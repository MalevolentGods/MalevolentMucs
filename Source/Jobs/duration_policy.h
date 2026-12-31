// duration_policy.h - recording duration limit policy (T027; spec FR-002).
#ifndef MM_JOBS_DURATION_POLICY_H
#define MM_JOBS_DURATION_POLICY_H

#include "Protocol/frames.h"

namespace mm {

enum class DurationDecision { ok, exceeds_default, invalid };

// Returns whether decoded frames N at source rate R are within the default
// 120-minute cap. Equality (N == 7200*R) is accepted (2:00:00 ok, 2:00:01
// blocked). Never truncates. data-model.md Import: N > 7200*R requires
// Unlimited or a new source. Zero/overflow -> invalid.
DurationDecision evaluate_duration(FrameCount n, FrameRate rate);

// Default cap in frames for a given rate (7200 s in frames).
FrameCount default_limit_frames(FrameRate rate);

} // namespace mm

#endif // MM_JOBS_DURATION_POLICY_H
