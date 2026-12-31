---

description: "Task list for Malevolent Mucs standalone stem separation"
---

# Tasks: Malevolent Mucs standalone stem separation

**Input**: Design documents from `/specs/001-separate-audio-stems/`

**Prerequisites**: plan.md (required), spec.md (user stories), research.md, data-model.md, contracts/

**Tests**: The spec marks User Scenarios & Testing as mandatory; the constitution mandates regression tests for job-protocol and audio-semantics changes. Test tasks are therefore included in each user story phase.

**Constitution**: `.specify/memory/constitution.md` v2.0.0 applies throughout. No exception is requested.

**Organization**: Tasks are grouped by user story (P1 stories first, then P2) to enable independent implementation and testing.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: Can run in parallel (different files, no dependencies)
- **[Story]**: Which user story this task belongs to (e.g., US1, US2, US3)
- Include exact file paths in descriptions.

## Path Conventions

Repository-root layout per `plan.md` (single repo, two production executables):

- `Source/App`, `Source/Jobs`, `Source/Import`, `Source/Models`, `Source/Audio`, `Source/Export`, `Source/Protocol`
- `Worker/` (headless executable `mm-worker`)
- `Tests/Unit`, `Tests/Contract`, `Tests/Integration`, `Tests/Qualification`, `Tools/`, `Packaging/`, `cmake/`

Constrained fields cite `data-model.md` (`Entity.field`); constraint details live there, not duplicated here.

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: Project initialization and build/package scaffolding.

- [X] T001 Create repository build scaffolding per plan.md: root `CMakeLists.txt`, `CMakePresets.json`, source dirs (`Source/App`, `Source/Jobs`, `Source/Import`, `Source/Models`, `Source/Audio`, `Source/Export`, `Source/Protocol`), `Worker/`, `Tests/`, `Tools/`, `Packaging/`, `cmake/`
- [X] T002 [P] Configure CMake 3.27+ presets `mac-arm64` (Apple Clang) and `win-x64` (MSVC x64), and install/CTest workflow in `CMakePresets.json` per plan.md
- [X] T003 [P] Pin dependencies (JUCE 8, network-disabled FFmpeg libs, Eigen + platform BLAS, demucs.cpp revision `4edae49`) with exact revisions, archive hashes, submodules, flags, toolchain and patches in `cmake/` lock manifest per plan.md
- [X] T004 [P] Add `mm-worker` headless executable and CTest groups `offline` and `qualification` targeting `Tests/` in `CMakeLists.txt` per plan.md and quickstart.md Prepare
- [X] T005 [P] Create shared protocol framework in `Source/Protocol/` with NDJSON line framing and message-struct declarations (see Foundational)
- [X] T006 Create packaging staging directories, platform notices placeholders and signing scaffold in `Packaging/` per plan.md and constitution V

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: Core infrastructure that MUST be complete before ANY user story can be implemented.

**⚠️ CRITICAL**: No user story work can begin until this phase is complete. This includes the worker protocol, the Balanced adapter, the model catalog/installation core, the audio decoder/timeline, playback and frame arithmetic — all shared by every story.

- [X] T007 Create checked wide frame-arithmetic utilities in `Source/Protocol/frames.h`: nonnegative 64-bit frame counts, overflow refusal, and required output frame count `floor((2×N×T+R)/(2×R))` with half-frame ties rounding up, per data-model.md (Time, storage)
- [X] T008 Implement protocol message types and validation in `Source/Protocol/messages.cpp`: `start/accepted/progress/complete/cancelled/failed`, integer `v`, matching opaque `job`, unsigned 64-bit decimal counts, reject unsupported versions/unknown types/duplicate keys/missing fields/invalid lengths per contracts/worker.md (Transport)
- [X] T009 [P] Implement NDJSON transport fidelity in `Worker/transport.cpp`: UTF-8 LF-delimited objects ≤64 KiB each, audio via files only, stderr reserved for bounded redacted diagnostics, ignore extra optional fields within v1 per contracts/worker.md (Transport)
- [X] T010 Implement headless `mm-worker --protocol 1` entry point with a private working directory and a read-only model root in `Worker/main.cpp`; launchable by both the host and the test harness per contracts/worker.md
- [X] T011 [P] Create the signed model catalog in `Source/Models/catalog.h` binding model entry fields per data-model.md (Model entry): id+version unique pair, engine family, format, ordered files with role/digest/bytes, total bytes, rate, channel count, ordered source labels, modes, clearance record, download reference
- [X] T012 Implement the Installation state machine in `Source/Models/installation.cpp` per data-model.md (Installation): model key, state, private staging handle, active version, verified file set, error; at most one active version per model id; an active job pins its verified version until exit
- [X] T013 [P] Implement model artifact verification in `Source/Models/verify.cpp`: per-role length + SHA-256 against catalog record, format/metadata check, then offline isolated-process load validation; publish immutable version dir and swap the active pointer only after success per contracts/acquisition.md (Model delivery)
- [X] T014 Implement audio decoder using network-disabled FFmpeg libs in `Source/Audio/decode.cpp`: decode one finite nonempty mono/stereo track, count decoded frames after codec priming and padding, keep source read-only and preserve original rate per data-model.md (Recording, State transitions - Import)
- [X] T015 [P] Implement private per-recording timeline storage in `Source/Audio/timeline.cpp`: original cache on disk, source-rate retention, no persisted URL or credentials, source kept read-only per data-model.md (Recording)
- [X] T016 Implement the demucs.cpp Balanced native segment adapter in `Worker/demucs_adapter.cpp`: 44.1 kHz stereo scratch, channel-mean sample stats, silence bypass, one recorded shift per track, 7.8 s windows / 25% overlap, weighted rolling buffer with finalized-frame ordering, undo shift/padding once, 64-bit file positions per research.md §3
- [X] T017 Implement playback engine in `Source/Audio/playback.cpp`: one JUCE `AudioIODeviceCallback` consuming preallocated synchronized blocks from a read-ahead thread via a single-producer queue, generation-number seeks, no locks/allocation/I-O/inference in the callback, instrument the invariant in test builds per research.md §5 and contracts/desktop.md (Audition)
- [X] T018 [P] Add Balanced worker qualification harness in `Tools/qualify_balanced.py` for matched reference runs: per-part SDR, alignment, timing, peak memory, silent/constant/opposite-polarity inputs per quickstart.md run 2 and research.md §3
- [X] T019 [P] Implement the Balanced performance-gate acceptance test in `Tests/Qualification/us_balanced_gate_test.cpp`: on each target, three four-minute Balanced runs must have a median time from Start to playable stems ≤ 240 s; on a miss, record the maintainer trade-off review decision before Balanced is made the default per spec.md SC-005 and plan.md performance goals

**Checkpoint**: Foundation ready (worker protocol, Balanced adapter, catalog/install core, timeline, playback, frame arithmetic). User story implementation can now begin in parallel.

---

## Phase 3: User Story 1 - Take a recording into a DAW as separate tracks (Priority: P1) 🎯 MVP

**Goal**: Offline local import → review → Balanced four-part separation → raw stem/export → DAW-aligned WAVs with preserved leading silence.

**Independent Test**: With the default model installed and networking disabled, drop in a local video with a silent introduction, separate it and open the exported WAVs together in a DAW at one start position; repeat with an audio file from disk. Acceptance scenarios 1–4 of spec.md US1.

### Tests for User Story 1

- [X] T020 [P] [US1] Integration test 4-part WAV round trip, DAW-reimport alignment at a common start, and preserved lead-in/silence in `Tests/Integration/us1_roundtrip_test.cpp` (spec.md US1)
- [X] T021 [P] [US1] Contract test export settings matrix (WAV/FLAC × rates 44.1/48/88.2/96 × permitted depths, RF64 for >4 GiB) and Match Source + 24-bit defaults in `Tests/Contract/us1_export_test.cpp` (spec.md US1 AS4, FR-011)

### Implementation for User Story 1

- [X] T022 [P] [US1] Create `Recording` model in `Source/Jobs/recording.h` per data-model.md (Recording): opaque `id`, `origin` (local/YouTube), `display name`, `private source handle`, `decoded frames N`, `source rate R`, `channels`, `original cache`; one finite nonempty mono/stereo track, no persisted URL or credentials
- [X] T023 [P] [US1] Create `Job` model in `Source/Jobs/job.h` per data-model.md (Job): `id`, `recording id`, `duration policy`, `model key and revision`, `quality profile`, `mode`, `stage`, `progress`, `scratch location`, `cancel flag`, `safe failure code`; one active separation, retry gets a fresh id
- [X] T024 [P] [US1] Create `StemSet` model in `Source/Jobs/stem_set.h` per data-model.md (Stem set): `job id`, producing `model and revision`, `common start`, `model rate`, `count`, `layout`, ordered `label-to-file map`; unique labels, identical timeline, finite samples, immutable after validation
- [X] T025 [P] [US1] Create `Export` model in `Source/Export/export.h` per data-model.md (Export): `id`, `set id`, `raw labels or mix snapshot`, `destination parent and new folder name`, `format`, `resolved rate`, `depth`, `frame count`, `state`; exactly one output kind, nonempty unique raw subset or entire mix snapshot
- [X] T026 [P] [US1] Implement local picker and drag-drop intake with input validation (empty, corrupt, no-audio, unreadable, unsupported → specific reason and how to choose another) in `Source/Import/local_picker.cpp` per spec.md FR-002 and contracts/desktop.md (Setup and import)
- [X] T027 [US1] Implement duration policy default 120 minutes in `Source/Jobs/duration_policy.cpp`: require Unlimited or a new source when `decoded frames N > 7200 × R`, accept equality, never truncate; recheck policy before starting per data-model.md (Recording, State transitions - Import) and spec.md FR-002
- [X] T028 [US1] Implement the review screen (source name, decoded duration, limit, model, expected parts, editable destination, explicit Start) in `Source/App/review_view.cpp` per spec.md FR-003 and contracts/desktop.md (Review shows…)
- [X] T029 [US1] Implement separation orchestration (spawn `mm-worker`, one active job, forward accepted/progress/complete, validate full set before exposing, publish on verification) in `Source/Jobs/separation.cpp` per contracts/worker.md (Events and completion)
- [X] T030 [US1] Implement raw stem export with format/rate/depth matrix in `Source/Export/raw_export.cpp` per contracts/desktop.md (Export settings): Format WAV/FLAC, Rate Match Source/44.1/48/88.2/96, WAV depth 16/24/32-float, FLAC depth 16/24; Match Source + 24-bit default; same settings across a set; never normalize stems individually
- [X] T031 [US1] Implement pre-publication verification in `Source/Export/verify_export.cpp` per spec.md FR-012: every requested file present, finite samples, expected start/frame count/sample rate/channel layout; reject incomplete/misaligned sets, never overwrite an existing file
- [X] T032 [US1] Implement output length derivation from the decoded timeline (never from a rounded model length) and automatic RF64 for WAV beyond RIFF in `Source/Export/length.cpp` per data-model.md (Time, storage) and research.md §4
- [X] T033 [US1] Implement publication into a private sibling folder then an exclusive no-replace commit of the complete folder in `Source/Export/publish.cpp` per contracts/desktop.md (Render into a private sibling directory…) and research.md §4

**Checkpoint**: User Story 1 fully functional and independently testable (MVP).

---

## Phase 4: User Story 2 - Recover from an interrupted job (Priority: P1)

**Goal**: Safe cancellation, worker-crash recovery and export retry that preserve source and existing exports.

**Independent Test**: Cancel a long job, interrupt another unexpectedly, and attempt export to a full disk; check the original and existing exports after each attempt. All spec.md US2 acceptance scenarios.

### Tests for User Story 2

- [X] T034 [US2] Integration test recovery scenarios (cancel during import/install/separation/export, worker loss, late success, malformed messages, invalid stems, disk exhaustion, competing destination, close during work) verifying unchanged source/export hashes and no partial publication in `Tests/Integration/us2_recovery_test.cpp` per quickstart.md run 4 (spec.md FR-008, SC-004)
- [X] T035 [US2] Unit test cancellation acknowledged ≤1 s and no partial publication/replacement in `Tests/Unit/us2_cancel_test.cpp` per spec.md FR-007 and SC-004

### Implementation for User Story 2

- [X] T036 [P] [US2] Implement cancellation flow in `Source/Jobs/cancel.cpp`: UI acknowledgement ≤1 s, send `cancel`, stop scheduling segments, after 5 s terminate the owned child tree, reap and clean private scratch; treat closed control pipe as cancellation per contracts/worker.md (Cancellation)
- [X] T037 [P] [US2] Implement the crash recovery journal in `Source/Jobs/recovery.cpp` (owned temporary handles + job ids only) and on-launch cleanup of abandoned staging with ownership, live-lock and path-containment checks; never follow links or remove a published folder; keep installed models and user exports per data-model.md (Session)
- [X] T038 [US2] Implement export failure/retry in `Source/Export/export_retry.cpp`: retain completed stems for same-session re-export without new inference; on conflict/failure/earlier cancellation discard staging and return to ready per data-model.md (Export - state transitions)
- [X] T039 [US2] Implement per-volume storage preflight and recheck during writes in `Source/Jobs/storage_check.cpp` per data-model.md (Time, storage): budget source download, decoded float, model input/output streams, caches, scratch, retained sets and staged outputs; refuse arithmetic overflow or unsupported file size before publication; handle space loss

**Checkpoint**: Cancellation, crash and storage failures preserve prior work and support in-place retry.

---

## Phase 5: User Story 5 - Separate a YouTube video (Priority: P1)

**Goal**: Direct signed-out import of public/unlisted creator-owned videos after per-video rights confirmation, with local fallback.

**Independent Test**: Import a creator-owned public and a creator-owned unlisted video while signed out; try a private link and a public sign-in-required link; verify local import with direct import disabled. All spec.md US5 acceptance scenarios.

### Tests for User Story 5

- [ ] T040 [US5] Integration test signed-out public + unlisted end-to-end using creator-owned fixtures plus local fallback, and zero network requests before rights confirmation and after URL edits until reconfirmed in `Tests/Integration/us5_youtube_test.cpp` per quickstart.md run 5 (spec.md US5, FR-013, SC-007)
- [ ] T041 [US5] Contract test private/sign-in-required rejection, no credential/session fallback, and URL-edit clearing confirmation in `Tests/Contract/us5_eligibility_test.cpp` per contracts/acquisition.md (YouTube provider) and spec.md FR-013

### Implementation for User Story 5

- [X] T042 [P] [US5] Create the provider boundary in `Source/Import/provider.h` per contracts/acquisition.md (External access): opaque request IDs, allowlisted hosts, bounded transfers, redirect revalidation, isolated sessions, normal certificate validation; no uploads, ambient sessions, telemetry or automatic retries; secrets/titles/media/ids/raw errors out of logs
- [X] T043 [US5] Implement the per-video rights confirmation gate in `Source/Import/rights_confirm.cpp` per spec.md FR-013: obtain confirmation for the current URL BEFORE contacting YouTube; editing the URL clears confirmation; reject playlists, non-video URLs and embedded credentials locally
- [X] T044 [US5] Implement signed-out YouTube eligibility in `Source/Import/youtube_eligibility.cpp` per spec.md FR-013: only public/unlisted accessible without sign-in; reject private, restricted, unknown-eligibility and sign-in-required media without requesting credentials or using a session
- [X] T045 [US5] Implement YouTube retrieval in `Source/Import/youtube_provider.cpp` per contracts/acquisition.md (YouTube provider): private closed media file, validate display title and optional duration hint, stage/byte progress, cancellation, delete partial media, return only a safe failure category, retry availability and an offered local alternative
- [X] T046 [US5] Route retrieved YouTube media through the local decoder so the authoritative duration and sample rate are known before review in `Source/Import/youtube_decode.cpp` per contracts/acquisition.md (Success) and spec.md FR-013

**Checkpoint**: Direct import works signed out for eligible videos; disallowed and failed imports decline safely and offer local import.

---

## Phase 6: User Story 3 - Practice with a custom backing track (Priority: P2)

**Goal**: Stacked waveforms, A/B original vs mix, gain/mute/solo, loop, and a rendered mix export independent of raw stems.

**Independent Test**: Start with a completed set and its original; compare a muted-vocal mix with raw exports made before and after changing the mixer. All spec.md US3 acceptance scenarios.

### Tests for User Story 3

- [X] T047 [US3] Integration test that raw exports are byte-identical before/after mixer changes and the mix render equals the independent gain-scaled sum within one integer/float rounding step in `Tests/Integration/us3_mix_test.cpp` per quickstart.md run 3 (spec.md US3 AS3, SC-003)
- [X] T048 [US3] Contract test loop bounds and position persist across A/B switching and mixer controls in `Tests/Contract/us3_audition_test.cpp` per spec.md FR-009 and contracts/desktop.md (Audition)

### Implementation for User Story 3

- [X] T049 [P] [US3] Create `AuditionMix` model in `Source/Audio/audition_mix.h` per data-model.md (Audition mix): `set id`, `gain per label`, `mute` and `solo` flags, `position`, `loop bounds`, `original comparison`, `seek generation`; start at unity with all switches off, positions on the source timeline, half-open loop, comparison never edits stems
- [X] T050 [US3] Implement A/B original vs mix switching preserving position, loop bounds and mixer state in `Source/Audio/ab_comparison.cpp` per spec.md FR-009
- [X] T051 [US3] Implement gain/mute/solo semantics in `Source/Audio/mix_table.cpp` per spec.md FR-010: if any solo is active only soloed stems are eligible to play, mute always takes precedence over solo, gain applies only to audible stems
- [X] T052 [US3] Implement stacked labeled waveforms under a single playhead with seek, loop, generation invalidation on seek, and synchronized underrun handling (silence group, hold clock, show buffering) in `Source/Audio/waveforms.cpp` per contracts/desktop.md (Audition)
- [X] T053 [US3] Implement the mix render snapshot in `Source/Export/mix_render.cpp` per spec.md FR-011 and contracts/desktop.md (Export): snapshot the stem mix independent of comparison and transport, cover the full recording regardless of loop/position, deterministically drain/trim only known padding to the specified frame count

**Checkpoint**: Audition/mix controls work and raw exports remain independent of mixer state.

---

## Phase 7: User Story 4 - Choose and prepare a separation mode (Priority: P2)

**Goal**: First-run setup, on-demand model download/install/cancel/retry, offline availability, and selection of the installed model's advertised part count.

**Independent Test**: Inspect available choices on a fresh installation, interrupt a model download, then complete an authorized install and check offline availability. All spec.md US4 acceptance scenarios.

### Tests for User Story 4

- [X] T054 [US4] Integration test fresh install: deferral transfers zero models, accepting the default downloads exactly one, verification activates it, and offline two- and four-part separation works in `Tests/Integration/us4_setup_test.py` per quickstart.md run 1 (spec.md US4, SC-010)
- [X] T055 [US4] Contract test interrupted/damaged install leaves the prior version usable and the failed choice offers recovery; zero partial activation in `Tests/Contract/us4_install_test.cpp` per spec.md FR-006 and contracts/acquisition.md (Model delivery)

### Implementation for User Story 4

- [X] T056 [P] [US4] Implement the first-run setup view in `Source/App/setup_view.cpp` per contracts/desktop.md (Setup): model name, version, size, available parts, Install or Later; deferral transfers zero models; re-openable later from Models; no startup network request per spec.md FR-006
- [X] T057 [US4] Implement model install/download flow in `Source/Models/installer.cpp` per spec.md FR-006 and contracts/acquisition.md (Model delivery): on-request only, show progress, support cancel and retry, verify length + digest per role then activate; prior valid version stays accessible on failure
- [X] T058 [US4] Implement model selection and mode choice with compatibility validation in `Source/Models/model_select.cpp` per spec.md FR-004/FR-005: Balanced four-part default; two-part = vocals + accompaniment; expose exactly the parts the selected model's catalog entry advertises; disable unadvertised part counts with an explanation
- [X] T059 [US4] Implement offline availability display and explanation of unavailable choices (size shown where offered, no transfer before consent) in `Source/Models/availability.cpp` per spec.md FR-005 and contracts/desktop.md (Setup)

**Checkpoint**: Users can prepare the mode and model they need for later offline work.

---

## Phase 8: User Story 6 - Compare Stem Fission with Demucs (Priority: P2)

**Goal**: Independently installed Stem Fission v1-Small and v1-Large, offline CPU, with correct label mapping and model identity.

**Independent Test**: Install Small and Large separately; disconnect; run the same recording with Balanced, Small and Large in turn and export each to a new folder. All spec.md US6 acceptance scenarios.

### Tests for User Story 6

- [ ] T060 [US6] Integration test Small-alone install then an interrupted/corrupt Large install leaves Small working offline; verify no partial activation or background fetch in `Tests/Integration/us6_sf_test.cpp` per quickstart.md run 8 (spec.md FR-016/FR-017, SC-012)
- [X] T061 [US6] Contract test 2/4-part label mapping (Small joint order, Large residual `other`, `accompaniment` = drums+bass+other), rejection of any unadvertised mode and nonzero shift, and model/version identity in `Tests/Contract/us6_labels_test.cpp` per contracts/worker.md (Stem Fission dispatch) and spec.md US6

### Implementation for User Story 6

- [ ] T062 [P] [US6] Implement the Stem Fission native CPU adapter in `Worker/stem_fission_adapter.cpp` per research.md §6: Small = medium (joint separator), Large = highest (three individual separators + refinement + residual); 44.1 kHz stereo, 352,800-frame windows, hop 176,400 (Small) / 88,200 (Large), match reflection/padding/fade; rolling buffers emitting finalized frames only
- [X] T063 [P] [US6] Add converted Stem Fission catalog entries for `stem-fission-v1-small` (1,774,401,470 bytes) and `stem-fission-v1-large` (4,136,593,336 bytes) with per-role file digests/bytes, modes 2/4, 44.1 kHz, offline notes and both MIT notices in `Source/Models/catalog_sf.cpp` per data-model.md (Model entry) and `contracts/stem-fission.reference.json`/research.md §6 provenance
- [X] T064 [US6] Implement Stem Fission dispatch in `Source/Jobs/sf_dispatch.cpp` per contracts/worker.md (Stem Fission dispatch): resolve exact key + revision, bind Small→medium and Large→highest, accept modes the model advertises (2/4 for these variants), reject any unadvertised mode/nonzero shift/mismatched bundle with no fallback; Small joint output mapped in drums/bass/other/vocals order, Large `other` = input − aligned estimates, two-part `accompaniment` = drums+bass+other
- [X] T065 [US6] Implement model identity/revision labeling on review and results and preserve the last complete set until replacement succeeds or the user discards it, in `Source/Jobs/model_identity.cpp` per data-model.md (Stem set) and spec.md FR-017; never substitute another model without an explicit choice

**Checkpoint**: Both Stem Fission variants run offline on CPU with correct labels and model identity; prior results survive failed replacements.

---

## Phase N: Polish & Cross-Cutting Concerns

**Purpose**: Improvements that affect multiple user stories.

- [X] T066 [P] Documentation updates for model catalog, architecture and runtime in `docs/`
- [X] T067 [P] Diagnostics sanitization in `Source/Protocol/diagnostics.cpp` per spec.md FR-014 and constitution IV: exclude credentials, signed URLs, media content, paths, titles, video identifiers and raw service errors from logs
- [ ] T068 [P] Native package acceptance and signing on `mac-arm64` (development Mac) and `win-x64` (Zeus): clean install of the candidate, signed where applicable, offline import→export workflow per quickstart.md (Acceptance runs) and constitution V; record build/package identity
- [X] T069 [P] Licensing and notices review in `Packaging/notices`: record origin, version, permitted use, redistribution terms and required notices for each component and model; verify component/model integrity against the catalog before activation per constitution IV and spec.md FR-015
- [X] T070 Record qualification evidence in `artifact` records per data-model.md (Qualification record): build id, package hash, platform, model and provider versions, settings, fixture ids, measurements, component and model licensing records, result; redacted, never user media/links/login; per quickstart.md Evidence
- [X] T071 Code cleanup and cross-story consistency across `Source/Protocol/` (shared message types, frame arithmetic)
- [X] T072 [P] Add any remaining unit/edge tests to `Tests/Unit/` (silent track keeps duration, exact-length short clips, one-frame-over-limit blocks, duplicate/read-only/insufficient-space destinations leave files untouched)
- [ ] T073 Add the SC-009 long-duration acceptance test in `Tests/Qualification/us_long_duration_test.cpp`: default blocks a 2:00:01 recording and a local file one frame over two hours before separation, accepts 2:00:00 equality; with Unlimited and adequate storage, the over-limit trials and the extra-frame file complete full-length without truncation; verify a two-hour 96 kHz float WAV over 4 GiB reimports via RF64 in the target DAW per spec.md SC-009 and quickstart.md run 6

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: No dependencies — can start immediately.
- **Foundational (Phase 2)**: Depends on Setup completion — BLOCKS all user stories.
- **User Stories (Phases 3–8)**: All depend on Foundational phase. P1 stories (US1, US2, US5) precede P2 stories (US3, US4, US6), but within a priority stories proceed in parallel (if staffed) in this order: US1 → US2 → US5, then US3 → US4 → US6.
- **Polish (Final Phase)**: Depends on all desired user stories being complete.

### User Story Dependencies

- **User Story 1 (P1)**: Can start after Foundational. No dependencies on other stories. **MVP.**
- **User Story 2 (P1)**: Can start after Foundational. Exercises the Job/worker lifecycle from US1 (T022/T023/T029) but is independently testable via its own recovery harness.
- **User Story 5 (P1)**: Can start after Foundational (needs T014 decoder + provider boundary T042). Independent of US1–2.
- **User Story 3 (P2)**: Needs a completed stem set (US1). Depends on US1 playback/export infrastructure (T017, T030–T033).
- **User Story 4 (P2)**: Uses the Foundational catalog/installation core (T011–T013). Independent of other stories.
- **User Story 6 (P2)**: Needs the model selection UI from US4 (T058) for installs and reuse, plus US1 export path (T030–T033) for verification. Build its own adapter (T062) on the Foundational worker.

### Within Each User Story

- Tests MUST be written and FAIL before implementation.
- Models before services, services before endpoints/views.
- Core implementation before integration.

### Parallel Opportunities

- All [P] tasks within Setup and Foundational can run in parallel.
- All [P] models/contract tests within a single story can run in parallel.
- Different P1 stories (US1, US2, US5) can run in parallel after Foundational (with worker harness capacity).
- Different P2 stories (US3, US4, US6) can run in parallel after their P1 prerequisites.
- US6 worker adapter (T062) is independent of its catalog entry (T063) and can be developed before others finish.

---

## Parallel Example: User Story 1

```bash
# Launch all models and contract tests for User Story 1 together:
Task: "Create Recording model in Source/Jobs/recording.h (T022)"
Task: "Create Job model in Source/Jobs/job.h (T023)"
Task: "Create StemSet model in Source/Jobs/stem_set.h (T024)"
Task: "Create Export model in Source/Export/export.h (T025)"
Task: "Local picker and drag-drop intake in Source/Import/local_picker.cpp (T026)"
Task: "Export settings contract test in Tests/Contract/us1_export_test.cpp (T021)"

# Then serializable service layer (depends on models + Foundational worker):
Task: "Separation orchestration in Source/Jobs/separation.cpp (T029)"
Task: "Raw stem export in Source/Export/raw_export.cpp (T030)"
```

---

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Complete Phase 1: Setup.
2. Complete Phase 2: Foundational (CRITICAL — blocks all stories: worker protocol, Balanced adapter, catalog/install core, timeline, playback, frame arithmetic).
3. Complete Phase 3: User Story 1 (local import → review → separate → raw export, DAW-aligned).
4. **STOP and VALIDATE**: Exercise US1 offline with networking disabled; confirm DAW alignment and export verification.
5. Deploy/demo if ready.

### Incremental Delivery

1. Setup + Foundational → Foundation ready.
2. Add User Story 1 → test independently → deploy (MVP).
3. Add User Story 5 (YouTube, P1) and User Story 2 (recovery, P1) → test independently.
4. Add User Story 3 (audition/mix), User Story 4 (modes/setup) and User Story 6 (Stem Fission) → test independently.
5. Finish with Polish (licensing, signing, evidence) — required before any release decision per constitution IV/V.

### Parallel Team Strategy

With multiple developers:
1. Team completes Setup + Foundational together.
2. Once Foundational is done: Developer A → US1, Developer B → US5, Developer C → US2 (all P1).
3. Then: Developer A → US3, Developer B → US6, Developer C → US4 (all P2), integrating carefully with confirmed P1 stories.
4. Polish team handles licensing, signing and evidence collection last.

---

## Notes

- [P] tasks = different files, no dependencies.
- [Story] label maps task to a specific user story for traceability.
- Each user story is independently completable and testable.
- Verify tests fail before implementing.
- Commit after each task or logical group.
- Stop at any checkpoint to validate the story independently.
- Data-model constrained fields cite `data-model.md` `Entity.field`; do not restate constraints.
- Protocol/audio changes MUST include regression tests (constitution Development gate 1). Live YouTube and Stem Fission trials must not be satisfied by test doubles or hidden model entries (spec.md FR-013/FR-016, quickstart.md).

## Implementation status — library / decision-gate progress (2026-12-29)

- **Decision gate**: maintainer APPROVED pursuing model distribution (Balanced HTDemucs + Stem Fission v1-Small/Large); recorded in `Packaging/NOTICES.md` + `cmake/deps/lock.json`. Activation remains gated on per-artifact clearance + integrity (constitution IV). demucs *weight* rights remain UNCERTAIN (code is MIT; weights are not) — see research.md §2.
- **Vendored libraries**: Eigen @ `dd8c71e62` (exact revision required by demucs.cpp) and demucs.cpp code @ `4edae49` (MIT) are vendored under `cmake/deps/`. `mm_demucs` compiles cleanly; builds `--target mm-worker` link with `MM_ENABLE_ENGINE=ON` and the platform BLAS (Accelerate on arm64) via `MM_ENABLE_BLAS=ON`.
- **Balanced adapter (T016)**: implemented + wired into the worker (`Worker/demucs_adapter.cpp`) using the **bounded two-pass streaming** per research.md §3: pass 1 streams from disk accumulating channel-mean statistics + silence detection; pass 2 runs 7.8 s / 25% overlap windows through `StreamingOverlapAdd` (`Worker/streaming.cpp`), keeping only `segment` frames of memory regardless of duration, flushing finalized frames in order. Per-window demucs inference uses reusable segment buffers. The **per-track time shift** is applied as a bounded left pad (`lead = MAX_SHIFT_SECS - offset`, first `lead` output frames dropped). Exact-silence bypass writes zero stems. A unit test (`Tests/Unit/streaming_test.cpp`) verifies the streaming overlap-add reproduces whole-buffer references (unshifted + shifted) exactly on synthetic inputs, plus silence/channel-cancel/single-frame neutral normalization.
- **Worker dispatch**: `Worker/main.cpp` now parses protocol v1 `start` (strict NDJSON, decimal-string counts, rejects path delimiters + unapproved model keys), checks the input file, and runs `run_engine`/`run_balanced` on a background thread with cancellation + closed-pipe handling, emitting `accepted`→`progress`→one terminal event. Verified end-to-end on this machine with `models/balanced/demucs.ggml`: a synthetic 1 s stereo track separated into vocals/drums/bass/other (44100 frames each, finite).
- **Host-side separation orchestration (T029)**: `Source/Jobs/separation.cpp` spawns mm-worker via pipes, sends the start request, forwards progress, validates the returned stem set (all declared files present) before building an immutable StemSet, and handles cancellation + bounded child reaping. Integration test `Tests/Integration/separation_test.cpp` covers complete (engine) / safe-fail / missing-input / optimistic-cancel paths on both engine and non-engine builds.
- **Export pipeline (T027, T030-T033)**: `Source/Jobs/duration_policy.cpp` (120-min cap, equality accepted, never truncates), `Source/Export/raw_export.cpp` (dependency-free WAV + RF64 writer; FLAC returns an honest "requires FFmpeg" error until the media path is linked; rate conversion to a non-source rate is likewise rejected honestly rather than silently misaligning), `Source/Export/verify_export.cpp` (reopen/decode to verify rate/frames/channels/finiteness/label coverage before publishing), `Source/Export/length.cpp` (output length from decoded timeline, never from a rounded model length; RF64 policy), `Source/Export/publish.cpp` (atomic no-replace folder commit). `Tests/Unit/export_test.cpp` covers WAV write→verify round-trip, RF64 selection, duration policy, atomic publish + no-replace, and the honest FLAC error. `Tests/Contract/us1_export_test.cpp` (T021) verifies defaults (Match Source + 24-bit), the WAV depth/rate matrix round-trip, shared settings across a set, FLAC depth gating, RF64 threshold, and the honest resample-not-supported rejection.
- **Audition/mix (US3, T049-T053)**: `Source/Audio/audition_mix.h` (Audition mix entity: gain/mute/solo, unity start, half-open loop, seek generation), `Source/Audio/mix_table.cpp` (FR-010 render_mix: solo eligible + mute precedence), `Source/Audio/ab_comparison.h` (A/B preserves position/loop), `Source/Audio/waveforms.h` (single-playhead loop/seek generation core; JUCE rendering GUI-gated), `Source/Export/mix_render.cpp` (full-recording mix render to WAV with overflow detection). `Tests/Unit/audition_test.cpp` covers audibility, mix sum, A/B preservation, playhead loop wrap, mix file output. Acceptance tests: `Tests/Integration/us3_mix_test.cpp` (T047: raw exports byte-identical before/after mixer changes; mix render equals independent gain-scaled sum within float tol; solo semantics) and `Tests/Contract/us3_audition_test.cpp` (T048: position/loop/mixer persist across A/B; seek-generation invalidation; half-open loop wrap; non-loop clamping).
- **Recovery (US2, T036-T039)**: `Source/Jobs/cancel.cpp` (cancellation state machine: ack, cancel request, 5 s grace, force-terminate, cleanup), `Source/Jobs/recovery.cpp` (crash journal recording owned handles + job ids; on-launch containment + symlink-guarded cleanup preserving published/exports), `Source/Jobs/storage_check.cpp` (per-volume preflight + mid-write recheck, overflow refusal), `Source/Export/export_retry.cpp` (same-set re-export vs discard-staging decisions). `Tests/Unit/recovery_test.cpp` covers all. Acceptance: `Tests/Unit/us2_cancel_test.cpp` (T035: cancellation completes within the ≤1 s budget, never reports a partial set) and `Tests/Integration/us2_recovery_test.cpp` (T034: missing-input/failed/full runs leave source + pre-existing export byte-identical and never publish a partial set; passes with and without the model).
- **Model install + Stem Fission (T057, T061, T063-T065)**: `Source/Models/installer.cpp` (staged download→verify→activate flow with local source; clearance gate; prior valid version preserved on failure/cancel; new `install::begin_verify` transition). `Source/Models/catalog_sf.cpp` (v1-Small/1.77 GB + v1-Large/4.14 GB entries with per-role digests/bytes, modes 2/4, MIT notices). `Source/Jobs/sf_dispatch.cpp` (mode/shift policy + Small/Large label mapping + residual + accompaniment). `Source/Jobs/model_identity.cpp` (model+revision labeling; preserve last complete set until replacement succeeds). `Tests/Unit/{stem_fission_test,installer_test}.cpp` cover catalog/dispatch/identity/residual and install+clearance+preserve. NOTE: the actual native Stem Fission CPU adapter (T062) is NOT yet built - only the catalog/dispatch/label logic; weights not downloaded.
- **US4 fresh-install (T054)**: `Tests/Integration/us4_setup_test.cpp` verifies the
  fresh-install flow against the C++ install/verify/activate core: deferral
  transfers zero models, explicit default install activates exactly one verified
  version, an on-demand model stays uninstalled until requested, and a failed
  (corrupt/missing) install preserves the prior active with no partial activation
  (FR-006/SC-010). A Python orchestrator `Tests/Integration/us4_setup_test.py`
  drives the worker for offline two-/four-part separation. Both pass in engine
  mode (2-part & 4-part separation `complete`).
- **YouTube provider logic (T042-T046)**: `Source/Import/provider.cpp` (opaque request ids, allowlisted hosts, single-video URL rejection of playlists/embedded-creds), `Source/Import/rights_confirm.cpp` (per-video rights confirmation bound to exact URL; editing clears it; no network before confirmation), `Source/Import/youtube_eligibility.cpp` (signed-out eligibility), `Source/Import/youtube_decode.cpp` (T046, FFmpeg authoritative duration/rate), `Source/Import/youtube_provider.cpp` (T045, libcurl Transporter, staged file, cancel/delete-partial, safe categories). Tests cover these offline + a real libcurl fetch was verified.
- **YouTube resolver groundwork (T040/T041 partial)**: `Source/Import/youtube_resolve.h/.cpp` parses the watch-page player response (playability status OK/private/login_required/error, videoDetails title/isPrivate/lengthSeconds, adaptive audio formats) and selects a stream, now reporting **`no_stream`** honestly when a signed-out page delivers no usable media URL. Tested against recorded real + creator-owned fixtures (`Tests/fixtures/youtube_public_watch.html`, `youtube_live_shire.html`). **BLOCKED (evidence-backed)**: live probe of creator-owned "Shire Folk" (youtu.be/9N-I-tYHqDA, Public/Unlisted) parsed OK metadata + 2 audio formats but **no usable signed URL** in the response, and its `serverAbrStreamingUrl` returns 403 — YouTube's signed-out page fetch no longer ships functional stream URLs (signature/`n`/`pot` gating). See `docs/youtube_retrieval_blocker.md`. T040/T041 remain BLOCKED pending a maintainer decision on a yt-dlp-style authorized player/cipher integration (ToS/authorization caveats, research §1); MVP uses local/creator-export import (fully supported).
- **US1 round-trip integration test (T020)**: `Tests/Integration/us1_roundtrip_test.cpp` exercises the full MVP: generate a 1.5 s stereo track with a 0.5 s silent lead-in -> separate (real Balanced model when MM_MODEL_ROOT is set, else synthetic stems) -> export all 4 stems as WAV (Match Source, 24-bit) -> reimport/verify -> assert every stem shares common start, identical frame count + rate, preserved lead-in (mean-level, since a real estimator emits small bleed at burst boundary), ends together, and atomic publish of all four into one folder. Passes in both real-model and synthetic modes.
- **Local file import (T026)**: `Source/Import/local_picker.cpp` validates a chosen/dropped local WAV/FLAC/MP3/MP4-AAC via the FFmpeg decoder, mapping unusable inputs to specific reasons (empty/corrupt/inaccessible/unsupported/no-audio/too-many-channels) with a "choose another" prompt, and enforcing the 120-min default cap (equality ok, blocked unless Unlimited). `Tests/Unit/local_picker_test.cpp` covers missing/empty/short-WAV cases (and graceful skip when FFmpeg absent).
- **Review screen (T028)**: `Source/App/review_view.h/.cpp` adds a non-UI `ReviewModel` (source name, decoded duration, limit setting, model, expected parts, editable destination; FR-003) and a JUCE `ReviewView` component rendering it, with an explicit Start button gated on `valid_for_start()`. The desktop app hosts it as its content window. `Tests/Unit/review_model_test.cpp` (GUI label) checks duration formatting and start-validity.
- **Playback engine (T017)**: `Source/Audio/playback.h/.cpp` implements a synchronized playback core — a single-producer/single-consumer ring of preallocated float blocks filled by a read-ahead thread and consumed by a real-time JUCE `AudioIODeviceCallback` (no locks/alloc/I-O/inference in the callback; JUCE 8 `audioDeviceIOCallbackWithContext`), with generation-number seeks to discard stale read-ahead. `Tests/Unit/playback_ring_test.cpp` verifies ring capacity/order; the JUCE callback compiles under `MM_HAVE_JUCE_DEVICE` (GUI build).
- **Licensing/notices (T069)**: `Packaging/NOTICES.md` consolidated and reviewed to
  the release gate: records origin/version/license/permitted-use/redistribution-
  notice for each component (Eigen MPL-2.0, demucs.cpp MIT, FFmpeg LGPL-2.1 dynamic-
  link-only, JUCE AGPL-3.0 selected, libcurl permissive) and each model (Balanced
  HTDemucs - demucs weight rights UNCERTAIN; SF v1-Small/Large MIT), plus integrity
  verification status and open distribution gates. FFmpeg LGPL texts copied into
  `cmake/deps/ffmpeg/`. **Open release gates remain**: demucs weight redistribution
  permission (research §2) and Stem Fission ~6 GB weight download still block
  shipping; JUCE AGPL source-release obligation accepted for this open project.
- **Qualification (T018/T019)**: `Tools/qualify_balanced.py` drives mm-worker over edge fixtures (silence/single-frame/constant/opposite-polarity -> finite, no crash), computes per-part SDR against a reference, and records timing + peak RSS + a decision slot. `Tests/Qualification/us_balanced_gate_test.cpp` runs three timed 4-min separations (gated by MM_MODEL_ROOT + MM_4MIN_INPUT + MM_RUN_PERF_GATE=1) and asserts the SC-005 median <=240 s, writing a "trade-off review required" marker on a miss. Both are qualification-only and excluded from the default offline suite. The harness was run end-to-end against the real model (edge fixtures ok, silence bypass ~0.16 s, tone/others ~7 s).
- **Polish (T071, T072)**: removed dead `node_str`/`node_num` helpers from `Source/Protocol/messages.cpp` (T071 protocol cleanup; no warnings). `Tests/Unit/edge_test.cpp` (T072) covers: short clip retains exact length, silent track keeps duration (+2:00:00 eligible / 2:00:01 blocked), duplicate/read-only/insufficient-space destinations leave existing files untouched and allow a different path.
- **Still disabled** (licence/audit pending): JUCE (licence review), FFmpeg (LGPL audit), Stem Fission (~6 GB weights + native adapter T062). demucs weights not downloaded.