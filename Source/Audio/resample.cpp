// resample.cpp - sample-rate conversion on a fixed timeline.
#include "Audio/resample.h"

#include <algorithm>

#if defined(MM_HAVE_FFMPEG)
extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}
#endif

namespace mm {

bool resample_stereo(const std::vector<float>& in, FrameRate from, FrameRate to,
                     FrameCount out_frames, std::vector<float>& out, std::string& err,
                     CancelFlag cancel) {
    if (from == 0 || to == 0 || in.empty() || in.size() % 2 != 0) {
        err = "Invalid audio for sample-rate conversion.";
        return false;
    }
    if (from == to && in.size() == out_frames * 2) {
        out = in;
        return true;
    }
#if !defined(MM_HAVE_FFMPEG)
    err = "Sample-rate conversion is unavailable in this build (FFmpeg not linked).";
    return false;
#else
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    SwrContext* swr = nullptr;
    if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, static_cast<int>(to),
                            &stereo, AV_SAMPLE_FMT_FLT, static_cast<int>(from),
                            0, nullptr) < 0 || !swr || swr_init(swr) < 0) {
        swr_free(&swr);
        err = "Sample-rate conversion could not start.";
        return false;
    }

    constexpr std::size_t kChunk = 65536; // input frames per call
    const std::size_t in_frames = in.size() / 2;
    std::vector<float> tmp;
    out.clear();
    out.reserve(static_cast<std::size_t>(out_frames + 64) * 2);

    auto convert = [&](const float* src, std::size_t n) {
        int cap = swr_get_out_samples(swr, static_cast<int>(n));
        if (cap < 0) return false;
        tmp.resize(static_cast<std::size_t>(cap + 1) * 2);
        auto* dst = reinterpret_cast<std::uint8_t*>(tmp.data());
        const auto* s = reinterpret_cast<const std::uint8_t*>(src);
        int got = swr_convert(swr, &dst, cap + 1, src ? &s : nullptr, static_cast<int>(n));
        if (got < 0) return false;
        out.insert(out.end(), tmp.begin(), tmp.begin() + static_cast<std::ptrdiff_t>(got) * 2);
        return true;
    };

    bool ok = true;
    for (std::size_t pos = 0; ok && pos < in_frames; pos += kChunk)
        ok = !is_cancelled(cancel) && convert(in.data() + pos * 2, std::min(kChunk, in_frames - pos));
    ok = ok && convert(nullptr, 0); // drain the filter
    swr_free(&swr);
    if (!ok) { err = "Sample-rate conversion failed."; return false; }

    // The drained length may differ from the required count by rounding only.
    // A larger shortfall means audio was lost.
    const std::size_t want = static_cast<std::size_t>(out_frames) * 2;
    if (out.size() + 2 * 2 < want) {
        err = "Sample-rate conversion returned too little audio.";
        return false;
    }
    out.resize(want, 0.0f);
    return true;
#endif
}

} // namespace mm
