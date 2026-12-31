// look.h - Muck monster palette, fonts, icons and LookAndFeel.
#ifndef MM_APP_UI_LOOK_H
#define MM_APP_UI_LOOK_H

#include <juce_gui_basics/juce_gui_basics.h>

#include <string>

namespace mm::ui {

namespace col {
inline const juce::Colour ink{0xff1d1022};   // window
inline const juce::Colour panel{0xff2b1932};
inline const juce::Colour line{0xff4a3154};
inline const juce::Colour cream{0xfff6eef5}; // text
inline const juce::Colour mute{0xffc3aecb};  // secondary text
inline const juce::Colour alert{0xffff9dae};
inline const juce::Colour slime{0xffb9f03e};
inline const juce::Colour coral{0xffff7d93};
inline const juce::Colour amber{0xffffb04a};
inline const juce::Colour lilac{0xffb9a2ff};
inline const juce::Colour sky{0xff62c8ff};
inline const juce::Colour mint{0xff45dcb4};
} // namespace col

juce::Colour part_colour(const std::string& label);

// UTF-8 literal or std::string -> juce::String
juce::String u8(const char* s);
juce::String u8(const std::string& s);

// Fonts at a CSS pixel size.
juce::Font display_font(float px); // Dela Gothic One
juce::Font body_font(float px);    // Familjen Grotesk
juce::Font semi_font(float px);
juce::Font bold_font(float px);

enum class Icon { none, check, chevron, download, warning, play, pause, stop, loop };
// Draws a 24-unit icon scaled into `area`.
void draw_icon(juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour);

// "~/Music/Stems" for a path inside the home folder.
juce::String short_path(const juce::String& path);

class Look final : public juce::LookAndFeel_V4 {
public:
    Look();
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font& f) override;

    void drawComboBox(juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackgroundWithOptions(juce::Graphics&, int w, int h, const juce::PopupMenu::Options&) override;
    void drawPopupMenuItemWithOptions(juce::Graphics&, const juce::Rectangle<int>&, bool highlighted,
                                      const juce::PopupMenu::Item&, const juce::PopupMenu::Options&) override;
    void getIdealPopupMenuItemSizeWithOptions(const juce::String& text, bool separator, int standard_height,
                                              int& w, int& h, const juce::PopupMenu::Options&) override;
    int getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&) override { return 6; }

    void fillTextEditorBackground(juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int w, int h, juce::TextEditor&) override;
};

} // namespace mm::ui

#endif // MM_APP_UI_LOOK_H
