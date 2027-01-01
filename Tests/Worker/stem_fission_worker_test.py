"""Protocol test for Worker/stem_fission_worker.py with tiny random models.

Run it with the Python that the app installs, or any with stem-fission:

    python Tests/Worker/stem_fission_worker_test.py
"""

import json
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

import torch

WORKER = Path(__file__).resolve().parents[2] / "Worker" / "stem_fission_worker.py"

# Shrinks the released models, then runs the worker as the host would.
TINY = """
import dataclasses, runpy, sys
from stem_fission import models
for name, model in list(models.MODELS.items()):
    separator = dataclasses.replace(model.separator, dim=64, heads=1, bands=8, spectral_dim=16, spectral_heads=2, feature_layers=3)
    models.MODELS[name] = dataclasses.replace(
        model, encoder=dataclasses.replace(model.encoder, dim=128, depth=2, heads=2), separator=separator)
"""
RUN = TINY + "sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name='__main__')"
MAKE = TINY + """
import torch
from stem_fission.encoder import AudioEncoder
from stem_fission.separator import Separator
torch.manual_seed(1)
for name in ("v1-Small", "v1-Large"):
    m = models.MODELS[name]
    parts = [(AudioEncoder(m.encoder), m.encoder_weights)] + [(Separator(m.separator), w) for w in m.separator_weights.values()]
    for module, file in parts:
        for p in module.parameters():
            torch.nn.init.normal_(p, std=0.02)
        torch.save(module.state_dict(), sys.argv[1] + "/" + file)
"""
RATE = 44100


class WorkerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.root = Path(cls.folder.name) / "models"
        cls.root.mkdir()
        subprocess.run([sys.executable, "-c", MAKE, str(cls.root)], check=True, stderr=subprocess.DEVNULL)
        (cls.root / "device.txt").write_text("cpu")

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def setUp(self):
        self.work = Path(tempfile.mkdtemp(dir=self.folder.name))

    def start(self, frames=10 * RATE, root=None, **changes):
        torch.manual_seed(0)
        self.audio = 0.1 * torch.randn(2 * frames)
        data = bytearray(4 * self.audio.numel())
        torch.frombuffer(data, dtype=torch.float32).copy_(self.audio)
        (self.work / "input.f32").write_bytes(data)
        # Written like serialize_start in Source/Jobs/separation.cpp.
        request = {"v": 1, "type": "start", "job": "app-1", "input": "input.f32", "frames": str(frames),
                   "rate": str(RATE), "model": "stem-fission-v1-small", "revision": "r", "mode": 4,
                   "threads": 2, "shiftFrames": "0", **changes}
        process = subprocess.Popen(
            [sys.executable, "-c", RUN, str(WORKER), "--protocol", "1", "--work", str(self.work),
             "--model-root", str(root or self.root)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(lambda: [stream.close() for stream in (process.stdin, process.stdout, process.stderr)])
        process.stdin.write(json.dumps(request) + "\n")
        process.stdin.flush()
        return process

    def events(self, process):
        events = [json.loads(line) for line in process.stdout]
        self.assertTrue(all(e["v"] == 1 and e["job"] == "app-1" for e in events), events)
        return events, process.wait(timeout=30)

    def stem(self, name):
        return torch.frombuffer(bytearray((self.work / name).read_bytes()), dtype=torch.float32)

    def test_four_parts(self):
        for model in ("stem-fission-v1-small", "stem-fission-v1-large"):
            events, status = self.events(self.start(model=model))
            self.assertEqual((status, events[0]["type"], events[-1]["type"]), (0, "accepted", "complete"), events)
            progress = [e["done"] for e in events if e["type"] == "progress" and e["stage"] == "separate"]
            self.assertEqual(progress, sorted(progress))
            self.assertEqual((progress[0], progress[-1]), (0, 10 * RATE))
            stems = events[-1]["stems"]
            self.assertEqual(set(stems), {"vocals", "drums", "bass", "other"})
            audio = {name: self.stem(file) for name, file in stems.items()}
            self.assertTrue(all(a.shape == self.audio.shape for a in audio.values()))
            if model.endswith("large"):  # "other" is what the three networks leave
                self.assertLess((sum(audio.values()) - self.audio).abs().max(), 1e-5)

    def test_two_parts_are_the_same_audio(self):
        self.events(self.start())
        four = {name: self.stem(f"{name}.f32") for name in ("vocals", "drums", "bass", "other")}
        events, _ = self.events(self.start(mode=2))
        self.assertEqual(set(events[-1]["stems"]), {"vocals", "accompaniment"})
        self.assertTrue(torch.allclose(self.stem("vocals.f32"), four["vocals"], atol=1e-5))
        rest = four["drums"] + four["bass"] + four["other"]
        self.assertTrue(torch.allclose(self.stem("accompaniment.f32"), rest, atol=1e-5))

    def test_device(self):
        def device(found, **changes):
            (self.root / "device.txt").write_text(found)
            events, _ = self.events(self.start(frames=500, **changes))
            self.assertEqual(events[-1]["type"], "complete", events)
            return events[-1]["device"]
        try:
            self.assertEqual(device("broken"), "cpu")  # the CPU was asked for: the GPU stays unused
            self.assertEqual(device("cpu", device="gpu"), "cpu")
            self.assertEqual(device("broken", device="gpu"), "cpu")  # a GPU that fails
            if torch.backends.mps.is_available():
                self.assertEqual(device("mps", device="gpu"), "gpu")
        finally:
            (self.root / "device.txt").write_text("cpu")

    def test_short_recording(self):
        events, _ = self.events(self.start(frames=500))
        self.assertEqual(events[-1]["type"], "complete", events)

    def test_cancel(self):
        for close in (False, True):
            process = self.start(frames=600 * RATE)
            for line in process.stdout:
                if '"separate"' in line:
                    break
            if close:
                process.stdin.close()
            else:
                process.stdin.write('{"v":1,"type":"cancel","job":"app-1"}\n')
                process.stdin.flush()
            asked = time.monotonic()
            events, status = self.events(process)
            self.assertEqual((events[-1]["type"], status), ("cancelled", 2))
            self.assertLess(time.monotonic() - asked, 5)

    def test_failures(self):
        empty = self.work / "empty"
        empty.mkdir()
        for changes, code in (({"mode": 6}, "BAD_REQUEST"), ({"device": "tpu"}, "BAD_REQUEST"), ({"shiftFrames": "5"}, "BAD_REQUEST"),
                              ({"model": "balanced"}, "BAD_REQUEST"), ({"input": "../x"}, "BAD_REQUEST"),
                              ({"root": empty}, "MODEL_INVALID"), ({"frames": 9, "input": "missing"}, "IO_ERROR")):
            events, status = self.events(self.start(**changes))
            self.assertEqual((events[-1]["type"], events[-1]["code"], status), ("failed", code, 1), changes)
        self.assertEqual(list(empty.iterdir()), [], "nothing may be downloaded during a separation")

    def test_self_test(self):
        (self.root / "device.txt").unlink()
        result = subprocess.run([sys.executable, "-c", RUN, str(WORKER), "--model-root", str(self.root),
                                 "--self-test", "stem-fission-v1-small"], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn((self.root / "device.txt").read_text(), ("cpu", "mps", "cuda"))


if __name__ == "__main__":
    unittest.main()
