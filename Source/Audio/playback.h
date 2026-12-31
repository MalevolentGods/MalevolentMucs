// playback.h - synchronized playback engine (T017; research.md §5,
// contracts/desktop.md Audition).
//
// Design (research §5): one read-ahead thread prepares aligned float blocks and
// pushes them through a single-producer, single-consumer ring; the JUCE audio
// callback (real-time thread) consumes preallocated blocks only — no locks, no
// allocation, no I/O, no inference. Seeks bump a generation number; stale blocks
// from an older generation are discarded on the next read-ahead fill.
#ifndef MM_AUDIO_PLAYBACK_H
#define MM_AUDIO_PLAYBACK_H

#include "Audio/waveforms.h"          // WaveformPlayhead
#include "Protocol/frames.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#if defined(MM_HAVE_JUCE_DEVICE)
#include <juce_audio_devices/juce_audio_devices.h>
#endif

namespace mm {

// Preallocated, reusable audio block (interleaved stereo float). A block is
// owned by the queue and never reallocated in the callback path.
struct AudioBlock {
    std::vector<float> samples; // capacity fixed at construction
    FrameCount frames = 0;      // valid frames this fill (0 = underrun/null)
    std::uint64_t generation = 0; // which seek generation produced it
};

// Single-producer / single-consumer ring of preallocated blocks.
// Producer: read_ahead thread. Consumer: audio callback.
// No locking: uses atomic head/tail indices; only one writer + one reader.
class BlockRing {
public:
    BlockRing(std::size_t capacity, std::size_t frames_per_block);

    // Producer.
    AudioBlock* acquire() noexcept {               // non-blocking ring slot
        std::size_t h = head_.load(std::memory_order_relaxed);
        std::size_t mm = (h + 1) % cap_;
        if (mm == tail_.load(std::memory_order_acquire)) return nullptr; // full
        pool_[h].frames = 0;
        return &pool_[h];
    }
    void publish() noexcept {
        std::size_t h = head_.load(std::memory_order_relaxed);
        head_.store((h + 1) % cap_, std::memory_order_release);
    }
    // Consumer. Returns nullptr when empty.
    AudioBlock* acquire_consumer() noexcept {
        std::size_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return nullptr;
        return &pool_[t];
    }
    void release_consumer() noexcept {
        std::size_t t = tail_.load(std::memory_order_relaxed);
        tail_.store((t + 1) % cap_, std::memory_order_release);
    }

private:
    std::size_t cap_;
    std::vector<AudioBlock> pool_;
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
};

// The playback engine owns the queue + generation counter. In a GUI build it
// also provides the JUCE AudioIODeviceCallback. The read-ahead fill function
// (`source_fill`) is supplied by the host (e.g., decodes/retrieves aligned
// blocks for the current generation).
class PlaybackEngine {
public:
    // source_fill(generation, target) -> fills `target.samples` up to capacity
    // and sets `frames` (0 => underrun/end). Returns true if any audio produced.
    using FillFn = std::function<bool(std::uint64_t generation, AudioBlock& target)>;

    PlaybackEngine(std::size_t queue_capacity, std::size_t frames_per_block,
                   FrameRate rate, FillFn fill);
    ~PlaybackEngine();

    // -------- seek / generation (host / UI thread) ----------------------
    void request_seek(FrameCount where);       // bumps generation; read-ahead refills

    // -------- read-ahead thread -----------------------------------------
    // Runs until stop(). Keep the queue full toward the producer side; honours
    // generation changes by discarding stale in-flight fills.
    void run();

    // -------- real-time audio callback (GUI build) ----------------------
#if defined(MM_HAVE_JUCE_DEVICE)
    class AudioCallback final : public juce::AudioIODeviceCallback {
    public:
        explicit AudioCallback(PlaybackEngine& owner) : owner_(owner) {}
        void audioDeviceIOCallbackWithContext(
            const float* const* in, int inCh,
            float* const* out, int outCh,
            int samples, const juce::AudioIODeviceCallbackContext& ctx) override;
        void audioDeviceAboutToStart(juce::AudioIODevice*) override {}
        void audioDeviceStopped() override {}
    private:
        PlaybackEngine& owner_;
    };
    AudioCallback& callback() { return *callback_; }
#endif

    void set_active(bool on) { active_.store(on, std::memory_order_relaxed); }

private:
    BlockRing ring_;
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<bool> stop_{false};
    std::atomic<bool> active_{true};
    FillFn fill_;
    FrameRate rate_;
#if defined(MM_HAVE_JUCE_DEVICE)
    std::unique_ptr<AudioCallback> callback_;
#endif
};

} // namespace mm

#endif // MM_AUDIO_PLAYBACK_H