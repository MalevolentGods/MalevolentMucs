"""Stem Fission separation worker (contracts/worker.md, protocol v1).

Runs in the app's private Python environment, never in the user's own. The host
starts it like mm-worker:

    python -I stem_fission_worker.py --protocol 1 --work DIR --model-root DIR

The model root holds the verified weights of one model. Nothing is downloaded
here. During setup the host runs it once with --self-test KEY, which loads the
model, tries a short sound, and records in device.txt where the model runs.

With --device cuda it runs on an AMD card, from the Python of GPU support
(Windows), and has no CPU path: the app has its own for that.
"""

import argparse
import functools
import json
import os
import queue
import sys
import threading
from pathlib import Path

os.environ.setdefault("PYTORCH_ENABLE_MPS_FALLBACK", "1")

# Quality profiles are fixed by contracts/worker.md.
VARIANTS = {
    "stem-fission-v1-small": ("v1-Small", "medium"),
    "stem-fission-v1-large": ("v1-Large", "highest"),
}
RATE = 44100


class Failure(Exception):
    def __init__(self, code, detail, stage="load"):
        super().__init__(detail)
        self.code, self.stage = code, stage


class Cancelled(Exception):
    pass


def candidate_devices():
    import torch

    if torch.cuda.is_available():
        yield "cuda"
    if torch.backends.mps.is_available():
        yield "mps"
    yield "cpu"


def load(key, root, device):
    import torch
    from stem_fission.models import MODELS
    from stem_fission.pipeline import StemSeparator

    variant, quality = VARIANTS[key]
    spec = MODELS[variant]
    for name in (spec.encoder_weights, *spec.separator_weights.values()):
        if not (root / name).is_file():  # from_pretrained would download it
            raise Failure("MODEL_INVALID", f"missing weights: {name}")
    # On an Apple GPU, half precision makes Large about three times as fast as
    # float32, in half the memory. bfloat16, the package's choice for CUDA, is as fast
    # there but too far from the CPU's result for the self-test.
    # AMD's build on Windows is like the Apple GPU: float16 is accurate there
    # (largest difference 0.003 on a Radeon RX 7900 XTX), bfloat16 is not (0.027).
    cuda = torch.float16 if torch.version.hip else torch.bfloat16
    dtype = {"cuda": cuda, "mps": torch.float16}.get(device, torch.float32)
    return StemSeparator.from_pretrained(variant, quality=quality, device=device, dtype=dtype, weights_dir=root)


def is_out_of_memory(error):
    return isinstance(error, MemoryError) or "out of memory" in str(error).lower()


def self_test(key, root):
    """Finds the fastest device that gives the same result as the CPU."""
    import torch

    time = torch.arange(3 * RATE) / RATE
    tone = 0.2 * torch.sin(2 * torch.pi * 110 * time) + 0.1 * torch.sin(2 * torch.pi * 880 * time)
    sound = torch.stack((tone, 0.8 * tone))

    def run(device):
        # One chunk at the lightest setting: this checks the device, not the quality.
        separator = load(key, root, device)
        separator.passes = 1
        return torch.stack(list(separator.separate(sound, RATE).values()))

    reference = run("cpu")
    if not reference.isfinite().all():
        raise Failure("INFERENCE_FAILED", "the model returned invalid audio", "separate")
    chosen = "cpu"
    for device in candidate_devices():
        if device == "cpu":
            break
        try:
            difference = (run(device) - reference).abs().max().item()
        except Exception as error:  # fall back to the next device
            print(f"{device}: {error}", file=sys.stderr)
            continue
        print(f"{device}: largest difference from the CPU {difference:.6f}", file=sys.stderr)
        if difference < 0.02:  # false for NaN
            chosen = device
            break
    (root / "device.txt").write_text(chosen)
    print(json.dumps({"device": chosen}))


def pick_device(request, root):
    """The CPU when the user chose it, else what the self-test found."""
    if request.get("device", "cpu") == "cpu":
        return "cpu"
    try:
        return (root / "device.txt").read_text().strip()
    except OSError:
        return next(candidate_devices())


class StemFiles:
    """The stems as interleaved stereo files, written as the audio is finished, so
    that memory does not grow with the length of a recording."""

    def __init__(self, work, names):
        self.names = {name: f"{name}.f32" for name in names}
        self.files = {name: open(work / file, "wb") for name, file in self.names.items()}

    def write(self, name, block):
        """Takes the next samples of a stem, as a tensor [2, samples]."""
        import torch

        if not block.isfinite().all():
            raise Failure("INFERENCE_FAILED", f"invalid audio in {name}", "separate")
        interleaved = block.T.contiguous().flatten()
        data = bytearray(4 * interleaved.numel())
        if data:
            torch.frombuffer(data, dtype=torch.float32).copy_(interleaved)
        self.files[name].write(data)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        for file in self.files.values():
            file.close()


class Recording:
    """The input file, [2, samples], read from the disk where it is needed."""

    def __init__(self, path, frames):
        if path.stat().st_size != 8 * frames:
            raise Failure("INPUT_INVALID", "the audio does not match the request")
        self.file = open(path, "rb")
        self.frames = frames
        for start in range(0, frames, 1 << 20):
            if not self.read(start, min(frames, start + (1 << 20))).isfinite().all():
                raise Failure("INPUT_INVALID", "the audio is not valid")

    def read(self, start, end):
        import torch

        if start == end:
            return torch.zeros(2, 0)
        self.file.seek(8 * start)
        data = bytearray(self.file.read(8 * (end - start)))
        return torch.frombuffer(data, dtype=torch.float32).view(-1, 2).T.contiguous()

    def reflected(self, start, end):
        """The same, but the ends of the recording are mirrors."""
        import torch

        last = self.frames - 1
        at = torch.arange(start, end).abs()
        at = torch.where(at > last, 2 * last - at, at)
        first = int(at.min())
        return self.read(first, int(at.max()) + 1)[:, at - first]


def separate_song(separator, recording, mode, work):
    """StemSeparator.separate for both released models, with the same result, but
    only the chunks that overlap are in memory. Returns the stem files."""
    import torch
    from stem_fission.pipeline import CHUNK_LENGTH

    frames = recording.frames
    hop = CHUNK_LENGTH // separator.overlap
    margin = CHUNK_LENGTH - hop
    padding = margin if frames > 2 * margin else 0  # the song is extended by reflection
    length = frames + 2 * padding
    made = [stem for stems in separator.separators for stem in stems]
    names = ("vocals", "accompaniment") if mode == 2 else separator.stems
    total = torch.zeros(len(made), 2, CHUNK_LENGTH)  # from `start` on
    weight = torch.zeros(CHUNK_LENGTH)

    with StemFiles(work, names) as files:
        for start in range(0, padding + frames, hop):
            end = min(start + CHUNK_LENGTH, length)
            size = end - start
            window = separator._window(size, first=start == 0, last=end == length)
            chunk = recording.reflected(start - padding, end - padding)
            total[..., :size] += (window * separator._separate_chunk(chunk.to(separator.device))).cpu()
            weight[:size] += window.cpu()

            # No later chunk reaches the samples before the next one starts.
            done = hop if start + hop < padding + frames else size
            skip = min(done, max(0, padding - start))
            stop = max(skip, min(done, padding + frames - start))
            if stop > skip:
                estimates = total[..., skip:stop] / weight[skip:stop]
                stems = dict(zip(made, estimates))
                if separator.residual in separator.stems:
                    at = start + skip - padding
                    stems[separator.residual] = recording.read(at, at + stop - skip) - sum(stems.values())
                if mode == 2:
                    stems["accompaniment"] = stems["drums"] + stems["bass"] + stems["other"]
                for name in names:
                    files.write(name, stems[name])
            total = torch.cat((total[..., hop:], torch.zeros_like(total[..., :hop])), -1)
            weight = torch.cat((weight[hop:], torch.zeros(hop)))
        return files.names


def separate(request, work, root, device, cancelled, progress):
    import torch

    frames = int(request["frames"])
    recording = Recording(work / request["input"], frames)

    if device == "cpu":
        torch.set_num_threads(max(1, int(request["threads"])))
    separator = load(request["model"], root, device)

    def check(*_):
        if cancelled.is_set():
            raise Cancelled

    # Between layers too: one chunk of the large model takes seconds.
    for module in (*separator.encoder.blocks, *(l for s in separator.separators.values() for l in s.layers)):
        module.register_forward_pre_hook(check)

    # Count the chunks that separate_song will separate.
    from stem_fission.pipeline import CHUNK_LENGTH

    hop = CHUNK_LENGTH // separator.overlap
    margin = CHUNK_LENGTH - hop
    chunks = len(range(0, (margin if frames > 2 * margin else 0) + frames, hop))
    finished = 0
    separate_chunk = separator._separate_chunk

    def counted(chunk):
        nonlocal finished
        check()
        result = separate_chunk(chunk)
        if not result.isfinite().all():  # too loud for half precision: go on in full
            for module in (separator.encoder, *separator.separators.values()):
                module.float()
            result = separate_chunk(chunk)
        if result.device.type != "cpu":
            result = result.cpu().to(result.device)  # waits for the GPU, so progress is real
        finished += 1
        progress("separate", min(frames, frames * finished // chunks), frames)
        return result

    separator._separate_chunk = counted
    progress("separate", 0, frames)
    with torch.inference_mode():
        return separate_song(separator, recording, request["mode"], work)


def check_request(request):
    ok = (
        request.get("v") == 1
        and request.get("type") == "start"
        and request.get("model") in VARIANTS
        and request.get("mode") in (2, 4)
        and request.get("device", "cpu") in ("cpu", "gpu")
        and int(request.get("rate", 0)) == RATE
        and int(request.get("shiftFrames", 0)) == 0
        and int(request.get("frames", 0)) > 0
        and int(request.get("threads", 0)) > 0
        and Path(request["input"]).name == request["input"]
    )
    if not ok:
        raise Failure("BAD_REQUEST", "unsupported request")


def split(request, work, root, cancelled, progress, forced=None):
    """Returns the stem files and the device that made them."""
    if forced:
        return separate(request, work, root, forced, cancelled, progress), "gpu"
    device = pick_device(request, root)
    try:
        files = separate(request, work, root, device, cancelled, progress)
    except RuntimeError as error:
        # The CPU needs even more memory, so it cannot help when that ran out.
        if device == "cpu" or cancelled.is_set() or is_out_of_memory(error):
            raise
        print(f"{device}: {error}; continuing on the CPU", file=sys.stderr)
        device = "cpu"
        files = separate(request, work, root, device, cancelled, progress)
    return files, "cpu" if device == "cpu" else "gpu"


def serve(work, root, check=check_request, run=split):
    """Protocol v1 over stdin and stdout. Also used by demucs_gpu_worker.py."""
    # Libraries may print. Only events may reach the host.
    events = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)
    # Read the control pipe under another number and leave standard input empty.
    # On Windows, a library that looks at standard input while a thread waits on
    # it hangs until the next line arrives.
    control = os.fdopen(os.dup(0), "r", encoding="utf-8")
    os.dup2(os.open(os.devnull, os.O_RDONLY), 0)

    lines = queue.Queue()
    cancelled = threading.Event()

    def read():
        for number, line in enumerate(control):
            if number == 0:
                lines.put(line)
            elif '"cancel"' in line:
                cancelled.set()
        lines.put("")
        cancelled.set()  # a closed control pipe cancels

    threading.Thread(target=read, daemon=True).start()

    job = "x"

    def emit(kind, **fields):
        events.write(json.dumps({"v": 1, "type": kind, "job": job, **fields}, separators=(",", ":")) + "\n")
        events.flush()

    def progress(stage, done, total):
        emit("progress", stage=stage, done=done, total=total)

    try:
        try:
            request = json.loads(lines.get())
            job = str(request["job"])
            check(request)
        except (ValueError, KeyError, TypeError, AttributeError) as error:
            raise Failure("BAD_REQUEST", str(error)) from error
        emit("accepted")
        progress("load", 0, 1)
        files, device = run(request, work, root, cancelled, progress)
        if cancelled.is_set():
            raise Cancelled
        emit("complete", frames=int(request["frames"]), rate=RATE, channels=2, stems=files,
             device=device)
        return 0
    except Cancelled:
        emit("cancelled")
        return 2
    except Exception as error:
        if cancelled.is_set():
            emit("cancelled")
            return 2
        code, stage = "INFERENCE_FAILED", "separate"
        if isinstance(error, Failure):
            code, stage = error.code, error.stage
        elif is_out_of_memory(error):
            code = "RESOURCE_LIMIT"
        elif isinstance(error, OSError):
            code = "IO_ERROR"
        print(f"worker: {type(error).__name__}: {error}", file=sys.stderr)
        emit("failed", stage=stage, code=code, retryable=False)
        return 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--protocol", type=int, default=1, choices=(1,))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--model-root", type=Path, required=True)
    parser.add_argument("--self-test", choices=VARIANTS)
    parser.add_argument("--device", choices=("cuda",))
    options = parser.parse_args()
    if options.self_test:
        try:
            self_test(options.self_test, options.model_root)
        except Exception as error:
            print(f"{type(error).__name__}: {error}", file=sys.stderr)
            return 1
        return 0
    if options.work is None:
        parser.error("--work is required")
    return serve(options.work, options.model_root, run=functools.partial(split, forced=options.device))


if __name__ == "__main__":
    status = main()
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(status)  # the reader thread may still wait on stdin
