# YouTube direct media retrieval — validated blocker (T040/T041)

> **Resolved 2026-12-31**: the maintainer approved yt-dlp, which now does the retrieval
> (`contracts/acquisition.md`, Tools). The direct resolver described here was removed.
> Kept as the record of why direct retrieval does not work.

**Date**: 2026-12-30 · **Fixture**: creator-owned Public/Unlisted
`https://youtu.be/9N-I-tYHqDA` ("Shire Folk", 211 s, 10 views)

## What was verified live

| Item | Result |
|------|--------|
| Rights gate + host allowlist + single-video | OK (`may_contact=1` after `confirm()`) |
| Live HTTPS fetch (libcurl Transporter) | OK — 1,290,411 bytes |
| `playabilityStatus` | `OK` (signed-out accessible) |
| `videoDetails` | title "Shire Folk", `isPrivate=false`, 211 s |
| `adaptiveFormats` audio | itag 140 (audio/mp4), 251 (audio/webm) |
| Usable media URL in response | **NONE** — no `url`, no `signatureCipher`/`cipher` |
| `serverAbrStreamingUrl` fetch | **HTTP 403 Forbidden** |
| `pot` / proof-of-origin refs in player response | 0 |

## Conclusion

**YouTube's current signed-out page fetch does not provide a functional media
stream URL.** `adaptiveFormats` carries format metadata (contentLength,
initRange, indexRange, itag) but no signed `url`, and the single
`videoplayback` URL present returns 403. Reproducing the authorized signed URL
requires YouTube's live player/`get_player` exchange including signature / `n` /
`pot` handling that changes continuously (and is what yt-dlp maintains as a
moving target). This is a **real, current-world blocker**, not a gap in the
resolver: our parse/classify/select + HTTPS transport + decode pipeline is built
and live-verified against this exact video; the blocker is producing the signed
media URL.

## Status

- **T040/T041 (US5 live YouTube trials): BLOCKED** — direct signed-out media
  retrieval cannot be qualified without evaluating YouTube's authorized
  player/cipher flow, which carries the ToS/authorization caveats flagged in
  research.md §1 ("Neither yt-dlp nor youtube-dl supplies authorization ...
  Failure to qualify the direct path blocks 1.0").
- **Documented dependency**: raising the blocker requires a maintainer decision
  on an orphaned YouTube player/cipher integration (yt-dlp-style), with
  licensing/ToS review. Until then, the MVP uses **local import / creator
  exports** (research §1: "Creator exports can serve as local inputs"), which
  are fully supported and release-qualifiable.
- **Boundary + robustness work is complete and tested**: eligibility, rights
  confirmation, host/URL checks, decode routing, transport, and the resolver
  (which now reports `no_stream` honestly instead of a fake `ok`).

## Evidence trail

- `Tests/fixtures/youtube_live_shire.html` — live capture of "Shire Folk" player
  response (parses: status OK, title, 211 s, 2 audio formats, no URL).
- `Tests/fixtures/youtube_public_watch.html` — second live public capture.
- `Tests/Unit/us5_youtube_resolve_test.cpp` — asserts real fixture outcomes
  (OK metadata + `no_stream`, private and LOGIN_REQUIRED rejection).
- `Tests/Unit/us5_youtube_provider_test.cpp` — transport orchestration
  (dev test double; real libcurl fetch verified separately).