// frames.h - checked wide frame arithmetic (data-model.md: Time, storage)
//
// All spans, offsets and counts are nonnegative 64-bit frame counts. Arithmetic
// is checked: any overflow or negative result is refused (option/expected<T>).
#ifndef MM_PROTOCOL_FRAMES_H
#define MM_PROTOCOL_FRAMES_H

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <limits>

namespace mm {

using FrameCount = std::uint64_t; // nonnegative 64-bit frame count
using FrameRate  = std::uint64_t; // frames per second (Hz)

// Distinct from audio-frame counts: a scratch/sample offset in bytes.
using ByteOffset = std::uint64_t;

// Products and sums that refuse to wrap. MSVC has no 128-bit integer, so the
// formulas below are arranged to stay within 64 bits for all real recordings.
inline FrameCount checked_mul(FrameCount a, FrameCount b, const char* what) {
    if (b != 0 && a > std::numeric_limits<FrameCount>::max() / b) throw std::overflow_error(what);
    return a * b;
}

inline FrameCount checked_add(FrameCount a, FrameCount b, const char* what) {
    if (a > std::numeric_limits<FrameCount>::max() - b) throw std::overflow_error(what);
    return a + b;
}

// Required output frame count for input of N frames at source rate R being
// rendered at target rate T, including leading silence:
//     floor((2*N*T + R) / (2*R))
// Half-frame ties round UP (the +R in the numerator). With N = q*R + r this is
// exactly q*T + floor((2*r*T + R) / (2*R)), where r*T is at most R*T.
inline FrameCount output_length(FrameCount n, FrameRate source_rate, FrameRate target_rate) {
    if (source_rate == 0) return 0; // no recording
    constexpr const char* what = "output_length: overflow";
    const FrameCount whole = checked_mul(n / source_rate, target_rate, what);
    const FrameCount twice = checked_mul(2, checked_mul(n % source_rate, target_rate, what), what);
    const FrameCount part = checked_add(twice, source_rate, what) / checked_mul(2, source_rate, what);
    return checked_add(whole, part, what);
}

// data-model.md Import: default duration cap is 120 minutes. For frames N at
// rate R the boundary is N > 7200*R. Equality is accepted (2:00:00 ok,
// 2:00:01 blocked).
inline bool exceeds_default_limit(FrameCount n, FrameRate rate) {
    // 7200 s = 120 min; N > 7200 * R.
    return n > checked_mul(7200, rate, "duration cap overflow");
}

// Half-open loop within the recording; a loop [b, e) is valid iff
// e > b (non-empty) and e <= total. Returns false for empty/inverted ranges.
inline bool valid_half_open_loop(FrameCount begin, FrameCount end, FrameCount total) {
    if (begin >= end) return false;   // empty/inverted
    if (end > total)  return false;   // past end of timeline
    return true;
}

} // namespace mm

// Link anchor declared here; defined in frames.cpp (see T005).
namespace mm {
FrameCount frames_translation_unit_anchor();
}

#endif // MM_PROTOCOL_FRAMES_H