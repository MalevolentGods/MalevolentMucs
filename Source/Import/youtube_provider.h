// youtube_provider.h - get the audio of one YouTube video with yt-dlp
// (spec FR-013, contracts/acquisition.md).
//
// Signed out only: no cookies, accounts or browser sessions. The result carries
// text written for the user, never yt-dlp's own messages or links.
#ifndef MM_IMPORT_YOUTUBE_PROVIDER_H
#define MM_IMPORT_YOUTUBE_PROVIDER_H

#include "Import/youtube_tools.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace mm {

enum class YouTubeOutcome {
    ok,
    cancelled,
    over_default_limit, // longer than 120 minutes, stopped before the download
    unavailable,        // removed, wrong link, or blocked in this country
    needs_sign_in,      // private, members only or age restricted
    live,
    rate_limited,
    network,
    disk,
    tools,              // yt-dlp itself does not work
    changed,            // YouTube probably changed: a newer yt-dlp may help
};

struct YouTubeAudio {
    YouTubeOutcome outcome = YouTubeOutcome::changed;
    std::string message;             // for the user, "" when ok or cancelled
    std::string title;
    std::uint64_t seconds = 0;       // as YouTube reports it
    std::filesystem::path file;      // inside work_dir, when ok
};

struct YouTubeRequest {
    std::string video_id;            // from a RightsConfirmation
    std::filesystem::path yt_dlp, deno;
    std::filesystem::path work_dir;  // private; the caller deletes it
    bool unlimited = false;          // allow more than 120 minutes
};

YouTubeAudio fetch_youtube_audio(const YouTubeRequest& req, const ImportHooks& hooks);

// Which problem yt-dlp's "ERROR:" text describes.
YouTubeOutcome classify_youtube_error(const std::string& text);

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_PROVIDER_H
