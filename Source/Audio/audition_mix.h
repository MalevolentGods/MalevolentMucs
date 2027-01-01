// audition_mix.h - Audition mix entity (data-model.md: Audition mix; FR-009/010).
//
// Per-part listening state: gain per label, mute and solo flags, position,
// loop bounds, original comparison switch and a seek generation. Starts at
// unity with all switches off; positions on the source timeline; half-open loop
// within the recording. Mutations NEVER edit the underlying stem samples.
#ifndef MM_AUDIO_AUDITION_MIX_H
#define MM_AUDIO_AUDITION_MIX_H

#include "Protocol/frames.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace mm {

// Per-source mixer column.
struct MixChannel {
    float gain = 1.0f; // unity at start (data-model.md: start at unity)
    bool mute = false;
    bool solo = false;
};

class AuditionMix {
public:
    // Build from an ordered label set; all channels start unity, switches off.
    explicit AuditionMix(std::vector<std::string> labels) {
        for (auto& l : labels) channels_[l] = MixChannel{};
    }

    // Gain/mute/solo setters (FR-010).
    bool set_gain(const std::string& label, float g) {
        auto it = channels_.find(label);
        if (it == channels_.end()) return false;
        it->second.gain = g;
        return true;
    }
    bool set_mute(const std::string& label, bool m) {
        auto it = channels_.find(label);
        if (it == channels_.end()) return false;
        it->second.mute = m;
        return true;
    }
    bool set_solo(const std::string& label, bool s) {
        auto it = channels_.find(label);
        if (it == channels_.end()) return false;
        it->second.solo = s;
        return true;
    }

    // Whether a stem is audible in a mix (FR-010): if any solo is active only
    // soloed stems are eligible; mute always takes precedence (muted solo = silent).
    bool audible(const std::string& label) const {
        auto it = channels_.find(label);
        if (it == channels_.end()) return false;
        if (it->second.mute) return false;
        bool any_solo = false;
        for (auto& kv : channels_) if (kv.second.solo) { any_solo = true; break; }
        if (any_solo) return it->second.solo;
        return true;
    }

    float gain(const std::string& label) const {
        auto it = channels_.find(label);
        return it == channels_.end() ? 1.0f : it->second.gain;
    }

    // --- transport (positions on the source timeline) -----------------------
    FrameCount position() const { return pos_; }
    void set_position(FrameCount p) { pos_ = p; ++seek_generation_; }

    // Half-open loop within the recording (data-model.md). Requires loop_on.
    bool loop_enabled() const { return loop_on_; }
    void set_loop(bool on) { loop_on_ = on; }
    bool valid_loop() const {
        return valid_half_open_loop(loop_begin_, loop_end_, total_frames_);
    }
    void set_loop_bounds(FrameCount b, FrameCount e) { loop_begin_ = b; loop_end_ = e; }
    std::pair<FrameCount, FrameCount> loop_bounds() const { return {loop_begin_, loop_end_}; }

    // Original-comparison switch (A/B) never edits the stems (data-model.md).
    bool comparing_original() const { return compare_original_; }
    void set_compare_original(bool c) { compare_original_ = c; }

    // Seek generation increments on every seek; used for read-ahead invalidation.
    std::uint64_t seek_generation() const { return seek_generation_; }

    void set_total_frames(FrameCount n) { total_frames_ = n; }

    const std::map<std::string, MixChannel>& channels() const { return channels_; }

private:
    std::map<std::string, MixChannel> channels_;
    FrameCount pos_ = 0;
    FrameCount total_frames_ = 0;
    FrameCount loop_begin_ = 0;
    FrameCount loop_end_ = 0;
    bool loop_on_ = false;
    bool compare_original_ = false;
    std::uint64_t seek_generation_ = 0;
};

} // namespace mm

#endif // MM_AUDIO_AUDITION_MIX_H