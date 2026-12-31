// recording.h - Recording entity (data-model.md: Recording).
//
// One finite nonempty mono/stereo source with a display name, an origin (local
// or YouTube), a private source handle, decoded frames N, source rate R, channel
// count and an original cache. No persisted URL or credentials. Source is kept
// read-only.
#ifndef MM_JOBS_RECORDING_H
#define MM_JOBS_RECORDING_H

#include "Protocol/frames.h"

#include <cstdint>
#include <string>

namespace mm {

enum class Origin { local, youtube };

struct Recording {
    std::string id;                 // opaque application-generated id
    Origin origin = Origin::local;
    std::string display_name;       // user-facing, sanitized
    std::string private_source_handle; // private handle, never a URL/credential
    FrameCount decoded_frames = 0;  // N, authoritative decoded count
    FrameRate source_rate = 0;      // R
    int channels = 0;               // 1 (mono) or 2 (stereo)
    std::string original_cache;     // private disk location of cached decoded audio

    bool valid_track() const {
        return decoded_frames > 0 && source_rate > 0 && (channels == 1 || channels == 2);
    }
};

// Source kept read-only: callers must never mutate the cached file through the
// handle. This stub documents the boundary; enforcement lives in the storage
// layer (timeline.cpp / recover.cpp) per constitution II.
bool has_valid_original_cache(const Recording& r);

} // namespace mm

#endif // MM_JOBS_RECORDING_H