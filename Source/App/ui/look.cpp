// look.cpp - Muck monster palette, fonts, icons and LookAndFeel.
#include "App/ui/look.h"

#include "MucsAssets.h"

namespace mm::ui {
namespace {

juce::Font make_font(const juce::Typeface::Ptr& face, float px) {
    return juce::Font(juce::FontOptions(face).withPointHeight(px));
}
#define MM_FACE(name)                                                                         \
    static const juce::Typeface::Ptr face =                                                   \
        juce::Typeface::createSystemTypefaceFor(MucsAssets::name, MucsAssets::name##Size)

} // namespace

juce::Font display_font(float px) { MM_FACE(DelaGothicOneRegular_ttf); return make_font(face, px); }
juce::Font body_font(float px)    { MM_FACE(FamiljenGroteskRegular_ttf); return make_font(face, px); }
juce::Font semi_font(float px)    { MM_FACE(FamiljenGroteskSemiBold_ttf); return make_font(face, px); }
juce::Font bold_font(float px)    { MM_FACE(FamiljenGroteskBold_ttf); return make_font(face, px); }

juce::String u8(const char* s) { return juce::String::fromUTF8(s); }
juce::String u8(const std::string& s) { return juce::String::fromUTF8(s.data(), static_cast<int>(s.size())); }

juce::Colour part_colour(const std::string& label) {
    if (label == "vocals") return col::slime;
    if (label == "drums") return col::coral;
    if (label == "bass") return col::amber;
    if (label == "guitar") return col::sky;
    if (label == "piano") return col::mint;
    if (label == "mix") return col::cream;
    return col::lilac; // other, accompaniment
}

void draw_icon(juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour) {
    const char* d = "";
    bool filled = false;
    switch (icon) {
        case Icon::none:     return;
        case Icon::check:    d = "M5 12l5 5 9-10"; break;
        case Icon::chevron:  d = "M6 9l6 6 6-6"; break;
        case Icon::download: d = "M12 4v12M7 11l5 5 5-5M5 20h14"; break;
        case Icon::warning:  d = "M12 8v5M12 17h.01M12 3l9.5 17h-19z"; break;
        case Icon::play:     d = "M8 5l11 7-11 7z"; filled = true; break;
        case Icon::pause:    d = "M8 5v14M16 5v14"; break;
        case Icon::stop:     d = "M6 6h12v12H6z"; filled = true; break;
        case Icon::loop:     d = "M17 2l4 4-4 4M3 11V9a3 3 0 0 1 3-3h15M7 22l-4-4 4-4M21 13v2a3 3 0 0 1-3 3H3"; break;
    }
    const auto path = juce::Drawable::parseSVGPath(d);
    const auto t = juce::AffineTransform::scale(area.getWidth() / 24.0f, area.getHeight() / 24.0f)
                       .translated(area.getX(), area.getY());
    g.setColour(colour);
    if (filled) g.fillPath(path, t);
    g.strokePath(path, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), t);
}

juce::String short_path(const juce::String& path) {
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
    if (path == home) return "~";
    return path.startsWith(home + juce::File::getSeparatorString()) ? "~" + path.substring(home.length()) : path;
}

// ---- LookAndFeel -------------------------------------------------------------

Look::Look() {
    setColour(juce::ResizableWindow::backgroundColourId, col::ink);
    setColour(juce::ComboBox::textColourId, col::cream);
    setColour(juce::Label::textColourId, col::cream);
    setColour(juce::PopupMenu::backgroundColourId, col::panel);
    setColour(juce::PopupMenu::textColourId, col::cream);
    setColour(juce::TextEditor::textColourId, col::cream);
    setColour(juce::TextEditor::backgroundColourId, col::panel);
    setColour(juce::TextEditor::highlightColourId, col::line);
    setColour(juce::ScrollBar::thumbColourId, col::mute);
    setColour(juce::CaretComponent::caretColourId, col::cream);
    setColour(juce::TooltipWindow::backgroundColourId, col::panel);
    setColour(juce::TooltipWindow::textColourId, col::cream);
    setColour(juce::TooltipWindow::outlineColourId, col::line);
}

juce::Typeface::Ptr Look::getTypefaceForFont(const juce::Font& f) {
    // Text we do not style ourselves (tooltips, menus) still uses the app font.
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return body_font(16.0f).getTypefacePtr();
    return LookAndFeel_V4::getTypefaceForFont(f);
}

void Look::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    const float a = box.isEnabled() ? 1.0f : 0.45f;
    auto r = juce::Rectangle<int>(w, h).toFloat().reduced(1.0f);
    g.setColour(col::ink);
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour((box.hasKeyboardFocus(true) ? col::cream : col::line).withMultipliedAlpha(a));
    g.drawRoundedRectangle(r, 10.0f, 2.0f);
    draw_icon(g, Icon::chevron, {static_cast<float>(w) - 26.0f, static_cast<float>(h) / 2 - 7.0f, 14.0f, 14.0f},
              col::cream.withMultipliedAlpha(a));
}

juce::Font Look::getComboBoxFont(juce::ComboBox&) { return body_font(14.0f); }

void Look::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBorderSize({0, 0, 0, 0});
    label.setBounds(12, 1, box.getWidth() - 40, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
    label.setMinimumHorizontalScale(1.0f);
}

juce::Font Look::getPopupMenuFont() { return body_font(15.0f); }

void Look::drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&) {
    g.fillAll(col::panel);
    g.setColour(col::line);
    g.drawRect(0, 0, w, h, 2);
}

void Look::getIdealPopupMenuItemSizeWithOptions(const juce::String& text, bool separator, int, int& w, int& h,
                                                const juce::PopupMenu::Options&) {
    h = separator ? 10 : 32;
    w = separator ? 50 : juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + 52;
}

void Look::drawPopupMenuItemWithOptions(juce::Graphics& g, const juce::Rectangle<int>& area, bool highlighted,
                                        const juce::PopupMenu::Item& item, const juce::PopupMenu::Options&) {
    auto r = area.toFloat().reduced(6.0f, 0.0f);
    if (item.isSeparator) {
        g.setColour(col::line);
        g.fillRect(r.withSizeKeepingCentre(r.getWidth(), 2.0f));
        return;
    }
    if (highlighted && item.isEnabled) {
        g.setColour(col::line);
        g.fillRoundedRectangle(r, 8.0f);
    }
    const auto c = item.isEnabled ? col::cream : col::mute.withAlpha(0.6f);
    if (item.isTicked) draw_icon(g, Icon::check, {r.getX() + 8, r.getCentreY() - 7, 14, 14}, col::slime);
    g.setColour(c);
    g.setFont(getPopupMenuFont());
    g.drawText(item.text, r.withTrimmedLeft(30.0f), juce::Justification::centredLeft, true);
}

void Look::fillTextEditorBackground(juce::Graphics& g, int w, int h, juce::TextEditor&) {
    g.setColour(col::panel);
    g.fillRoundedRectangle(juce::Rectangle<int>(w, h).toFloat().reduced(1.0f), 19.0f);
}

void Look::drawTextEditorOutline(juce::Graphics& g, int w, int h, juce::TextEditor& t) {
    g.setColour(t.hasKeyboardFocus(true) ? col::cream : col::line);
    g.drawRoundedRectangle(juce::Rectangle<int>(w, h).toFloat().reduced(1.0f), 19.0f, 2.0f);
}

} // namespace mm::ui
