// setup_screen.cpp - import and review.
#include "App/ui/setup_screen.h"

namespace mm::ui {

// One model on one line. An installed one can be chosen. Any other leads to the
// popup that explains how to get it.
class ModelCard final : public juce::Button {
public:
    explicit ModelCard(const SetupModelEntry& e)
        : Button(u8(e.display_name)), entry_(e),
          side_(e.download_bytes ? u8(size_text(*e.download_bytes)) : juce::String("Download"), PillButton::Kind::secondary, 14.0f) {
        setMouseClickGrabsKeyboardFocus(false);
        sub_ = u8(e.parts_text) + ", " + u8(e.version);
        setTooltip(u8(e.display_name) + ", version " + u8(e.version) + (e.uses_python ? ". Uses Python." : "."));
        setTitle(u8(e.display_name) + (e.uses_python ? ". Meta. " : ". Demucs. ") + u8(e.parts_text) + ". "
                 + (e.installed ? juce::String("Works offline.") : e.uses_python ? juce::String("Uses Python.") : u8(e.status) + "."));
        if (e.setting_up || (e.installed && !e.removable)) return;
        if (e.installed) {
            side_.setButtonText("Remove");
            side_.setTitle("Remove " + u8(e.display_name));
            side_.onClick = [this] { if (on_remove) on_remove(); };
        } else { // shows the size; the whole card is the button
            side_.set_icon(Icon::download, 13.0f);
            side_.setInterceptsMouseClicks(false, false);
            side_.setWantsKeyboardFocus(false);
            side_.setAccessible(false);
        }
        addAndMakeVisible(side_);
    }
    std::function<void()> on_remove;
    const std::string& id() const { return entry_.model_id; }
    void set_percent(int p) { if (p != percent_) { percent_ = p; repaint(); } }
    void resized() override {
        const int w = side_.ideal_width(10);
        side_.setBounds(getWidth() - 8 - w, (getHeight() - 26) / 2, w, 26);
    }
    void paintButton(juce::Graphics& g, bool over, bool) override {
        const bool on = getToggleState();
        const float a = isEnabled() ? 1.0f : 0.6f;
        const auto r = getLocalBounds().toFloat();
        g.setColour(col::ink);
        g.fillRoundedRectangle(r, 12.0f);
        g.setColour(on ? col::slime : over && isEnabled() ? col::mute : col::line);
        g.drawRoundedRectangle(r.reduced(1.0f), 11.0f, 2.0f);
        if (hasKeyboardFocus(true)) draw_focus_ring(g, r, 12.0f);
        const auto dot = juce::Rectangle<float>(12.0f, r.getCentreY() - 9.0f, 18.0f, 18.0f);
        g.setColour(on ? col::slime : col::mute.withMultipliedAlpha(a));
        const float w = on ? 5.5f : 1.5f;
        g.drawEllipse(dot.reduced(w / 2), w);
        g.setColour(col::cream.withMultipliedAlpha(isEnabled() ? 1.0f : 0.8f));
        g.setFont(semi_font(16.0f));
        g.drawText(getButtonText(), r.withTrimmedLeft(40.0f), juce::Justification::centredLeft);
        g.setColour(col::mute);
        g.setFont(body_font(14.0f));
        g.drawText(sub_, r.withTrimmedLeft(180.0f), juce::Justification::centredLeft); // one column for all
        if (!side_.isVisible())
            g.drawText(entry_.setting_up ? juce::String(percent_) + "%" : u8(entry_.status), r.withTrimmedRight(16.0f), juce::Justification::centredRight);
    }

private:
    SetupModelEntry entry_;
    juce::String sub_;
    PillButton side_;
    int percent_ = 0;
};

SetupScreen::SetupScreen()
    : title_(display_font(36), col::cream, 1.448f),
      about_("About", PillButton::Kind::secondary), back_("Back to stems", PillButton::Kind::secondary),
      file_(display_font(21), col::cream, 1.448f),
      info_(body_font(16), col::mute),
      hint_(body_font(16), col::cream),
      choose_("Choose file", PillButton::Kind::secondary),
      use_damaged_("Use it anyway", PillButton::Kind::secondary),
      youtube_title_(bold_font(18), col::cream),
      youtube_import_("Import", PillButton::Kind::secondary),
      youtube_rights_("I have the rights to download and process this video", 14.0f),
      youtube_note_(body_font(14), col::mute),
      model_title_(display_font(21), col::cream, 1.448f),
      split_title_(display_font(21), col::cream, 1.448f),
      parts_({"4 parts", "2 parts"}, "Split into"),
      device_title_(display_font(21), col::cream, 1.448f),
      device_({"GPU", "CPU"}, "Run on"),
      remove_gpu_("Remove", PillButton::Kind::secondary, 13.0f),
      bleed_note_(body_font(14), col::mute),
      folder_label_(body_font(13), col::mute),
      folder_({}),
      unlimited_("Allow recordings over 120 minutes", 15.0f),
      notice_(body_font(14), col::mute),
      separate_("Separate into 4 parts", PillButton::Kind::primary, 19.0f) {
    title_.set_text("Feed me a recording");
    file_.set_justification(juce::Justification::horizontallyCentred);
    file_.set_max_lines(1);
    info_.set_justification(juce::Justification::horizontallyCentred);
    info_.set_max_lines(3);
    youtube_title_.set_text("Or a YouTube link");
    model_title_.set_text("Model");
    split_title_.set_text("Split into");
    device_title_.set_text("Run on");
    bleed_note_.set_text("Parts can share some sound, or be almost silent.");
    folder_label_.set_text("Save in");

    youtube_link_.setTitle("YouTube link");
    youtube_link_.setFont(body_font(16));
    youtube_link_.setIndents(14, 0);
    youtube_link_.setJustification(juce::Justification::centredLeft);
    youtube_link_.setTextToShowWhenEmpty("Paste a link", col::mute.withAlpha(0.8f));
    youtube_link_.setInputRestrictions(2048);
    youtube_link_.onTextChange = [this] { // every video needs its own confirmation (FR-013)
        rights_.on_link_edited();
        refresh();
    };
    youtube_link_.onReturnKey = [this] { if (youtube_import_.isEnabled()) youtube_import_.triggerClick(); };
    youtube_rights_.onClick = [this] {
        rights_.on_link_edited();
        if (youtube_rights_.getToggleState()) rights_.confirm(youtube_link_.getText().toStdString());
        refresh();
    };
    youtube_import_.onClick = [this] { if (on_youtube && rights_.confirmed()) on_youtube(rights_); };

    choose_.onClick = [this] { if (auto& f = s_.importing.isEmpty() ? on_choose : on_cancel_import) f(); };
    use_damaged_.onClick = [this] { if (on_use_damaged) on_use_damaged(); };
    about_.onClick = [this] { if (on_about) on_about(); };
    back_.onClick = [this] { if (on_back) on_back(); };
    separate_.onClick = [this] { if (on_separate) on_separate(); };
    parts_.on_change = [this](int i) { if (on_parts) on_parts(i == 0 ? 4 : 2); };
    device_.on_change = [this](int i) { if (on_device) on_device(i == 0); };
    remove_gpu_.setTitle("Remove GPU files");
    remove_gpu_.onClick = [this] { if (on_remove_gpu) on_remove_gpu(); };
    unlimited_.onClick = [this] { if (on_unlimited) on_unlimited(unlimited_.getToggleState()); };
    folder_.on_change = [this](const juce::String& f) { if (on_folder) on_folder(f); };

    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &title_, &about_, &back_, &monster_, &file_, &info_, &hint_, &use_damaged_, &choose_, &youtube_title_, &youtube_link_,
             &youtube_import_, &youtube_rights_, &youtube_note_, &model_title_, &split_title_, &parts_,
             &device_title_, &device_, &remove_gpu_, &bleed_note_, &folder_label_, &folder_, &unlimited_, &notice_, &separate_})
        addAndMakeVisible(c);
    refresh();
}

SetupScreen::~SetupScreen() = default;

void SetupScreen::set_state(const SetupState& s) { s_ = s; refresh(); }

void SetupScreen::clear_youtube_link() {
    youtube_link_.setText({}, juce::dontSendNotification);
    rights_.on_link_edited();
    refresh();
}

void SetupScreen::set_drag_over(bool over) {
    if (over == drag_over_) return;
    drag_over_ = over;
    monster_.set_hungry(over);
    refresh();
}

void SetupScreen::refresh() {
    const auto& r = s_.review;
    const bool loaded = r.decoded_frames > 0;
    const bool busy = s_.importing.isNotEmpty();
    const bool over_limit = r.over_default_limit() && !r.unlimited;
    bool installed = false, any_installed = false;
    for (auto& m : s_.models.models) {
        any_installed = any_installed || m.installed;
        installed = installed || (m.installed && m.model_id == r.model_key);
    }

    // ---- the monster's mouth
    info_.set_colour(col::mute);
    info_.set_font(body_font(16));
    info_.set_text({});
    if (drag_over_) {
        file_.set_text("Drop it in");
    } else if (busy) {
        file_.set_text(s_.importing);
        info_.set_text(s_.import_stage);
    } else {
        file_.set_text(loaded ? u8(r.source_name) : juce::String("Drop a file here"));
        if (s_.import_error.isNotEmpty()) {
            info_.set_colour(col::alert);
            info_.set_font(body_font(14));
            info_.set_text(s_.import_error);
        } else {
            info_.set_text(loaded ? u8(r.duration_text()) + (r.channels == 1 ? ", mono, " : ", stereo, ") + u8(rate_text(r.sample_rate))
                                  : juce::String("WAV, FLAC, MP3 or MP4"));
        }
    }
    const bool damaged = s_.damaged && !busy && !drag_over_;
    use_damaged_.setVisible(damaged);
    hint_.set_text(busy || damaged ? "" : loaded ? "Drop another here, or" : "or");
    choose_.setButtonText(busy ? "Cancel" : "Choose file");
    back_.setVisible(s_.has_result);

    // ---- YouTube
    const auto link = youtube_link_.getText().trim();
    const bool video = !youtube_video_id(link.toStdString()).empty();
    const bool usable = !busy && YouTubeTools::supported();
    youtube_link_.setEnabled(usable);
    youtube_rights_.setEnabled(usable && video);
    youtube_rights_.setToggleState(rights_.confirmed(), juce::dontSendNotification);
    youtube_import_.setEnabled(usable && rights_.confirmed());
    youtube_note_.set_colour(link.isNotEmpty() && !video ? col::alert : col::mute);
    youtube_note_.set_text(!YouTubeTools::supported() ? u8("YouTube import isn’t available on this system.")
                           : link.isNotEmpty() && !video ? u8("That isn’t a link to one YouTube video.")
                           : video && !rights_.confirmed() ? juce::String("Tick the box to import this video.")
                                                          : juce::String("Works with public and unlisted videos. No sign-in."));

    // ---- model and parts
    juce::String shown;
    for (auto& m : s_.models.models) shown << u8(m.model_id) << (m.removable ? "*" : m.installed ? "+" : m.setting_up ? "~" : "-");
    if (shown != shown_models_) { // keeps keyboard focus on unrelated changes
        shown_models_ = shown;
        cards_.clear();
        for (auto& m : s_.models.models) {
            auto* c = cards_.add(new ModelCard(m));
            c->onClick = [this, id = m.model_id] { if (on_model) on_model(id); };
            c->on_remove = [this, id = m.model_id] { if (on_remove_model) on_remove_model(id); };
            addAndMakeVisible(c, getIndexOfChildComponent(&split_title_));
        }
    }
    for (auto* c : cards_) {
        c->setToggleState(installed && c->id() == r.model_key, juce::dontSendNotification);
        c->set_percent(s_.setup_percent);
    }
    int most = 4;
    for (auto& m : s_.models.models) if (m.model_id == r.model_key && !m.modes.empty()) most = m.modes.back();
    parts_.set_name(0, juce::String(most) + " parts");
    parts_.select(r.mode == 2 ? 1 : 0);
    device_title_.setVisible(s_.gpu_available);
    device_.setVisible(s_.gpu_available);
    device_.select(s_.use_gpu ? 0 : 1);
    remove_gpu_.setVisible(s_.gpu_available && s_.gpu_removable);
    part_names_.clear();
    for (auto& p : r.expected_parts) {
        auto* t = part_names_.add(new TextBlock(semi_font(16), part_colour(p)));
        t->set_text(u8(part_title(p)));
        addAndMakeVisible(t);
    }
    folder_.set_folder(u8(r.destination), u8(r.default_destination));
    unlimited_.setToggleState(r.unlimited, juce::dontSendNotification);

    // ---- what is still missing, next to the button it blocks
    juce::String missing;
    if (!installed && any_installed) missing = "Choose an installed model above.";
    else if (!installed) missing = juce::String("There is no model yet. Select one above to get it.");
    else if (over_limit) missing = u8("This recording is over 120 minutes. Tick the box above to allow it.");
    else if (!loaded) missing = busy ? juce::String() : juce::String("Feed me a recording first.");
    notice_.set_colour(over_limit || !installed ? col::alert : col::mute);
    notice_.set_text(missing.isNotEmpty() && !(missing.startsWith("Feed") && s_.notice.isNotEmpty()) ? missing : s_.notice);
    separate_.setButtonText("Separate into " + juce::String(r.mode) + " parts");
    separate_.setEnabled(installed && !busy && r.valid_for_start());
    resized();
    repaint();
}

int SetupScreen::left_width() const { return getWidth() - juce::jlimit(456, 600, getWidth() * 516 / 1280); }

void SetupScreen::paint(juce::Graphics& g) {
    g.fillAll(col::ink);
    g.setColour(col::panel);
    g.fillRect(getLocalBounds().withTrimmedLeft(left_width()));
}

void SetupScreen::resized() {
    if (getWidth() == 0) return;
    // ---- left: title, monster, YouTube
    auto left = getLocalBounds().withWidth(left_width()).reduced(32, 24);
    auto title = left.removeFromTop(52);
    about_.setBounds(title.removeFromRight(about_.ideal_width(16)).withSizeKeepingCentre(about_.ideal_width(16), 36));
    title.removeFromRight(10);
    if (back_.isVisible()) back_.setBounds(title.removeFromRight(back_.ideal_width(16)).withSizeKeepingCentre(back_.ideal_width(16), 36));
    title_.set_font(display_font(36));
    if (title_.text_width() > title.getWidth()) title_.set_font(display_font(28)); // the smallest window with both buttons
    title_.setBounds(title);

    auto yt = left.removeFromBottom(129);
    youtube_title_.setBounds(yt.removeFromTop(23));
    yt.removeFromTop(10);
    auto row = yt.removeFromTop(40);
    youtube_import_.setBounds(row.removeFromRight(youtube_import_.ideal_width(16)));
    row.removeFromRight(10);
    youtube_link_.setBounds(row);
    yt.removeFromTop(10);
    youtube_rights_.setBounds(yt.removeFromTop(18));
    yt.removeFromTop(10);
    youtube_note_.setBounds(yt);

    const float scale = juce::jmin(static_cast<float>(left.getWidth()) / Monster::kWidth,
                                   static_cast<float>(left.getHeight() - 16) / Monster::kHeight);
    const auto m = left.withSizeKeepingCentre(juce::roundToInt(Monster::kWidth * scale), juce::roundToInt(Monster::kHeight * scale));
    monster_.setBounds(m);

    // The mouth is centred at 295 and spans 110..590 on the monster's canvas.
    const int w = juce::roundToInt(440 * scale);
    const int info_h = juce::jmax(20, info_.height_for(w));
    const int mouth_h = 30 + 4 + info_h + 6 + 34;
    auto mouth = juce::Rectangle<int>(w, mouth_h).withCentre({m.getCentreX(), m.getY() + juce::roundToInt(293 * scale)});
    file_.setBounds(mouth.removeFromTop(30));
    mouth.removeFromTop(4);
    info_.setBounds(mouth.removeFromTop(info_h));
    mouth.removeFromTop(6);
    const int bw = choose_.ideal_width(16), hw = hint_.text_width();
    const int uw = use_damaged_.isVisible() ? use_damaged_.ideal_width(16) + 12 : 0;
    auto line = mouth.withSizeKeepingCentre(bw + (hw ? hw + 12 : 0) + uw, 34);
    if (uw) use_damaged_.setBounds(line.removeFromLeft(uw).withTrimmedRight(12));
    hint_.setBounds(line.removeFromLeft(hw + 2).withSizeKeepingCentre(hw + 2, 20));
    choose_.setBounds(line.removeFromRight(bw));

    // ---- right: model, parts, folder, start
    auto r = getLocalBounds().withTrimmedLeft(left_width()).reduced(32, 28);
    separate_.setBounds(r.removeFromBottom(56));
    model_title_.setBounds(r.removeFromTop(30));
    r.removeFromTop(14);
    if (const int n = cards_.size(); n > 0) { // what the rest of the panel leaves, notice included
        const int each = juce::jlimit(34, 48, (r.getHeight() - 296) / n - 6);
        for (auto* c : cards_) { c->setBounds(r.removeFromTop(each)); r.removeFromTop(6); }
    }
    r.removeFromTop(12);
    auto titles = r.removeFromTop(30);
    r.removeFromTop(14);
    auto choices = r.removeFromTop(42);
    if (s_.gpu_available) { // two columns, so that the panel keeps its height
        const int w = (r.getWidth() - 24) / 2;
        auto device = titles.removeFromRight(w);
        if (remove_gpu_.isVisible())
            remove_gpu_.setBounds(device.removeFromRight(remove_gpu_.ideal_width(10)).withSizeKeepingCentre(remove_gpu_.ideal_width(10), 28));
        device_title_.setBounds(device);
        device_.setBounds(choices.removeFromRight(w));
        titles.removeFromRight(24);
        choices.removeFromRight(24);
    }
    split_title_.setBounds(titles);
    parts_.setBounds(choices);
    r.removeFromTop(14);
    auto names = r.removeFromTop(20);
    for (auto* t : part_names_) { t->setBounds(names.removeFromLeft(t->text_width() + 2)); names.removeFromLeft(14); }
    r.removeFromTop(14);
    bleed_note_.setBounds(r.removeFromTop(18));
    r.removeFromTop(14);
    folder_label_.setBounds(r.removeFromTop(16));
    r.removeFromTop(5);
    folder_.setBounds(r.removeFromTop(34));
    r.removeFromTop(14);
    unlimited_.setBounds(r.removeFromTop(19));
    const int nh = notice_.height_for(r.getWidth());
    notice_.setBounds(r.removeFromBottom(juce::jmin(nh + 10, r.getHeight())).withHeight(nh));
}

} // namespace mm::ui
