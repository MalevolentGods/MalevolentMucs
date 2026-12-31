# Desktop and file contract v1

[Data model](../data-model.md) · [External access](acquisition.md)

## Setup and import

Show setup with model name, version, size, available parts and Install or Later.
Offer setup again in Models. Show installed, unavailable, downloading, verifying,
failed or ready with an actionable reason. No startup network request.

List Stem Fission v1-Small and v1-Large as separate on-demand models. Show total
download and installed sizes, measured memory requirements and offline readiness.
Disable any part count the selected model's catalog record does not advertise, with
an explanation. On model change, reuse the decoded source and return to review. Keep the previous result labeled with its own model and revision
while a replacement runs. Never relabel existing audio or silently switch engines.

Accept one file by picker or drop. Support mono/stereo WAV, FLAC, MP3 and MP4 with
one AAC audio track. Reject empty, corrupt, inaccessible, unsupported and no-audio
sources with a reason. Route YouTube imports through the same local decoder.
Review shows title, decoded duration, limit setting, model, expected parts and
editable destination. Default to 120 minutes and Balanced four. Explain bleed and
near-silent parts. Require Start, show current stage and progress, and allow Cancel.
Keep the last completed results usable if a new job fails.

## Audition

Stack labeled waveforms under a single playhead. Play resumes, Pause holds, Stop
returns to zero, and seek updates all tracks. Loop the selected half-open range.
A/B switches between the level-independent original and the current mix at the same
position. Preserve the loop and controls. Apply gain only to unmuted parts and,
when any solo is set, only to soloed parts. A muted solo remains silent.

One read-ahead thread prepares aligned blocks. Invalidate prior generations on seek.
On underrun silence the group, hold its clock and show buffering. Resume together
when primed. The callback consumes prepared blocks only, with no locks, allocation,
I/O or inference. Instrument this invariant in test builds.

## Export

Separate actions **Export Stems** and **Export Mix**. Show all labels with selection
for raw export. Snapshot the stem mix for rendering even while comparing the original.
Ignore transport position and loop in both actions. Keep mixer settings out of raw
exports. Never normalize stems individually. Detect integer overflow before publishing
and offer float WAV or a lower mix gain where applicable. No silent clipping.

| Setting | Choices | Initial value |
| --- | --- | --- |
| Format | WAV or FLAC | WAV |
| Rate | Match Source, 44.1, 48, 88.2, 96 kHz | Match Source |
| WAV depth | 16-bit integer, 24-bit integer, 32-bit float | 24-bit |
| FLAC depth | 16-bit integer, 24-bit integer | 24-bit |

Changing float WAV to FLAC visibly resets depth to 24-bit. Use identical settings
across a set. Render deterministically. Compensate filter delay, drain once and trim
only known padding to the [specified frame count](../data-model.md). Treat unexplained
short reads as failures. Preserve channel order and origin. Use RF64 automatically
when RIFF cannot contain the WAV. Explain compatibility before large-file export.

Show the proposed new folder and sanitized recording name. Use one labeled file per
part such as `Take-vocals.wav`, or `Take-mix.flac`. Reject conflicting names including
case-equivalent names on the destination volume. Render into a private sibling
directory. Reopen and decode every staged file to check depth, rate, frames, finite
audio, label coverage and layout. Check timing against known markers in qualification
fixtures. Commit the complete folder in one no-replace rename. Offer a new name or
parent on conflict, and reveal the folder on success.
