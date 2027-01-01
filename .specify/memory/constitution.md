<!--
Sync Impact Report
Version change: 3.1.0 → 3.2.0 (2027-01-01: a free release may offer the Demucs weights as
optional downloads although their licence is unclear)
Earlier: 3.0.0 → 3.1.0 (optional Python also for graphics card splitting on Windows)
Modified sections: IV. Content rights and distribution.
Added or removed sections: none.
Reason: Nobody has stated clear terms for the weights. The maintainer accepted the
remaining risk for an app that stays free and open source.
Migration: None. The downloads and the licence warning are in the app already.
Deferred TODOs: none.
Remove this temporary report after review and before committing.
-->
# Malevolent Mucs Constitution

## Core Principles

### I. Standalone offline operation

With a supported model installed, users MUST be able to import local audio or video,
separate it on the CPU, audition the stems, and export them without network access,
a DAW, a GPU, or a separately installed development environment. Optional models may
need more, under the conditions in Architecture and Dependencies. The application MUST
keep media and inference on the user's machine. Network imports and model downloads
MUST be user-initiated. Failure of either MUST leave installed models and local workflows
usable. This keeps a recording session independent of external services.

### II. Sample-accurate audio

All stems from a job MUST share the decoded source timeline, including leading silence.
At the selected output rate, every stem MUST have the same start frame, frame count,
sample rate, and channel layout. The exporter MUST reject missing stems, non-finite
samples, or timing mismatches before reporting success. Playback, seeking, and looping
MUST use one sample clock. Raw stem exports MUST remain independent of audition gain,
mute, and solo. Users MUST explicitly select a mix render to apply those controls.
These guarantees let producers import all stems at one DAW position without realignment.

### III. Failure isolation and recovery

Separation MUST run in a cancellable worker process with bounded concurrency.
The UI MUST remain responsive and expose progress, cancellation, and actionable failures.
The playback callback MUST perform no inference, file access, network access, blocking
waits, or heap allocation. Each job MUST stage its outputs privately and validate the
complete set before publication. Cancellation or failure MUST preserve the source and
existing exports, clean up partial work, and permit retry. A worker crash MUST leave
the application and previously completed work usable.

### IV. Content rights and distribution

For each YouTube import, the user MUST confirm that they have the right to download
and process the specific recording. This personal research project
does not require separate proof of platform authorization for development, testing
or release. This internal decision leaves external terms unchanged.
Unsupported requests MUST fail with an explanation and a local import option.
Diagnostics MUST exclude credentials, signed URLs, and media content.

Before bundling or offering a download, maintainers MUST record the origin, version,
permitted use, redistribution terms, and required notices for each component and model.
Model weights MUST be reviewed separately from inference code, including after format
conversion. Unresolved permissions block the affected distribution channel, with one
exception: a free release MAY offer the Demucs weights as an optional download. They MUST
stay out of the repository, the packages and our own hosting, and the app MUST show that
their licence is unclear before the download. Charging for the app ends this exception.
Downloaded models MUST pass integrity verification against a trusted manifest before activation.

### V. Native platform evidence

Every advertised OS and architecture MUST pass the release workflow on that native
target. Initial targets are macOS on Apple Silicon and Windows x64. Linux x64 remains
a candidate until it passes the same checks. Performance and quality claims MUST identify
the tested build, model, input, hardware, and settings. Upstream results can guide
experiments but MUST NOT count as project qualification. This prevents a successful
development build from masking missing runtime dependencies or platform-specific drift.

## Architecture and Dependencies

The initial desktop stack is C++20, JUCE, and CMake. The application MUST separate
media acquisition, decoding, inference, and playback through documented interfaces.
A replaceable import helper and FFmpeg are the proposed media path. The native worker
MUST expose a versioned protocol for requests, progress, cancellation, failure, and
completion that can be exercised without the GUI. Audio MUST travel outside the control
protocol. The initial design uses files for samples and line-delimited JSON for control.

Evaluate demucs.cpp with four-source HTDemucs first. Python Demucs is the development
reference. The shipped separation workflow MUST run without a Python or PyTorch
installation. There are two exceptions, each an optional, private Python installation:
Stem Fission, and GPU support for the Demucs models on Windows. The app MUST state the
requirements when the user asks for either, install nothing before the user agrees, and
keep every other feature working without it. CPU separation MUST stay available, and
MUST take over when a graphics card fails. Backend and stack changes MUST document compatibility, performance,
packaging, and licensing effects. Builds MUST pin dependency revisions, record local
patches, and avoid instruction sets specific to the build host.

## Development and Release Gates

1. **Plan.** Each feature plan MUST identify affected principles, acceptance checks,
   target platforms, and any new dependencies. Changes to job protocols or audio
   semantics MUST include regression tests covering the affected behavior.
2. **Qualify the engine.** Before selecting a default, compare the native worker with
   Python Demucs on both initial targets using authorized, matched inputs and models.
   Include short and full-length material, silence, and known reference stems. Measure
   alignment, signal-to-distortion ratio, elapsed time, and peak memory. Listen for bleed
   and segment artifacts. Record thread counts, math libraries, and the decision.
   The initial Balanced target is processing within the input duration. A miss MUST
   trigger a documented trade-off review before selection.
3. **Verify recovery and audio.** Integration tests MUST cover missing or corrupt models,
   cancellation, worker failure, retry, and preservation of existing files. Verify raw
   stem alignment after export and reimport, including across segment boundaries.
4. **Qualify the package.** Run general validation on the development Mac and
   Windows-specific checks on Zeus. For each release target, install the candidate
   on a clean system, verify signing where applicable, and exercise offline import
   through export, synchronized playback, and DAW alignment. Record the build revision,
   package identity, environment, results, and outstanding failures. Release claims
   MUST exclude targets or features that have not passed their required checks.

## Governance

This constitution takes precedence over conflicting proposals, plans, and implementation
practices. PROPOSAL.md provides design context. Reviewers MUST check compliance during
planning, before merge, and before release. Each review MUST identify supporting evidence
or explain why a check is inapplicable. Unresolved violations block the affected change
until corrected or addressed by an approved amendment.

Amendments MUST document the proposed wording, rationale, affected work, and migration
steps. The project maintainer MUST approve amendments before adoption. Preserve the
ratification date and update the amendment date and version on adoption. Increment MAJOR
for incompatible changes or removal of a principle, MINOR for new principles or materially
expanded guidance, and PATCH for clarifications that leave obligations unchanged.

**Version**: 3.2.0 | **Ratified**: 2026-12-23 | **Last Amended**: 2027-01-01
