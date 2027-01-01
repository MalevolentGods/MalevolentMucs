// streaming.h - bounded two-pass native separation (research.md §3).
//
// Upstream demucs.cpp holds track-sized tensors; for long recordings that
// memory is unbounded in duration. This module implements a bounded version:
//
//   Pass 1 (normalize): stream the input once, accumulating stable per-time
//     channel-mean statistics (mean + std across time), and detect whether the
//     whole track is exact silence (which bypasses inference). Channel-cancelled
//     or constant inputs fall back to neutral normalization.
//   Pass 2 (separate): process 7.8 s windows with 25% overlap one at a time,
//     accumulate weighted output in a rolling window of `segment` frames, and
//     flush only finalized frames in order. Frames are finalized once their
//     last covering segment has been processed, so memory stays bounded.
//
// The per-window inference itself is provided by the caller via a callback so
// this core can be unit-tested against a whole-buffer reference without a model.
#ifndef MM_WORKER_STREAMING_H
#define MM_WORKER_STREAMING_H

#include "Protocol/frames.h"
#include "Protocol/messages.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace mm {

inline constexpr std::uint64_t kChannelMono = 1;
inline constexpr std::uint64_t kSegmentLenSecsFloat = 7; // informational

// ---------------------------------------------------------------------------
// Pass 1: per-time channel-mean statistics (research.md §3: "accumulating stable
// channel-mean sample statistics"). Mirrors demucs.cpp demucs_inference:
//   ref_mean = mean_t( (L[t]+R[t])/2 )
//   ref_std  = sqrt( sum_t(mean_t - ref_mean)^2 / (N-1) )
// If std is undefined/negligible (constant, single frame, channel cancellation)
// we fall back to neutral normalization (std=1) rather than dividing by zero.
// ---------------------------------------------------------------------------
class TrackStatistics {
public:
    void feed_frame(float left, float right) {
        double m = 0.5 * (static_cast<double>(left) + static_cast<double>(right));
        sum_ += m;
        sumsq_ += m * m;
        ++n_;
    }

    // Accumulate over a slice of interleaved stereo samples.
    void feed(const float* interleaved, std::size_t frames) {
        for (std::size_t i = 0; i < frames; ++i)
            feed_frame(interleaved[2 * i], interleaved[2 * i + 1]);
    }

    std::uint64_t frames() const { return n_; }

    float mean() const { return n_ ? static_cast<float>(sum_ / static_cast<double>(n_)) : 0.0f; }

    // Sample-standard-deviation of the channel-mean signal. Falls back to 1.0
    // (neutral) when n<2 or variance is negligible. Never returns NaN.
    float std(FrameCount n) const {
        if (n < 2) return 1.0f;
        double mean = sum_ / static_cast<double>(n);
        double var = (sumsq_ - static_cast<double>(n) * mean * mean) / static_cast<double>(n - 1);
        if (var < 0.0) var = 0.0;
        return var > 1e-12 ? static_cast<float>(std::sqrt(var)) : 1.0f;
    }

private:
    double sum_ = 0.0;
    double sumsq_ = 0.0;
    std::uint64_t n_ = 0;
};

// ---------------------------------------------------------------------------
// Pass 2 core: streaming weighted overlap-add with finalized-frame flush.
//
// The geometry matches demucs.cpp split_inference:
//   segment  = SEGMENT_LEN_SECS * 44100   (7.8 s)
//   stride   = (1 - OVERLAP) * segment    (0.75 * segment)
//   weight   = triangular window normalized to [0,1]^TRANSITION_POWER
// For window starting at `offset` it contributes to frames [offset, offset+len)
// with weight[k % len]. A frame p is covered by every window with
// offset <= p < offset+segment; its last covering window is the one starting at
// floor(p/stride)*stride, so it is finalized once that window is processed.
//
// We keep only `segment` frames of accumulation in a ring and dwelled copies of
// the retained overlap so an arbitrarily long track uses bounded memory.
class StreamingOverlapAdd {
public:
    struct Params {
        std::uint64_t segment = 0; // samples per window (44.1k * 7.8s)
        std::uint64_t stride = 0;  // step between windows
        int nb_sources = 4;
        float transition_power = 1.0f;
        // Total frames the streaming pass should process. When 0, it is taken
        // from TrackStatistics::frames(). Used to prepend a per-track shift
        // lead while still finalizing the full padded length in order.
        std::uint64_t total = 0;
        // Windows to run at the same time, each in its own thread. window_fn must
        // allow that. The result does not depend on it: windows are always added
        // up in order.
        int parallel = 1;
    };

    using WindowFn = std::function<void(
        const float* center_normalized /*2 x len interleaved*/,
        std::size_t len,
        std::vector<std::vector<float>>& /*[source][2*samples] outputs*/,
        bool& cancelled)>;

    // Extracted for testability: builds the triangular overlap weight.
    static std::vector<float> make_weight(const Params& p);

    // Process all windows. Input is a stream function that copies the next
    // segment's raw interleaved stereo frames into out (returns count, or 0 on
    // EOF). `stats`/`mean`/`std` are pass-1 results; window_fn runs on
    // normalized frames. Returns false on cancellation or window failure.
    //
    // `write_finalized` receives [source][2] at frame p once p is final:
    //   void write_finalized(int source, float l, float r, uint64_t frame)
    // Caller applies the reference mean/std and writes output.
    bool run(
        const Params& p,
        TrackStatistics& stats,
        const std::function<std::size_t(float*, std::size_t)>& next_window,
        const WindowFn& window_fn,
        const std::function<void(int, float, float, std::uint64_t)>& write_finalized,
        bool& cancelled);

private:
    // rolling accumulation: acc[s][2][seg]
};

} // namespace mm

#endif // MM_WORKER_STREAMING_H