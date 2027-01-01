// playback.h - synchronized stem playback (T017; research.md §5,
// contracts/desktop.md Audition).
//
// One read-ahead thread reads aligned blocks that hold every track and hands
// them through a single-producer, single-consumer ring. render() runs on the
// audio callback: it only consumes prepared blocks and applies gains, with no
// locks, allocation or I/O. A seek or loop change starts a new generation, and
// blocks of older generations are dropped. All tracks share one clock.
#ifndef MM_AUDIO_PLAYBACK_H
#define MM_AUDIO_PLAYBACK_H

#include "Protocol/frames.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace mm {

// Preallocated block: every track's interleaved stereo frames, track after track.
struct AudioBlock {
    std::vector<float> samples;   // capacity fixed at construction
    FrameCount start = 0;         // timeline position of the first frame
    FrameCount frames = 0;        // valid frames in this block
    std::uint64_t generation = 0; // seek generation that produced it
    bool last = false;            // the recording ends with this block
};

// Single-producer / single-consumer ring of preallocated blocks. Lock-free.
class BlockRing {
public:
    BlockRing(std::size_t capacity, std::size_t frames_per_block, std::size_t tracks = 1);

    // Producer. Returns nullptr when full.
    AudioBlock* acquire() noexcept {
        std::size_t h = head_.load(std::memory_order_relaxed);
        if ((h + 1) % cap_ == tail_.load(std::memory_order_acquire)) return nullptr;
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
    // Consumer. Number of blocks ready to read.
    std::size_t readable() const noexcept {
        std::size_t t = tail_.load(std::memory_order_relaxed);
        return (head_.load(std::memory_order_acquire) + cap_ - t) % cap_;
    }

private:
    std::size_t cap_;
    std::vector<AudioBlock> pool_;
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
};

class StemPlayer {
public:
    // Fills `n` interleaved stereo frames of `track` from `start`. Called on the
    // read-ahead thread only. Returns false on a read error.
    using ReadFn = std::function<bool(std::size_t track, FrameCount start, std::size_t n, float* out)>;

    static constexpr std::size_t kBlockFrames = 512;
    static constexpr std::size_t kRingBlocks = 48;
    static constexpr std::size_t kPrimeBlocks = 4; // needed to start or resume

    StemPlayer(std::size_t tracks, FrameCount total, ReadFn read);
    ~StemPlayer();
    StemPlayer(const StemPlayer&) = delete;
    StemPlayer& operator=(const StemPlayer&) = delete;

    // ---- control (message thread) ------------------------------------------
    void play();               // resumes; from the start when the end was reached
    void pause();              // holds the position
    void stop();               // pauses and returns to zero
    void seek(FrameCount where);
    // Half-open [begin, end). Keeps the position when it is inside the loop,
    // otherwise moves it to the loop start. An invalid range is ignored.
    void set_loop(FrameCount begin, FrameCount end);
    void clear_loop();
    void set_gain(std::size_t track, float gain);

    bool playing() const;
    bool buffering() const { return playing() && buffering_.load(std::memory_order_relaxed); }
    bool read_failed() const { return read_failed_.load(std::memory_order_relaxed); }
    FrameCount position() const;
    FrameCount total() const { return total_; }

    // ---- audio callback ----------------------------------------------------
    // Writes `n` frames to one or two channels (others are silenced).
    void render(float* const* out, int channels, int n) noexcept;

private:
    void start_generation(FrameCount where); // mutex_ held
    void read_ahead();

    const std::size_t tracks_;
    const FrameCount total_;
    const ReadFn read_;
    BlockRing ring_;

    // Message thread -> read-ahead thread.
    std::mutex mutex_;
    std::condition_variable wake_;
    bool quit_ = false;
    FrameCount loop_begin_ = 0, loop_end_ = 0;
    bool loop_ = false;

    std::atomic<std::uint64_t> generation_{1};
    std::atomic<FrameCount> target_{0};               // start of the generation
    std::atomic<std::uint64_t> finished_generation_{0}; // last block was queued
    std::atomic<std::uint64_t> ended_generation_{0};    // last block was heard
    std::atomic<bool> playing_{false};
    std::atomic<bool> buffering_{false};
    std::atomic<bool> read_failed_{false};
    std::atomic<FrameCount> position_{0};
    std::atomic<std::uint64_t> position_generation_{0};
    std::unique_ptr<std::atomic<float>[]> gains_;

    // Audio callback only.
    std::uint64_t current_generation_ = 0;
    std::size_t offset_ = 0; // frames already used of the front block
    bool primed_ = false;
    float master_ = 0.0f;    // fades play and pause
    std::vector<float> smoothed_, step_;

    std::thread thread_;
};

// ReadFn over headerless interleaved stereo f32 files, one per track.
StemPlayer::ReadFn read_f32_files(const std::vector<std::filesystem::path>& files);

} // namespace mm

#endif // MM_AUDIO_PLAYBACK_H
