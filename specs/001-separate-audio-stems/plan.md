# Implementation Plan: Malevolent Mucs standalone stem separation

**Branch**: `001-separate-audio-stems` (Spec Kit feature identifier) | **Date**: 2026-12-24 | **Spec**: [spec.md](spec.md)

**Input**: `specs/001-separate-audio-stems/spec.md` with the 2026-12-29 model scope update.
Git remained on `main` during planning.

## Summary

Build a native desktop application for personal research that turns local recordings and public
or unlisted YouTube videos into aligned stems. Let musicians compare the original,
practice with a custom mix, and export a complete set or mix for a DAW.

**Model scope.** Keep Balanced as the first-run model. Support both Stem Fission
song models as individually requested installs in the same worker. Both require
qualification on each initial target. The separate vocal dereverb model is out of scope.

**Planning outcome (updated 2026-12-29).** Local and live import research can proceed
under the content rights workflow. Version 1.0 requires a permitted model download
path and successful native acceptance runs on both platforms. Local-only builds and
test doubles cannot satisfy the live import trials.
The [research decisions](research.md) describe the unresolved external evidence.

## Technical Context

| Area | Selected approach |
| --- | --- |
| Language and build | C++20, CMake 3.27+ presets, Apple Clang and MSVC x64. Lock exact dependency revisions, archive hashes, submodules, flags, toolchain and patches before builds. |
| Primary dependencies | JUCE 8 desktop and device I/O, network-disabled FFmpeg libraries for local media and encoding, demucs.cpp candidate with Eigen and platform BLAS, native HTTPS and filesystem services. Separate native Stem Fission adapter. Python Demucs and Stem Fission serve as development references only. |
| Storage | Private per-job disk files, persistent verified model versions and settings, destination-side staging. No database, application account or saved project. |
| Testing | CTest offline and qualification groups, protocol fault injection, matched reference runs, clean installs, DAW reimport, listening and usability trials. |
| Target platforms | macOS Apple Silicon and Windows x64. General validation on the development Mac, Windows-specific validation on Zeus. Linux x64 requires later qualification. |
| Project type | Standalone desktop executable plus a private command-line worker. No plugin, server, batch queue or cloud processing. |
| Performance goals | Cancel acknowledgment within 1 s. Median Balanced time ≤240 s over three four-minute runs per reference machine. Document trade-offs before accepting a miss. |
| Constraints | Local CPU separation works offline after explicit model installation. No ambient authentication or unsolicited transfers. One clock, zero relative frame drift, at most half an output frame of duration rounding. |
| Scale | One active separation, at the installed model's advertised part count, 120 minutes inclusive by default, Unlimited removes the duration cap. Disk space scales with recording length. In-memory processing windows remain bounded. |

## Constitution Check

[Constitution v2.0.0](../../.specify/memory/constitution.md) applies throughout.
Pass means the design enforces a principle. Product evidence is evaluated separately.

| Principle | Before Phase 0 | After Phase 1 | Required evidence before release |
| --- | --- | --- | --- |
| I. Standalone offline | Pass. Local CPU path independent of service. | Pass. Explicit setup, offline catalog and network-isolated media path. | SC-001, SC-010 on clean installs |
| II. Sample accuracy | Pass. Shared source timeline and separate raw/mix semantics. | Pass. Checked frame arithmetic, synchronized read-ahead and readback verification. | SC-002, SC-003, SC-011 and DAW markers |
| III. Failure isolation | Pass. Child process, one separation, cancellable stages. | Pass. Versioned terminal events, bounded shutdown and exclusive folder commit. | SC-004 plus crash, disk and race tests |
| IV. Content rights and distribution | Pass. Require per-video confirmation. | Pass. Reset confirmation on URL edits and verify model integrity. | Component and model rights, notices, SC-007 and SC-009 live trials |
| V. Native evidence | Pass. Separate target qualification required. | Pass. Repeatable presets and per-package acceptance matrix defined. | Signed clean installs and all applicable SC-001 through SC-012 on both targets |

No constitutional exception is requested. A failed gate or incompatible
artifact stops the affected operation. Record supporting evidence during planning,
merge and release review. Protocol or audio changes require regression tests.

## Project Structure

### Documentation (this feature)

```text
specs/001-separate-audio-stems/
├── spec.md
├── checklists/requirements.md
├── plan.md
├── research.md
├── data-model.md
├── contracts/
│   ├── acquisition.md
│   ├── desktop.md
│   ├── stem-fission.reference.json
│   └── worker.md
└── quickstart.md
```

### Source Code (repository root)

Proposed layout for implementation:

```text
CMakeLists.txt
CMakePresets.json
cmake/                  dependency lock, native builds and packaging
Source/
├── App/                application lifecycle, setup and views
├── Jobs/               state transitions, process control and recovery
├── Import/             local picker, provider boundary and rights confirmation
├── Models/             catalog, install and validation
├── Audio/              decoding, timeline, waveforms and synchronized playback
├── Export/             conversion, verification and publication
└── Protocol/           shared message types and validation
Worker/                 headless entry point and bounded Demucs and Stem Fission adapters
Tests/
├── Unit/
├── Contract/
├── Integration/
└── Qualification/
Tools/                  reference comparison and evidence collection
Packaging/              macOS and Windows staging, notices and signing
```

**Structure Decision**: Keep a single repository with two production executables.
Link inference engines only into the worker. Keep filesystem publication, network
policy and UI in the host. Share message definitions and frame arithmetic. Separate
test doubles from shipped providers. CI builds and tests pinned inputs on native
runners. Keep authorized fixtures, signing material and private license records out of Git.

## Phase 0 — Research decisions

[Research](research.md) resolves the candidate stack, dependency boundaries,
long-track strategy, delivery policy and alternatives. Treat two investigations
as immediate feasibility priorities before investing in full UI work.

1. Evaluate signed-out import with creator-owned public and unlisted test videos.
   Verify per-video confirmation, rejection of restricted links and local fallback.
2. Establish permitted evaluation and distribution for specific model artifacts.
   Until evaluation is allowed use a deterministic test double. Until distribution
   is allowed, withhold the download entry. Keep engine selection provisional.

## Phase 1 — Design and validation handoff

The [data model](data-model.md) defines the session, installation, job and export
lifecycles. Follow these dependency boundaries during implementation.

1. **Qualify the worker first.** Exercise the [worker protocol](contracts/worker.md)
   headlessly. Compare a pinned segment adapter with the matched reference on both
   machines. Record memory, quality, timing and seam behavior. Resolve mismatches or
   replace the backend before declaring Balanced qualified. Then run the
   [Stem Fission feasibility study](research.md#6-stem-fission-native-feasibility)
   for Small followed by Large. Require an offline native CPU pass for each on both
   platforms. A Python reference run or a hidden model entry cannot fulfill FR-016.
2. **Prove the local path.** The host streams decoded audio into private files and
   retains the source timeline. Review before Start. Validate the entire returned set
   before exposing it. Test a four-part WAV round trip, interruption and retry.
3. **Complete the user workflow.** Apply the [desktop contract](contracts/desktop.md)
   for the mixer, original comparison, waveforms, FLAC, converted rates, RF64 and
   publication. Apply the [acquisition contract](contracts/acquisition.md) to first-run
   setup and direct import. Test live imports separately from simulated failures.
4. **Qualify the package.** Run the [quickstart](quickstart.md) against each installed
   candidate. A failed direct import remains a release blocker even if local tests pass.

| Specification coverage | Design owner | Quickstart runs |
| --- | --- | --- |
| FR-001, FR-002, FR-003, FR-004 | Import, Audio, Jobs and Worker | 1, 2, 6 |
| FR-005, FR-006 | Models and acquisition policy | 1 |
| FR-007, FR-008 | Jobs and worker lifecycle | 4 |
| FR-009, FR-010 | Audio and App | 3, 7 |
| FR-011, FR-012 | Export and timeline | 3, 4, 6, 7 |
| FR-013, FR-014 | Import and acquisition policy | 1, 5, 6 |
| FR-015 | Packaging and permission review | Setup, evidence and release decision |
| FR-016, FR-017 | Models, Worker, Jobs and App | 1, 2, 3, 4, 6, 8 |

The plan ends at design. Presets, code, fixtures, packages and test results remain
future implementation deliverables.
