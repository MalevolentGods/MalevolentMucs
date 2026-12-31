// peaks.h - waveform overview of one stem file (contracts/desktop.md Audition).
#ifndef MM_AUDIO_PEAKS_H
#define MM_AUDIO_PEAKS_H

#include "Protocol/frames.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace mm {

// Reads a headerless interleaved stereo f32 file and returns the absolute peak
// of each of `bins` equal time slices. Fails when the file does not hold exactly
// `frames` finite frames, so it also checks that a part lines up.
bool compute_peaks(const std::filesystem::path& file, FrameCount frames, std::size_t bins,
                   std::vector<float>& peaks, std::string& err);

// Reduces peaks to `points` values, keeping the maximum of every slice.
std::vector<float> resize_peaks(const std::vector<float>& peaks, std::size_t points);

} // namespace mm

#endif // MM_AUDIO_PEAKS_H
