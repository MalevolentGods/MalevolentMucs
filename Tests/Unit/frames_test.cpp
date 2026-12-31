// frames_test.cpp - unit tests for checked frame arithmetic.
#include "Protocol/frames.h"

#include <cassert>
#include <cmath>
#include <cstdio>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main() {
    using namespace mm;

    // Same rate: identity.
    CHECK(output_length(44100, 44100, 44100) == 44100);

    // 48k source, 96k target: doubles (exact).
    CHECK(output_length(1000, 48000, 96000) == 2000);

    // Half-frame tie rounds UP: N=1, R=44100, T=22050 (0.5 frame) -> 1.
    // floor((2*1*22050 + 44100) / (2*44100)) = floor((44100+44100)/88200)=1
    CHECK(output_length(1, 44100, 22050) == 1);

    // 2:00:00 at 48k = 7200*48000 = 345,600,000 frames -> NOT exceeding default.
    // 2:00:01 = 7201*48000 = 345,648,000 -> exceeding.
    CHECK(!exceeds_default_limit(7200ULL * 48000ULL, 48000ULL));
    CHECK(exceeds_default_limit(7201ULL * 48000ULL, 48000ULL));
    CHECK(exceeds_default_limit(7200ULL * 48000ULL + 1ULL, 48000ULL)); // one frame over

    // Equality at the cap is accepted (data-model.md).
    const std::uint64_t N = 7200ULL * 48000ULL;
    CHECK(!exceeds_default_limit(N, 48000ULL));

    // Valid half-open loop: [0,10) okay; [5,5) empty/no; [5,100) with total 100 ok
    CHECK(valid_half_open_loop(0, 10, 10));
    CHECK(!valid_half_open_loop(5, 5, 100)); // empty/inverted
    CHECK(!valid_half_open_loop(5, 105, 100)); // past end

    // Overflow is refused, not silently wrapped. With R=1 and T=max, doubling the
    // frame count yields a result beyond uint64 range (stays within int128).
    bool threw = false;
    try { (void)output_length(2, 1, UINT64_MAX); }
    catch (const std::overflow_error&) { threw = true; }
    CHECK(threw);

    std::puts("frames_test: OK");
    return 0;
}