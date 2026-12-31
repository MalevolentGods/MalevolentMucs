// youtube_provider.cpp - get the audio of one YouTube video with yt-dlp.
#include "Import/youtube_provider.h"

#include "Import/process.h"
#include "Jobs/duration_policy.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace mm {
namespace fs = std::filesystem;
namespace {

// The bundled decoder reads AAC but not Opus. YouTube normally offers AAC, as a
// separate track or, failing that, inside an MP4.
constexpr const char* kFormat = "bestaudio[acodec^=mp4a]/best[acodec^=mp4a]";

std::string clean_title(const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) if (c >= 32 && c != 127) out.push_back(static_cast<char>(c));
    if (out.size() > 200) {
        std::size_t n = 200;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n; // keep whole characters
        out.resize(n);
    }
    return out.find_first_not_of(' ') == std::string::npos ? "YouTube video" : out;
}

std::string message_for(YouTubeOutcome o) {
    switch (o) {
        case YouTubeOutcome::ok:
        case YouTubeOutcome::cancelled: return "";
        case YouTubeOutcome::over_default_limit: return "This video is longer than 120 minutes.";
        case YouTubeOutcome::unavailable: return "YouTube says this video isn’t available. Check the link, or open a copy from your computer.";
        case YouTubeOutcome::needs_sign_in: return "This video is private or needs a sign-in, so it can’t be imported. Open a copy from your computer.";
        case YouTubeOutcome::live: return "This is a live stream. Try again after it has ended.";
        case YouTubeOutcome::rate_limited: return "YouTube is refusing requests from your network for now. Wait an hour, or open a copy from your computer.";
        case YouTubeOutcome::network: return "Couldn’t reach YouTube. Check your internet connection, then try again.";
        case YouTubeOutcome::disk: return "There isn’t enough free disk space for this video.";
        case YouTubeOutcome::tools: return "yt-dlp couldn’t start. Try again, or open a copy from your computer.";
        case YouTubeOutcome::changed: break;
    }
    return "YouTube didn’t hand over this video. Select Import again to look for a yt-dlp update first.";
}

} // namespace

YouTubeOutcome classify_youtube_error(const std::string& text) {
    std::string s = text;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto has = [&s](std::initializer_list<const char*> words) {
        return std::any_of(words.begin(), words.end(), [&s](const char* w) { return s.find(w) != std::string::npos; });
    };
    // Order matters: the bot check also says "sign in", and a rate limit also
    // says that the content is not available.
    if (has({"not a bot", "http error 429", "too many requests", "rate-limited", "rate limited"})) return YouTubeOutcome::rate_limited;
    if (has({"private video", "video is private", "confirm your age", "age-restricted", "members-only", "members only",
             "join this channel", "sign in", "login required", "requires payment"})) return YouTubeOutcome::needs_sign_in;
    if (has({"live event will begin", "premieres in", "is live", "live stream recording is not available"})) return YouTubeOutcome::live;
    if (has({"no space left", "not enough space", "disk full"})) return YouTubeOutcome::disk;
    if (has({"failed to resolve", "getaddrinfo", "timed out", "connection refused", "connection reset", "network is unreachable",
             "no route to host", "nodename nor servname", "certificate_verify_failed", "remote end closed"})) return YouTubeOutcome::network;
    if (has({"video unavailable", "video is unavailable", "video is not available", "has been removed", "been terminated",
             "in your country", "no longer available", "does not exist", "drm protected"})) return YouTubeOutcome::unavailable;
    return YouTubeOutcome::changed;
}

YouTubeAudio fetch_youtube_audio(const YouTubeRequest& req, const ImportHooks& hooks) {
    YouTubeAudio out;
    const auto finish = [&out](YouTubeOutcome o) {
        out.outcome = o;
        out.message = message_for(o);
        return out;
    };
    std::error_code ec;
    fs::create_directories(req.work_dir / "tmp", ec);
    if (ec) return finish(YouTubeOutcome::disk);

    bool live = false, too_long = false;
    std::string errors;
    int percent = -1;
    ProcessRequest run;
    run.program = req.yt_dlp;
    run.working_dir = req.work_dir;
    run.temp_dir = req.work_dir / "tmp";
    run.args = {"--ignore-config", "--no-plugin-dirs", "--no-playlist", "--no-update",
                "--no-js-runtimes", "--js-runtimes", "deno:" + path_utf8(req.deno),
                "--no-cache-dir", "--no-cookies", "--color", "never", "--encoding", "utf-8",
                "--socket-timeout", "20", "--retries", "3", "--fragment-retries", "3",
                "--abort-on-unavailable-fragments", "--fixup", "never", "--no-mtime", "--no-warnings",
                "--match-filters", "live_status!=is_live & live_status!=is_upcoming",
                "--format", kFormat, "--output", "audio.%(ext)s",
                "--no-simulate", "--progress", "--newline", "--progress-delta", "0.2",
                "--print", "pre_process:MM-LIVE %(live_status)s",
                "--print", "pre_process:MM-TITLE %(title)s",
                "--print", "pre_process:MM-SECONDS %(duration)s",
                "--progress-template", "download:MM-BYTES %(progress.downloaded_bytes)s "
                                       "%(progress.total_bytes,progress.total_bytes_estimate)s",
                "--", "https://www.youtube.com/watch?v=" + req.video_id};
    run.on_line = [&](const std::string& line) {
        const auto after = [&line](const char* tag) {
            const std::string t = tag;
            return line.rfind(t, 0) == 0 ? line.substr(t.size()) : std::string();
        };
        if (auto v = after("MM-TITLE "); !v.empty()) {
            out.title = clean_title(v);
        } else if (v = after("MM-LIVE "); !v.empty()) {
            live = v == "is_live" || v == "is_upcoming";
        } else if (v = after("MM-SECONDS "); !v.empty()) {
            out.seconds = std::strtoull(v.c_str(), nullptr, 10);
            too_long = !req.unlimited && evaluate_duration(out.seconds, 1) == DurationDecision::exceeds_default;
        } else if (v = after("MM-BYTES "); !v.empty()) {
            std::istringstream words(v);
            double done = 0, total = 0; // estimates may have decimals
            words >> done >> total;
            const ImportProgress p{"download", static_cast<std::uint64_t>(done), static_cast<std::uint64_t>(total)};
            if (p.percent() != percent && hooks.on_progress) hooks.on_progress(p);
            percent = p.percent();
        } else if (line.rfind("ERROR:", 0) == 0) {
            errors += line + "\n";
        }
    };
    run.cancelled = [&] { return live || too_long || (hooks.cancelled && hooks.cancelled()); };
    if (hooks.on_progress) hooks.on_progress({"find", 0, 0});

    const auto res = run_process(run);
    if (hooks.cancelled && hooks.cancelled()) return finish(YouTubeOutcome::cancelled);
    if (!res.started) return finish(YouTubeOutcome::tools);
    if (live) return finish(YouTubeOutcome::live);
    if (too_long) return finish(YouTubeOutcome::over_default_limit);
    if (res.exit_code != 0) return finish(classify_youtube_error(errors));
    for (auto& e : fs::directory_iterator(req.work_dir, ec)) {
        const auto name = e.path().filename();
        if (e.is_regular_file(ec) && name.stem() == "audio" && name.extension() != ".part") out.file = e.path();
    }
    return finish(out.file.empty() ? YouTubeOutcome::changed : YouTubeOutcome::ok);
}

} // namespace mm
