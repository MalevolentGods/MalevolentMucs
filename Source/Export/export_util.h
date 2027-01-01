// export_util.h - shared export pipeline (spec FR-011/FR-012, desktop.md).
//
// Exports raw stems (or a rendered mix) as WAV/FLAC into a private sibling
// staging dir, then commits the complete folder atomically (no-replace rename).
// Key rules:
//   - Match Source defaults to the source rate; otherwise one of
//     44.1 / 48 / 88.2 / 96 kHz.
//   - WAV depth: 16-bit int, 24-bit int, 32-bit float. FLAC: 16/24 int only.
//   - Every file in one export shares the same settings.
//   - Output length comes from the decoded timeline: floor((2NT+R)/(2R)) frames
//     (data-model.md Time/storage), never from a rounded model length.
//   - RF64 is used automatically when the WAV would exceed 4 GiB.
//   - Raw stems must NOT be normalized individually; mix renders apply the
//     mixer gain/mute/solo.
#ifndef MM_EXPORT_EXPORT_UTIL_H
#define MM_EXPORT_EXPORT_UTIL_H

#include "Export/export.h"
#include "Jobs/stem_set.h"
#include "Protocol/frames.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mm {

// Resolved export settings (one "Match Source" + format/depth applicability).
struct ExportSettings {
    ExportFormat format = ExportFormat::wav;
    FrameRate source_rate = 44100;       // source's decoded rate
    std::optional<FrameRate> target_rate; // nullopt => Match Source
    ExportDepth depth = ExportDepth::bit24;

    FrameRate resolved_rate() const {
        return target_rate.has_value() ? *target_rate : source_rate;
    }
    // FLAC cannot carry 32-bit float.
    bool valid() const {
        if (depth == ExportDepth::bit32_float && format == ExportFormat::flac) return false;
        return true;
    }
};

// Resolve the output frame count from the ORIGINAL decoded timeline N and the
// requested rate (never from a rounded model length). Half-frame ties round up
// (data-model.md Time/storage; frames.h output_length).
FrameCount export_length(FrameCount decoded_frames, FrameRate source_rate,
                         FrameRate target_rate);

// True if the WAV header must be RF64 (RIFF cannot contain the file).
bool needs_rf64(FrameCount frames, FrameRate rate, int channels, ExportDepth depth);

// Sanitize a recording/proposed display name for use in a file base name.
std::string sanitize_base_name(const std::string& raw);

// A single labeled export target with its output path.
struct RawTarget {
    std::string label;
    std::filesystem::path input;  // source f32 file (in the stem set staging dir)
    std::filesystem::path output; // staged output file (in export staging dir)
};

} // namespace mm

#endif // MM_EXPORT_EXPORT_UTIL_H