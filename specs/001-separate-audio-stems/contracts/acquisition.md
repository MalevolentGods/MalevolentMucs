# External access contract v1

All external access follows an explicit user request. Local file handling, inference,
audition and export have no network dependency. No accounts, uploads, telemetry,
ambient browser sessions, credential prompts, or automatic retries. Use platform
HTTPS clients with normal certificate validation, isolated sessions, allowlisted hosts,
bounded transfers and redirect revalidation. Pass opaque request IDs through the UI.
Keep secrets, paths, titles, media, video identifiers and raw service errors out of logs.

## YouTube provider

For each video, ask the user to confirm their right to download and process the
recording before contacting YouTube. The [research decision](../research.md) removes
the separate platform authorization check.

| Input or result | Required behavior |
| --- | --- |
| Request | Single HTTPS YouTube video URL, user rights confirmation for that video, request id, cancellation handle. Invalidate confirmation on URL edits. |
| Before retrieval | Validate the host and require explicit confirmation for the current URL. Reject playlists, non-video URLs and embedded credentials locally. A video link copied from a playlist imports that one video. |
| Eligibility | Only public or unlisted videos accessible while signed out. Reject unknown eligibility, private, restricted or sign-in-required media. No session fallback. |
| Progress | Show stage and bytes when known. Preserve cancellation for eligibility checks and transfer. |
| Success | Private closed media file, validated display title and optional duration hint. Local decoding supplies authoritative duration and sample rate before review. |
| Failure | Return only a safe category, retry availability and optional wait time. Delete partial media and always offer local import. |

Use separate outcomes for unavailable method, missing rights confirmation, invalid URL,
denied access, rate limit, network interruption, invalid media, insufficient space
and cancellation. Honor service retry delays. Retry requires a user action and
renewed eligibility checks. Do not contact a provider for unsupported or unconfirmed
requests. A test double may supply approved local fixtures in development only.
No test switch may enable live traffic or produce release evidence.

### Tools

yt-dlp retrieves the audio, and Deno runs the player code that yt-dlp needs. The app
bundles neither. Before the first import, explain what is downloaded, from where, how
large it is and where it is kept, and download only after the user agrees.

- Source: the official GitHub releases, over HTTPS, with redirects limited to GitHub's
  hosts. Check each file against the SHA-256 published with that release, then start it
  once. Only then does it replace the installed version.
- Updates: YouTube changes too often for a version pinned in the app. An import first
  looks for a newer yt-dlp, at most once a day, or at the next import after a failure
  that an update might fix. Deno is replaced when it is over 180 days old. A failed
  update keeps the installed version. Nothing is checked outside an import.
- Use: run yt-dlp as a child process without user configuration, plugins, cookies or
  a cache. Cancelling stops it and everything it started. Never show or log its messages.

## Model delivery

The signed package contains a reviewed catalog version and one record per eligible
artifact. Each record binds model id, revision, label order, supported modes, sample
rate, engine format, exact byte count, SHA-256 digest, reviewed HTTPS location,
app compatibility, and a provenance and permission reference. Unavailable choices
have an explanation and no retrieval action. No executable payloads.

For Stem Fission, one catalog key covers a complete versioned file set. Show the
aggregate transfer size before consent. Check each component against its own role,
length and digest. Stage and activate the set as one unit. A missing, corrupt or
mixed-revision component fails the install without touching other models. Never
invoke an automatic upstream weight fetch during separation. The
[reference inventory](stem-fission.reference.json) identifies upstream inputs only.
Converted packages need distinct signed catalog entries with their actual file sizes,
hashes, runtime compatibility and both license notices.

Install or Retry requests name exactly one catalog key. Verify length and digest
against the trusted record, check the format and metadata, then validate loading
offline in an isolated process. Publish an immutable version directory and replace
the active pointer only after success. Recheck integrity before loading. A failed
attempt leaves prior valid versions accessible. Release retired files only after
the last reader exits. On failure offer retry or another installed choice.
Cancel, partial response, digest mismatch, unexpected redirect, incompatible model
and disk-full must all leave zero partially installed active versions.
