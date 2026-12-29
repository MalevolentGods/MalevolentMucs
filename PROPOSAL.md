# Malevolent Mucs

**Proposal · 23 December 2026 · Pending native feasibility tests**

Malevolent Mucs is a personal research project exploring a standalone desktop application for musicians and producers who want to turn an audio or video file into synchronized stems. A user can import a local file or a YouTube video they have the right to download and process, separate the mix, audition individual parts, and export files that line up when dropped into a DAW.

**Recommendation.** Build a C++20 desktop application with JUCE and CMake. Evaluate [demucs.cpp](https://github.com/sevagh/demucs.cpp) as the default CPU separation engine in a separate native process. Qualify macOS on Apple Silicon and Windows x64 first. Keep Linux x64 in the design and add it to the release matrix after native validation.

The first milestone is a command-line comparison with Python Demucs. The deciding questions are how long users must wait, how much memory the worker needs, and whether it preserves separation quality and timing on both target platforms.

## First release

1. **Import.** Drop in an audio or video file, choose one from disk, or paste a supported YouTube URL and confirm rights to the recording. Show the source, duration, and output location before processing.
2. **Separate.** Default to vocals, drums, bass, and other. Offer vocals plus accompaniment by combining the three non-vocal outputs. Add guitar and piano when using the six-source model. Show progress and allow cancellation while the interface remains responsive.
3. **Audition.** Display stacked waveforms with one playhead, seeking, looping, and per-stem gain, mute, and solo. Let the user compare the mix with the original.
4. **Export.** Save individual WAV or FLAC stems or render the current mix. Keep every stem at the same start time, sample rate, and frame count, including leading silence. Keep mixer adjustments separate from raw stem exports.

Once the model is installed, local processing should work offline. Audio stays on the computer. Explain that separation estimates the parts of a mix and can leave audible bleed, especially with compressed input.

## Architecture

```text
Local media ──────────────────────┐
YouTube URL ───→ import helper ───┴→ FFmpeg → decoded audio
                                                   │
JUCE application → job manager → native worker ←───┘
                                     │
                               aligned stems
                                     │
                        JUCE transport and mixer
                                     │
                           stem or mix export
```

| Component | Responsibility |
| --- | --- |
| JUCE desktop application | Import controls, job status, model settings, waveform cache, synchronized playback, and export |
| Import helper | Isolate youtube-dl or yt-dlp behind a replaceable interface so extractor updates can ship independently |
| FFmpeg and ffprobe | Inspect streams and decode once to the model's required PCM format without an intermediate lossy encode |
| Job manager | Own temporary files, launch workers, report progress, handle cancellation, and validate results before publishing them |
| Native separation worker | Load verified model weights, run the selected Demucs or Stem Fission engine with bounded CPU parallelism, and write aligned stems |
| Model manager | Track installed models, versions, sizes, checksums, provenance, and distribution permissions |

Use a versioned, line-delimited JSON protocol over standard input and output for requests, progress, cancellation, errors, and completion. Exchange audio through files and reserve standard error for diagnostics. Give each job a private working directory. On failure or cancellation, preserve the source and existing exports, clean up partial results, and allow retry.

Process isolation lets the application recover from a worker crash and reclaim inference memory when a job finishes. Keep decoding, inference, and file operations off the playback callback. Drive all stems from one sample clock to prevent drift.

## Why demucs.cpp

The C++17 library uses Eigen for inference and GGML-format files for converted weights. It can run inside a C++20 worker without shipping Python or PyTorch for separation. Keep Python Demucs as a development reference and optional weight conversion tool. The import helper has its own runtime requirements.

The main trade-off is CPU speed. Upstream targets CPU inference. Metal and CUDA would require additional work or another backend. Use the same worker interface for Demucs and Stem Fission.

### Proposed model choices

| Preset | Model | Approximate reference weights | Use |
| --- | --- | ---: | --- |
| Balanced (default) | HTDemucs | 81 MB | Four stems or vocals plus accompaniment |
| Fast | HDemucs MMI v3 | 160 MB | Candidate for shorter processing times |
| High quality | HTDemucs FT | 324 MB | Four specialist models with additional processing cost |
| Extended | HTDemucs 6s | 53 MB | Six stems including guitar and piano |
| Stem Fission Small | v1-Small | 1.77 GB | On-demand two or four stems |
| Stem Fission Large | v1-Large | 4.14 GB | On-demand two or four stems with refinement |

Demucs sizes come from the [converted model inventory](https://github.com/sevagh/demucs.cpp#convert-weights). Stem Fission sizes come from [pinned upstream metadata](specs/001-separate-audio-stems/contracts/stem-fission.reference.json). Display actual package sizes before installation. Validate the speed and quality labels before exposing them. Two-stem output still requires the four-source inference pass.

### Stem Fission support

Add [Meta Stem Fission](https://github.com/facebookresearch/stem-fission) alongside Demucs.
Both song models feed the existing mixer and export workflow. Qualify Small first,
then Large, comparing each with its own Python reference. Keep first-run setup limited
to Balanced. The separate dereverb model processes isolated vocals and is outside
this song-separation workflow.

### Evidence and limits

On a Ryzen 5950X, the author reports **4 minutes 9 seconds** for a four-minute track using parallel HTDemucs segments, compared with 10 minutes 23 seconds for sequential segments. Parallel v3 took about 2 minutes 30 seconds. The [performance notes](https://github.com/sevagh/demucs.cpp/blob/main/.github/PERFORMANCE.md) also describe how segment concurrency and BLAS threads interact. Benchmark both together to avoid excessive CPU and memory use.

In the published [four-source quality comparison](https://github.com/sevagh/demucs.cpp/blob/main/.github/SDR_scores.md), the C++ and PyTorch signal-to-distortion ratios differed by less than 0.1 dB for each stem. That limited comparison warrants a broader test across recordings. These figures are upstream results. No project-specific build, timing, or quality result has been established.

## Native feasibility milestone

Run general checks on the development Mac and Windows-specific checks on Zeus. Use the same authorized local fixtures and corresponding model versions on both machines. Include a short clip, a full track, silence, and material with known isolated reference stems.

| Check | Evidence to collect |
| --- | --- |
| Build and package | Build a pinned revision with Apple Clang and MSVC. Run the packaged worker without a developer Python environment or system BLAS installation. |
| Model loading | Load the Demucs variants and both Stem Fission song models. Verify missing or corrupt weights produce actionable errors. |
| Timing and integrity | Check stem names, channel layout, sample rate, exact frame counts, finite samples, leading silence, and alignment across segment boundaries. |
| Quality | Compare each engine against its matching upstream reference and settings. Measure SDR against known stems and listen for bleed, transients, and boundary artifacts. |
| Performance | Record CPU, OS, model, BLAS library, thread counts, elapsed time, audio duration, and peak memory. Compare sequential and parallel processing. |
| Recovery | Cancel mid-job, simulate a worker failure, and retry. Verify no incomplete output appears as a finished export. |

Use processing time at or below the track duration as an initial target for Balanced on each test machine. Record slower results and review the quality and memory trade-offs before choosing a fallback. If CPU performance is inadequate, compare the faster model and an accelerated backend before committing to the default.

### Portability work

- Adapt [upstream CMake settings](https://github.com/sevagh/demucs.cpp/blob/main/CMakeLists.txt) for Apple Clang and MSVC. Replace machine-specific paths and host-only CPU flags such as `-march=native` in distributable builds.
- Benchmark Apple Accelerate against OpenBLAS on Apple Silicon. Start with OpenBLAS on Windows and Linux. Evaluate vendor libraries only if measurements justify the packaging cost.
- Pin upstream dependencies. Keep any fork small and limit changes to portability, progress, cancellation, thread control, and error handling.
- Use CMake presets and GitHub Actions for repeatable platform builds and tests. Verify signed packages on clean machines before release.

## Import and distribution decisions

**YouTube access.** Evaluate the existing youtube-dl checkout and [yt-dlp](https://github.com/yt-dlp/yt-dlp#dependencies), including helper runtime and update requirements. [YouTube's terms](https://www.youtube.com/static?template=terms) restrict automated access and downloading. The research tool asks users to confirm their rights to the specific recording before retrieval. Platform terms remain a separate consideration. Users can also import their own files exported through [YouTube Studio or Google Takeout](https://support.google.com/youtube/answer/56100?hl=en). Keep local import independent of service availability.

**Model rights.** Both Demucs implementations use MIT-licensed code. The [Demucs maintainer flags uncertainty about pretrained weight licensing](https://github.com/adefossez/demucs#license). Conversion to GGML does not establish redistribution rights. Resolve permitted use and redistribution for each model before offering it bundled or through the model manager. If necessary, select a model with documented permissions.

[Stem Fission code and weights](https://github.com/facebookresearch/stem-fission#license) are MIT-licensed. Preserve both the Meta and PupuM2D notices with the models and any converted copies. Review additional runtime dependencies separately.

**Application packaging.** Choose a compatible JUCE licensing route and review the actual FFmpeg build, downloader binaries, numerical libraries, and runtime dependencies. Record versions, notices, and redistribution obligations with each release.

## Delivery sequence

1. **Prove the worker.** Complete the native feasibility milestone and record the backend decision.
2. **Build the local workflow.** Deliver file import, four-stem separation, cancellation, synchronized audition, and WAV export.
3. **Complete the desktop experience.** Add model management, additional stem options, looping, FLAC and mix export, and direct signed-out import of public and unlisted YouTube videos.
4. **Qualify releases.** Test clean installations, offline operation, failure recovery, and DAW alignment on macOS and Windows. Extend qualification to Linux.

Future candidates include region separation, batch jobs, tempo and key detection, variable-speed playback, direct drag-and-drop into DAWs, and a companion VST3 plugin.
