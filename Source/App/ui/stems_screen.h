// stems_screen.h - audition, mixer and export (FR-009..FR-011, desktop.md).
#ifndef MM_APP_UI_STEMS_SCREEN_H
#define MM_APP_UI_STEMS_SCREEN_H

#include "App/app_controller.h"
#include "App/audio_output.h"
#include "App/ui/widgets.h"
#include "Audio/playback.h"

namespace mm::ui {

// Stacked waveforms with one playhead. Click seeks, drag selects a loop.
class WaveView final : public juce::Component {
public:
    void set_result(std::shared_ptr<const StemResult> r);
    void set_audible(std::size_t part, bool audible);
    void set_position(FrameCount p);
    void set_loop(FrameCount b, FrameCount e, bool on);

    std::function<void(FrameCount)> on_seek;
    std::function<void(FrameCount, FrameCount)> on_loop;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    float x_of(FrameCount f) const;
    FrameCount frame_at(float x) const;
    juce::Rectangle<float> waves() const { return getLocalBounds().toFloat().reduced(0.0f, 4.0f); }

    std::shared_ptr<const StemResult> result_;
    std::vector<juce::Path> paths_;
    std::vector<bool> audible_;
    FrameCount position_ = 0, loop_begin_ = 0, loop_end_ = 0;
    bool loop_ = false, dragging_ = false;
    float down_x_ = 0.0f;
};

class StemsScreen final : public juce::Component, private juce::Timer {
public:
    explicit StemsScreen(AppController& c);
    ~StemsScreen() override;

    // Show a finished separation. Keeps playback and mixer when it is unchanged.
    void set_result(std::shared_ptr<const StemResult> r);
    void set_folder(const juce::String& folder, const juce::String& default_folder);
    void set_exporting(bool busy);
    void set_export_error(const juce::String& message);
    void pause();

    std::function<void()> on_change_split, on_new_recording, on_cancel_export;
    std::function<void(const juce::String&)> on_folder;
    std::function<void(OutputKind, std::vector<std::string>)> on_export;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    class Channel;
    void timerCallback() override;
    void toggle_play();
    void apply_mix();       // mixer -> controller, player and captions
    void refresh_transport();
    void refresh_export();
    void settings_changed();
    std::vector<std::string> chosen_labels() const;

    AppController& ctrl_;
    std::shared_ptr<const StemResult> result_;
    AudioOutput output_;                 // stops before the player goes away
    std::unique_ptr<StemPlayer> player_;
    juce::String audio_problem_;

    TextBlock name_, info_;
    PillButton change_, new_;
    WaveView waves_;
    PillButton play_, stop_;
    TextBlock time_;
    PillButton loop_;
    TextBlock transport_note_;
    TextBlock listen_label_;
    Segmented listen_;
    FrameCount loop_begin_ = 0, loop_end_ = 0;
    bool loop_on_ = false;

    juce::OwnedArray<Channel> channels_;

    TextBlock export_title_;
    juce::OwnedArray<CheckBox> choices_;
    TextBlock format_label_, depth_label_, rate_label_;
    juce::ComboBox format_, depth_, rate_;
    FolderButton folder_;
    TextBlock export_error_;
    PillButton export_stems_, export_mix_;
    TextBlock stems_caption_, mix_caption_;
    juce::Rectangle<int> export_area_;
    bool exporting_ = false, cancelling_ = false;
};

} // namespace mm::ui

#endif // MM_APP_UI_STEMS_SCREEN_H
