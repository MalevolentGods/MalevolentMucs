// peaks.cpp - waveform overview of one stem file.
#include "Audio/peaks.h"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace mm {

bool compute_peaks(const std::filesystem::path& file, FrameCount frames, std::size_t bins,
                   std::vector<float>& peaks, std::string& err) {
    std::error_code ec;
    if (frames == 0 || bins == 0 || std::filesystem::file_size(file, ec) != frames * 2 * sizeof(float) || ec) {
        err = "A part has the wrong length.";
        return false;
    }
    std::ifstream in(file, std::ios::binary);
    peaks.assign(bins, 0.0f);
    std::vector<float> buf(2 * 65536);
    for (FrameCount pos = 0; pos < frames;) {
        const FrameCount n = std::min<FrameCount>(buf.size() / 2, frames - pos);
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(n * 2 * sizeof(float)));
        if (!in) { err = "A part could not be read."; return false; }
        for (FrameCount i = 0; i < n; ++i) {
            const float v = std::max(std::fabs(buf[2 * i]), std::fabs(buf[2 * i + 1]));
            if (!std::isfinite(buf[2 * i]) || !std::isfinite(buf[2 * i + 1])) {
                err = "A part contains invalid audio.";
                return false;
            }
            auto bin = static_cast<std::size_t>(static_cast<__int128>(pos + i) * bins / frames);
            peaks[bin] = std::max(peaks[bin], v);
        }
        pos += n;
    }
    return true;
}

std::vector<float> resize_peaks(const std::vector<float>& peaks, std::size_t points) {
    std::vector<float> out(points, 0.0f);
    if (peaks.empty()) return out;
    for (std::size_t i = 0; i < points; ++i) {
        const std::size_t b = i * peaks.size() / points;
        const std::size_t e = std::max(b + 1, (i + 1) * peaks.size() / points);
        out[i] = *std::max_element(peaks.begin() + static_cast<std::ptrdiff_t>(b),
                                   peaks.begin() + static_cast<std::ptrdiff_t>(std::min(e, peaks.size())));
    }
    return out;
}

} // namespace mm
