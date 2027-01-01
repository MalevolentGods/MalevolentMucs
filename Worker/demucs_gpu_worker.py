"""Demucs separation on a graphics card, with PyTorch (Windows).

Runs in the app's private Python, started like the other workers:

    python -I demucs_gpu_worker.py --protocol 1 --work DIR --model-root DIR

It reads the same weight files as the built-in engine, and prepares the audio
the same way, so the stems are close to the processor's. There is no fallback
here: when it fails or crashes, the app splits with the built-in engine.

--self-test checks during setup that the graphics card computes what the
processor does. It needs no weight files.
"""

import argparse
import os
import struct
import sys
from fractions import Fraction
from pathlib import Path

sys.dont_write_bytecode = True  # a __pycache__ in the app would break its signature and MG Launcher's check
sys.path.insert(0, str(Path(__file__).resolve().parent))
from stem_fission_worker import Cancelled, Failure, Recording, StemFiles, serve  # the protocol

RATE = 44100
FOUR = ["drums", "bass", "other", "vocals"]
SIX = FOUR + ["guitar", "piano"]
# Per model: its weight files and their magic numbers. High quality has one
# network for each part, and only that part is taken from it.
MODELS = {
    "balanced": [("demucs.ggml", 0x646D6334, None)],
    "demucs-fast": [("demucs.ggml", 0x646D6333, None)],
    "demucs-high-quality": [(f"{part}.ggml", 0x646D6334, part) for part in FOUR],
    "demucs-extended": [("demucs.ggml", 0x646D6336, None)],
}


def gpu():
    import torch

    if torch.cuda.is_available():  # NVIDIA, and AMD's build
        return "cuda"
    if hasattr(torch, "xpu") and torch.xpu.is_available():
        return "xpu"
    raise Failure("INFERENCE_FAILED", "PyTorch found no graphics card", "load")


def network(magic):
    """An untrained network of the shape the weight file was made from."""
    if magic == 0x646D6333:
        from demucs.hdemucs import HDemucs

        return HDemucs(sources=FOUR, channels=48, segment=Fraction(39, 5))
    from demucs.htdemucs import HTDemucs

    return HTDemucs(
        sources=SIX if magic == 0x646D6336 else FOUR, segment=Fraction(39, 5), dconv_mode=3,
        bottom_channels=0 if magic == 0x646D6336 else 512, t_sparse_attn_window=400)


def load(path, magic):
    """demucs.cpp's file: the magic number, then each tensor's shape, name and
    half-precision values, under the names PyTorch uses."""
    import numpy as np
    import torch

    model = network(magic)
    wanted = model.state_dict()
    state = {}
    try:
        with open(path, "rb") as file:
            if struct.unpack("<I", file.read(4))[0] != magic:
                raise ValueError("another model")
            while head := file.read(8):
                dims, length = struct.unpack("<ii", head)
                shape = struct.unpack(f"<{dims}i", file.read(4 * dims))
                name = file.read(length).decode()
                count = 1
                for size in shape:
                    count *= size
                values = np.frombuffer(file.read(2 * count), np.float16).astype(np.float32)
                state[name] = torch.from_numpy(values).reshape(wanted[name].shape)
        model.load_state_dict(state)
    except (OSError, ValueError, KeyError, RuntimeError, struct.error) as error:
        raise Failure("MODEL_INVALID", f"{Path(path).name}: {error}") from error
    return model.eval()


class Mix:
    """The recording prepared like in the built-in engine: level by the mono mix, and
    half a second of silence in front. Read from the disk where it is needed."""

    def __init__(self, path, frames):
        import numpy as np

        self.recording = Recording(path, frames)
        self.lead = RATE // 2
        self.length = self.lead + frames
        blocks = [(at, min(frames, at + (1 << 20))) for at in range(0, frames, 1 << 20)]
        mono = lambda block: self.recording.read(*block).numpy().astype(np.float64).mean(0)
        self.mean = float(sum(mono(b).sum() for b in blocks) / frames)
        spread = sum(((mono(b) - self.mean) ** 2).sum() for b in blocks)
        self.deviation = float((spread / (frames - 1)) ** 0.5) if frames > 1 else 0.0
        self.silent = not any(self.recording.read(*b).any() for b in blocks)

    def read(self, start, end):
        """Samples of the prepared mix as a tensor [1, 2, samples]."""
        import torch

        audio = self.recording.read(max(0, start - self.lead), max(0, end - self.lead))
        silence = torch.zeros(2, end - start - audio.shape[1])
        return ((torch.cat((silence, audio), 1) - self.mean) / (self.deviation or 1.0))[None]


def separate(model, mix, device, emit):
    """demucs.apply.apply_model over windows of one segment that overlap by a quarter,
    with the same result, but only one window is in memory. `emit` receives the
    finished samples in order, as a tensor [sources, 2, samples]."""
    import torch
    from demucs.apply import TensorChunk, apply_model

    segment = int(model.samplerate * model.segment)
    stride = int(0.75 * segment)
    weight = torch.cat([torch.arange(1, segment // 2 + 1, device=device),
                        torch.arange(segment - segment // 2, 0, -1, device=device)])
    weight = weight / weight.max()
    total = torch.zeros(len(model.sources), 2, segment)  # from `start` on
    weights = torch.zeros(segment)
    for start in range(0, mix.length, stride):
        size = min(segment, mix.length - start)
        # A short window is filled up with the audio around it.
        first, last = max(0, start - segment), min(mix.length, start + 2 * segment)
        window = TensorChunk(mix.read(first, last), start - first, size)
        out = apply_model(model, window, shifts=0, split=False, device=device)[0]
        total[..., :size] += (weight[:size] * out).cpu()
        weights[:size] += weight[:size].cpu()
        # No later window reaches the samples before the next one starts.
        done = min(stride, size)
        emit(total[..., :done] / weights[:done])
        total = torch.cat((total[..., stride:], torch.zeros_like(total[..., :stride])), -1)
        weights = torch.cat((weights[stride:], torch.zeros(stride)))


def split(request, work, root, cancelled, progress):
    import torch

    device = gpu()
    frames = int(request["frames"])
    mix = Mix(work / request["input"], frames)
    specs = MODELS[request["model"]]
    names = SIX if specs[0][1] == 0x646D6336 else FOUR
    total = 1
    finished = 0

    def check(*_):
        if cancelled.is_set():
            raise Cancelled

    def counted(*_):
        nonlocal finished
        getattr(torch, device).synchronize()  # so progress is real
        finished += 1
        progress("separate", min(frames, frames * finished // total), frames)

    with StemFiles(work, names) as files:
        progress("separate", 0, frames)
        for file, magic, only in specs:
            check()
            model = load(root / file, magic)
            wanted = [(index, name) for index, name in enumerate(names) if only in (None, name)]
            if mix.silent:
                for start in range(0, frames, 1 << 20):
                    for _, name in wanted:
                        files.write(name, torch.zeros(2, min(1 << 20, frames - start)))
                continue
            total = len(specs) * len(range(0, mix.length, int(0.75 * int(RATE * model.segment))))
            model.register_forward_pre_hook(check)
            model.register_forward_hook(counted)
            skip = mix.lead

            def emit(block):
                nonlocal skip
                dropped = min(skip, block.shape[-1])
                skip -= dropped
                for index, name in wanted:
                    files.write(name, block[index, :, dropped:] * mix.deviation + mix.mean)

            with torch.inference_mode():
                separate(model, mix, device, emit)
        check()
        return files.names, "gpu"


def check_request(request):
    ok = (
        request.get("v") == 1
        and request.get("type") == "start"
        and request.get("model") in MODELS
        and int(request.get("rate", 0)) == RATE
        and int(request.get("shiftFrames", 0)) == 0
        and int(request.get("frames", 0)) > 0
        and Path(request["input"]).name == request["input"]
    )
    if not ok:
        raise Failure("BAD_REQUEST", "unsupported request")


def self_test():
    """One window through an untrained network, on the card and the processor."""
    import torch

    device = gpu()
    torch.manual_seed(1)
    model = network(0x646D6334).eval()
    mix = torch.randn(1, 2, 3 * RATE)
    with torch.inference_mode():
        here = model(mix)
        there = model.to(device)(mix.to(device)).cpu()
    difference = ((here - there).abs().max() / here.abs().max()).item()
    print(f"{device}: largest difference from the CPU {difference:.6f}")
    if not difference < 0.01:  # false for NaN
        raise Failure("INFERENCE_FAILED", "the graphics card computes something else", "load")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--protocol", type=int, default=1, choices=(1,))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--model-root", type=Path)
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        try:
            self_test()
        except Exception as error:
            print(f"{type(error).__name__}: {error}", file=sys.stderr)
            return 1
        return 0
    if options.work is None or options.model_root is None:
        parser.error("--work and --model-root are required")
    return serve(options.work, options.model_root, check_request, split)


if __name__ == "__main__":
    status = main()
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(status)  # the reader thread may still wait on stdin
