// audio_output.h - plays a StemPlayer through the default output device.
#ifndef MM_APP_AUDIO_OUTPUT_H
#define MM_APP_AUDIO_OUTPUT_H

#include "Audio/playback.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <vector>

namespace mm {

// The device keeps its own sample rate; audio is converted in the callback with
// preallocated state. The callback takes no locks, allocates nothing and does
// no I/O.
class AudioOutput final : private juce::AudioIODeviceCallback {
public:
    ~AudioOutput() override { close(); }

    // Opens the device on first use. Returns "" or why nothing can be heard.
    juce::String open(StemPlayer& player, FrameRate source_rate);
    // Waits for a running callback; the player may be destroyed afterwards.
    void close();
    // Set when the device disappears during playback.
    bool lost() const { return lost_.load(std::memory_order_relaxed); }

private:
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int channels, int n,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    juce::AudioDeviceManager devices_;
    bool initialised_ = false;
    StemPlayer* player_ = nullptr;
    double source_rate_ = 0.0;
    std::atomic<bool> lost_{false};
    std::atomic<bool> closing_{false};

    // Callback only (prepared before the device starts).
    double ratio_ = 1.0; // source frames per device frame
    int chunk_ = 0;
    int held_ = 0;       // converted-input frames waiting in fifo_
    std::vector<float> fifo_[2];
    juce::WindowedSincInterpolator interpolator_[2];
};

} // namespace mm

#endif // MM_APP_AUDIO_OUTPUT_H
