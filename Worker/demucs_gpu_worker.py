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

sys.path.insert(0, str(Path(__file__).resolve().parent))
from stem_fission_worker import Cancelled, Failure, serve  # the protocol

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


def split(request, work, root, cancelled, progress):
    import numpy as np
    import torch
    from demucs.apply import apply_model

    device = gpu()
    frames = int(request["frames"])
    audio = np.fromfile(work / request["input"], np.float32)
    if audio.size != 2 * frames or not np.isfinite(audio).all():
        raise Failure("INPUT_INVALID", "the audio does not match the request")
    audio = audio.reshape(-1, 2)

    # The built-in engine's preparation: level by the mono mix, and half a second
    # of silence in front, which is dropped from the result.
    mono = audio.astype(np.float64).mean(1)
    mean, deviation = float(mono.mean()), float(mono.std(ddof=1)) if frames > 1 else 0.0
    lead = RATE // 2
    silent = not audio.any()
    padded = np.concatenate([np.zeros((lead, 2), np.float32), audio])
    mix = torch.from_numpy(((padded - mean) / (deviation or 1.0)).astype(np.float32).T.copy())[None]

    specs = MODELS[request["model"]]
    names = SIX if specs[0][1] == 0x646D6336 else FOUR
    total = 0
    finished = 0

    def check(*_):
        if cancelled.is_set():
            raise Cancelled

    def counted(*_):
        nonlocal finished
        getattr(torch, device).synchronize()  # so progress is real
        finished += 1
        progress("separate", min(frames, frames * finished // total), frames)

    stems = {}
    progress("separate", 0, frames)
    for file, magic, only in specs:
        check()
        model = load(root / file, magic)
        if not silent:
            # apply_model takes windows of one segment, a quarter overlapping.
            stride = int(0.75 * int(RATE * model.segment))
            total = len(specs) * len(range(0, mix.shape[-1], stride))
            model.register_forward_pre_hook(check)
            model.register_forward_hook(counted)
            with torch.inference_mode():
                out = apply_model(model, mix, shifts=0, split=True, overlap=0.25, device=device, progress=False)[0]
            out = (out.cpu().numpy() * deviation + mean).transpose(0, 2, 1)[:, lead:]
        for index, name in enumerate(names):
            if only in (None, name):
                stems[name] = np.zeros((frames, 2), np.float32) if silent else out[index].astype(np.float32)

    files = {}
    for name, stem in stems.items():
        check()
        if stem.shape != (frames, 2) or not np.isfinite(stem).all():
            raise Failure("INFERENCE_FAILED", f"invalid audio in {name}", "separate")
        files[name] = f"{name}.f32"
        stem.tofile(work / files[name])
    return files, "gpu"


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
