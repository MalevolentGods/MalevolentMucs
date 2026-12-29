# Phase 0 research — Malevolent Mucs

2026-12-24 · [Plan](plan.md) · [Approved scope](spec.md)

The decisions below resolve the design questions. Model rights records, profiling and
acceptance results require separate evidence. No model or video was downloaded.

## 1. Can the required signed-out YouTube workflow ship?

**Decision updated 2026-12-29.** The maintainer removed the internal platform
authorization prerequisite for personal research. Require per-video confirmation
of content rights before network access. Use creator-owned fixtures for signed-out
public and unlisted trials. Keep offline doubles for repeatable negative tests.

**External considerations.** [YouTube terms](https://www.youtube.com/static?template=terms) restrict
automated access, copying and alteration. The [developer policies](https://developers.google.com/youtube/terms/developer-policies)
also restrict downloading and expressly prohibit audio separation in connection with
API Services. A grant to download alone would leave that issue unresolved. Public and
unlisted are visibility settings. Neither establishes permission.

**Alternatives.** [videos.list](https://developers.google.com/youtube/data/reference/rest/v3/videos/list)
supplies metadata. Neither the local youtube-dl revision `41b856099` nor
[yt-dlp](https://github.com/yt-dlp/yt-dlp#dependencies) supplies authorization.
Evaluate pinned adapters for signed-out operation, privacy and packaging.
[Creator exports](https://support.google.com/youtube/answer/56100?hl=en) can serve as
local inputs. Neither local imports nor simulated success count for SC-007 or SC-009.
Failure to qualify the direct path blocks 1.0 on both targets.

## 2. What model can be offered at setup?

**Decision.** Evaluate four-source HTDemucs first. Keep its download entry inactive
until permission for the exact weights, conversion, hosting, delivery and intended use
is documented. Record provenance separately for each optional model. If the default
cannot be cleared, qualify a cleared four-source substitute against the same tests
and document the change before selection.

**Rationale.** The [maintainer's license note](https://github.com/adefossez/demucs#license)
explicitly distinguishes MIT code from uncertain weight rights. A hash verifies file
identity, not rights. An app-bundled catalog anchored in the signed package lets users
see sizes and defer setup offline. Publish catalog changes with reviewed app updates.

**Alternatives.** Bundled weights conflict with first-run choice. Automatic remote
catalog checks conflict with offline startup. Arbitrary local models bypass compatibility
and integrity checks. None solves clearance.

## 3. Can native inference handle long recordings?

**Decision.** Start with [demucs.cpp revision 4edae49](https://github.com/sevagh/demucs.cpp/tree/4edae497a114de1ccb17ac9b4a2b8fc0144714d7).
Build its inference sources under our own CMake target, pin Eigen and patches, and
expose the native segment operation in a narrow adapter. Compare Apple Accelerate with
OpenBLAS on arm64 and use a pinned x64 OpenBLAS baseline on Windows. Begin with one
segment at a time and an explicit BLAS thread budget. Increase concurrency only after
measuring total threads, peak memory, timing and playback responsiveness.

**Rationale.** The [upstream driver](https://github.com/sevagh/demucs.cpp/blob/4edae497a114de1ccb17ac9b4a2b8fc0144714d7/src/model_apply.cpp#L67-L244)
holds full-track tensors and uses track-wide statistics and a shift. Four stereo float
outputs alone require 10,160,640,000 bytes at 44.1 kHz for two hours. Its
[build flags](https://github.com/sevagh/demucs.cpp/blob/4edae497a114de1ccb17ac9b4a2b8fc0144714d7/CMakeLists.txt)
include host-specific assumptions. Avoid native-only instructions, unsafe fast math,
absolute library paths and accidental threading dependencies. Verify Unicode paths.

Use two bounded passes. Stream to a 44.1 kHz stereo scratch file while accumulating
stable channel-mean sample statistics. Bypass inference for exact silence. For a
single frame, constant input or channel cancellation with nonzero signal, use neutral
normalization if variance is undefined or negligible. Reject non-finite input.
Use one recorded shift per track, 7.8 s windows and 25% overlap for the candidate.
Accumulate weighted output and weights in a rolling buffer, flush only finalized
samples in order, undo shift and padding once, and restore levels. Check first,
last and seam frames against matched reference runs. Keep file positions 64-bit.

**Alternatives.** Independent whole-file calls per chunk change normalization and
boundary context. A Python runtime adds deployment dependencies. Use Python Demucs
revision `829d21890023800713e5dd231c67e43ecc06069b` only for offline comparisons with
matched approved weights, source order, shifts, overlap and preprocessing. Upstream
[benchmarks](https://github.com/sevagh/demucs.cpp/blob/main/.github/PERFORMANCE.md)
cannot qualify this adapter. If parity or speed falls short, compare alternatives and
record a maintainer decision before selecting the default.

## 4. How can long exports preserve timing?

**Decision.** Use pinned, dynamically linked FFmpeg libraries with network protocols
disabled for media processing. Count decoded frames after codec priming and padding.
Use continuous [libswresample](https://ffmpeg.org/doxygen/trunk/group__lswr.html)
state per stream, flush delayed frames and derive each output length from the original
decoded timeline. Keep playback and export conversions independent. Use seekable
[WAV output with RF64 auto](https://ffmpeg.org/ffmpeg-formats.html#wav) and test large
files in actual DAWs. Verify FLAC sample depth and decoded count on readback.

**Rationale.** A two-hour stereo 96 kHz float WAV carries 5,529,600,000 bytes of samples
before headers, already beyond classic RIFF. [FLAC STREAMINFO](https://www.rfc-editor.org/rfc/rfc9639.html#section-8.2)
has a 36-bit total count, with zero indicating unknown. Preflight the tested writer,
filesystem and target limits. Unlimited removes the product duration cutoff only.

**Alternatives.** Per-window rounding accumulates drift. Trusting metadata misses
encoder padding. Splitting into separate songs would break full-length exports.
Stage one folder on the destination volume. Use exclusive publication on supported
filesystems via [renamex_np with RENAME_EXCL](https://manp.gs/mac/2/rename) or
[MoveFileExW](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-movefileexw)
without replace or copy flags. Reject destinations lacking safe publication.

## 5. How will playback and packages remain independent of the build machine?

**Decision.** Use JUCE 8 with one [device callback](https://docs.juce.com/master/classjuce_1_1AudioIODeviceCallback.html)
and preallocated synchronized blocks passed from a read-ahead thread through a
[single-producer queue](https://docs.juce.com/master/classjuce_1_1AbstractFifo.html).
Use generation numbers for seeks. Prefer one clock over per-stem transports to
avoid drift. Keep inference in a child process to contain crashes and support cancellation.

**Rationale.** A separate process can release all inference memory at exit. Local
pipes and private files avoid network listeners. [CMake presets](https://cmake.org/cmake/help/v3.27/manual/cmake-presets.7.html)
can express the same configure, build and test workflow for both native toolchains.

**Alternatives.** System-installed codecs and ambient Python packages make builds
machine-dependent. Package exact reviewed libraries with a lock manifest, source
revisions, hashes, flags, patches, notices and corresponding source obligations.
Review the applicable [JUCE terms](https://juce.com/get-juce/) before distribution.
Follow the [FFmpeg checklist](https://ffmpeg.org/legal.html) for an LGPL configuration
excluding GPL and nonfree components. Audit the resulting binaries and transitive
dependencies independently. No licensing route or signed build is assumed approved.

## 6. Stem Fission native feasibility

Added 2026-12-29. [Meta's reference implementation](https://github.com/facebookresearch/stem-fission/tree/68b464ecb92f6d6b60747e52a46279b77e401db5)
uses Python 3.11+ and PyTorch. GPU use is recommended. The upstream GPU figures
cannot predict CPU RAM or throughput. Neither native inference nor acceptable
performance has been established on either target.

**Decision.** Compare two separately installed song models. Start with v1-Small
at medium quality (joint prediction). Then test v1-Large at highest quality
(three individual separators, three refinement passes and a residual). Keep these
profiles fixed for the first comparison. The [model definitions](https://github.com/facebookresearch/stem-fission/blob/68b464ecb92f6d6b60747e52a46279b77e401db5/stem_fission/models.py)
also list dereverb-v1-Large. It expects isolated vocals and has different outputs,
so exclude it from full-song separation.

**Provenance.** The [reference inventory](contracts/stem-fission.reference.json)
captures the six upstream checkpoint names, byte counts and published SHA-256
values for the [pinned weights](https://huggingface.co/facebook/stem-fission/tree/ae009a93ae9a4eeecc05568b55ce9f13056ca335).
Small totals 1,774,401,470 bytes and Large 4,136,593,336 bytes. These are upstream
metadata, not verified downloads or deployed package sizes. Preserve the
[Meta MIT notice](https://huggingface.co/facebook/stem-fission/blob/ae009a93ae9a4eeecc05568b55ce9f13056ca335/LICENSE)
and [PupuM2D encoder MIT notice](https://huggingface.co/facebook/stem-fission/blob/ae009a93ae9a4eeecc05568b55ce9f13056ca335/LICENSE_PupuM2D).
Track transformation tools, source digests and native output digests independently.

**Rationale and experiment.** Build an offline conversion experiment with a native
C++ CPU adapter. Convert verified reference tensors to a versioned, data-only format
with validated names, shapes, types and offsets. Probe encoder features, attention,
spectral transforms, reconstruction and refinement separately before a whole clip.
Do not load Python checkpoints in the desktop app or reuse the Demucs weight reader.
Keep the native runtime choice provisional until operator coverage and parity pass.

Follow the [reference pipeline](https://github.com/facebookresearch/stem-fission/blob/68b464ecb92f6d6b60747e52a46279b77e401db5/stem_fission/pipeline.py).
Use 352,800-frame stereo windows at 44.1 kHz, hops of 176,400 for Small and
88,200 for Large. Match the length-dependent reflection, last-chunk padding and
fade weights. Accumulate in rolling buffers and emit finalized frames only. Retain
original counts for final rate conversion. Compare reference and candidate using
identical 44.1 kHz worker input. Large computes other on that common timeline.
Test source-rate conversion independently, including 48 kHz input. The upstream
reference computes the residual after resampling back to its caller's rate.

**Acceptance.** Check per-label alignment, finite output, exact lengths, silence,
short clips, seams at window and hop boundaries, listening and reference SDR on
known active stems. Proposed parity threshold for the initial experiment is no more
than 0.1 dB loss in per-stem SDR versus the matching reference on each active fixture.
Report silent sources separately. Record runtime, peak memory and cancellation
latency for each variant. Investigate discrepancies before enabling that variant.
Repeat the clean offline package tests on macOS arm64 and Windows x64.

**Alternatives.** A Python CLI is useful for development comparisons, but it can
fetch missing files and requires a runtime excluded by the constitution. A GPU-only
port would miss offline CPU qualification. If the native port fails, record the
blocking operation and evaluate an alternative native runtime before claiming support.
