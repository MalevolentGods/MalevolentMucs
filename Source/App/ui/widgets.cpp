// widgets.cpp - controls in the Muck monster look.
#include "App/ui/widgets.h"

#include <cmath>

namespace mm::ui {
namespace {
float width_of(const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }
} // namespace

void draw_focus_ring(juce::Graphics& g, juce::Rectangle<float> r, float radius) {
    g.setColour(col::ink);
    g.drawRoundedRectangle(r.reduced(3.5f), juce::jmax(0.0f, radius - 3.5f), 3.0f);
    g.setColour(col::cream);
    g.drawRoundedRectangle(r.reduced(1.25f), radius - 1.25f, 2.5f);
}

// ---- TextBlock ---------------------------------------------------------------

TextBlock::TextBlock(juce::Font font, juce::Colour colour, float line_height)
    : font_(std::move(font)), colour_(colour), line_height_(line_height) {
    setInterceptsMouseClicks(false, false);
    setPaintingIsUnclipped(true); // descenders reach below tight line heights
}

void TextBlock::set_text(const juce::String& t) {
    if (t == text_) return;
    text_ = t;
    setTitle(t);
    if (auto* h = getAccessibilityHandler()) h->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    repaint();
}
void TextBlock::set_colour(juce::Colour c) { colour_ = c; repaint(); }
void TextBlock::set_font(juce::Font f) { font_ = std::move(f); repaint(); }

std::unique_ptr<juce::AccessibilityHandler> TextBlock::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

float TextBlock::line_px() const { return font_.getHeightInPoints() * line_height_; }
float TextBlock::indent() const { return icon_ == Icon::none ? 0.0f : font_.getHeightInPoints() * 1.86f; }

juce::StringArray TextBlock::wrap(float width) const {
    juce::StringArray lines;
    juce::String line;
    auto words = juce::StringArray::fromTokens(text_, " ", "");
    for (int i = 0; i < words.size(); ++i) {
        auto word = words[i];
        const auto joined = line.isEmpty() ? word : line + " " + word;
        if (width_of(font_, joined) <= width) { line = joined; continue; }
        if (line.isNotEmpty()) lines.add(line);
        // A single word wider than the block breaks between characters.
        while (width_of(font_, word) > width && word.length() > 1) {
            int n = word.length() - 1;
            while (n > 1 && width_of(font_, word.substring(0, n)) > width) --n;
            lines.add(word.substring(0, n));
            word = word.substring(n);
        }
        line = word;
    }
    lines.add(line);
    if (max_lines_ > 0 && lines.size() > max_lines_) {
        auto last = lines[max_lines_ - 1];
        lines.removeRange(max_lines_ - 1, lines.size());
        const auto dots = u8("…");
        while (last.isNotEmpty() && width_of(font_, last + dots) > width) last = last.dropLastCharacters(1);
        lines.add(last.trimEnd() + dots);
    }
    return lines;
}

int TextBlock::height_for(int width) const {
    if (text_.isEmpty()) return 0;
    return static_cast<int>(std::lround(static_cast<float>(wrap(static_cast<float>(width) - indent()).size()) * line_px()));
}

int TextBlock::text_width() const { return static_cast<int>(std::ceil(width_of(font_, text_))); }

void TextBlock::paint(juce::Graphics& g) {
    if (text_.isEmpty()) return;
    const float w = static_cast<float>(getWidth()) - indent();
    const auto lines = wrap(w);
    g.setColour(colour_);
    float y = (line_px() - font_.getHeight()) / 2 + font_.getAscent();
    if (icon_ != Icon::none) {
        const float s = font_.getHeightInPoints() * 1.29f;
        draw_icon(g, icon_, {0.0f, (line_px() - s) / 2, s, s}, colour_);
    }
    for (auto& l : lines) {
        float x = indent();
        if (just_.testFlags(juce::Justification::horizontallyCentred)) x += (w - width_of(font_, l)) / 2;
        else if (just_.testFlags(juce::Justification::right)) x += w - width_of(font_, l);
        juce::GlyphArrangement ga;
        ga.addLineOfText(font_, l, x, y);
        ga.draw(g);
        y += line_px();
    }
}

// ---- PillButton --------------------------------------------------------------

PillButton::PillButton(const juce::String& text, Kind kind, float font_px)
    : Button(text), kind_(kind), font_px_(font_px) {
    setButtonText(text);
    setMouseClickGrabsKeyboardFocus(false);
}

int PillButton::ideal_width(int padding) const {
    const float icon = icon_ == Icon::none ? 0.0f : icon_px_ + 8.0f;
    return static_cast<int>(std::ceil(width_of(bold_font(font_px_), getButtonText()) + icon)) + 2 * padding;
}

void PillButton::paintButton(juce::Graphics& g, bool over, bool down) {
    const Kind kind = getToggleState() ? Kind::light : kind_;
    const auto r = getLocalBounds().toFloat();
    const float radius = juce::jmin(r.getWidth(), r.getHeight()) / 2;
    juce::Colour fill, edge, ink = col::cream;
    switch (kind) {
        case Kind::primary:   fill = edge = col::slime; ink = col::ink; break;
        case Kind::light:     fill = edge = col::cream; ink = col::ink; break;
        case Kind::outline:   fill = col::panel; edge = col::cream; break;
        case Kind::secondary: fill = col::panel; edge = col::line; break;
    }
    if (isEnabled() && down) fill = fill.darker(0.15f);
    else if (isEnabled() && over) fill = fill.brighter(kind == Kind::secondary || kind == Kind::outline ? 0.12f : 0.3f);
    if (!isEnabled()) {
        // Clearly inactive, while the label stays readable.
        fill = kind == Kind::primary ? col::line : fill;
        edge = kind == Kind::primary ? col::line : col::line.withAlpha(0.7f);
        ink = col::mute.withAlpha(0.8f);
    }
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(edge);
    g.drawRoundedRectangle(r.reduced(1.0f), radius - 1.0f, 2.0f);
    if (hasKeyboardFocus(true)) draw_focus_ring(g, r, radius);

    const auto text = getButtonText();
    const auto font = kind == Kind::primary || kind == Kind::light ? bold_font(font_px_) : semi_font(font_px_);
    const float tw = icon_ != Icon::none && getWidth() == getHeight() ? 0.0f : width_of(font, text);
    const float gap = tw > 0 ? 8.0f : 0.0f;
    const float iw = icon_ == Icon::none ? 0.0f : icon_px_ + gap;
    float x = r.getCentreX() - (tw + iw) / 2;
    if (icon_ != Icon::none) draw_icon(g, icon_, {x, r.getCentreY() - icon_px_ / 2, icon_px_, icon_px_}, ink);
    if (tw > 0) {
        g.setColour(ink);
        g.setFont(font);
        const float inset = 10.0f;
        g.drawText(text, r.withLeft(juce::jmax(inset, x + iw)).withRight(r.getWidth() - inset + 4.0f),
                   tw + iw > r.getWidth() - 2 * inset ? juce::Justification::centred : juce::Justification::centredLeft, true);
    }
}

// ---- Segmented ---------------------------------------------------------------

Segmented::Segmented(const juce::StringArray& names, const juce::String& group_name) {
    setTitle(group_name);
    setFocusContainerType(FocusContainerType::focusContainer);
    for (int i = 0; i < names.size(); ++i) {
        auto* b = buttons_.add(new PillButton(names[i], PillButton::Kind::secondary));
        b->setToggleState(i == 0, juce::dontSendNotification);
        b->onClick = [this, i] {
            if (i == selected_) return;
            select(i);
            if (on_change) on_change(i);
        };
        addAndMakeVisible(b);
        set_name(i, names[i]);
    }
}

void Segmented::set_name(int index, const juce::String& name) {
    buttons_[index]->setButtonText(name);
    buttons_[index]->setTitle(getTitle() + ": " + name);
}

void Segmented::select(int index) {
    selected_ = index;
    for (int i = 0; i < buttons_.size(); ++i) buttons_[i]->setToggleState(i == index, juce::dontSendNotification);
}

void Segmented::resized() {
    auto r = getLocalBounds();
    for (int i = 0; i < buttons_.size(); ++i) buttons_[i]->setBounds(r.removeFromLeft(r.getWidth() / (buttons_.size() - i)));
}

// ---- CheckBox ----------------------------------------------------------------

CheckBox::CheckBox(const juce::String& text, float font_px, juce::Colour colour)
    : ToggleButton(text), font_px_(font_px), colour_(colour) {
    setMouseClickGrabsKeyboardFocus(false);
}

void CheckBox::paintButton(juce::Graphics& g, bool over, bool) {
    const float a = isEnabled() ? 1.0f : 0.55f;
    const juce::Rectangle<float> box(0.0f, (static_cast<float>(getHeight()) - 18.0f) / 2, 18.0f, 18.0f);
    if (getToggleState()) {
        g.setColour(colour_.withMultipliedAlpha(a));
        g.fillRoundedRectangle(box, 4.0f);
        draw_icon(g, Icon::check, box.reduced(2.0f), col::ink);
    } else {
        g.setColour((over && isEnabled() ? col::cream : col::mute).withMultipliedAlpha(a));
        g.drawRoundedRectangle(box.reduced(0.75f), 4.0f, 1.5f);
    }
    if (hasKeyboardFocus(true)) {
        g.setColour(col::cream);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f).withLeft(0.75f), 5.0f, 1.5f);
    }
    g.setColour(isEnabled() ? col::cream : col::mute.withAlpha(0.8f));
    g.setFont(body_font(font_px_));
    g.drawText(getButtonText(), getLocalBounds().toFloat().withTrimmedLeft(font_px_ < 16.0f ? 28.0f : 26.0f),
               juce::Justification::centredLeft, true);
}

// ---- FolderButton ------------------------------------------------------------

FolderButton::FolderButton(const juce::String& prefix) : Button("Save in"), prefix_(prefix) {
    setMouseClickGrabsKeyboardFocus(false);
}

void FolderButton::set_folder(const juce::String& folder, const juce::String& default_folder) {
    folder_ = folder;
    default_ = default_folder;
    setTitle("Save in " + short_path(folder));
    setTooltip(folder);
    repaint();
}

void FolderButton::paintButton(juce::Graphics& g, bool over, bool) {
    const float a = isEnabled() ? 1.0f : 0.45f;
    auto r = getLocalBounds().toFloat();
    g.setColour(col::ink);
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour((hasKeyboardFocus(true) ? col::cream : over && isEnabled() ? col::mute : col::line).withMultipliedAlpha(a));
    g.drawRoundedRectangle(r.reduced(1.0f), 9.0f, 2.0f);
    draw_icon(g, Icon::chevron, {r.getRight() - 26.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f}, col::cream.withMultipliedAlpha(a));
    g.setColour(col::cream.withMultipliedAlpha(a));
    g.setFont(body_font(prefix_.isEmpty() ? 16.0f : 14.0f));
    g.drawText(prefix_ + short_path(folder_), r.withTrimmedLeft(12.0f).withTrimmedRight(32.0f),
               juce::Justification::centredLeft, true);
}

void FolderButton::clicked() {
    juce::PopupMenu menu;
    menu.addItem(1, short_path(default_), true, folder_ == default_);
    if (folder_ != default_) menu.addItem(2, short_path(folder_), true, true);
    menu.addSeparator();
    menu.addItem(3, u8("Choose folder…"));
    juce::Component::SafePointer<FolderButton> self(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMinimumWidth(getWidth()), [self](int id) {
        if (!self) return;
        auto choose = [self](const juce::String& f) {
            self->set_folder(f, self->default_);
            if (self->on_change) self->on_change(f);
        };
        if (id == 1) choose(self->default_);
        if (id != 3) return;
        auto start = juce::File(self->folder_);
        while (!start.isDirectory() && start != start.getParentDirectory()) start = start.getParentDirectory();
        self->chooser_ = std::make_unique<juce::FileChooser>("Save in", start);
        self->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                    [self, choose](const juce::FileChooser& fc) {
                                        if (self && fc.getResult() != juce::File()) choose(fc.getResult().getFullPathName());
                                    });
    });
}

// ---- ProgressBar -------------------------------------------------------------

void ProgressBar::set_percent(int p) {
    if (p == percent_) return;
    percent_ = p;
    setTitle(juce::String(p) + "% done");
    repaint();
}

void ProgressBar::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const float radius = r.getHeight() / 2;
    juce::Path clip;
    clip.addRoundedRectangle(r, radius);
    g.reduceClipRegion(clip);
    g.fillAll(col::ink);
    g.setColour(col::slime);
    if (percent_ > 0) g.fillRoundedRectangle(r.withWidth(juce::jmax(r.getHeight(), r.getWidth() * static_cast<float>(percent_) / 100.0f)), radius);
}

std::unique_ptr<juce::AccessibilityHandler> ProgressBar::createAccessibilityHandler() {
    struct Value final : public juce::AccessibilityRangedNumericValueInterface {
        explicit Value(ProgressBar& b) : bar(b) {}
        bool isReadOnly() const override { return true; }
        double getCurrentValue() const override { return bar.percent_; }
        void setValue(double) override {}
        AccessibleValueRange getRange() const override { return {{0.0, 100.0}, 1.0}; }
        ProgressBar& bar;
    };
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::progressBar, juce::AccessibilityActions{},
                                                        juce::AccessibilityHandler::Interfaces{std::make_unique<Value>(*this)});
}

// ---- Fader -------------------------------------------------------------------

Fader::Fader(const juce::String& part, juce::Colour colour) : colour_(colour) {
    setSliderStyle(juce::Slider::LinearVertical);
    setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    // Upper half: 24 dB per length, as in the mockup. Lower half: steepens to silence.
    juce::NormalisableRange<double> range(
        kSilence, 6.0,
        [](double, double, double p) {
            const double x = 0.5 - p;
            return x <= 0 ? -6.0 - 24.0 * x : -6.0 - 24.0 * x - 168.0 * x * x;
        },
        [](double, double, double db) {
            if (db >= -6.0) return 0.5 + (db + 6.0) / 24.0;
            return juce::jlimit(0.0, 0.5, 0.5 - (-24.0 + std::sqrt(576.0 - 672.0 * (db + 6.0))) / 336.0);
        },
        [](double, double, double db) { return juce::jlimit(kSilence, 6.0, std::round(db * 10.0) / 10.0); });
    range.interval = 0.5; // arrow-key step
    setNormalisableRange(range);
    setValue(0.0, juce::dontSendNotification);
    setDoubleClickReturnValue(true, 0.0);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setTitle(part + " level");
    textFromValueFunction = [](double v) { return text(v); };
}

float Fader::gain() const {
    const double db = getValue();
    return db <= kSilence ? 0.0f : static_cast<float>(std::pow(10.0, db / 20.0));
}

juce::String Fader::text(double db) {
    if (db <= kSilence) return u8("−∞ dB");
    if (std::abs(db) < 0.05) return "0.0 dB";
    return (db < 0 ? u8("−") : juce::String("+")) + juce::String(std::abs(db), 1) + " dB";
}

void Fader::paint(juce::Graphics& g) {
    // JUCE keeps the thumb inside a region inset by its radius; draw to match.
    const float inset = static_cast<float>(getLookAndFeel().getSliderThumbRadius(*this));
    const float h = static_cast<float>(getHeight()) - 2 * inset;
    const float y = inset + h * static_cast<float>(1.0 - valueToProportionOfLength(getValue()));
    g.setColour(col::line);
    for (int i = 0; i < 7; ++i)
        g.fillRect(0.0f, inset + (h - 2.0f) * static_cast<float>(i) / 6.0f, i % 3 == 0 ? 22.0f : 14.0f, 2.0f);
    g.setColour(col::ink);
    g.fillRoundedRectangle(44.0f, inset, 10.0f, h, 5.0f);
    g.setColour(audible_ ? colour_ : col::line);
    g.fillRoundedRectangle(44.0f, y, 10.0f, inset + h - y, 5.0f);
    const juce::Rectangle<float> thumb(27.0f, y - 11.0f, 44.0f, 22.0f);
    g.setColour(col::cream);
    g.fillRoundedRectangle(thumb, 11.0f);
    if (hasKeyboardFocus(true)) {
        g.setColour(col::ink);
        g.drawRoundedRectangle(thumb.reduced(3.5f), 7.5f, 2.0f);
    }
}

} // namespace mm::ui
