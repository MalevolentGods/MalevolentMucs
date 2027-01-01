// duration_policy.cpp - duration policy (T027, FR-002).
#include "Jobs/duration_policy.h"

namespace mm {

FrameCount default_limit_frames(FrameRate rate) {
    // 7200 s = 120 minutes.
    return 7200 * rate;
}

DurationDecision evaluate_duration(FrameCount n, FrameRate rate) {
    if (rate == 0) return DurationDecision::invalid;
    // Reject any overflow-prone cap computation defensively.
    FrameCount cap;
    try { cap = default_limit_frames(rate); }
    catch (...) { return DurationDecision::invalid; }
    if (n == 0) return DurationDecision::invalid;
    if (n > cap) return DurationDecision::exceeds_default;
    return DurationDecision::ok; // accepts equality
}

} // namespace mm
