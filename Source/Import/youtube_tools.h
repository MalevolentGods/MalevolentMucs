// youtube_tools.h - the two programs behind YouTube import: yt-dlp, and Deno,
// which yt-dlp needs to run YouTube's player code.
//
// Both are downloaded from their official GitHub releases after the user agrees,
// checked against the release's published SHA-256, and kept in one private
// folder. YouTube changes often, so an import first looks for a newer yt-dlp, at
// most once a day or after an import that an update might fix. A failed update
// keeps the installed version.
#ifndef MM_IMPORT_YOUTUBE_TOOLS_H
#define MM_IMPORT_YOUTUBE_TOOLS_H

#include "Import/https.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace mm {

// What an import is doing. Stages in order: "yt-dlp" and "deno" (being
// downloaded), "find", "download", "read". total is 0 when it is unknown.
struct ImportProgress {
    std::string stage;
    std::uint64_t done = 0;
    std::uint64_t total = 0;
    int percent() const { return total ? static_cast<int>(100 * done / total) : 0; }
};

struct ImportHooks {
    std::function<void(const ImportProgress&)> on_progress;
    std::function<bool()> cancelled;
};

// The hash of `asset` in a release's checksum file, in lower case, or "".
std::string published_sha256(const std::string& text, const std::string& asset);

class YouTubeTools {
public:
    explicit YouTubeTools(std::filesystem::path dir, HttpGet get = https_get);

    static bool supported(); // tools exist for this system
    bool installed() const;
    std::string version() const { return value("yt-dlp"); }
    std::filesystem::path yt_dlp() const;
    std::filesystem::path deno() const;

    struct Prepared {
        std::string error;     // "" when both tools are ready
        bool cancelled = false;
        bool newest = false;   // this call confirmed that yt-dlp is the newest
    };
    // Installs what is missing and updates what is due.
    Prepared prepare(const ImportHooks& hooks);
    // Look for an update at the next import, whenever the last check was.
    void check_next_time();

private:
    struct Tool;
    static const Tool& yt_dlp_tool();
    static const Tool& deno_tool();
    std::string value(const std::string& key) const;
    std::int64_t time_of(const std::string& key) const;
    void load();
    bool save() const;
    std::filesystem::path program(const Tool& t) const;
    bool present(const Tool& t) const;
    std::string newest_tag(const Tool& t, const ImportHooks& hooks) const;
    std::string install(const Tool& t, const std::string& tag, const ImportHooks& hooks);

    std::filesystem::path dir_;
    HttpGet get_;
    std::map<std::string, std::string> state_;
};

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_TOOLS_H
