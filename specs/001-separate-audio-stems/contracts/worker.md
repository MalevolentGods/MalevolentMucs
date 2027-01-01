# Native separation worker contract v1

The host launches one `mm-worker --protocol 1` per job with a private working
directory and a read-only model root. No network or GUI is required. The headless
test harness uses the same contract. The host owns every path and publishes results.

## Transport

Use UTF-8 newline-delimited JSON over stdin and stdout. Each line is one object
up to 64 KiB including newline. Require integer `v`, string `type` and a matching
opaque `job`. Counts are decimal strings representing unsigned 64-bit integers.
Reserve stderr for bounded, redacted diagnostics. Send audio only through files.
Reject unsupported versions, unknown message types, duplicate keys, missing fields,
escape paths, links and invalid lengths. Ignore extra optional fields within v1.

## Requests

The first message is start. Only cancel may follow. Examples show a one-second
fixture and the optional cancellation request.

```json
{"v":1,"type":"start","job":"j17","input":"input.f32","frames":"44100","rate":44100,"model":"balanced","revision":"r1","mode":4,"threads":4,"shiftFrames":0}
{"v":1,"type":"cancel","job":"j17"}
```

`input` is a basename for headerless little-endian interleaved stereo float32.
Require exactly frames × 8 bytes, finite samples, a matching verified installed
model key and sample rate, a compatible mode from the model's advertised modes
(current engines advertise 2 or 4; Extended advertises 2 or 6), a positive bounded thread budget and an
engine-specific shift. On the CPU, Demucs splits `threads` windows at the same time, 2 GB or more
each, with the same result for every value. For HTDemucs use 44100 Hz and 0–22050 shift
frames. The example revisions illustrate protocol semantics.
Resolve only catalog-approved keys. The worker never accepts a URL or export path.

`device` is optional: `"gpu"` or `"cpu"`, default `"cpu"`. Reject other values. An
engine that cannot use the GPU, or loses it during a job, continues on the CPU, so a
GPU problem never fails a job. The exception is Stem Fission running out of memory:
it needs even more on the CPU, so it reports `RESOURCE_LIMIT`. `complete` then carries the device that finished the job.

On Windows the built-in engine has no GPU path. With GPU support installed, a `"gpu"`
request for a Demucs model goes to `demucs_gpu_worker.py`, which speaks this protocol
and has no CPU path of its own. When it ends any other way than `complete` or a
cancel, a crash included, the host sends the job to `mm-worker` with `"cpu"`.
Stem Fission on an AMD card goes the same way: `stem_fission_worker.py --device cuda`
first, then the ordinary Stem Fission worker on the CPU.

### Stem Fission dispatch

```json
{"v":1,"type":"start","job":"j18","input":"input.f32","frames":"352800","rate":44100,"model":"stem-fission-v1-small","revision":"r1","mode":4,"threads":4,"shiftFrames":0}
```

Resolve the exact installed key and revision before loading. Bind
`stem-fission-v1-small` to the medium profile and `stem-fission-v1-large` to highest.
Both take stereo float at 44100 Hz, mode 2 or 4, and zero shift. Reject another mode,
nonzero shift or a mismatched bundle as a failure. No fallback. Keep progress in
finalized frames across the whole song, including when running several passes.

Map Small's joint output in drums, bass, other, vocals order to named files.
For Large, subtract the three aligned estimates from the input at the worker rate
to form other. Two-part output is `vocals` and `accompaniment` (drums + bass + other).
Use the same completion and cancellation rules for all engines.

## Events and completion

```json
{"v":1,"type":"accepted","job":"j17"}
{"v":1,"type":"progress","job":"j17","stage":"separate","done":"22050","total":"44100"}
{"v":1,"type":"complete","job":"j17","frames":"44100","rate":44100,"channels":2,"stems":{"vocals":"vocals.f32","drums":"drums.f32","bass":"bass.f32","other":"other.f32"}}
```

Send accepted once after validation. During load, separate and finalize, emit
monotone progress within each stage using a stable total and done ≤ total. Count
finalized model frames for separate. No percentage is required for unknown work.
Close staged files before complete. Output shares input encoding and length.

Exactly one terminal event is allowed. Alternative examples follow.

```json
{"v":1,"type":"cancelled","job":"j17"}
{"v":1,"type":"failed","job":"j17","stage":"load","code":"MODEL_INVALID","retryable":false}
```

Exit 0 for complete, 2 for cancelled, 1 for failed. A rejected request may fail
before acceptance. Map errors to `BAD_REQUEST`, `MODEL_INVALID`, `INPUT_INVALID`,
`RESOURCE_LIMIT`, `IO_ERROR` or `INFERENCE_FAILED`. The host supplies localized
remedies. Any unparseable stream, mismatched exit, extra terminal, premature EOF
or invalid output becomes a host failure. Require complete, clean exit and independent
file checks before committing the set. Stale events cannot change a newer job.

Acknowledge Cancel in the UI within one second, send cancel, and stop scheduling
segments. Repeated cancellation is harmless. If still alive after five seconds,
terminate the owned child tree, reap and clean private scratch. Treat a closed
control pipe as cancellation. Exercise graceful and forced shutdown on both OSes.
A cancelled job cannot become ready through a late complete event.
