// resample.h - sample-rate conversion on a fixed timeline (FFmpeg swresample).
#ifndef MM_AUDIO_RESAMPLE_H
#define MM_AUDIO_RESAMPLE_H

#include "Audio/stereo_source.h"

#include <memory>
#include <string>
#include <vector>

namespace mm {

// `in` at another rate. The result has exactly `out_frames` frames and starts at the
// same instant as the input. It fails when conversion is unavailable or comes up short.
std::unique_ptr<StereoSource> resampled(std::unique_ptr<StereoSource> in, FrameRate from, FrameRate to,
                                        FrameCount out_frames);

// The same for audio in memory. Returns false and sets `err` when it fails or is cancelled.
bool resample_stereo(const std::vector<float>& in, FrameRate from, FrameRate to,
                     FrameCount out_frames, std::vector<float>& out, std::string& err,
                     CancelFlag cancel = nullptr);

} // namespace mm

#endif // MM_AUDIO_RESAMPLE_H
