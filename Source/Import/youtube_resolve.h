// youtube_resolve.h - signed-out media resolution (T040/T041 groundwork;
// research.md §1). 
//
// Parses a YouTube watch-page player response into a playability classification
// + a list of audio formats, and selects a stream for the libcurl Transporter.
// 
// Honest scope:
//  - The player-response PARSING, playability classification, metadata and
//    format enumeration are fully implemented and tested against recorded live
//    fixtures.
//  - Signature/`n` DECIPHERING is a pluggable seam (`SignatureResolver`). The
//    built-in default only accepts formats that already carry a usable direct
//    URL; if a selected format needs cipher resolution it returns a clear
//    "cipher required - not release-qualified" outcome. A real opmap must be
//    supplied + verified live before SC-007 release evidence.
#ifndef MM_IMPORT_YOUTUBE_RESOLVE_H
#define MM_IMPORT_YOUTUBE_RESOLVE_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace mm {

enum class PlaybackStatus {
    ok,                 // OK
    private_video,      // isPrivate
    login_required,     // LOGIN_REQUIRED / age gate
    error_arg,          // ERROR / other non-ok
    unavailable,        // could not parse player response
};

struct AudioFormat {
    int itag = 0;
    std::string mime;            // e.g. "audio/mp4; codecs=..." 
    std::string container;       // derived: mp4 / webm
    std::uint64_t bitrate = 0;
    std::uint64_t approx_ms = 0; // approxDurationMs
    std::optional<std::string> url;      // direct URL when present
    std::optional<std::string> signature_cipher; // cipher blob when present
    bool has_audio = false;
};

struct PlayerResponse {
    PlaybackStatus status = PlaybackStatus::unavailable;
    std::string reason;              // playabilityStatus.reason (sanitized)
    std::string title;
    bool is_private = false;
    std::optional<std::uint64_t> length_seconds;
    std::vector<AudioFormat> formats; // audio + combined
};

// Parse a watch-page HTML string into a PlayerResponse. Returns an empty
// PlayerResponse (status=unavailable) if no player response could be found.
PlayerResponse parse_youtube_player(const std::string& watch_html);

// Signature/`n` decipher seam. Input: the raw cipher (parsed URL or the
// signature + n fields). Output: a usable signed URL, or nullopt if it cannot
// be resolved (=> cipher required, not release-qualified).
using SignatureResolver = std::function<std::optional<std::string>(const std::string& cipher)>;

// Select the best audio stream from a PlayerResponse:
//   - prefers a format with a direct, usable URL and audio
//   - if the chosen one needs a cipher, uses `resolve` (default: returns nullopt
//     => outcome cipher_required)
enum class ResolveOutcome {
    ok,           // a usable stream URL was selected
    no_audio,     // formats enumerated but none usable directly
    cipher_required, // stream exists but needs signature/n decipher (seam)
    no_stream,    // formats present but NO usable media URL is provided by the
                  //   signed-out page (YouTube 2024+ signed-out is signed-url gated)
    unavailable,  // player response not OK / not parseable
};
struct ResolvedStream {
    ResolveOutcome outcome = ResolveOutcome::unavailable;
    std::string url;     // usable URL to feed the Transporter
    AudioFormat meta;    // selected format metadata
    bool had_cipher = false;
    // Distinguish "formats existed but none had any URL at all" (signed-out
    // gating) from "there were direct URLs but none audio":
    bool saw_any_url = false;
    bool saw_audio_format = false;
};
ResolvedStream select_audio_stream(const PlayerResponse& pr,
                                   const SignatureResolver& resolve = nullptr);

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_RESOLVE_H