// widgets.h - controls in the Muck monster look.
#ifndef MM_APP_UI_WIDGETS_H
#define MM_APP_UI_WIDGETS_H

#include "App/ui/look.h"

#include <functional>

namespace mm::ui {

// Wrapped text with a CSS-like line height. Read by screen readers.
class TextBlock final : public juce::Component, public juce::SettableTooltipClient {
public:
    TextBlock(juce::Font font, juce::Colour colour, float line_height = 1.25f);

    void set_text(const juce::String& t);
    const juce::String& text() const { return text_; }
    void set_colour(juce::Colour c);
    void set_font(juce::Font f);
    void set_max_lines(int n) { max_lines_ = n; }
    void set_justification(juce::Justification j) { just_ = j; }
    void set_icon(Icon i) { icon_ = i; } // drawn before the first line

    int height_for(int width) const;
    int text_width() const; // on one line, without the icon

    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::StringArray wrap(float width) const;
    float line_px() const;
    float indent() const;

    juce::Font font_;
    juce::Colour colour_;
    float line_height_;
    int max_lines_ = 0;
    Icon icon_ = Icon::none;
    juce::Justification just_ = juce::Justification::left;
    juce::String text_;
};

// Pill button. Toggled on, it turns light. Shows a ring for keyboard focus.
class PillButton : public juce::Button {
public:
    enum class Kind { primary, secondary, outline, light };
    PillButton(const juce::String& text, Kind kind, float font_px = 16.0f);

    void set_kind(Kind k) { kind_ = k; repaint(); }
    void set_icon(Icon i, float px) { icon_ = i; icon_px_ = px; repaint(); }
    int ideal_width(int padding) const;

    void paintButton(juce::Graphics&, bool over, bool down) override;

private:
    Kind kind_;
    float font_px_;
    Icon icon_ = Icon::none;
    float icon_px_ = 14.0f;
};

// Two or more joined pills of which one is on.
class Segmented final : public juce::Component {
public:
    Segmented(const juce::StringArray& names, const juce::String& group_name);
    void select(int index);
    int selected() const { return selected_; }
    void set_name(int index, const juce::String& name);
    std::function<void(int)> on_change;
    void resized() override;

private:
    juce::OwnedArray<PillButton> buttons_;
    int selected_ = 0;
};

class CheckBox final : public juce::ToggleButton {
public:
    CheckBox(const juce::String& text, float font_px, juce::Colour colour = col::slime);
    void paintButton(juce::Graphics&, bool over, bool down) override;

private:
    float font_px_;
    juce::Colour colour_;
};

// Field-shaped button that offers the default folder or a folder picker.
class FolderButton final : public juce::Button {
public:
    explicit FolderButton(const juce::String& prefix);
    void set_folder(const juce::String& folder, const juce::String& default_folder);
    const juce::String& folder() const { return folder_; }
    std::function<void(const juce::String&)> on_change;
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void clicked() override;

private:
    juce::String prefix_, folder_, default_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

class ProgressBar final : public juce::Component {
public:
    void set_percent(int p);
    void paint(juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int percent_ = 0;
};

// Vertical gain fader, +6 dB to silence, with 0 dB at a quarter from the top.
class Fader final : public juce::Slider {
public:
    static constexpr double kSilence = -60.0;
    Fader(const juce::String& part, juce::Colour colour);
    void set_audible(bool a) { audible_ = a; repaint(); }
    float gain() const;                // linear, 0 at the bottom
    static juce::String text(double db);
    void paint(juce::Graphics&) override;

private:
    juce::Colour colour_;
    bool audible_ = true;
};

// Cream ring that marks keyboard focus.
void draw_focus_ring(juce::Graphics& g, juce::Rectangle<float> r, float radius);

} // namespace mm::ui

#endif // MM_APP_UI_WIDGETS_H
