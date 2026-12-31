// audio_output.cpp - plays a StemPlayer through the default output device.
#include "App/audio_output.h"

#include <algorithm>
#include <cmath>

namespace mm {

juce::String AudioOutput::open(StemPlayer& player, FrameRate source_rate) {
    if (player_ == &player && !lost_.load() && devices_.getCurrentAudioDevice() != nullptr) return {};
    close();
    if (!initialised_ || devices_.getCurrentAudioDevice() == nullptr) {
        const auto err = devices_.initialiseWithDefaultDevices(0, 2);
        initialised_ = err.isEmpty();
        if (err.isNotEmpty() || devices_.getCurrentAudioDevice() == nullptr)
            return "No sound output was found. Connect speakers or headphones, then press Play again.";
    }
    player_ = &player;
    source_rate_ = static_cast<double>(source_rate);
    lost_.store(false);
    closing_.store(false);
    devices_.addAudioCallback(this);
    return {};
}

void AudioOutput::close() {
    closing_.store(true);
    devices_.removeAudioCallback(this);
    player_ = nullptr;
}

void AudioOutput::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    ratio_ = source_rate_ / device->getCurrentSampleRate();
    chunk_ = std::max(device->getCurrentBufferSizeSamples(), 512);
    held_ = 0;
    const auto room = static_cast<std::size_t>(std::ceil(chunk_ * ratio_)) + 16;
    for (auto& f : fifo_) f.assign(room, 0.0f);
    for (auto& i : interpolator_) i.reset();
    lost_.store(false);
}

void AudioOutput::audioDeviceStopped() {
    if (!closing_.load()) lost_.store(true);
}

void AudioOutput::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int channels, int n,
                                                   const juce::AudioIODeviceCallbackContext&) {
    if (std::abs(ratio_ - 1.0) < 1e-9) {
        player_->render(out, channels, n);
        return;
    }
    for (int c = 0; c < channels; ++c)
        if (out[c]) std::fill(out[c], out[c] + n, 0.0f);
    for (int done = 0; done < n;) {
        const int take = std::min(n - done, chunk_);
        const int need = static_cast<int>(std::ceil(take * ratio_)) + 2;
        if (need > held_) {
            float* dst[2] = {fifo_[0].data() + held_, fifo_[1].data() + held_};
            player_->render(dst, 2, need - held_);
            held_ = need;
        }
        int used = 0;
        for (int c = 0; c < std::min(channels, 2); ++c)
            if (out[c]) used = interpolator_[c].process(ratio_, fifo_[c].data(), out[c] + done, take);
        held_ = std::max(0, held_ - used);
        for (auto& f : fifo_) std::copy(f.begin() + used, f.begin() + used + held_, f.begin());
        done += take;
    }
}

} // namespace mm
