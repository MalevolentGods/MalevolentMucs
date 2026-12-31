# Architecture

Malevolent Mucs is a standalone desktop stem separator (C++20 / CMake). This
document records the implemented structure as of this build.

## Repo layout

- `Source/Protocol/` — worker protocol v1 (frames arithmetic, NDJSON messages,
  sanitized diagnostics). No external dependencies.
- `Source/Models/` — signed model catalog, installation state machine, artifact
  verification (SHA-256), model selection, availability.
- `Source/Jobs/` — Recording, Job, stem-set entities + lifecycle.
- `Source/Export/` — Export entity.
- `Worker/` — headless `mm-worker` daemon: NDJSON transport + engine adapter
  dispatch.
- `Tests/Unit|Contract|Integration|Qualification/` — CTest suites.
- `cmake/deps/` — dependency lock manifest (release gate, constitution IV).
- `Packaging/` — packaging staging + notices.

## Two executables

1. `mm-worker` — headless inference daemon. Consumes protocol v1 NDJSON over
   stdin/stdout; audio passes only through files. Always built.
2. Host desktop app (Source/App) — gated behind `MM_ENABLE_GUI`; requires JUCE.

## Implemented (this build)

- Checked 64-bit frame arithmetic incl. `floor((2NT+R)/(2R))` output length and
  the 120-minute duration cap (`N > 7200R`).
- Protocol v1 message serialization + strict wire validation (≤64 KiB lines, no
  control bytes, decimal count strings).
- NDJSON streaming reader with cancellation-on-EOF semantics.
- Signed model catalog (unique id/version; clearance-gated distribution).
- Installation state machine preserving prior active versions on failure.
- Dependency-free SHA-256 digest verification against the catalog.
- Model-driven part selection (parts come from the catalog record; two-part =
  vocals + accompaniment; unadvertised modes rejected).
- Offline availability/explanations.
- Redacted, bounded diagnostics.

## Engine + BLAS (added 2026-12-29)

- Vendored Eigen @ `dd8c71e62` (exact requirement of demucs.cpp) and demucs.cpp
  code @ `4edae49` (MIT) under `cmake/deps/`.
- `MM_ENABLE_ENGINE=ON` (default via presets) compiles the demucs inference
  sources into `mm_demucs` and wires the real Balanced adapter
  (`Worker/demucs_adapter.cpp`, T016) into `mm-worker`.
- `MM_ENABLE_BLAS=ON` (default) links the platform BLAS for dense Eigen
  inference: **Accelerate** on macOS arm64, `find_package(BLAS)` on
  Windows/other.
- The Balanced adapter uses **bounded two-pass streaming** (research.md §3):
  pass 1 streams the source from disk into `TrackStatistics` (channel-mean
  mean/std, silence detection); pass 2 runs 7.8 s / 25%-overlap windows through
  `StreamingOverlapAdd` (`Worker/streaming.cpp`), whose rolling ring holds only
  `segment` frames regardless of recording length, flushing finalized frames in
  order. This removes the track-sized tensor footprint of the upstream
  `demucs_inference`, satisfying the bounded-memory requirement for long
  recordings (SC-009). A window fn drives reusable demucs segment buffers.
  The **per-track time shift** is applied as a bounded left pad (stream =
  `[lead zeros][original]`, `lead = MAX_SHIFT_SECS - offset`, first `lead` output
  frames dropped), implementing research.md §3 "one recorded shift per track."
- When the engine is disabled or a model file is absent, the adapter returns a
  safe non-retryable MODEL_INVALID rather than a fabricated success.

## GPU inference (macOS, added 2026-12-31)

- `Worker/demucs_metal.mm` runs one HTDemucs window as a single MPSGraph, built from
  the weights `load_demucs_model` already loaded. It includes the STFT and its inverse.
  Normalisation over the track, overlap-add and output files are shared with the CPU.
- No new dependency or download: Metal and MPSGraph are part of macOS. Built when
  `MM_ENABLE_METAL=ON` (default on Apple) and the deployment target is macOS 14 or later
  (MPSGraph Fourier transforms). It needs Apple silicon at run time.
- The app defaults to the GPU where there is one, with the CPU as the other choice under
  "Run on". The CPU path stays complete, as constitution I requires.
- If the GPU cannot start or fails on a window, the worker continues on the CPU from that
  window. `complete` reports the device, and the stems screen shows it.
- Measured on an Apple M5 Ultra with 36 CPU cores, Balanced, 44.1 kHz stereo synthetic
  music, worker process only: 60 s of audio took 86.6 s on the CPU and 1.1 s on the GPU;
  240 s took 2.3 s on the GPU. The first run after a build adds about 6 s while macOS
  prepares the shaders. Peak memory was 0.8 GB (3.6 GB on the CPU). GPU and CPU stems
  differ by less than 2e-5 of full scale. Other Macs are not measured.

## Worker dispatch (fully wired 2026-12-29)

- `mm-worker` now parses protocol v1 `start` requests (strict NDJSON with
  decimal-string counts), strips path delimiters and unknown model keys, checks
  the input file, and dispatches to `run_engine`/`run_balanced` on a background
  thread with cancellation. It emits `accepted` -> `progress` -> exactly one
  terminal event per contracts/worker.md, and treats a closed control pipe as
  cancellation.
- End-to-end verified on this machine: with `models/balanced/demucs.ggml`
  present, a 1 s synthetic stereo track was separated into vocals/drums/bass/
  other (each 44100 frames, finite samples).

- **FFmpeg (network-disabled media path)**: built LGPL-only, no GPL/nonfree,
  network protocols compiled out (`--disable-network`); `file` protocol enabled
  for local media only. `Source/Audio/decode.cpp` (T014) decodes WAV/FLAC/MP3/
  AAC/MP4 to a mono/stereo float32 timeline preserving the source rate and
  counting frames after codec priming/padding; `Source/Audio/timeline.cpp` (T015)
  stores/loads the decoded timeline as a private cache (no URLs/paths). Dynamic-
  link notice required under LGPL. Built artifacts are gitignored via
  `cmake/deps/ffmpeg/`; provenance in `cmake/deps/lock.json`.

- `Tools/record_qualification_evidence.py` appends redacted qualification-evidence
  records to `artifacts/<revision>/<platform>/evidence.json` per data-model.md
  (build id, package hash, platform, model/provider versions, settings, fixture
  ids, measurements, licensing, result), excluding media/URLs/keys/login data.
  `Tools/qualify_balanced.py` similarly emits a JSON qualification report.

## Host-side separation orchestration (T029)

- `Source/Jobs/separation.cpp` spawns `mm-worker` over pipes, writes the start
  request, forwards progress, validates the returned stem set (every declared
  file must be present in the private work dir) before building an immutable
  `StemSet`, and handles cancellation with bounded child reaping (SIGKILL after
  5 s grace). POSIX (macOS/Linux); a Windows CreateProcess port is a follow-on.
- `Tests/Integration/separation_test.cpp` covers complete / safe-fail /
  missing-input / optimistic-cancel across both engine and non-engine builds.
  In non-engine builds `run_balanced` returns a safe MODEL_INVALID and the host
  surfaces a failure rather than a partial set.

## Export pipeline (T027, T030-T033)

- `Source/Jobs/duration_policy.cpp` — 120-minute default cap (`N > 7200R`, equality
  accepted, never truncates) per spec FR-002 / data-model Import.
- `Source/Export/raw_export.cpp` — dependency-free WAV writer incl. RF64 for >4 GiB;
  raw stems never normalized individually. FLAC (16 and 24-bit) goes through JUCE
  and is available in GUI builds; rate conversion goes through libswresample.
  Integer depths refuse audio over full scale instead of clipping it.
- `Source/Export/verify_export.cpp` — reopens/decodes every staged file, checking
  rate/frame-count/channel layout/finiteness/label coverage before publish (FR-012).
- `Source/Export/length.cpp` — output length from the decoded timeline
  `floor((2NT+R)/(2R))`, never from a rounded model length; RF64 policy.
- `Source/Export/publish.cpp` — atomic no-replace folder commit (staging moved to
  destination; conflicts refuse and leave files intact).
- `Tests/Unit/export_test.cpp` validates the round-trip + RF64 + policy + publish.

## Audition & mix (US3, T049-T053)

- `Source/Audio/audition_mix.h` — Audition mix entity (unity start, gain/mute/solo
  per label, position, half-open loop, original-comparison, seek generation).
- `Source/Audio/mix_table.cpp` — FR-010 semantics: solo restricts eligibility,
  mute always takes precedence (muted solo is silent).
- `Source/Audio/ab_comparison.h` — A/B switching preserves position/loop/mixer.
- `Source/Audio/waveforms.h` — single-playhead transport: seek generation
  invalidation, half-open loop wrap; JUCE rendering is GUI-gated.
- `Source/Audio/playback.h/.cpp` (T017) — `StemPlayer`: one read-ahead thread reads
  all stems plus the original in step into a preallocated single-producer/
  single-consumer ring; `render()` mixes them with no locks/alloc/I-O. Seeks and
  loops bump a generation number that discards stale read-ahead. Device-free, tested
  by `Tests/Unit/playback_test.cpp`.
- `Source/App/audio_output.h/.cpp` — the JUCE device callback around `render()`. The
  device keeps its own rate; the callback converts.
- `Source/Audio/peaks.h/.cpp` — waveform peaks from the stem files.
- `Source/Export/mix_render.cpp` — full-recording mix render to a staged WAV
  with overflow (would_clip) detection (FR-011). Acceptance tests: T047
  `Tests/Integration/us3_mix_test.cpp` (raw exports unchanged by mixer edits;
  mix = independent gain-scaled sum within float tol) and T048
  `Tests/Contract/us3_audition_test.cpp` (position/loop/mixer persist across A/B,
  seek-generation invalidation, half-open loop wrap, non-loop clamping).

## Recovery & cancellation (US2, T036-T039)

- `Source/Jobs/cancel.cpp` — cancellation state machine: immediate ack, cancel
  request, bounded grace (5 s), force-terminate, scratch cleanup.
- `Source/Jobs/recovery.cpp` — crash journal (owned handles + job ids only);
  on-launch cleanup guarded by path containment + symlink refusal; never removes
  published folders; preserves models/export.
- `Source/Jobs/storage_check.cpp` — per-volume preflight + recheck during writes;
  refuses arithmetic overflow / unsupported file size before publication.
- `Source/Export/export_retry.cpp` — same-set re-export (no new inference) vs
  discard-staging-and-ready on conflict/failure/cancel (data-model.md Export).

## Model install + Stem Fission (T057, T061, T063-T065)

- `Source/Models/installer.cpp` — staged install flow (download->verify->activate)
  with a local source; distribution clearance is a hard gate (constitution IV);
  a failed/cancelled/corrupt install preserves the prior active version. Adds the
  `install::begin_verify` transition to the Installation state machine.
- `Source/Models/catalog_sf.cpp` — Stem Fission v1-Small (1,774,401,470 B) and
  v1-Large (4,136,593,336 B) catalog entries with per-role digests/bytes, modes
  2/4, 44.1 kHz, and MIT notices (from contracts/stem-fission.reference.json).
- `Source/Jobs/sf_dispatch.cpp` — mode/shift policy (2/4, zero shift; no fallback),
  Small joint ordering (drums,bass,other,vocals) vs Large aligned, two-part
  accompaniment (*drums+bass+other*) and Large residual (`input - sum`).
- `Source/Jobs/model_identity.cpp` — labels results with producing model+revision
  and preserves the last complete set until a replacement succeeds or is discarded
  (FR-017).
- Tests: `Tests/Unit/{stem_fission,installer}_test.cpp`. NOTE: the actual native
  Stem Fission CPU adapter (T062) is not yet built; only the dispatch/catalog/
  label/residual logic is implemented offline.

## YouTube provider logic (T042-T044)

- `Source/Import/provider.cpp` — opaque request ids, allowlisted hosts, single-
  video URL validation rejecting playlists and embedded credentials; safe,
  bounded ProviderResult outcomes (no secrets/raw errors).
- `Source/Import/rights_confirm.cpp` — per-video rights confirmation bound to the
  exact URL (FR-013); editing the URL clears it; `may_contact_provider` returns
  false (and hence no network) until confirmed + allowlisted + single-video.
- `Source/Import/youtube_eligibility.cpp` — signed-out eligibility: public/unlisted
  accessible without sign-in are eligible; private/sign-in/restricted are rejected
  without requesting credentials or using a session.
- `Source/Import/youtube_provider.cpp` (T045) — retrieval orchestrator + a
  pluggable `Transporter`: **libcurl** implements real HTTPS (cert validation,
  host allowlisted by caller); a test double is injectable for development. Stages
  a private closed file with byte-progress + cancellation, deletes partial on any
  failure, and returns only safe `ProviderResult` categories with local-import offer.
- `Source/Import/youtube_decode.cpp` (T046) — routes the retrieved file through
  the local FFmpeg decoder (authoritative duration/rate; safe failure mapping).
- Tests: `Tests/Unit/{youtube,us5_youtube_decode,us5_youtube_provider}_test.cpp`
  (dev test double only; no release evidence). A real libcurl fetch was verified.
- `Source/Import/youtube_resolve.h/.cpp` — parses the YouTube watch-page player
  response into a playability classification (OK / private / login_required /
  error), videoDetails (title, isPrivate, lengthSeconds), and adaptive audio
  formats; `select_audio_stream` adds an honest **`no_stream`** outcome: when a
  signed-out page enumerates audio formats but carries no usable per-format
  media URL, it reports `no_stream` (never a fake `ok`). Tested against a RECORDED
  real watch page and the RECORDED CREATOR-OWNED live page
  (`Tests/fixtures/youtube_public_watch.html` and `youtube_live_shire.html`).
  A live probe of creator-owned "Shire Folk" (youtu.be/9N-I-tYHqDA, Public/
  Unlisted) returned OK metadata + 6 audio formats but NO usable stream URL, and
  its `serverAbrStreamingUrl` Returns 403 to a bare request — YouTube signed-out
  no longer ships functional stream URLs without the signature/`n`/`pot`
  authorized flow. Therefore the cipher seam (yt-dlp-style opmap) remains
  REQUIRED and NOT release-qualified; private and LOGIN_REQUIRED responses are
  classified and rejected without credential fallback.
- NOTE: live signed-out YouTube trials (T040/T041) remain gated on network +
  creator-owned fixtures — a test double cannot qualify SC-007 release evidence.

## GUI (JUCE 8, AGPLv3) & desktop app

- **Licence decision (2026-12-30): AGPL-3.0** selected (maintainer-approved, Path A).
  JUCE 8 has no GPL/MIT option; the free distribution path is AGPLv3 (complete-
  corresponding-source to recipients + AGPL notice in About). Recorded in
  `cmake/deps/lock.json` (juce) + `Packaging/NOTICES.md`; the commercial path is
  documented as an alternative.
- **Vendored** `cmake/deps/juce` @ 8.0.3 (source+headers tracked; dylibs ignored).
  `MM_ENABLE_GUI` now defaults **ON**; `add_subdirectory(juce)` provides
  `juce_add_gui_app`. Top-level `project()` gained `C`/`ASM` languages (required
  by JUCE's nested project()).
- **`mm_app_core`** (`app_controller`, `models`, `app_paths`): the workflow without any
  UI, usable and tested in builds without JUCE. Its callbacks arrive on worker
  threads; the host moves them to the message thread. A result owns its files, so a
  failed or cancelled job leaves the previous one usable.
- **`Source/App/main_content`** shows one screen at a time: `ui/setup_screen`,
  `ui/stems_screen`, and the monster screens in `ui/panel_screens` (first run,
  separating, failed, exported, close prompt). `ui/look`, `ui/widgets` and
  `ui/monster` hold the shared look; the design is in `docs/gui-mockups/`.
- **`mm_ui_screens`** (CTest label `gui`, macOS with a login session) drives the real
  window through every screen with scripted workers, checks for clipped or
  overlapping content at three sizes, and saves a PNG of each. To refresh
  `docs/gui-mockups/built/`, run it with that folder as its argument.

## Still disabled (blocked)

Model *weights* for Stem Fission are not downloaded (constitution IV); native
Stem Fission adapter (T062) and live YouTube trials remain. See
`cmake/deps/lock.json`, `Packaging/NOTICES.md`, and
`docs/youtube_retrieval_blocker.md` (validated blocker). (JUCE/FFmpeg are now
enabled.)