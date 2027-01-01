// streaming.cpp - bounded two-pass native separation core (research.md §3).
#include "Worker/streaming.h"

#include <algorithm>
#include <exception>
#include <functional>
#include <future>
#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace mm {

std::vector<float> StreamingOverlapAdd::make_weight(const Params& p) {
    // Triangular window: rises 1..seg/2 then falls, normalized to max 1, taken
    // to TRANSITION_POWER (matches demucs.cpp split_inference exactly).
    std::uint64_t half = p.segment / 2;
    std::vector<float> w(p.segment);
    for (std::uint64_t i = 0; i < half; ++i)
        w[i] = static_cast<float>(i + 1);
    for (std::uint64_t i = 0; i < half; ++i)
        w[half + i] = w[half - 1 - i];
    float mx = *std::max_element(w.begin(), w.end());
    if (mx > 0.0f) for (auto& v : w) v /= mx;
    if (p.transition_power != 1.0f) for (auto& v : w) v = std::pow(v, p.transition_power);
    return w;
}

namespace {

// Ring slot: value per (source,channel) plus a per-frame weight sum. A stamp
// marks which absolute frame currently occupies the slot; writing a different
// frame clears the slot first so reuse after finalization is always clean.
struct Slot {
    std::vector<float> v; // [nbSources*2]
    float wsum = 0.0f;
    std::uint64_t stamp = kMaxStamp; // sentinel = "empty"
    static constexpr std::uint64_t kMaxStamp = ~std::uint64_t{0};
};

class RingAcc {
public:
    RingAcc(std::uint64_t segment, int sources)
        : seg_(segment), nb_sources_(sources),
          slots_(static_cast<std::size_t>(segment)) {
        for (auto& s : slots_) s.v.assign(static_cast<std::size_t>(nb_sources_) * 2, 0.0f);
    }

    // Accumulate v[source][ch] into frame `abs`, with weight w applied to the
    // per-frame weight sum (once per frame, on ch==0). If the slot currently
    // holds a different frame, it is reset first.
    void add_value(std::uint64_t abs, int source, int ch, float v) {
        auto& sl = slots_[static_cast<std::size_t>(abs % seg_)];
        if (sl.stamp != abs) {
            sl.stamp = abs;
            std::fill(sl.v.begin(), sl.v.end(), 0.0f);
            sl.wsum = 0.0f;
        }
        sl.v[static_cast<std::size_t>(source) * 2 + (ch ? 1u : 0u)] += v;
    }

    // Track the per-frame weight sum once per (frame, window).
    void add_weight_sum(std::uint64_t abs, float w) {
        auto& sl = slots_[static_cast<std::size_t>(abs % seg_)];
        if (sl.stamp != abs) {
            sl.stamp = abs;
            std::fill(sl.v.begin(), sl.v.end(), 0.0f);
            sl.wsum = 0.0f;
        }
        sl.wsum += w;
    }

    // Finalized-frame read: returns result[l/r] and weight sum for frame abs.
    float weight_sum(std::uint64_t abs) const {
        auto& sl = slots_[static_cast<std::size_t>(abs % seg_)];
        return sl.stamp == abs ? sl.wsum : 0.0f;
    }
    float get(std::uint64_t abs, int source, int ch) const {
        auto& sl = slots_[static_cast<std::size_t>(abs % seg_)];
        return sl.stamp == abs ? sl.v[static_cast<std::size_t>(source) * 2 + (ch ? 1u : 0u)] : 0.0f;
    }

private:
    std::uint64_t seg_;
    int nb_sources_;
    std::vector<Slot> slots_;
};

} // namespace

bool StreamingOverlapAdd::run(
    const Params& p,
    TrackStatistics& stats,
    const std::function<std::size_t(float*, std::size_t)>& next_window,
    const WindowFn& window_fn,
    const std::function<void(int, float, float, std::uint64_t)>& write_finalized,
    bool& cancelled) {

    if (p.segment == 0 || p.stride == 0 || p.stride > p.segment)
        throw std::invalid_argument("streaming params invalid");
    const std::uint64_t total = p.total ? p.total : stats.frames();
    // Std is computed over the ACTUAL signal frames, not the padded total, so
    // the Bessel correction (n-1) uses the true sample count (research §3).
    const float mean = stats.mean();
    const float sd = stats.std(stats.frames()); // neutral 1.0 fallback if undefined

    RingAcc ring(p.segment, p.nb_sources);
    const auto weight = make_weight(p);

    struct Window {
        std::vector<float> in;               // normalized, interleaved
        std::vector<std::vector<float>> out; // [source][2*samples]
        std::size_t len = 0;
        bool cancelled = false;
        std::exception_ptr error;
    };
    std::vector<Window> batch(static_cast<std::size_t>(std::max(1, p.parallel)));
    for (auto& w : batch) w.out.resize(static_cast<std::size_t>(p.nb_sources));

    auto infer = [&](Window& w) {
        try {
            window_fn(w.in.data(), w.len, w.out, w.cancelled);
        } catch (...) {
            w.error = std::current_exception();
        }
    };

    std::uint64_t offset = 0;
    std::uint64_t n_finalized = 0;
    bool more = true;

    while (more) {
        if (cancelled) return false;

        std::size_t count = 0;
        while (count < batch.size()) {
            if (offset + count * p.stride >= total) { more = false; break; }
            Window& w = batch[count];
            w.in.resize(2 * static_cast<std::size_t>(p.segment));
            w.len = next_window(w.in.data(), p.segment);
            if (w.len == 0) { more = false; break; }
            // Normalize this window by the pass-1 global mean/std (affine transform).
            for (std::size_t i = 0; i < 2 * w.len; ++i)
                w.in[i] = (w.in[i] - mean) / sd;
            for (auto& s : w.out) s.assign(2 * w.len, 0.0f);
            ++count;
        }

        std::vector<std::future<void>> others;
        for (std::size_t i = 1; i < count; ++i)
            others.push_back(std::async(std::launch::async, infer, std::ref(batch[i])));
        if (count > 0) infer(batch[0]);
        for (auto& f : others) f.get();

        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t len = batch[i].len;
            const auto& out = batch[i].out;
            if (batch[i].error) std::rethrow_exception(batch[i].error);
            if (batch[i].cancelled) { cancelled = true; return false; }

            // Accumulate weighted output into frames [offset, offset+len). The
            // window weight w[k] scales every (source,channel) of that sample, and
            // the per-frame weight sum is tracked exactly once per sample per window.
            for (std::size_t k = 0; k < len; ++k) {
                std::uint64_t abs = offset + k;
                float w = weight[k % len];
                ring.add_weight_sum(abs, w);
                for (int s = 0; s < p.nb_sources; ++s)
                    for (int ch = 0; ch < 2; ++ch)
                        ring.add_value(abs, s, ch, w * out[s][2 * k + ch]);
            }

            // Frames [offset, offset+stride) are finalized by this window; their last
            // covering window is the one at `floor(p/stride)*stride == offset`.
            std::uint64_t begin = offset;
            std::uint64_t end = std::min(offset + p.stride, total);
            for (std::uint64_t pf = begin; pf < end; ++pf) {
                float ws = ring.weight_sum(pf);
                if (ws > 0.0f) {
                    for (int s = 0; s < p.nb_sources; ++s) {
                        float l = ring.get(pf, s, 0) / ws;
                        float r = ring.get(pf, s, 1) / ws;
                        write_finalized(s, l, r, pf);
                    }
                }
                ++n_finalized;
            }

            offset += p.stride;
        }
    }

    // Tail: EOF (or offset>=total) — flush any pending frames in order.
    for (std::uint64_t pf = n_finalized; pf < total; ++pf) {
        float ws = ring.weight_sum(pf);
        if (ws > 0.0f) {
            for (int s = 0; s < p.nb_sources; ++s) {
                float l = ring.get(pf, s, 0) / ws;
                float r = ring.get(pf, s, 1) / ws;
                write_finalized(s, l, r, pf);
            }
        }
    }
    return true;
}

} // namespace mm