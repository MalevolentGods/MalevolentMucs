// resample.h - sample-rate conversion on a fixed timeline (FFmpeg swresample).
#ifndef MM_AUDIO_RESAMPLE_H
#define MM_AUDIO_RESAMPLE_H

#include "Protocol/frames.h"

#include <string>
#include <vector>

namespace mm {

// Convert interleaved stereo float from one rate to another. The result has
// exactly `out_frames` frames and starts at the same instant as the input.
// Returns false and sets `err` when conversion is unavailable or comes up short.
bool resample_stereo(const std::vector<float>& in, FrameRate from, FrameRate to,
                     FrameCount out_frames, std::vector<float>& out, std::string& err);

} // namespace mm

#endif // MM_AUDIO_RESAMPLE_H
