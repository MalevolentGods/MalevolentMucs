// mix_render.h - mix render export (T053; FR-011).
#ifndef MM_EXPORT_MIX_RENDER_H
#define MM_EXPORT_MIX_RENDER_H

#include "Audio/audition_mix.h"
#include "Export/export_util.h"
#include "Jobs/cancel_flag.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace mm {

struct MixRenderRequest {
    const AuditionMix* mix = nullptr;
    std::vector<std::pair<std::string, std::filesystem::path>> stems; // label, stereo f32 file
    ExportSettings settings;            // format/rate/depth
    FrameCount source_frames = 0;       // original decoded frames N (for length)
    std::filesystem::path output;       // staged mix output path
    CancelFlag cancel = nullptr;        // stops the render soon after it is set
};

struct MixRenderResult {
    bool ok = false;
    std::string message;
    std::filesystem::path output;       // staged mix file
    bool would_clip = false;            // detected potential overflow (FR-011)
};

// Renders the CURRENT mixer state to a single WAV or FLAC file covering the FULL
// recording (transport position/loop ignored per FR-011). Only the mix render
// applies gain/mute/solo; raw exports never do. Writes a staged file; caller
// publishes it via publish.cpp. Integer depths fail with would_clip set when the
// mix peaks over full scale.
MixRenderResult render_mix_to_file(const MixRenderRequest& req);

} // namespace mm

#endif // MM_EXPORT_MIX_RENDER_H