// panel_screens.cpp - monster on the left, one message on the right.
#include "App/ui/panel_screens.h"

#include "Export/raw_export.h"

namespace mm::ui {

#if defined(_WIN32)
static constexpr const char* kReveal = "Show in Explorer";
#else
static constexpr const char* kReveal = "Show in Finder";
#endif
namespace {
TextBlock paragraph(juce::Colour c = col::mute) { return TextBlock(body_font(17), c, 1.45f); }
constexpr int kGap = 20;
} // namespace

// ---- PanelScreen -------------------------------------------------------------

PanelScreen::PanelScreen(Mood mood) : heading_(display_font(36), col::cream, 1.2f), monster_(mood) {
    addAndMakeVisible(monster_);
    add(heading_);
}

void PanelScreen::add(juce::Component& c, std::function<int(int)> height) {
    addAndMakeVisible(c);
    items_.push_back({&c, {}, 0, 0, std::move(height)});
}

void PanelScreen::add(TextBlock& t) { add(t, [&t](int w) { return t.height_for(w); }); }

void PanelScreen::add_buttons(std::vector<PillButton*> buttons, int height, int padding) {
    for (auto* b : buttons) addAndMakeVisible(b);
    items_.push_back({nullptr, std::move(buttons), height, padding, {}});
}

int PanelScreen::panel_width() const { return juce::jlimit(456, 600, getWidth() * 516 / 1280); }

void PanelScreen::paint(juce::Graphics& g) {
    g.fillAll(col::ink);
    g.setColour(col::panel);
    g.fillRect(getLocalBounds().removeFromRight(panel_width()));
}

int PanelScreen::place(const Item& item, juce::Rectangle<int> area, bool apply) const {
    if (item.component) {
        const int h = item.height(area.getWidth());
        if (apply) item.component->setBounds(area.withHeight(h));
        return h;
    }
    int x = 0, y = 0;
    bool any = false;
    for (auto* b : item.buttons) {
        if (!b->isVisible()) continue;
        const int w = juce::jmin(area.getWidth(), b->ideal_width(item.padding));
        if (x > 0 && x + w > area.getWidth()) { x = 0; y += item.button_height + 12; }
        if (apply) b->setBounds(area.getX() + x, area.getY() + y, w, item.button_height);
        x += w + 12;
        any = true;
    }
    return any ? y + item.button_height : 0;
}

void PanelScreen::resized() {
    if (getWidth() == 0) return;
    auto area = getLocalBounds();
    auto panel = area.removeFromRight(panel_width()).reduced(40, 24);
    const auto room = area.reduced(32).toFloat();
    const float scale = 0.8f * juce::jmin(room.getWidth() / Monster::kWidth, room.getHeight() / Monster::kHeight);
    monster_.setBounds(room.withSizeKeepingCentre(Monster::kWidth * scale, Monster::kHeight * scale).toNearestInt());

    int total = 0;
    for (auto& i : items_) if (const int h = place(i, panel, false)) total += h + kGap;
    int y = panel.getY() + juce::jmax(0, (panel.getHeight() - (total - kGap)) / 2);
    for (auto& i : items_)
        if (const int h = place(i, panel.withY(y), true)) y += h + kGap;
}

// ---- first run ---------------------------------------------------------------

class FirstRunScreen::Card final : public juce::Component {
public:
    Card() { setTitle("Balanced, 84 MB. Demucs. Splits into 2 or 4 parts."); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }
    void paint(juce::Graphics& g) override {
        const auto r = getLocalBounds().toFloat();
        g.setColour(col::ink);
        g.fillRoundedRectangle(r, 16.0f);
        g.setColour(col::line);
        g.drawRoundedRectangle(r.reduced(1.0f), 15.0f, 2.0f);
        auto in = r.reduced(22.0f);
        auto top = in.removeFromTop(23.0f);
        g.setColour(col::cream);
        g.setFont(bold_font(18));
        g.drawText("Balanced", top, juce::Justification::centredLeft);
        g.setColour(col::mute);
        g.setFont(body_font(16));
        g.drawText("84 MB", top, juce::Justification::centredRight);
        g.drawText("Demucs. Splits into 2 or 4 parts.", in.removeFromBottom(20.0f), juce::Justification::centredLeft);
    }
};

FirstRunScreen::FirstRunScreen(const juce::String& model_folder)
    : PanelScreen(Mood::open), intro_(paragraph()), reason_(paragraph()), problem_(paragraph(col::alert)),
      optional_(paragraph()), card_(std::make_unique<Card>()),
      download_("Download Balanced", PillButton::Kind::primary, 17.0f),
      check_("Check again", PillButton::Kind::outline, 17.0f),
      later_("Later", PillButton::Kind::secondary, 17.0f) {
    heading_.set_text("I need a brain first");
    intro_.set_text("Splitting needs a model, and Balanced suits most songs. After the download it works without internet.");
    reason_.set_text("Already have demucs.ggml? Put it in " + short_path(model_folder) + ", then select Check again.");
    optional_.set_text("Select Later to pick a different model. Any one of them is enough.");
    download_.onClick = [this] { if (on_download) on_download(); };
    check_.onClick = [this] { if (on_check) on_check(); };
    later_.onClick = [this] { if (on_later) on_later(); };
    add(intro_);
    add(*card_, [](int) { return 99; });
    add_buttons({&download_, &check_, &later_}, 48, 20);
    add(problem_);
    add(optional_);
    add(reason_);
}

// ---- YouTube setup -----------------------------------------------------------

YouTubeSetupScreen::YouTubeSetupScreen(const juce::String& folder)
    : PanelScreen(Mood::open), what_(paragraph(col::cream)), size_(paragraph(col::cream)), updates_(paragraph()),
      folder_(paragraph()),
      accept_("Download and import", PillButton::Kind::primary, 17.0f),
      later_("Not now", PillButton::Kind::secondary, 17.0f) {
    heading_.set_text("YouTube needs a one-time setup");
    what_.set_text(u8("Importing uses two free tools: yt-dlp gets the audio, and Deno runs the YouTube code that yt-dlp needs."));
    size_.set_text(u8("The app downloads both from GitHub, about 80 MB. You don’t need Python, an account or an admin password."));
    updates_.set_text(u8("YouTube changes often. When you import a video, at most once a day, the app also looks for a newer yt-dlp and installs it."));
    folder_.set_text("Kept in " + short_path(folder) + ". Delete that folder to remove both tools.");
    accept_.onClick = [this] { if (on_accept) on_accept(); };
    later_.onClick = [this] { if (on_later) on_later(); };
    add(what_);
    add(size_);
    add(updates_);
    add(folder_);
    add_buttons({&accept_, &later_}, 48, 20);
}

// ---- separating --------------------------------------------------------------

class SeparatingScreen::StatusRow final : public juce::Component {
public:
    void set(const juce::String& stage, int percent) {
        const auto right = percent < 0 ? juce::String() : juce::String(percent) + "%";
        if (stage == left_ && right == right_) return;
        left_ = stage;
        right_ = right;
        setTitle(left_ + " " + right_);
        repaint();
    }
    void paint(juce::Graphics& g) override {
        g.setColour(col::cream);
        g.setFont(bold_font(18));
        g.drawText(left_, getLocalBounds(), juce::Justification::centredLeft);
        g.drawText(right_, getLocalBounds(), juce::Justification::centredRight);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::String left_, right_;
};

class SeparatingScreen::Steps final : public juce::Component {
public:
    void set_current(int s) {
        if (s == current_) return;
        current_ = s;
        setTitle("Step " + juce::String(s + 1) + " of 3: " + kNames[s]);
        repaint();
    }
    int current() const { return current_; }
    void paint(juce::Graphics& g) override {
        for (int i = 0; i < 3; ++i) {
            const float y = static_cast<float>(i) * 31.0f;
            const juce::Rectangle<float> box(0.0f, y + 1.5f, 18.0f, 18.0f);
            if (i < current_) {
                g.setColour(col::slime);
                g.fillRoundedRectangle(box, 4.0f);
                draw_icon(g, Icon::check, box.reduced(2.0f), col::ink);
            } else {
                const float w = i == current_ ? 5.5f : 1.5f;
                g.setColour(i == current_ ? col::slime : col::mute);
                g.drawEllipse(box.reduced(w / 2), w);
            }
            g.setColour(i > current_ ? col::mute : col::cream);
            g.setFont(i == current_ ? bold_font(17) : body_font(17));
            g.drawText(kNames[i], juce::Rectangle<float>(28.0f, y, static_cast<float>(getWidth()) - 28.0f, 21.0f), juce::Justification::centredLeft);
        }
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    static constexpr const char* kNames[3] = {"Load the model", "Separate the parts", "Check the parts line up"};
    int current_ = -1;
};

SeparatingScreen::SeparatingScreen()
    : PanelScreen(Mood::chewing), intro_(paragraph()), kept_(paragraph()), status_(std::make_unique<StatusRow>()),
      steps_(std::make_unique<Steps>()), cancel_("Cancel", PillButton::Kind::outline, 17.0f) {
    heading_.set_text("Chewing");
    kept_.set_text("Your last result is kept until this one finishes.");
    cancel_.onClick = [this] { if (on_cancel) on_cancel(); };
    add(intro_);
    add(*status_, [](int) { return 23; });
    add(bar_, [](int) { return 20; });
    add(*steps_, [](int) { return 83; });
    add_buttons({&cancel_});
    add(kept_, [this](int w) { return kept_.isVisible() ? kept_.height_for(w) : 0; });
}

SeparatingScreen::~SeparatingScreen() = default;

void SeparatingScreen::start(const juce::String& description, bool has_result) {
    cancelling_ = false;
    cancel_.setEnabled(true);
    cancel_.setButtonText("Cancel");
    heading_.set_text("Chewing");
    intro_.set_text(description);
    kept_.setVisible(has_result);
    set_progress({"load", 0, 1});
    resized();
}

void SeparatingScreen::set_progress(const AppProgress& p) {
    if (cancelling_) return;
    const int step = p.stage == "check" ? 2 : p.stage == "separate" ? 1 : 0;
    static const char* const names[] = {"Loading", "Separating", "Checking"};
    // Loading reports no measurable progress.
    status_->set(names[step], step == 0 ? -1 : p.percent());
    bar_.set_percent(step == 0 ? 0 : p.percent());
    steps_->set_current(step);
}

void SeparatingScreen::set_cancelling() {
    cancelling_ = true;
    status_->set(u8("Cancelling…"), -1);
    cancel_.setEnabled(false);
}

// ---- failed ------------------------------------------------------------------

FailedScreen::FailedScreen()
    : PanelScreen(Mood::sick), what_(paragraph(col::alert)), safe_(paragraph()), details_(body_font(14), col::mute, 1.4f),
      retry_("Try again", PillButton::Kind::primary, 17.0f),
      choose_("Choose another file", PillButton::Kind::secondary, 17.0f),
      back_("Back to stems", PillButton::Kind::secondary, 17.0f),
      show_details_("Show details", PillButton::Kind::secondary) {
    heading_.set_text(u8("That didn’t go down well"));
    what_.set_icon(Icon::warning);
    details_.set_max_lines(8);
    retry_.onClick = [this] { if (on_retry) on_retry(); };
    choose_.onClick = [this] { if (on_choose) on_choose(); };
    back_.onClick = [this] { if (on_back) on_back(); };
    show_details_.onClick = [this] {
        const bool show = !details_.isVisible();
        details_.setVisible(show);
        show_details_.setButtonText(show ? "Hide details" : "Show details");
        resized();
    };
    add(what_);
    add(safe_);
    add_buttons({&retry_, &choose_, &back_});
    add_buttons({&show_details_}, 36, 16);
    add(details_, [this](int w) { return details_.isVisible() ? details_.height_for(w) : 0; });
}

void FailedScreen::set_failure(const AppProgress& at, const juce::String& details, bool has_result) {
    juce::String where = "The separation stopped while loading the model.";
    if (at.stage == "separate")
        where = "The separation stopped while separating the parts, at " + juce::String(at.percent()) + "%.";
    if (at.stage == "check") where = "The separation stopped while checking that the parts line up.";
    what_.set_text(where);
    safe_.set_text(has_result ? "Your recording and your last result are safe. Nothing was saved from this attempt."
                              : "Your recording is safe. Nothing was saved from this attempt.");
    details_.set_text(details);
    details_.setVisible(false);
    show_details_.setButtonText("Show details");
    back_.setVisible(has_result);
    resized();
}

// ---- exported ----------------------------------------------------------------

class ExportedScreen::Files final : public juce::Component {
public:
    void set(std::vector<std::pair<std::string, std::string>> files) {
        files_ = std::move(files);
        juce::StringArray names;
        for (auto& f : files_) names.add(u8(f.second));
        setTitle(names.joinIntoString(", "));
        repaint();
    }
    int height() const { return static_cast<int>(files_.size()) * 45; }
    void paint(juce::Graphics& g) override {
        g.setFont(body_font(17));
        auto r = getLocalBounds().toFloat();
        for (auto& f : files_) {
            auto row = r.removeFromTop(45.0f);
            g.setColour(col::line);
            g.fillRect(row.removeFromTop(2.0f));
            g.setColour(part_colour(f.first));
            g.fillEllipse(row.getX(), row.getCentreY() - 7.0f, 14.0f, 14.0f);
            g.setColour(col::cream);
            g.drawText(u8(f.second), row.withTrimmedLeft(26.0f), juce::Justification::centredLeft, true);
        }
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    std::vector<std::pair<std::string, std::string>> files_;
};

ExportedScreen::ExportedScreen()
    : PanelScreen(Mood::happy), where_(paragraph()), summary_(paragraph()), files_(std::make_unique<Files>()),
      reveal_(kReveal, PillButton::Kind::primary, 17.0f), back_("Back to stems", PillButton::Kind::secondary, 17.0f) {
    where_.set_max_lines(3);
    reveal_.onClick = [this] { if (on_reveal) on_reveal(); };
    back_.onClick = [this] { if (on_back) on_back(); };
    add(where_);
    add(*files_, [this](int) { return files_->height(); });
    add(summary_);
    add_buttons({&reveal_, &back_});
}

ExportedScreen::~ExportedScreen() = default;

void ExportedScreen::set_outcome(const ExportOutcome& o) {
    const int n = static_cast<int>(o.files.size());
    const bool mix = o.kind == OutputKind::mix;
    heading_.set_text(mix ? juce::String("Mix saved") : juce::String(n) + (n == 1 ? " stem saved" : " stems saved"));
    where_.set_text("In " + short_path(u8(o.folder)));
    files_->set(o.files);
    static const char* const together[] = {"", "It covers the whole recording.", "Both start and end together.",
                                           "All three start and end together.", "All four start and end together.",
                                           "All five start and end together.", "All six start and end together."};
    summary_.set_text(juce::String(o.settings.format == ExportFormat::flac ? "FLAC, " : "WAV, ")
                      + u8(depth_text(o.settings.depth)) + ", " + u8(rate_text(o.settings.resolved_rate())) + ". "
                      + together[juce::jlimit(0, 6, n)]);
    resized();
}

// ---- closing -----------------------------------------------------------------

CloseScreen::CloseScreen()
    : PanelScreen(Mood::chewing), what_(paragraph()),
      stay_("Keep working", PillButton::Kind::primary, 17.0f), stop_("Stop and close", PillButton::Kind::outline, 17.0f) {
    heading_.set_text("Still chewing");
    stay_.onClick = [this] { if (on_stay) on_stay(); };
    stop_.onClick = [this] { if (on_stop) on_stop(); };
    add(what_);
    add(bar_, [this](int) { return show_progress_ ? 20 : 0; });
    add_buttons({&stay_, &stop_});
}

void CloseScreen::set_job(const juce::String& what, bool show_progress) {
    what_.set_text(what);
    show_progress_ = show_progress;
    bar_.setVisible(show_progress);
    stay_.setEnabled(true);
    stop_.setEnabled(true);
    stop_.setButtonText("Stop and close");
    resized();
}

void CloseScreen::set_stopping() {
    stay_.setEnabled(false);
    stop_.setEnabled(false);
    stop_.setButtonText(u8("Stopping…"));
    resized();
}

} // namespace mm::ui
