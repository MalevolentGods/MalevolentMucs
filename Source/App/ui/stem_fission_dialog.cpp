// stem_fission_dialog.cpp - requirements, guided setup and removal.
#include "App/ui/stem_fission_dialog.h"

#include "App/models.h"

namespace mm::ui {

namespace {
constexpr int kWidth = 660, kPad = 32, kGap = 16;
} // namespace

int setup_percent(const SetupProgress& p) {
    const auto part = [&](int from, int to) {
        return p.total ? from + static_cast<int>((to - from) * std::min(p.done, p.total) / p.total) : from;
    };
    switch (p.step) {
        case SetupStep::python:   return 0;
        case SetupStep::packages: return 3;
        case SetupStep::model:    return part(8, 95);
        case SetupStep::check:    return 95;
    }
    return 0;
}

// One requirement: a mark, its name and what this computer has.
class StemFissionDialog::CheckRow final : public juce::Component {
public:
    explicit CheckRow(const SetupCheck& c)
        : state_(c.state), label_(bold_font(16), col::cream),
          text_(body_font(16), c.state == SetupCheck::State::problem || c.state == SetupCheck::State::warning ? col::alert : col::mute) {
        label_.set_text(u8(c.label));
        text_.set_text(u8(c.text));
        addAndMakeVisible(label_);
        addAndMakeVisible(text_);
    }
    int height_for(int width) const { return juce::jmax(20, text_.height_for(width - kText)); }
    void resized() override {
        label_.setBounds(28, 0, kText - 38, 20);
        text_.setBounds(getLocalBounds().withTrimmedLeft(kText));
    }
    void paint(juce::Graphics& g) override {
        const bool good = state_ == SetupCheck::State::ok;
        if (state_ == SetupCheck::State::info) return;
        draw_icon(g, good ? Icon::check : Icon::warning, {0.0f, 1.0f, 18.0f, 18.0f}, good ? col::slime : col::alert);
    }

private:
    static constexpr int kText = 136;
    SetupCheck::State state_;
    TextBlock label_, text_;
};

StemFissionDialog::StemFissionDialog()
    : heading_(display_font(28), col::cream, 1.25f), text_(body_font(16), col::mute, 1.4f),
      problem_(body_font(16), col::alert, 1.4f), details_(body_font(13), col::mute, 1.35f),
      step_(bold_font(17), col::cream), footer_(body_font(14), col::mute, 1.35f),
      primary_("", PillButton::Kind::primary, 17.0f), secondary_("", PillButton::Kind::secondary, 17.0f),
      show_details_("Show details", PillButton::Kind::secondary),
      get_("Get Visual C++ from Microsoft", PillButton::Kind::outline) {
    details_.set_max_lines(8);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&heading_, &text_, &problem_, &step_, &bar_, &footer_,
                                                                      &details_, &primary_, &secondary_, &show_details_, &get_})
        addChildComponent(c);
    primary_.onClick = [this] {
        switch (view_) {
            case View::requirements:
            case View::failed:  if (on_install) on_install(); break;
            case View::running: close(); break; // the setup goes on
            case View::ready:   if (on_use) on_use(); break;
            case View::remove:  if (on_remove) on_remove(); break;
            case View::hidden:  break;
        }
    };
    secondary_.onClick = [this] {
        if (view_ == View::running) { if (on_stop) on_stop(); }
        else close();
    };
    show_details_.onClick = [this] {
        const bool show = !details_.isVisible();
        details_.setVisible(show);
        show_details_.setButtonText(show ? "Hide details" : "Show details");
        resized();
    };
    get_.onClick = [this] { juce::URL(link_).launchInDefaultBrowser(); };
    setWantsKeyboardFocus(true);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setVisible(false);
}

StemFissionDialog::~StemFissionDialog() = default;

void StemFissionDialog::open(View v, const juce::String& heading, const juce::String& text) {
    const bool was_open = view_ != View::hidden;
    view_ = v;
    setTitle(heading);
    heading_.set_text(heading);
    text_.set_text(text);
    heading_.setVisible(true);
    text_.setVisible(text.isNotEmpty());
    for (juce::Component* c : std::initializer_list<juce::Component*>{&problem_, &step_, &bar_, &footer_, &details_, &show_details_, &get_})
        c->setVisible(false);
    rows_.clear();
    primary_.setVisible(true);
    primary_.setEnabled(true);
    secondary_.setVisible(true);
    secondary_.setEnabled(true);
    setVisible(true);
    toFront(false);
    if (!was_open && isShowing()) grabKeyboardFocus();
}

void StemFissionDialog::show_requirements(const juce::String& model, const SetupPlan& plan, bool large) {
    open(View::requirements, "Set up " + model,
         u8(large ? "Meta’s newer splitting model, in its largest and slowest version. "
                  : "Meta’s newer splitting model, in its smaller and faster version. ")
             + "It runs on Python, which Balanced doesn" + u8("’") + "t need. The app gets everything for you.");
    for (auto& c : plan.checks) {
        addAndMakeVisible(rows_.add(new CheckRow(c)));
        if (!c.link.empty()) { link_ = u8(c.link); get_.setVisible(true); }
    }
    footer_.set_text(u8("After setup it works without internet. Everything stays in one folder, and you can remove it "
                        "from the model list. Free to use under the MIT licence, by Meta and PupuM2D."));
    footer_.setVisible(true);
    primary_.setButtonText("Download and set up");
    primary_.setEnabled(plan.can_install);
    secondary_.setButtonText(plan.can_install ? "Not now" : "Close");
    resized();
}

void StemFissionDialog::show_running(const juce::String& model, const SetupProgress& p) {
    open(View::running, "Setting up " + model,
         u8("You can hide this and keep using the app. If you stop, the next try continues the model download where it left off."));
    step_.setVisible(true);
    bar_.setVisible(true);
    primary_.setButtonText("Hide");
    secondary_.setButtonText("Stop");
    set_progress(p);
    resized();
}

void StemFissionDialog::set_progress(const SetupProgress& p) {
    if (view_ != View::running || !secondary_.isEnabled()) return;
    juce::String s;
    switch (p.step) {
        case SetupStep::python:   s = u8("Getting Python…"); break;
        case SetupStep::packages:
            s = u8("Installing PyTorch…");
            if (p.done > 0) s << " " << u8(size_text(p.done)) << " so far";
            break;
        case SetupStep::model:
            s = "Downloading the model: " + u8(size_text(p.done)) + " of " + u8(size_text(p.total));
            break;
        case SetupStep::check:    s = u8("Trying it on a short sound…"); break;
    }
    if (s != step_.text()) step_.set_text(s);
    bar_.set_percent(setup_percent(p));
}

void StemFissionDialog::set_stopping() {
    if (view_ != View::running) return;
    secondary_.setEnabled(false);
    step_.set_text(u8("Stopping…"));
}

void StemFissionDialog::show_failed(const juce::String& model, const SetupResult& r) {
    open(View::failed, model + u8(" isn’t ready"), {});
    problem_.set_icon(Icon::warning);
    problem_.set_text(u8(r.message));
    problem_.setVisible(true);
    text_.set_text(u8("The rest of the app works as before. Trying again keeps what is already downloaded."));
    text_.setVisible(true);
    details_.set_text(u8(r.details).trim());
    show_details_.setButtonText("Show details");
    show_details_.setVisible(!r.details.empty());
    primary_.setButtonText("Try again");
    secondary_.setButtonText("Close");
    resized();
}

void StemFissionDialog::show_ready(const juce::String& model) {
    open(View::ready, model + " is ready", "It works without internet from now on. You can switch models any time.");
    primary_.setButtonText("Use it");
    secondary_.setButtonText("Close");
    resized();
}

void StemFissionDialog::show_remove(const juce::String& model, std::uint64_t bytes) {
    open(View::remove, "Remove " + model + "?",
         "This frees at least " + u8(size_text(bytes)) + ". Your recordings and stems stay. To use the model again, you would download it again.");
    primary_.setButtonText("Remove");
    secondary_.setButtonText("Keep it");
    resized();
}

void StemFissionDialog::close() {
    if (view_ == View::hidden) return;
    view_ = View::hidden;
    setVisible(false);
    if (on_closed) on_closed();
}

bool StemFissionDialog::keyPressed(const juce::KeyPress& k) {
    if (k != juce::KeyPress::escapeKey) return false;
    close();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> StemFissionDialog::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::dialogWindow);
}

void StemFissionDialog::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black.withAlpha(0.6f));
    g.setColour(col::panel);
    g.fillRoundedRectangle(panel_.toFloat(), 22.0f);
    g.setColour(col::line);
    g.drawRoundedRectangle(panel_.toFloat().reduced(1.0f), 21.0f, 2.0f);
}

void StemFissionDialog::resized() {
    if (getWidth() == 0 || view_ == View::hidden) return;
    const int w = juce::jmin(kWidth, getWidth() - 48) - 2 * kPad;

    struct Item { juce::Component* c; int height, gap; };
    std::vector<Item> items;
    const auto text = [&](TextBlock& t, int gap = kGap) { if (t.isVisible()) items.push_back({&t, t.height_for(w), gap}); };
    text(heading_, 10);
    text(problem_, 10);
    text(text_, 20);
    for (auto* r : rows_) items.push_back({r, r->height_for(w), 12});
    if (get_.isVisible()) items.push_back({&get_, 36, kGap});
    text(step_, 10);
    if (bar_.isVisible()) items.push_back({&bar_, 20, kGap});
    text(footer_);
    if (show_details_.isVisible()) items.push_back({&show_details_, 36, 12});
    text(details_);

    int total = 2 * kPad + 48 + 6;
    for (auto& i : items) total += i.height + i.gap;
    panel_ = getLocalBounds().withSizeKeepingCentre(w + 2 * kPad, juce::jmin(total, getHeight() - 16));
    auto r = panel_.reduced(kPad);
    for (auto& i : items) {
        auto b = r.removeFromTop(i.height);
        if (auto* button = dynamic_cast<PillButton*>(i.c)) b = b.withWidth(button->ideal_width(16));
        i.c->setBounds(b);
        r.removeFromTop(i.gap);
    }
    r.removeFromTop(6);
    auto buttons = r.removeFromTop(48);
    primary_.setBounds(buttons.removeFromLeft(primary_.ideal_width(24)));
    buttons.removeFromLeft(12);
    secondary_.setBounds(buttons.removeFromLeft(secondary_.ideal_width(24)));
    repaint();
}

} // namespace mm::ui
