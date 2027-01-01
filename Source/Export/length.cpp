// length.cpp - export output length + RF64 policy (T032; spec FR-011/FR-012).
#include "Export/export_util.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace mm {

FrameCount export_length(FrameCount decoded_frames, FrameRate source_rate,
                         FrameRate target_rate) {
    // Output length derives from the ORIGINAL decoded timeline and the target
    // rate, using the checked formula floor((2NT+R)/(2R)); never from a rounded
    // model length (data-model.md Time/storage).
    return output_length(decoded_frames, source_rate, target_rate);
}

bool needs_rf64(FrameCount frames, FrameRate rate, int channels, ExportDepth depth) {
    // Bytes of sample data (stereo). RF64 triggers whenever classic RIFF (which
    // uses a 32-bit size field, max ~4 GiB total) cannot hold the file.
    std::uint64_t bytes_per_sample = 8; // worst: 32-bit float stereo = 8 B/frame
    if (depth == ExportDepth::bit16) bytes_per_sample = static_cast<std::uint64_t>(channels) * 2;
    else if (depth == ExportDepth::bit24) bytes_per_sample = static_cast<std::uint64_t>(channels) * 3;
    else bytes_per_sample = static_cast<std::uint64_t>(channels) * 4;

    std::uint64_t data_bytes = frames * bytes_per_sample;
    // RIFF header + data must fit in a 0xFFFFFFFF (4 GiB - 1) size field.
    constexpr std::uint64_t kRiffLimit = 0xFFFFFFFFULL;
    return data_bytes + 44ULL > kRiffLimit;
}

std::string sanitize_base_name(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    bool last_sep = false;
    for (char c : raw) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9');
        if (ok) { out.push_back(c); last_sep = false; }
        else if (!last_sep) { out.push_back('-'); last_sep = true; }
        if (out.size() >= 120) break;
    }
    // Collapse trailing separators and ensure non-empty.
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.empty()) out = "track";
    return out;
}

} // namespace mm