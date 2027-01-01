// mix_table.cpp - mix rendering (T051; FR-010, FR-011).
#include "Audio/mix_table.h"

#include <algorithm>

namespace mm {

std::vector<float> render_mix(const AuditionMix& mix,
                              const std::vector<StemBuffer>& stems, CancelFlag cancel) {
    // Determine output length = max stem length (all aligned).
    std::size_t out_frames = 0;
    for (auto& s : stems) if (s.frames > out_frames) out_frames = static_cast<std::size_t>(s.frames);
    std::vector<float> out(0u);
    if (out_frames == 0) return out;
    out.assign(out_frames * 2u, 0.0f);

    // Gain/mute/solo. Mute always wins; solo filters eligibility.
    for (auto& s : stems) {
        if (!mix.audible(s.label)) continue;  // muted or not soloed-out
        float g = mix.gain(s.label);
        const std::size_t n = std::min(static_cast<std::size_t>(s.frames) * 2u, out.size());
        for (std::size_t i = 0; i < n;) {
            if (is_cancelled(cancel)) return {};
            for (const std::size_t end = std::min(n, i + kCancelStep); i < end; ++i)
                out[i] += g * s.samples[i];
        }
    }
    return out;
}

bool mix_would_clip(const AuditionMix& mix, const std::vector<StemBuffer>& stems) {
    // Detect potential integer/wav overflow: if the sum of absolute gains of all
    // audible stems exceeds 1.0 the mix may exceed full scale. (Conservative:
    // phase could still align to trigger it in the worst case.)
    float sum_gain = 0.0f;
    for (auto& s : stems) {
        if (!mix.audible(s.label)) continue;
        sum_gain += std::fabs(mix.gain(s.label));
    }
    return sum_gain > 1.0f;
}

} // namespace mm