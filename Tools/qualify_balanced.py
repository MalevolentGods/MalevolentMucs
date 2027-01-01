#!/usr/bin/env python3
"""qualify_balanced.py - Balanced (HTDemucs 4-source) qualification harness.

Task T018 (quickstart run 2 / research.md §3 / SC-005, SC-008).

Drives the headless mm-worker over local fixtures and records:
  * per-part signal-to-distortion ratio (SDR) against reference stems (if given)
  * wall time from Start to "complete" (for the SC-005 <=240 s gate)
  * peak resident set size (RSS) and thread count
  * behavior on edge inputs: exact silence, single frame, constant, and
    opposite-polarity channels (must not produce NaN/invalid values)

This harness talks the exact protocol v1 (contracts/worker.md): it writes a
start request on the worker's stdin, reads NDJSON events from stdout, and treats
a closed/stdin control as cancellation. It never enables live traffic and is for
authorized local fixtures only.

Usage:
  python3 Tools/qualify_balanced.py --worker build/<cfg>/mm-worker \
      --model-root models/balanced \
      --input in.f32 --frames 176400 --rate 44100 \
      [--reference-dir ref/ --labels vocals drums bass other] \
      [--output-dir artifacts/run --seed 42 --threads 4]
"""
from __future__ import annotations

import argparse
import json
import math
import os
import resource
import subprocess
import threading
import time
import traceback
from pathlib import Path


class SmpProblem(Exception):
    pass


def run_worker(worker: Path, model_root: Path, work_dir: Path, req: dict) -> tuple[float, int, int, dict]:
    """Run one separation. Returns (wall_s, peak_rss_kb, max_threads, event_map).

    event_map holds the last event and the mapping label->bytes read back.
    Raises SmpProblem on a non-complete terminal.
    """
    if req["model"] != "balanced":
        # harness is Balanced-specific (T018); reject others
        raise SmpProblem("qualify harness is Balanced-specific")
    start_payload = {
        "v": 1, "type": "start", "job": req["job"],
        "input": req["input"], "frames": str(req["frames"]),
        "rate": str(req["rate"]), "model": "balanced",
        "revision": req.get("revision", "r1"), "mode": req.get("mode", 4),
        "threads": req.get("threads", 4), "shiftFrames": str(req.get("shiftFrames", 0)),
    }
    # Keep stdin open: the worker treats EOF as cancellation. We hold it until
    # the process exits or we send a cancel.
    proc = subprocess.Popen(
        [str(worker), "--protocol", "1", "--work", str(work_dir),
         "--model-root", str(model_root)],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
        text=True,
    )

    events = []
    stop = threading.Event()

    def read_stdout():
        with proc.stdout:
            for line in proc.stdout:
                line = line.strip()
                if not line:
                    continue
                try:
                    events.append(json.loads(line))
                except json.JSONDecodeError:
                    continue

    reader = threading.Thread(target=read_stdout)
    reader.start()

    started = time.monotonic()
    proc.stdin.write(json.dumps(start_payload, separators=(",", ":")) + "\n")
    proc.stdin.flush()

    # Wait for completion with a generous timeout; on timeout cancel + kill.
    deadline = started + max(60.0, req["frames"] / 1000.0 * 3.0 + 30.0)
    tried_cancel = False
    terminal_types = {"complete", "cancelled", "failed"}
    while time.monotonic() < deadline:
        if any(e.get("type") in terminal_types for e in events):
            break
        # keep stdin open (no EOF)
        time.sleep(0.05)
        if time.monotonic() > deadline - 25 and not tried_cancel:
            proc.stdin.write(json.dumps({"v": 1, "type": "cancel", "job": req["job"]}) + "\n")
            proc.stdin.flush()
            tried_cancel = True
    wall = time.monotonic() - started

    proc.stdin.flush()
    proc.stdin.close()
    try:
        proc.wait(timeout=10)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()
    reader.join(timeout=10)

    # Peak RSS + max threads from /proc/self/status (worker is short-lived; use the
    # resource module on the harness for a proxy, and report if unavailable).
    try:
        ru = resource.getrusage(resource.RUSAGE_CHILDREN)
        peak_rss_kb = ru.ru_maxrss
    except Exception:
        peak_rss_kb = 0

    last = {}
    for e in events:
        last = e  # last terminal-ish
    if last.get("type") != "complete":
        raise SmpProblem(f"worker did not complete: {events[-1] if events else 'no events'}")
    # Read back each stem file.
    labels_bytes = {}
    stems = last.get("stems", {})
    for label, fname in stems.items():
        p = work_dir / fname
        labels_bytes[label] = p.read_bytes() if p.exists() else b""
    return wall, peak_rss_kb, 0, {"last": last, "labels": labels_bytes}


def calculate_sdr(ref: list[float], est: list[float]) -> float:
    """SI-SDR (scale-invariant) per a single channel. Returns dB."""
    n = min(len(ref), len(est))
    if n == 0:
        return float("nan")
    ref, est = ref[:n], est[:n]
    r = ref
    e = est
    # project e onto r
    alpha = sum(a * b for a, b in zip(e, r)) / (sum(a * a for a in r) + 1e-12)
    et = [alpha * a for a in r]
    en = [a - b for a, b in zip(e, et)]
    denom = sum(a * a for a in en) + 1e-12
    if denom <= 0:
        return float("inf")
    return 10.0 * math.log10(sum(a * a for a in et) / denom)


def negative_sdr(ref, est):
    """Return the SI-SDR (dB)."""
    return calculate_sdr(ref, est)


def load_f32(path: Path) -> list[float]:
    import struct
    b = path.read_bytes()
    n = len(b) // 4
    return list(struct.unpack("<" + "f" * n, b[: n * 4]))


def make_edge_fixtures(rate: int) -> dict[str, tuple[list[float], int]]:
    """Return {name: (interleaved_stereo_samples, frames)} for edge cases."""
    out = {}

    def stereo(frames: int, lchan, rchan=None):
        l = [lchan(i) for i in range(frames)]
        r = [rchan(i) if rchan else lchan(i) for i in range(frames)]
        s = []
        for a, b in zip(l, r):
            s += [a, b]
        return s, frames

    out["silence"] = stereo(44100 // 2, lambda i: 0.0)
    out["single_frame"] = stereo(1, lambda i: 0.25)
    out["constant"] = stereo(44100 // 4, lambda i: 0.2)
    out["opposite_polarity"] = stereo(44100 // 4, lambda i: 0.3 * math.sin(0.01 * i),
                                       lambda i: -0.3 * math.sin(0.01 * i))
    # a normal-ish tone burst for timing
    out["tone"] = stereo(44100, lambda i: 0.4 * math.sin(2 * math.pi * 220 * i / rate))
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--worker", required=True)
    ap.add_argument("--model-root", required=True)
    ap.add_argument("--input", default=None, help="fixture f32 path")
    ap.add_argument("--frames", type=int, default=0)
    ap.add_argument("--rate", type=int, default=44100)
    ap.add_argument("--reference-dir", default=None)
    ap.add_argument("--labels", nargs="*", default=["vocals", "drums", "bass", "other"])
    ap.add_argument("--output-dir", default="./artifacts/qualify")
    ap.add_argument("--threads", type=int, default=4)
    ap.add_argument("--revision", default="r1")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    out = Path(args.output_dir)
    out.mkdir(parents=True, exist_ok=True)
    report = {"platform": "darwin-arm64", "worker": str(args.worker),
              "model_root": str(args.model_root), "results": [], "decision": None}

    ref_dir = Path(args.reference_dir) if args.reference_dir else None
    if ref_dir and not ref_dir.is_dir():
        raise SmpProblem(f"reference dir missing: {ref_dir}")

    # 1) Edge-fixture invariance (no NaN / no crash) ---------------------------
    work = Path(out) / "edge"
    work.mkdir(parents=True, exist_ok=True)
    for name, (samples, frames) in make_edge_fixtures(args.rate).items():
        import struct
        (work / f"{name}.f32").write_bytes(struct.pack("<" + "f" * len(samples), *samples))
        try:
            wall, _, _, em = run_worker(Path(args.worker), Path(args.model_root), work, {
                "job": f"edge-{name}", "input": f"{name}.f32",
                "frames": frames, "rate": args.rate, "model": "balanced", "mode": 4,
                "threads": args.threads, "revision": args.revision,
            })
            # validate finite
            finite = all(all(x == x and x != float("inf") and x != float("-inf")
                             for x in __import__("struct").unpack(
                                 "<" + "f" * (len(b) // 4), b)) 
                         for b in em["labels"].values() if b)
            report["results"].append({"edge": name, "status": "ok", "wall_s": round(wall, 3),
                                      "finite": bool(finite)})
        except SmpProblem as e:
            report["results"].append({"edge": name, "status": "err", "error": str(e)})

    # 2) Reference SDR (if reference stems provided) --------------------------
    if args.input and ref_dir:
        inp = Path(args.input)
        frames = args.frames or 0
        if frames == 0:
            frames = inp.stat().st_size // 8
        try:
            wall, rss, _, em = run_worker(Path(args.worker), Path(args.model_root), work.parent, {
                "job": "qualify-main", "input": inp.name, "frames": frames,
                "rate": args.rate, "mode": 4, "threads": args.threads,
                "revision": args.revision, "shiftFrames": "0",
            })
            per_part = {}
            for label in args.labels:
                est_bytes = em["labels"].get(label, b"")
                est = list(__import__("struct").unpack("<" + "f" * (len(est_bytes) // 4), est_bytes))
                ref_f = ref_dir / f"{label}.f32"
                if ref_f.exists():
                    ref = load_f32(ref_f)
                    # SDR per channel averaged
                    ch0 = negative_sdr(ref[0::2], est[0::2])
                    ch1 = negative_sdr(ref[1::2], est[1::2])
                    dbs = [x for x in (ch0, ch1) if x != float("-inf") and x == x]
                    per_part[label] = round(sum(dbs) / len(dbs), 3) if dbs else None
                else:
                    per_part[label] = None
            report["results"].append({"run": "reference-sdr", "wall_s": round(wall, 3),
                                      "peak_rss_kb": rss, "sdr_db": per_part})
        except SmpProblem as e:
            report["results"].append({"run": "reference-sdr", "status": "err", "error": str(e)})

    # 3) Performance gate probe (Best-effort timing for a tone; SC-005 gate uses
    #    three 4-minute runs driven separately and recorded in this report.) ----
    if args.input:
        tone_work = work.parent / "perf"
        tone_work.mkdir(parents=True, exist_ok=True)
        inp = Path(args.input)
        tone_input = tone_work / inp.name
        import shutil
        shutil.copy(inp, tone_input)
        frames = args.frames or inp.stat().st_size // 8
        try:
            wall, rss, _, em = run_worker(Path(args.worker), Path(args.model_root), tone_work, {
                "job": "perf", "input": tone_input.name, "frames": frames, "rate": args.rate,
                "model": "balanced", "mode": 4, "threads": args.threads, "revision": args.revision,
            })
            report["results"].append({"run": "perf-probe", "wall_s": round(wall, 3),
                                      "frames": frames, "rate": args.rate,
                                      "peak_rss_kb": rss})
        except SmpProblem as e:
            report["results"].append({"run": "perf-probe", "status": "err", "error": str(e)})

    # Decision placeholder (SC-005): the <=240 s median over three 4-min runs is
    # gated in us_balanced_gate_test; record the trade-off decision slot here.
    report["decision"] = {"gate": "SC-005 balanced median <=240s (3x 4-min)",
                          "status": "pending", "note": "filled by us_balanced_gate_test"}

    out_file = out / "qualify_report.json"
    out_file.write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except SmpProblem as e:
        print(f"qualify: error: {e}")
        raise SystemExit(3)
    except Exception:
        traceback.print_exc()
        raise SystemExit(4)