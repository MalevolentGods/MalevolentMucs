// raw_export.h - raw stem + mix export pipeline (T030).
#ifndef MM_EXPORT_RAW_EXPORT_H
#define MM_EXPORT_RAW_EXPORT_H

#include "Audio/stereo_source.h"
#include "Export/export_util.h"
#include "Jobs/cancel_flag.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mm {

// A rendered channel buffer (interleaved float samples) for one output file.
struct ChannelData {
    std::vector<float> samples; // interleaved [L R] or single channel
    int channels = 2;
};

struct ExportResult {
    bool ok = false;
    std::string message;
    std::filesystem::path staging_folder;
};

// Writes a collection of labeled outputs into `staging_dir`. Each target is
// encoded to `settings.format` at `settings.resolved_rate()`/depth with the
// given `frame_count`; identical settings across all files. On any error the
// function returns false and leaves no partial file (caller removes staging).
// All functions here also return false soon after `cancel` is set.
bool write_export_files(const ExportSettings& settings,
                        FrameCount frame_count,
                        const std::vector<RawTarget>& targets,
                        const std::filesystem::path& staging_dir,
                        ExportResult& result,
                        CancelFlag cancel = nullptr);

// Encode stereo audio on the source timeline as WAV or FLAC at the resolved rate and
// depth, `frame_count` frames long. Integer depths refuse audio that would clip
// (desktop.md: no silent clipping). `overflow_db`, when given, receives how far the
// peak is over full scale, or 0. The audio passes through in pieces.
bool write_audio(std::unique_ptr<StereoSource> in, const ExportSettings& settings,
                 FrameCount frame_count, const std::filesystem::path& out,
                 std::string& err, float* overflow_db = nullptr, CancelFlag cancel = nullptr);

// The same for a stereo buffer in memory.
bool write_audio_file(const ChannelData& data, const ExportSettings& settings,
                      FrameCount frame_count, const std::filesystem::path& out,
                      std::string& err, float* overflow_db = nullptr,
                      CancelFlag cancel = nullptr);

// Whether this build can encode FLAC and convert sample rates.
bool flac_export_available();
bool rate_conversion_available();

// "16-bit", "24-bit" or "32-bit float".
std::string depth_text(ExportDepth d);

// Write a single raw target file. Exposed for testing; `force_rf64` writes the
// large-file header for a file of any size.
bool write_one_wav(const ChannelData& data, FrameRate rate,
                   ExportDepth depth, const std::filesystem::path& out,
                   std::string& err, bool force_rf64 = false,
                   CancelFlag cancel = nullptr);

} // namespace mm

#endif // MM_EXPORT_RAW_EXPORT_H