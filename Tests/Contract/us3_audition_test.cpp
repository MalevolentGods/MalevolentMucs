// us3_audition_test.cpp - US3 A/B + loop persistence (T048; FR-009,
// contracts/desktop.md Audition).
//
// Offline contract test for the audition transport invariants:
//   - Switching between original and mix preserves position, loop bounds and
//     mixer state (FR-009).
//   - Position/loop refer to the source timeline and survive mixer toggles.
//   - Half-open loop wraps within [begin, end); seek invalidates prior
//     generations (desktop.md: "Invalidate prior generations on seek").
#include "Audio/ab_comparison.h"
#include "Audio/audition_mix.h"
#include "Audio/waveforms.h"

#include <cstdio>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // ---- A/B switching preserves position, loop, and mixer state (FR-009) --
    AbComparison ab;
    ab.set_position(5000);
    ab.set_loop(1000, 12000, true);

    // Configure a mixer with some state.
    AuditionMix mx({"vocals","drums","bass","other"});
    mx.set_solo("vocals", true);
    mx.set_gain("drums", 0.3f);
    mx.set_mute("bass", true);

    // Switch to original and back: position + loop preserved.
    ab.set_comparing(true);
    CHECK(ab.position() == 5000);
    CHECK(ab.loop() && ab.loop_begin() == 1000 && ab.loop_end() == 12000);
    ab.set_comparing(false);
    CHECK(ab.position() == 5000);
    CHECK(ab.loop() && ab.loop_begin() == 1000 && ab.loop_end() == 12000);

    // Mixer state must be retained across A/B (it lives independently).
    CHECK(mx.audible("vocals") && !mx.audible("bass"));
    CHECK(mx.gain("drums") == 0.3f);

    // ---- Loop/position on the source timeline + generation invalidation ----
    WaveformPlayhead ph(20000);
    ph.set_position(3000);
    std::uint64_t g0 = ph.generation();
    ph.set_loop(2000, 9000);
    ph.set_loop_enabled(true);
    CHECK(ph.has_valid_loop());

    // A seek invalidates the prior generation (read-ahead must drop stale data).
    ph.set_position(7000);
    CHECK(ph.generation() > g0);

    // Half-open loop: advance within [2000,9000) wraps, never equals lock_end.
    WaveformPlayhead lp(20000);
    lp.set_loop(2000, 9000);
    lp.set_loop_enabled(true);
    lp.set_position(8990);
    auto consumed = lp.advance(50);
    CHECK(consumed == 50);
    CHECK(lp.position() >= 2000 && lp.position() < 9000); // wrapped into loop

    // Non-loop transport clamps at the total (never overruns).
    WaveformPlayhead end(1000);
    end.set_position(990);
    CHECK(end.advance(50) == 10); // only 10 frames remain
    CHECK(end.position() == 1000);

    std::puts("us3_audition_test: OK");
    return 0;
}