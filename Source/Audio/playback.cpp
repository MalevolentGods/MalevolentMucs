// playback.cpp - synchronized playback engine (T017).
#include "Audio/playback.h"

#include <thread>

namespace mm {

BlockRing::BlockRing(std::size_t capacity, std::size_t frames_per_block)
    : cap_(capacity ? capacity : 1),
      pool_(cap_) {
    for (auto& b : pool_) b.samples.assign(frames_per_block * 2, 0.0f);
}

PlaybackEngine::PlaybackEngine(std::size_t queue_capacity, std::size_t frames_per_block,
                               FrameRate rate, FillFn fill)
    : ring_(queue_capacity, frames_per_block),
      fill_(std::move(fill)), rate_(rate) {
#if defined(MM_HAVE_JUCE_DEVICE)
    callback_.reset(new AudioCallback(*this));
#endif
}

PlaybackEngine::~PlaybackEngine() {
    stop_.store(true, std::memory_order_relaxed);
}

void PlaybackEngine::request_seek(FrameCount) {
    // A seek invalidates all prior generations: bump the generation so the
    // read-ahead thread refills aligned blocks and the callback discards stale.
    generation_.fetch_add(1, std::memory_order_acq_rel);
}

void PlaybackEngine::run() {
    while (!stop_.load(std::memory_order_relaxed)) {
        // Fill as many free slots as we can with the CURRENT generation.
        auto gen = generation_.load(std::memory_order_acquire);
        // Top up the ring toward full.
        for (int attempt = 0; attempt < 8; ++attempt) { // bounded work per loop
            AudioBlock* slot = ring_.acquire();
            if (!slot) break; // ring full
            bool ok = false;
            if (fill_) ok = fill_(gen, *slot);
            // Discard stale blocks: if the generation changed mid-fill, the host
            // blocker will refill on the next request_seek; we honour any newer
            // generation by leaving the slot empty (frames=0) for this round.
            if (!ok) { slot->frames = 0; }
            ring_.publish();
        }
        std::this_thread::yield();
    }
}

#if defined(MM_HAVE_JUCE_DEVICE)
void PlaybackEngine::AudioCallback::audioDeviceIOCallbackWithContext(
    const float* const*, int, float* const* out, int outCh, int samples,
    const juce::AudioIODeviceCallbackContext&) {
    if (!owner_.active_.load(std::memory_order_relaxed) || samples <= 0) {
        // Zero the output buffers (real-time safe: no locks/alloc).
        for (int c = 0; c < outCh; ++c)
            if (out[c]) std::fill(out[c], out[c] + samples, 0.0f);
        return;
    }
    AudioBlock* blk = owner_.ring_.acquire_consumer();
    int written = 0;
    if (blk && blk->frames > 0) {
        // Copy up to `samples` frames (2 channels assumed; clamp to available).
        FrameCount avail = blk->frames;
        FrameCount take = avail < (FrameCount)samples ? avail : (FrameCount)samples;
        for (int i = 0; i < (int)take; ++i) {
            for (int c = 0; c < outCh && c < 2; ++c)
                if (out[c]) out[c][i] = blk->samples[2 * i + c];
        }
        written = (int)take;
        owner_.ring_.release_consumer();
    }
    // Zero any remainder (no allocation, no locks).
    for (int c = 0; c < outCh; ++c)
        if (out[c]) std::fill(out[c] + written, out[c] + samples, 0.0f);
}
#endif

} // namespace mm