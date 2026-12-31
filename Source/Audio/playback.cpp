// playback.cpp - synchronized stem playback (T017).
#include "Audio/playback.h"

#include <algorithm>
#include <chrono>
#include <fstream>

namespace mm {

BlockRing::BlockRing(std::size_t capacity, std::size_t frames_per_block, std::size_t tracks)
    : cap_(capacity ? capacity : 1), pool_(cap_) {
    for (auto& b : pool_) b.samples.assign(frames_per_block * 2 * tracks, 0.0f);
}

StemPlayer::StemPlayer(std::size_t tracks, FrameCount total, ReadFn read)
    : tracks_(tracks), total_(total), read_(std::move(read)),
      ring_(kRingBlocks, kBlockFrames, tracks),
      gains_(new std::atomic<float>[tracks]),
      smoothed_(tracks, 0.0f), step_(tracks, 0.0f) {
    for (std::size_t t = 0; t < tracks_; ++t) gains_[t].store(0.0f);
    thread_ = std::thread([this] { read_ahead(); });
}

StemPlayer::~StemPlayer() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

// ---- control ---------------------------------------------------------------

void StemPlayer::start_generation(FrameCount where) {
    target_.store(std::min(where, total_), std::memory_order_relaxed);
    generation_.fetch_add(1, std::memory_order_acq_rel);
}

void StemPlayer::seek(FrameCount where) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        start_generation(where);
    }
    wake_.notify_one();
}

void StemPlayer::play() {
    if (total_ == 0) return;
    if (position() >= total_) seek(0);
    playing_.store(true, std::memory_order_release);
    wake_.notify_one();
}

void StemPlayer::pause() { playing_.store(false, std::memory_order_release); }

void StemPlayer::stop() {
    pause();
    seek(0);
}

void StemPlayer::set_loop(FrameCount begin, FrameCount end) {
    if (!valid_half_open_loop(begin, end, total_)) return;
    const FrameCount pos = position();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        loop_begin_ = begin;
        loop_end_ = end;
        loop_ = true;
        start_generation(pos >= begin && pos < end ? pos : begin);
    }
    wake_.notify_one();
}

void StemPlayer::clear_loop() {
    const FrameCount pos = position();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!loop_) return;
        loop_ = false;
        start_generation(pos);
    }
    wake_.notify_one();
}

void StemPlayer::set_gain(std::size_t track, float gain) {
    if (track < tracks_) gains_[track].store(gain, std::memory_order_relaxed);
}

bool StemPlayer::playing() const {
    return playing_.load(std::memory_order_relaxed) &&
           ended_generation_.load(std::memory_order_acquire) != generation_.load(std::memory_order_acquire);
}

FrameCount StemPlayer::position() const {
    // Until the callback has rendered the current generation, the position is
    // where that generation starts.
    if (position_generation_.load(std::memory_order_acquire) == generation_.load(std::memory_order_acquire))
        return position_.load(std::memory_order_relaxed);
    return target_.load(std::memory_order_relaxed);
}

// ---- read-ahead thread -----------------------------------------------------

void StemPlayer::read_ahead() {
    using namespace std::chrono_literals;
    std::uint64_t generation = 0;
    FrameCount cursor = 0, loop_begin = 0, loop_end = 0;
    bool loop = false, done = false;

    while (true) {
        AudioBlock* slot = nullptr;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (quit_) return;
            if (generation != generation_.load(std::memory_order_relaxed)) {
                generation = generation_.load(std::memory_order_relaxed);
                cursor = target_.load(std::memory_order_relaxed);
                loop = loop_;
                loop_begin = loop_begin_;
                loop_end = loop_end_;
                done = false;
            }
            if (!done) slot = ring_.acquire();
            if (!slot) {
                // The callback must not signal, so poll for free slots while it runs.
                const auto wait = !done && playing_.load(std::memory_order_relaxed) ? 2ms : 25ms;
                wake_.wait_for(lock, wait, [&] {
                    return quit_ || generation != generation_.load(std::memory_order_relaxed);
                });
                continue;
            }
        }

        const bool in_loop = loop && cursor < loop_end;
        const FrameCount limit = in_loop ? loop_end : total_;
        const auto n = static_cast<std::size_t>(std::min<FrameCount>(kBlockFrames, limit - cursor));
        for (std::size_t t = 0; n > 0 && t < tracks_; ++t) {
            float* dst = slot->samples.data() + t * kBlockFrames * 2;
            if (!read_(t, cursor, n, dst)) {
                std::fill(dst, dst + n * 2, 0.0f);
                read_failed_.store(true, std::memory_order_relaxed);
            }
        }
        slot->start = cursor;
        slot->frames = n;
        slot->generation = generation;
        cursor += n;
        if (in_loop && cursor == loop_end) cursor = loop_begin;
        slot->last = done = !in_loop && cursor >= total_;
        ring_.publish();
        if (done) finished_generation_.store(generation, std::memory_order_release);
    }
}

// ---- audio callback --------------------------------------------------------

void StemPlayer::render(float* const* out, int channels, int n) noexcept {
    for (int c = 0; c < channels; ++c)
        if (out[c]) std::fill(out[c], out[c] + n, 0.0f);
    if (n <= 0) return;

    const std::uint64_t generation = generation_.load(std::memory_order_acquire);
    if (generation != current_generation_) {
        current_generation_ = generation;
        offset_ = 0;
        primed_ = false;
    }
    AudioBlock* block = ring_.acquire_consumer();
    while (block && block->generation != generation) {
        ring_.release_consumer();
        block = ring_.acquire_consumer();
    }

    const bool want = playing_.load(std::memory_order_acquire) &&
                      ended_generation_.load(std::memory_order_relaxed) != generation;
    if (!want && master_ == 0.0f) return;

    if (!primed_) {
        primed_ = ring_.readable() >= kPrimeBlocks ||
                  finished_generation_.load(std::memory_order_acquire) == generation;
        buffering_.store(!primed_, std::memory_order_relaxed);
        if (!primed_) { // hold the clock and stay silent as a group
            master_ = 0.0f;
            return;
        }
    }

    // Ramp every level across the buffer, so that no control change clicks.
    const float inv = 1.0f / static_cast<float>(n);
    for (std::size_t t = 0; t < tracks_; ++t)
        step_[t] = (gains_[t].load(std::memory_order_relaxed) - smoothed_[t]) * inv;
    const float master_step = ((want ? 1.0f : 0.0f) - master_) * inv;

    int done = 0;
    while (done < n) {
        block = ring_.acquire_consumer();
        if (!block || block->generation != generation) { // underrun
            primed_ = false;
            buffering_.store(true, std::memory_order_relaxed);
            break;
        }
        const int take = static_cast<int>(std::min<FrameCount>(static_cast<FrameCount>(n - done),
                                                               block->frames - offset_));
        for (std::size_t t = 0; t < tracks_; ++t) {
            const float* src = block->samples.data() + (t * kBlockFrames + offset_) * 2;
            const float from = smoothed_[t], step = step_[t];
            if (from == 0.0f && step == 0.0f) continue;
            for (int i = 0; i < take; ++i) {
                const float at = static_cast<float>(done + i + 1);
                const float g = (from + step * at) * (master_ + master_step * at);
                if (channels == 1) {
                    if (out[0]) out[0][done + i] += 0.5f * g * (src[2 * i] + src[2 * i + 1]);
                } else {
                    if (out[0]) out[0][done + i] += g * src[2 * i];
                    if (out[1]) out[1][done + i] += g * src[2 * i + 1];
                }
            }
        }
        done += take;
        offset_ += static_cast<std::size_t>(take);
        position_.store(block->start + offset_, std::memory_order_relaxed);
        position_generation_.store(generation, std::memory_order_release);
        if (offset_ >= block->frames) {
            const bool last = block->last;
            offset_ = 0;
            ring_.release_consumer();
            if (last) {
                ended_generation_.store(generation, std::memory_order_release);
                break;
            }
        }
    }

    for (std::size_t t = 0; t < tracks_; ++t) smoothed_[t] = gains_[t].load(std::memory_order_relaxed);
    master_ = want && done == n ? 1.0f : 0.0f;
}

// ---- file source -----------------------------------------------------------

StemPlayer::ReadFn read_f32_files(const std::vector<std::filesystem::path>& files) {
    auto streams = std::make_shared<std::vector<std::ifstream>>();
    for (auto& f : files) streams->emplace_back(f, std::ios::binary);
    return [streams](std::size_t track, FrameCount start, std::size_t n, float* out) {
        auto& in = (*streams)[track];
        in.clear();
        in.seekg(static_cast<std::streamoff>(start * 2 * sizeof(float)));
        in.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(n * 2 * sizeof(float)));
        return static_cast<bool>(in);
    };
}

} // namespace mm
