// about_screen.h - version, source offer and the licences in the app (FR-015).
#ifndef MM_APP_UI_ABOUT_SCREEN_H
#define MM_APP_UI_ABOUT_SCREEN_H

#include "App/ui/widgets.h"

namespace mm::ui {

class AboutScreen final : public juce::Component {
public:
    AboutScreen();
    std::function<void()> on_back;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    TextBlock heading_, terms_, source_, downloads_, pick_label_;
    PillButton back_;
    juce::ComboBox pick_;
    juce::TextEditor text_;
    juce::StringArray licences_; // in the order of pick_
};

} // namespace mm::ui

#endif // MM_APP_UI_ABOUT_SCREEN_H
