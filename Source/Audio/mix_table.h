// mix_table.h - mix rendering (T051; FR-010, FR-011).
#ifndef MM_AUDIO_MIX_TABLE_H
#define MM_AUDIO_MIX_TABLE_H

#include "Audio/audition_mix.h"
#include "Jobs/cancel_flag.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mm {

struct StemBuffer {
    std::string label;
    // Interleaved stereo samples aligned to the source timeline (full length).
    std::vector<float> samples; // [L R L R ...]
    FrameCount frames = 0;
};

// Render a full-recording mix from a set of aligned stem buffers according to
// the AuditionMix (gain/mute/solo: FR-010). Any solo => only soloed stems; mute
// always takes precedence. The output length is the maximum stem length (all
// stems are time-aligned). Clipping is NOT applied (no silent clipping);
// mix rendering to a file detects overflow separately (FR-011). Empty when cancelled.
std::vector<float> render_mix(const AuditionMix& mix,
                              const std::vector<StemBuffer>& stems,
                              CancelFlag cancel = nullptr);

// Whether audibility can cause clipping given gains across the audible set.
bool mix_would_clip(const AuditionMix& mix, const std::vector<StemBuffer>& stems);

} // namespace mm

#endif // MM_AUDIO_MIX_TABLE_H