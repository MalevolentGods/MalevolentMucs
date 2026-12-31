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

// Overflow-safe signed wide arithmetic used for intermediate products before
// narrowing back to unsigned counts. We deliberately use __int128 where
// available so that N*T+R cannot overflow before the floor division.
struct WideProduct {
    __int128 value = 0;
};

inline WideProduct wide_mul(FrameCount a, FrameCount b) {
    return WideProduct{static_cast<__int128>(a) * static_cast<__int128>(b)};
}

inline FrameCount wide_to_u64(WideProduct p, const char* what) {
    if (p.value < 0 || p.value > static_cast<__int128>(std::numeric_limits<FrameCount>::max()))
        throw std::overflow_error(what);
    return static_cast<FrameCount>(p.value);
}

// Required output frame count for input of N frames at source rate R being
// rendered at target rate T, including leading silence:
//     floor((2*N*T + R) / (2*R))
// Half-frame ties round UP (the +R in the numerator). Uses checked wide math so
// no intermediate can overflow (data-model.md: Time, storage).
inline FrameCount output_length(FrameCount n, FrameRate source_rate, FrameRate target_rate) {
    __int128 d = 2 * static_cast<__int128>(n) * static_cast<__int128>(target_rate);
    __int128 e = d + static_cast<__int128>(source_rate);
    __int128 f = 2 * static_cast<__int128>(source_rate);
    auto q = e / f;
    if (q < 0) throw std::underflow_error("output_length: negative result");
    if (q > static_cast<__int128>(std::numeric_limits<FrameCount>::max()))
        throw std::overflow_error("output_length: overflow");
    return static_cast<FrameCount>(q);
}

// data-model.md Import: default duration cap is 120 minutes. For frames N at
// rate R the boundary is N > 7200*R. Equality is accepted (2:00:00 ok,
// 2:00:01 blocked).
inline bool exceeds_default_limit(FrameCount n, FrameRate rate) {
    // 7200 s = 120 min; N > 7200 * R.
    return n > wide_to_u64(wide_mul(7200, rate), "duration cap overflow");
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