// stereo_source.h - interleaved stereo audio, read from start to end in pieces.
//
// Import, splitting and export chain these, so that the memory they need does
// not grow with the length of a recording (plan.md, Constraints).
#ifndef MM_AUDIO_STEREO_SOURCE_H
#define MM_AUDIO_STEREO_SOURCE_H

#include "Jobs/cancel_flag.h"
#include "Protocol/frames.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mm {

constexpr std::size_t kPieceFrames = 65536; // frames that are handled at a time

class StereoSource {
public:
    virtual ~StereoSource() = default;
    // Writes up to `frames` frames to `out`, and fewer only at the end. 0 is the
    // end, or a failure that error() explains.
    virtual std::size_t read(float* out, std::size_t frames) = 0;
    const std::string& error() const { return error_; }

protected:
    std::string error_;
};

// A headerless stereo f32 file.
std::unique_ptr<StereoSource> open_f32(const std::filesystem::path& file);
// `samples` has to stay alive.
std::unique_ptr<StereoSource> from_memory(const std::vector<float>& samples);
// The sum of equally long files, each times its gain. Silence when there are none.
std::unique_ptr<StereoSource> sum_of(const std::vector<std::pair<std::filesystem::path, float>>& files, FrameCount frames);

// Writes the whole source to a headerless stereo f32 file. False when it fails or
// is cancelled; `err` is empty after a cancel.
bool write_f32(StereoSource& in, const std::filesystem::path& file, std::string& err, CancelFlag cancel = nullptr);

} // namespace mm

#endif // MM_AUDIO_STEREO_SOURCE_H
