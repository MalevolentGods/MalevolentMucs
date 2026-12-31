# Feature Specification: Malevolent Mucs standalone stem separation

**Feature Branch**: `main` (current branch, no feature branch created)

**Created**: 2026-12-23

**Status**: Draft

**Input**: Give musicians and producers a standalone desktop application that turns local
media or a YouTube video the user has rights to download and process into individual audio parts called stems. Users
can listen to the parts together, make a backing track, or take aligned files into a
digital audio workstation (DAW).

## Clarifications

### Session 2026-12-23

- Q: Should direct YouTube URL importing be required for the first release of Malevolent Mucs? → A: Yes. Version 1.0 requires both local file import and direct YouTube URL import.
- Q: Which types of YouTube videos should Malevolent Mucs support in its first release? → A: Public and unlisted videos accessible without signing in, with user confirmation of content rights.
- Q: What maximum recording duration should Malevolent Mucs support? → A: Default to 120 minutes inclusive for local and YouTube recordings, with an Unlimited option.
- Q: How should Malevolent Mucs obtain its AI separation models? → A: Offer the default model download during first-run setup and additional models on demand. Start each download only on user request.
- Q: What audio quality and sample rate options should be available when exporting stems? → A: Default to the source rate and 24-bit. Offer 44.1, 48, 88.2, and 96 kHz with 16-bit or 24-bit WAV and FLAC, plus 32-bit float WAV.

### Amendment 2026-12-29

For personal research, remove the internal requirement to document YouTube platform
authorization. Per-video content rights confirmation and live import tests remain
mandatory.

### Model scope update 2026-12-29

Include Stem Fission v1-Small and v1-Large alongside Demucs. Both are optional
installs for the user. Balanced remains the first-run choice.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Take a recording into a DAW as separate tracks (Priority: P1)

A producer has a stereo mix or a video of a rehearsal. Working offline, they want to
separate the full recording and place all parts at the same point in a new session.

**Why this priority**: This is the smallest complete workflow and works even when a
source website is unavailable.

**Independent Test**: With the default model installed and networking disabled, drop in
a local video with a silent introduction, separate it, and open the exported WAV files
together in a DAW. Repeat with an audio file chosen from disk.

**Acceptance Scenarios**:

1. **Given** a supported file, **When** the producer imports it, **Then** they can review
   the source name, duration, four default parts, and destination before starting.
2. **Given** a confirmed source, **When** separation completes, **Then** the producer
   sees vocals, drums, bass, and other and can export all four in one action.
3. **Given** the exported tracks, **When** placed at the same start position, **Then**
   they retain the original lead-in and end together without manual timing adjustments.
4. **Given** a 48 kHz recording, **When** the producer opens export settings, **Then**
   48 kHz and 24-bit are selected. Choosing 96 kHz and 32-bit float WAV applies to every
   selected stem. Switching to FLAC offers only 16-bit and 24-bit.

---

### User Story 2 - Recover from an interrupted job (Priority: P1)

A musician starts separating the wrong take or encounters a failure. They need to stop,
keep earlier work, correct the problem, and try again without reopening the application.

**Why this priority**: Long operations must be safe to interrupt, particularly when the
destination already contains a previous take.

**Independent Test**: Cancel a long job, interrupt another unexpectedly, and attempt
export to a full disk. Check the original and existing exports after each attempt.

**Acceptance Scenarios**:

1. **Given** a running job, **When** the user cancels, **Then** the display acknowledges
   cancellation, clears partial work, and returns to a state where another job can start.
2. **Given** an unexpected separation failure, **When** processing stops, **Then** the
   app remains open, identifies the failed stage, and offers retry or source selection.
3. **Given** an export fails midway, **When** the user selects a writable location,
   **Then** they can export the completed stems again without repeating separation.

---

### User Story 3 - Practice with a custom backing track (Priority: P2)

A singer wants to loop a chorus, listen to the vocal alone, then save a full-length
backing track while keeping the individual parts available for later editing.

**Why this priority**: Audition and mix controls make the results useful without a DAW.

**Independent Test**: Start with a completed set of stems and its original. Compare a
muted-vocal mix with raw exports made before and after changing the mixer.

**Acceptance Scenarios**:

1. **Given** playback in a loop, **When** the singer switches between the original and
   stem mix, **Then** the position and loop persist and the mix settings are retained.
2. **Given** the singer solos vocals, **When** they clear solo, mute vocals and lower
   drums, **Then** the audible mix contains quieter drums and no vocal stem.
3. **Given** those settings and an active loop, **When** the singer exports a mix and
   raw FLAC stems, **Then** the full mix reflects those settings and the full raw parts
   match their pre-adjustment audio, including vocals.

---

### User Story 4 - Choose and prepare a separation mode (Priority: P2)

A musician wants to pick which parts a recording is separated into — vocals and
accompaniment for rehearsal, or the individual instruments a model can provide for
transcription. They want to see what is available before leaving Wi-Fi.

**Why this priority**: Users can choose the parts they need and prepare for offline work.

**Independent Test**: Inspect available choices on a fresh installation, interrupt a
model download, then complete an authorized installation and check offline availability.

**Acceptance Scenarios**:

1. **Given** no usable model, **When** the user imports a recording, **Then** they see
   what is missing, its download size if offered, and how to proceed before any transfer.
2. **Given** a working four-part model, **When** a second installation is interrupted
   or damaged, **Then** the original remains usable and the failed choice offers recovery.
3. **Given** compatible installed models, **When** the user selects a part count that
   the chosen model's catalog entry advertises, **Then** the preview lists exactly the
   requested parts and the results match that list.
4. **Given** a fresh install, **When** first-run setup opens, **Then** the user can
   download the default model or defer setup. After installation, the default works
   offline and no additional model downloads until explicitly requested.

---

### User Story 5 - Separate a YouTube video (Priority: P1)

A creator wants stems from their own video. They can paste a public or unlisted
link while signed out or open a local copy.

**Why this priority**: Direct URL import is a core promise of version 1.0. Local video
import remains available during outages and for unsupported links.

**Independent Test**: Import a creator-owned public video and a creator-owned unlisted video
while signed out. Try a private link and a public link requiring sign-in. Verify the
local alternative with direct import disabled.

**Acceptance Scenarios**:

1. **Given** a supported video link, **When** the creator confirms their
   rights and requests import, **Then** they can review the retrieved title and duration,
   choose a destination, and separate and export just as with a local file.
2. **Given** unconfirmed content rights or an unsupported link, **When** the creator attempts
   import, **Then** the app declines the transfer, explains why, and offers local import.
3. **Given** a lost connection during import, **When** the transfer stops, **Then** no
   partial recording is offered for separation and the creator can retry or open a file.
4. **Given** a private video or one requiring sign-in, **When** the creator submits its
   URL, **Then** the app explains the restriction and offers local import without asking
   for credentials.

---

### User Story 6 - Compare Stem Fission with Demucs (Priority: P2)

A producer wants to try another separation model on a difficult recording without
reimporting it or losing the previous result if the new attempt fails.

**Why this priority**: Producers can choose a model for each recording and keep
multi-gigabyte downloads off machines that only need Balanced.

**Independent Test**: Install Small and Large separately. Disconnect, then run the
same recording with Balanced, Small and Large in turn and export each to a new folder.

**Acceptance Scenarios**:

1. **Given** only Balanced is installed, **When** the producer requests Small, **Then**
   only Small downloads and its complete installation becomes available offline.
2. **Given** either Stem Fission model, **When** the producer chooses four parts,
   **Then** the result identifies the model and provides vocals, drums, bass and other
   for synchronized audition, raw export and mix rendering.
3. **Given** the same model and recording, **When** the producer selects two parts,
   **Then** they receive vocals and combined accompaniment. Six parts is unavailable.
4. **Given** a completed set, **When** a switch fails or is cancelled, **Then** the
   previous set remains playable and exportable. The app explains the failure and
   never substitutes another model without an explicit choice.

### Edge Cases

- A video without audio, an empty file, or unreadable media produces a specific error.
  A valid silent track keeps its duration and produces silence.
- A recording exactly 120 minutes long is eligible by default. For a longer recording,
  show the duration and offer Unlimited or another source. Never truncate the recording.
  In Unlimited mode, explain resource or output format limits and preserve prior work
  if the full recording cannot be processed.
- A short clip must retain its exact length. A long recording must stay aligned through
  quiet passages and at the end, even after repeated seeking and looping.
- A recording lacking content for a requested part may yield an almost silent stem.
  Warn users that estimates can contain bleed. Never describe estimated tracks as
  original studio takes.
- A duplicate filename, read-only folder, or insufficient space must leave existing files
  untouched and allow a different destination. A lost source must allow reselection.
- A second separation request during an active job must leave that job running and
  explain how to cancel it. Closing during processing must offer to stay or cancel safely.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: With a supported model installed, users MUST be able to import, separate,
  audition, and export offline on the computer's CPU without an account, DAW, dedicated
  graphics hardware, or separately installed development tools.
- **FR-002**: Users MUST be able to choose or drop one local audio or video file. The
  app MUST identify unusable inputs before separation and explain how to choose another.
  For local and YouTube sources, the recording limit MUST default to 120 minutes of
  decoded audio inclusive. Check duration before separation and block longer recordings
  unless the user selects Unlimited. Unlimited MUST remove the duration cap while
  retaining resource checks, cancellation, and full-length export requirements.
- **FR-003**: Before separation, the app MUST display the source name, duration, selected
  model, expected parts, and editable export destination. Starting requires user action.
- **FR-004**: Balanced four-part separation MUST be the default. Available part counts
  come from the installed model's catalog entry (its advertised modes and ordered source
  labels), not from a fixed list. Two-part mode MUST yield vocals and the combined
  non-vocal parts. The app MUST NOT invent or promise parts the selected model does not
  advertise; a model advertises additional parts only through its catalog record.
- **FR-005**: The app MUST show each offered model's version, supported parts, size,
  installation status, and offline availability. It MUST explain unavailable choices,
  disclose separation limitations, and allow selection among compatible installed models.
- **FR-006**: First-run setup MUST offer the Balanced four-part model for download,
  show its size, and allow deferral and later setup. Additional models MUST be available
  on demand only. All downloads MUST start only on request, show progress, and support
  cancellation and retry. Only verified, complete models may become active. Failed
  installs MUST preserve prior working versions and offer a recovery action.
- **FR-007**: The app MUST allow one active separation at a time, show the current stage
  and progress, and accept cancellation during import, separation, and export. Closing
  during a job MUST require a choice to continue working or cancel before closing.
- **FR-008**: Failure or cancellation MUST leave the source and previous exports unchanged,
  remove partial results, keep the app usable, and identify the next available action.
  Export failures MUST retain completed stems for retry in the current session.
- **FR-009**: Users MUST see stacked, labeled waveforms with one playhead. Play, pause,
  stop, seek, loop, and switching between original and mix MUST keep all tracks on the
  same timeline. Switching MUST preserve position, loop boundaries, and mixer state.
- **FR-010**: Users MUST be able to adjust gain, mute, and solo independently per stem.
  If any solo is active, only soloed stems are eligible to play. Mute always takes precedence.
- **FR-011**: Users MUST be able to export one, several, or all raw stems as labeled WAV
  or FLAC files, or explicitly render the current stem mix in either format. Only mix
  renders apply gain, mute, and solo. All exports cover the full recording regardless of
  loop, position, or original comparison. Show the saved location on success.
  Stem and mix exports MUST default to the original audio sample rate and 24-bit.
  Users MUST be able to choose Match Source, 44.1, 48, 88.2, or 96 kHz. Both formats
  MUST offer 16-bit and 24-bit integer audio. Only WAV may offer 32-bit float and MUST
  include that choice. All files in one export MUST share the chosen settings.
- **FR-012**: Before reporting success, the app MUST verify every requested file is present,
  has valid finite audio samples, and matches the expected start, frame count, sample rate,
  and channel layout. Preserve leading silence and the entire decoded audio duration.
  At a different rate, use the source duration rounded to the nearest output frame
  for all stems and the full mix.
  Reject incomplete or misaligned sets and never overwrite an existing file.
- **FR-013**: Version 1.0 MUST support direct YouTube URL import on every release
  platform for public and unlisted videos accessible without signing in. Before contacting
  YouTube for a video, the app MUST obtain confirmation that the user has rights to download and
  process that video. Editing the URL MUST clear confirmation. The app MUST reject
  private videos and videos that require sign-in without requesting credentials or
  using an existing account session. Explain restrictions and offer local import
  whenever direct import cannot proceed.
- **FR-014**: All separation and audition MUST happen locally. The app MUST initiate
  network transfers only for explicitly requested imports or model downloads, never
  upload recordings or stems, and exclude credentials, signed links, and media from
  diagnostics.
- **FR-015**: Each release MUST identify supported platforms and modes, provide applicable
  notices, and offer only components and models with documented permission for the
  intended use and distribution method. Unverified options MUST remain unavailable.
- **FR-016**: Users MUST be able to install and select Stem Fission v1-Small and
  v1-Large independently on macOS Apple Silicon and Windows x64. Show the complete
  download size and resource requirements before installation. Neither model may
  download during Balanced setup. An incomplete install MUST remain inactive.
- **FR-017**: Both variants MUST work offline on CPU for local and imported recordings,
  with the same duration, cancellation, audition and export rules as Balanced. Offer
  two and four parts only. Show the chosen model and version at review and with results.
  Switching models MUST allow reuse of the current recording without another retrieval.
  Preserve the last complete set until replacement succeeds or the user discards it.

### Key Entities *(include if feature involves data)*

- **Recording** — One source with a display name, origin, duration, and audio timeline.
- **Model** — A versioned separation choice with supported parts and installation state.
- **Job** — One recording, selected model and mode, progress, outcome, and retry options.
- **Stem set** — Time-aligned parts labeled with their source job, model and version.
- **Audition mix** — Per-part listening settings, shared position, and optional loop.
- **Export** — A destination, format, sample rate, bit depth, and selection of raw
  parts or one rendered mix.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On each advertised platform, every supported test file completes the
  offline workflow from local import to playable exports with zero network requests.
- **SC-002**: Every tested stem set reimports at a common start with zero frames of
  relative offset or length difference. Known timing markers at the beginning, middle,
  and end remain aligned after ten seeks and ten loop repetitions.
- **SC-003**: At unchanged export settings, raw exports contain identical audio before
  and after mixer adjustments. Every rendered mix matches the audible stem selection and gain
  across the full track, including when a shorter loop is active.
- **SC-004**: Every cancellation is visibly acknowledged within one second. Across all
  interruption and storage failure scenarios, zero existing files change, zero partial
  sets appear as successful, and users can retry without restarting the application.
- **SC-005**: The Balanced target is a median wait of four minutes or less from starting
  separation to playable stems over three runs of a four-minute recording on each
  reference computer. A missed target requires documented review before default selection.
- **SC-006**: At least four of five first-time musicians independently export four stems
  and a vocal-muted backing track and rate the distinction between the two export choices
  clear or very clear on a five-point scale.
- **SC-007**: Every unavailable or disallowed link test offers local import. On each release
  platform, a creator must complete three trials from import through separation and
  export using a local file and the creator's own public and unlisted YouTube videos.
  Unconfirmed and edited links must trigger zero network requests until confirmed.
  Both URL trials must succeed while signed out. Local fallback cannot satisfy either
  URL trial. Private and sign-in-required links must never prompt for login.
  No test diagnostics contain sensitive links, credentials, or recorded media.
- **SC-008**: On each target, at least four of five musicians listening to a fixed set of
  three authorized recordings with known parts can identify the intended part in each
  active four-stem solo and report no audible timing jumps during uninterrupted playback.
- **SC-009**: On each release platform, both local and YouTube trials must
  complete full-length export at 2:00:00 and block 2:00:01 before separation by default.
  A local file one frame over two hours must also be blocked. With Unlimited selected
  and sufficient resources, both over-limit trials and the extra-frame file must
  complete without truncation.
- **SC-010**: On each fresh installation, deferring setup transfers zero models.
  Accepting the default downloads exactly one model. After verification, both two-
  and four-part separation must work offline. Each optional model requires a separate
  request.
- **SC-011**: On each target, verify all 20 fixed combinations of rate, format, and
  bit depth for both stems and mixes. Reopened files must match the selected settings.
  Verify Match Source and 24-bit defaults with 32 kHz and 48 kHz inputs. Every converted
  set must meet SC-002 with duration error no greater than half an output frame.
- **SC-012**: On each initial platform, pass all four Stem Fission variant and mode
  combinations offline on CPU. For each, verify exact labels, full duration, alignment,
  playback and raw and mix export. In four-part runs apply SC-008 independently to
  each variant. A cancelled or corrupt install must activate zero incomplete models.
  A failed replacement must leave the previous audio and model identity unchanged.

## Assumptions

- Initial release targets are macOS on Apple Silicon and Windows x64. Linux x64 awaits
  separate qualification. Results must be recorded on each advertised target.
- The proposed minimum input set is mono or stereo WAV, FLAC, MP3, and MP4 video with
  one AAC audio track. Tests include silence, short clips, and full songs. The audio
  track defines the timeline. Timing checks cover original and converted sample rates.
- One recording is processed at a time. Temporary work lasts for the session. Users
  keep exports and installed models across launches. Batch processing, saved projects,
  region-only exports, vocal dereverberation, plugins, and cloud processing are outside this release.
- Models are downloaded separately from the application. First setup needs internet
  access. Release requires a qualified Balanced model and both on-demand Stem Fission
  variants with permitted download rights.
  Additional Fast, High Quality, and Extended choices depend on evidence for
  their claims and distribution rights. Version 1.0 is blocked until both local
  and direct YouTube URL import pass on each release platform.
- Timing and usability thresholds are proposed acceptance targets. They carry no claim
  of measured performance. The [proposal](../../PROPOSAL.md) and
  [constitution](../../.specify/memory/constitution.md) govern feasibility and release review.
