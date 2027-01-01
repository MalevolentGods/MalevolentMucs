// timeline.h - per-recording timeline storage (T015; data-model.md Recording).
//
// Stores the decoded audio as a private per-recording cache on disk, retaining
// the source rate, keeping the original media read-only, and persisting NO URL
// or credentials. Provides a load/store for the raw interleaved float timeline
// so the host can stream it to the worker without re-decoding.
#ifndef MM_AUDIO_TIMELINE_H
#define MM_AUDIO_TIMELINE_H

#include "Protocol/frames.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mm {

// A decoded source timeline artifact on disk.
struct TimelineHandle {
    std::string recording_id;  // opaque application id (never a URL/path/cred)
    FrameCount frames = 0;
    FrameRate rate = 0;
    int channels = 2;
    std::filesystem::path cache_file; // headerless LE interleaved float32
};

// Store decoded samples into the app cache. Creates the cache dir if needed.
// Never stores the source path or any URL. Returns false on I/O error.
bool timeline_store(const TimelineHandle& h, const std::vector<float>& samples,
                    std::string& err);

// Load a cached timeline back. Returns false if missing/corrupt (frames*ch
// floats expected).
bool timeline_load(const TimelineHandle& h, std::vector<float>& samples,
                   std::string& err);

// Remove an owned cache file for a recording (private scratch cleanup). Only
// removes the file under the cache root's safe location.
bool timeline_discard(const TimelineHandle& h, std::string& err);

// The application cache directory (host-owned). Creates it if missing.
std::filesystem::path app_cache_dir();

} // namespace mm

#endif // MM_AUDIO_TIMELINE_H