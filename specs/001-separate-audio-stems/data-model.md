# Phase 1 data model

[Specification](spec.md) · [Worker contract](contracts/worker.md) · [Desktop contract](contracts/desktop.md)

All IDs below are application-generated opaque identifiers. Never derive paths from
a remote title or allow an external process to select a user's output location.
Durations and offsets use nonnegative 64-bit frame counts, not UI time strings.

## Entities and invariants

| Entity | Fields and relationships | Invariants |
| --- | --- | --- |
| Recording | id, local or YouTube origin, display name, private source handle, decoded frames N, source rate R, channels, original cache | One finite, nonempty mono or stereo track. No persisted URL or credentials. Capture decoded audio before review and keep original media read-only. |
| Model entry | id and version, engine family, format, ordered files with role, digest and bytes, total bytes, rate, channel count, ordered source labels, modes, clearance record, download reference | The signed application catalog defines unique id/version pairs. Only complete verified artifacts with matching permission and compatibility records may be active. |
| Installation | model key, state, private staging handle, active version, verified file set, error | At most one active version per model id. An active job pins its verified version until exit. |
| Job | id, recording id, duration policy, model key and revision, quality profile, mode, stage, progress, scratch location, cancel flag, safe failure code | One active separation. A retry has a fresh id. Ignore stale events. Keep prior ready results until replacement succeeds or the user discards them. |
| Stem set | job id, producing model and revision, common start, model rate, count, layout, ordered label-to-file map | One complete set per successful job. Unique labels, identical timeline, finite samples. Immutable after validation. |
| Audition mix | set id, gain per label, mute and solo flags, position, loop bounds, original comparison, seek generation | Start at unity with all switches off. Positions refer to the source timeline. Half-open loop within the recording. Comparison never edits stems. |
| Export | id, set id, raw labels or mix snapshot, destination parent and new folder name, format, resolved rate, depth, frame count, state | Exactly one output kind. Nonempty unique subset for raw, entire mixer snapshot for mix. No partial successes or replacements. |
| Qualification record | build id, package hash, platform, model and provider versions, settings, fixture ids, measurements, component and model licensing records, result | Separate from session data. Store redacted evidence, never user media, links or login information. |

## State transitions

- **Import** — Empty → acquiring → decoding → review. Stop with a reason for
  missing YouTube rights confirmation, unsupported input, missing audio or low space. For
  N > 7200 × R, require Unlimited or a new source. Accept equality. Never use the
  rounded metadata duration for this decision. Unlimited still checks free space
  and writer limits. Changing policy rechecks the recording before starting.
- **Installation** — Unavailable without clearance. Otherwise available → requested
  → downloading → verifying → installed. Cancellation or failure discards staging
  and restores the last valid version. Quarantine corrupt active files, fall back
  only to a verified compatible version, or request a fresh install. Never auto-fetch.
- **Separation** — Review → running → validating → ready. Require a usable model,
  source, space and explicit Start. A second Start leaves the first job untouched.
  Cancel moves through cancelling to cancelled. Worker loss, invalid manifest, or
  failed validation leads to failed. Neither path can publish a new stem set.
  Return to review for retry, or reselect a missing source.
- **Export** — Ready → staging → verifying → committing → published. Cancellation
  before the exclusive rename prevents publication. Serialize cancellation with
  commit. After publication, report success even if a late cancellation arrives.
  On conflict, failure or earlier cancellation discard staging and return to ready.
  Retry from the same stem set without new inference.
- **Session** — On close during active work, offer stay or cancel and close. Reap
  children before cleanup. A crash recovery journal records owned temporary handles
  and job ids only. On next launch remove abandoned staging after checking ownership,
  live locks and path containment. Never follow links or remove a published folder.
  Keep installed models and user exports. No saved project or automatic resume.

## Time, storage and validation

Use checked wide intermediate arithmetic. The required output for rate T contains
`floor((2 × N × T + R) / (2 × R))` frames, including leading silence. Half-frame ties
round up. Compute model length the same way from N and R. Never derive an export
length from a rounded model length. A job retains the original rate even when the
device or model uses another rate.

Preflight each volume separately. Budget the source download if applicable,
original decoded float audio (N × channels × 4 bytes), stereo model input and
simultaneous output streams (model frames × 8 bytes each), peak caches, scratch,
retained sets, and staged outputs including headers. Include conversion overhead
and a conservative encoder bound for compressed files. Recheck during writes and
handle space loss. Window buffers and read-ahead stay bounded as duration grows.
Refuse arithmetic overflow or an unsupported file size before publication.

Each Stem Fission variant is one independently installed logical model. Small requires
an encoder and joint separator. Large requires its encoder and all three individual
separators. Check all files before activation, pin the full revision during a job and
budget staging alongside any previous install. The recording may have multiple
successive jobs. Only a validated replacement changes the current result.

Validate the complete label set against the selected mode. Supported modes and
their output labels come from the selected model's catalog record, not a fixed
list. Balanced returns vocals, drums, bass and other (four). Stem Fission variants
return vocals, drums, bass and other in four-part mode; in two-part mode outputs
are vocals and the combined non-vocal parts (accompaniment). Each model advertises
its own ordered source labels and modes; the app exposes exactly those.
Bind by model labels rather than display order. Keep all stems stereo, duplicating
mono input for inference. Preserve the original timeline for comparison.
