// waveforms.h - single-playhead transport core (T052; contracts/desktop.md
// Audition: "One read-ahead thread... Invalidate prior generations on seek").
//
// Non-UI core that models the audition transport invariants that are testable
// without JUCE: one shared playhead, seek generation invalidation, half-open
// loop, and synchronized position. The JUCE waveform/device-callback rendering
// is GUI-linked separately; this core is what tests can exercise deterministically.
#ifndef MM_AUDIO_WAVEFORMS_H
#define MM_AUDIO_WAVEFORMS_H

#include "Protocol/frames.h"

#include <cstdint>

namespace mm {

class WaveformPlayhead {
public:
    explicit WaveformPlayhead(FrameCount total) : total_(total) {}

    void set_position(FrameCount p) {
        if (p > total_) p = total_;
        pos_ = p;
        ++generation_;
    }
    FrameCount position() const { return pos_; }

    std::uint64_t generation() const { return generation_; }

    void set_loop(FrameCount b, FrameCount e) {
        loop_begin_ = b; loop_end_ = e;
    }
    bool loop() const { return loop_on_; }
    void set_loop_enabled(bool on) { loop_on_ = on; }
    FrameCount loop_begin() const { return loop_begin_; }
    FrameCount loop_end() const { return loop_end_; }
    bool has_valid_loop() const { return valid_half_open_loop(loop_begin_, loop_end_, total_); }

    // Advance one block of `n` frames. On loop enabled, wraps within [b,e).
    // Returns the actual frames consumed.
    FrameCount advance(FrameCount n) {
        if (n == 0) return 0;
        ++generation_;
        if (loop_on_ && has_valid_loop()) {
            FrameCount span = loop_end_ - loop_begin_;
            FrameCount next = pos_ + n;
            if (next >= loop_end_) {
                // wrap at loop bound
                FrameCount consumed_to_end = loop_end_ - pos_;
                if (consumed_to_end == 0) { pos_ = loop_begin_; return n; }
                pos_ = loop_begin_ + ((n - consumed_to_end) % span);
                return n;
            }
            pos_ = next;
            return n;
        }
        FrameCount avail = total_ - pos_;
        FrameCount took = n < avail ? n : avail;
        pos_ += took;
        return took;
    }

    FrameCount total() const { return total_; }

private:
    FrameCount total_ = 0;
    FrameCount pos_ = 0;
    FrameCount loop_begin_ = 0, loop_end_ = 0;
    bool loop_on_ = false;
    std::uint64_t generation_ = 0;
};

} // namespace mm

#endif // MM_AUDIO_WAVEFORMS_H