// ab_comparison.h - A/B original-vs-mix switching (T050; FR-009).
#ifndef MM_AUDIO_AB_COMPARISON_H
#define MM_AUDIO_AB_COMPARISON_H

#include <cstdint>

namespace mm {

// A/B comparison state: switching between the raw original and the mixer keeps
// position, loop bounds and mixer state intact; only the audible source changes.
class AbComparison {
public:
    void set_position(std::uint64_t p) { pos_ = p; }
    std::uint64_t position() const { return pos_; }

    void set_loop(std::uint64_t b, std::uint64_t e, bool on) { lb_ = b; le_ = e; loop_ = on; }
    std::uint64_t loop_begin() const { return lb_; }
    std::uint64_t loop_end() const { return le_; }
    bool loop() const { return loop_; }

    // Switching never resets position/loop/mixer; it only toggles the source.
    void set_comparing(bool c) { comparing_ = c; }
    bool comparing() const { return comparing_; }

private:
    std::uint64_t pos_ = 0;
    std::uint64_t lb_ = 0, le_ = 0;
    bool loop_ = false;
    bool comparing_ = false;
};

} // namespace mm

#endif // MM_AUDIO_AB_COMPARISON_H