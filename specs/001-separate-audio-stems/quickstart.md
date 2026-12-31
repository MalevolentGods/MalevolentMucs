# Validation quickstart

This is the acceptance guide for the planned build. The repository currently contains
design documents. The following presets, targets and test groups are implementation
deliverables. Do not count an unavailable command or skipped fixture as a passing test.

## Prepare

Run from the repository root on the development Mac for general checks. Use Zeus
only for Windows-specific native builds and qualification. Use the same clean source
revision, pinned dependencies, CMake 3.27 or later, and Xcode Apple Clang on Apple
Silicon or an x64 Visual Studio 2022 developer shell on Windows. Use a standard
user account for installed-app trials. Record OS, CPU, RAM and free space.

Provide a private fixture directory with a manifest of authorized input hashes,
rates, decoded counts, markers, isolated reference parts and model revisions.
Include mono/stereo WAV, FLAC, MP3, MP4/AAC, an empty file, a corrupt file, silent
audio, video without audio, a short clip, three known mixes and a four-minute track.
Include 32, 44.1 and 48 kHz material, leading silence, known transients near seams
and the duration cases below. Supply approved reference weights and matched Python
results for engine tests. No downloads during offline tests. Keep live URLs out of
fixtures, command lines, screenshots and published results.

## Build and run

On macOS with the planned macOS preset:

```sh
export MM_FIXTURES="$HOME/mm-fixtures"
cmake --preset mac-arm64
cmake --build --preset mac-arm64 --config Release
ctest --preset mac-arm64 -C Release -L offline --no-tests=error --output-on-failure
ctest --preset mac-arm64 -C Release -L qualification --no-tests=error --output-on-failure
cmake --install build/mac-arm64 --config Release --prefix stage/mac-arm64
open "stage/mac-arm64/Malevolent Mucs.app"
```

On Windows (setup and limits are in `docs/windows.md`):

```powershell
$env:MM_FIXTURES = Join-Path $HOME 'mm-fixtures'
cmake --preset win-x64
cmake --build --preset win-x64 --config Release
ctest --preset win-x64 -C Release -L offline --no-tests=error --output-on-failure
ctest --preset win-x64 -C Release -L qualification --no-tests=error --output-on-failure
cmake --install build/win-x64 --config Release --prefix stage/win-x64
& ".\stage\win-x64\Malevolent Mucs.exe"
```

Expect successful commands and nonempty suites. Offline covers contract, arithmetic,
synthetic failure and provider-double tests. Qualification adds actual authorized
local media and model runs. Neither suite contacts YouTube. Repeat packaged trials
on clean target systems without developer tools installed. The staged app alone
cannot establish signed installer readiness.

## Acceptance runs

1. **Setup and offline use (SC-001, SC-010).** Start fresh, defer setup and verify
   zero transfers. Explicitly install Balanced once via the approved channel. Interrupt
   a separate optional install and try a corrupt artifact. Verify recovery and the old
   model. Disconnect, relaunch, drop a video and pick an audio file. Review and run two
   and four parts. Verify all formats, playback and export with zero network attempts.
   Test each advertised part count. Ensure unadvertised modes explain their status.
2. **Engine (SC-005, SC-008).** Compare the [worker](contracts/worker.md) with the
   matched Python reference using identical preprocessing, model, shift and fixture
   labels. Measure per-part signal-to-distortion ratio against known active references,
   individual differences from Python, peak memory, wall time and thread counts.
   Inspect silence, one frame, constant and opposite-polarity channels for invalid
   values. Listen around boundaries. On each target time three four-minute runs from
   Start to playable. Median target ≤240 s. Document a trade-off review for a miss.
   Require a recorded parity and performance decision before selecting the default.
3. **Playback and export (SC-002, SC-003, SC-011).** Use [desktop controls](contracts/desktop.md)
   for ten seeks and ten loop cycles. Toggle original, mute, multiple solos and gain.
   Reimport stems at one DAW position. Check first, middle and last markers, zero
   relative frame offset and equal lengths. Run four rates × five format/depth pairs
   for raw sets and mixes (40 cases), plus Match Source defaults at 32 and 48 kHz.
   Verify headers and full decoded durations within half an output frame. Compare raw
   samples before/after edits for equality. Compare full mix to the independent sum
   with identical gain and selection, allowing one integer step for quantization or
   float rounding tolerance. Confirm no loop trimming or original substitution.
4. **Recovery (SC-004).** Cancel during import, model install, separation and export.
   Require visible acknowledgment within one second. Simulate worker loss, late success,
   malformed messages, invalid stems, disk exhaustion, a competing destination, and
   close during work. Verify unchanged source and existing export hashes, no partial
   publication, safe cleanup and successful retry. Re-export without new separation.
5. **Online access (SC-007).** Use doubles to verify zero requests before rights
   confirmation and after URL edits until reconfirmed. Test private videos, sign-in,
   throttling, disconnect, retry, local fallback and sanitized logs. On both platforms
   run the [signed-out workflow](contracts/acquisition.md) end-to-end with public and unlisted
   videos you own or have permission to process and a local control. Confirm rights for each video.
   Record distinct results by fixture id. Missing or failed live trials block 1.0.
6. **Long recordings (SC-009).** On both targets use local and creator-owned online
   recordings with decoded lengths 2:00:00 and 2:00:01. Also test a local recording
   exactly one frame over two hours. Default accepts equality only among these cases.
   Unlimited completes all longer cases with adequate storage. Compare memory growth
   against the short run, check boundary markers and full decoded length. Include a
   two-hour stereo 96 kHz float WAV over 4 GiB. Verify RF64 reimport in the target DAW.
7. **Musicians (SC-006, SC-008).** On each target observe five first-time musicians.
   At least four must independently export four stems and a muted-vocal backing track
   and rate the distinction 4 or 5 out of 5. Separately require four of five to
   identify every active solo across three known recordings and hear no timing jumps.

8. **Stem Fission (SC-012).** On each clean target, confirm setup fetched neither
   variant. Install Small alone, interrupt Large, and confirm Small still works.
   Try a missing encoder, swapped component, incorrect digest and incomplete Large
   set. Verify no partial activation or background fetch. Install Large explicitly.
   With networking off and no Python or PyTorch installed, repeat the same recording
   with each variant in two and four parts. Reject any unadvertised mode and nonzero shifts.
   Reuse a previously imported video without another retrieval. Verify model identity
   and label mapping, including Small's joint order and Large's residual. Compare
   two-part accompaniment to the corresponding three-part sum. Test cancellation
   during refinement, resource failure, and switching back to Balanced. Preserve
   existing results on failure. Repeat the timing, long recording, export and listening
   checks above per variant. Record CPU time and peak memory separately from Balanced.

   For the development comparison only, use the [pinned reference inventory](contracts/stem-fission.reference.json).
   In an isolated reference environment with the pinned CLI, supply preverified local
   files for the requested model. Block outbound traffic. Use a short authorized
   stereo 44.1 kHz fixture and distinct empty output directories for these commands.

   ```sh
   stem-fission fixture.wav --device cpu --model v1-Small --quality medium --weights-dir weights --output-dir reference-small
   stem-fission fixture.wav --device cpu --model v1-Large --quality highest --weights-dir weights --output-dir reference-large
   ```

   Use CPU for comparisons. Compare against the matching four named reference WAVs
   before any export conversion. Apply the [parity checks](research.md#6-stem-fission-native-feasibility).
   These CLI runs never count as native qualification.

## Evidence and release decision

Record each case as pass, fail or blocked under `artifacts/<revision>/<platform>/`.
Include package hash, toolchain, dependencies, component and model licenses, signing checks, model
identity, fixture IDs, DAW version, measurements and redacted failure summaries.
Exclude media and sensitive URLs. Review offline and live evidence separately.
Never promote a simulated, skipped, or single-platform result to release approval.
