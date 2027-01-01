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

namespace {

#if defined(MM_HAVE_FFMPEG)
class Resampler final : public StereoSource {
public:
    Resampler(std::unique_ptr<StereoSource> in, FrameRate from, FrameRate to, FrameCount out_frames)
        : in_(std::move(in)), left_(out_frames), piece_(kPieceFrames * 2) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&swr_, &stereo, AV_SAMPLE_FMT_FLT, static_cast<int>(to),
                                &stereo, AV_SAMPLE_FMT_FLT, static_cast<int>(from),
                                0, nullptr) < 0 || !swr_ || swr_init(swr_) < 0)
            error_ = "Sample-rate conversion could not start.";
    }
    ~Resampler() override { swr_free(&swr_); }

    std::size_t read(float* out, std::size_t frames) override {
        std::size_t done = 0;
        while (error_.empty() && done < frames && left_ > 0) {
            if (at_ == ready_.size() && !fill()) break;
            const auto n = static_cast<std::size_t>(std::min<FrameCount>(std::min(frames - done, (ready_.size() - at_) / 2), left_));
            std::copy_n(ready_.begin() + static_cast<std::ptrdiff_t>(at_), n * 2, out + done * 2);
            at_ += n * 2;
            done += n;
            left_ -= n;
        }
        return error_.empty() ? done : 0;
    }

private:
    bool fill() { // converts the next piece; false on an error
        at_ = 0;
        ready_.clear();
        while (ready_.empty()) {
            if (drained_) {
                // The drained length may differ from the required count by rounding
                // only. A larger shortfall means audio was lost.
                if (left_ > 2) { error_ = "Sample-rate conversion returned too little audio."; return false; }
                ready_.assign(static_cast<std::size_t>(left_) * 2, 0.0f);
                return true;
            }
            const std::size_t n = in_->read(piece_.data(), kPieceFrames);
            if (!in_->error().empty()) { error_ = in_->error(); return false; }
            drained_ = n == 0;
            const int cap = swr_get_out_samples(swr_, static_cast<int>(n));
            if (cap < 0) { error_ = "Sample-rate conversion failed."; return false; }
            ready_.resize(static_cast<std::size_t>(cap + 1) * 2);
            auto* dst = reinterpret_cast<std::uint8_t*>(ready_.data());
            const auto* src = reinterpret_cast<const std::uint8_t*>(piece_.data());
            const int got = swr_convert(swr_, &dst, cap + 1, n ? &src : nullptr, static_cast<int>(n));
            if (got < 0) { error_ = "Sample-rate conversion failed."; return false; }
            ready_.resize(static_cast<std::size_t>(got) * 2);
        }
        return true;
    }

    std::unique_ptr<StereoSource> in_;
    FrameCount left_;
    std::vector<float> piece_, ready_;
    std::size_t at_ = 0;
    bool drained_ = false;
    SwrContext* swr_ = nullptr;
};
#endif

class Failed final : public StereoSource {
public:
    explicit Failed(const char* why) { error_ = why; }
    std::size_t read(float*, std::size_t) override { return 0; }
};

} // namespace

std::unique_ptr<StereoSource> resampled(std::unique_ptr<StereoSource> in, FrameRate from, FrameRate to,
                                        FrameCount out_frames) {
    if (from == 0 || to == 0) return std::make_unique<Failed>("Invalid audio for sample-rate conversion.");
    if (from == to) return in;
#if defined(MM_HAVE_FFMPEG)
    return std::make_unique<Resampler>(std::move(in), from, to, out_frames);
#else
    (void)out_frames;
    return std::make_unique<Failed>("Sample-rate conversion is unavailable in this build (FFmpeg not linked).");
#endif
}

bool resample_stereo(const std::vector<float>& in, FrameRate from, FrameRate to,
                     FrameCount out_frames, std::vector<float>& out, std::string& err,
                     CancelFlag cancel) {
    if (in.empty() || in.size() % 2 != 0) {
        err = "Invalid audio for sample-rate conversion.";
        return false;
    }
    const auto source = resampled(from_memory(in), from, to, out_frames);
    out.clear();
    for (std::size_t n = 1; n > 0;) {
        if (is_cancelled(cancel)) { err = "Sample-rate conversion failed."; return false; }
        const std::size_t at = out.size();
        out.resize(at + kPieceFrames * 2);
        n = source->read(out.data() + at, kPieceFrames);
        out.resize(at + n * 2);
    }
    err = source->error();
    return err.empty();
}

} // namespace mm
