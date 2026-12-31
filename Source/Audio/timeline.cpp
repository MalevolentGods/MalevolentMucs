// timeline.cpp - per-recording timeline storage (T015).
#include "Audio/timeline.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace mm {
namespace fs = std::filesystem;

std::filesystem::path app_cache_dir() {
    // Host-owned app cache; override via env for tests.
    if (const char* d = std::getenv("MM_CACHE_DIR")) return fs::path(d);
    const char* home = std::getenv("HOME");
    fs::path base = home ? fs::path(home) : fs::temp_directory_path();
    return base / ".malevolent_mucs" / "cache";
}

static fs::path safe_cache_file(const TimelineHandle& h) {
    // Only the recording id (opaque) is used in the name — never a URL/path.
    return app_cache_dir() / (h.recording_id + ".f32");
}

bool timeline_store(const TimelineHandle& h, const std::vector<float>& samples,
                    std::string& err) {
    if (h.recording_id.empty()) { err = "recording id required"; return false; }
    if (h.channels != 1 && h.channels != 2) { err = "unsupported channels"; return false; }
    std::error_code ec;
    fs::create_directories(app_cache_dir(), ec);
    fs::path p = safe_cache_file(h);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot open timeline cache"; return false; }
    f.write(reinterpret_cast<const char*>(samples.data()),
            static_cast<std::streamsize>(samples.size() * sizeof(float)));
    if (!f.good()) { err = "timeline write failed"; return false; }
    return true;
}

bool timeline_load(const TimelineHandle& h, std::vector<float>& samples,
                   std::string& err) {
    fs::path p = safe_cache_file(h);
    std::ifstream f(p, std::ios::binary);
    if (!f) { err = "timeline cache missing"; return false; }
    std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(f),
                                  std::istreambuf_iterator<char>()};
    std::size_t expect = static_cast<std::size_t>(h.frames) *
                         static_cast<std::size_t>(h.channels) * sizeof(float);
    if (raw.size() != expect) { err = "timeline cache corrupt (size mismatch)"; return false; }
    samples.resize(static_cast<std::size_t>(h.frames) * static_cast<std::size_t>(h.channels));
    std::memcpy(samples.data(), raw.data(), raw.size());
    return true;
}

bool timeline_discard(const TimelineHandle& h, std::string& err) {
    fs::path p = safe_cache_file(h);
    std::error_code ec;
    // Only remove a regular file within the cache dir; never follow links / dirs.
    if (!fs::is_regular_file(p, ec)) { err = "no timeline to discard"; return false; }
    if (fs::is_symlink(p, ec)) { err = "refusing to remove symlink"; return false; }
    if (!fs::remove(p, ec)) { err = "failed to remove timeline"; return false; }
    return true;
}

} // namespace mm