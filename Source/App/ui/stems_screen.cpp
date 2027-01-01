// stems_screen.cpp - audition, mixer and export.
#include "App/ui/stems_screen.h"

#include "App/ui/monster.h"
#include "Audio/peaks.h"
#include "Export/raw_export.h"

#include <algorithm>
#include <cmath>

namespace mm::ui {

// ---- WaveView ----------------------------------------------------------------

void WaveView::set_result(std::shared_ptr<const StemResult> r) {
    result_ = std::move(r);
    audible_.assign(result_ ? result_->peaks.size() : 0, true);
    position_ = loop_begin_ = loop_end_ = 0;
    loop_ = dragging_ = false;
    setTitle("Waveforms and playhead");
    setDescription("Click to move the playhead, drag to select a loop. Left and right arrows move by 5 seconds.");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::IBeamCursor);
    resized();
}

void WaveView::set_audible(std::size_t part, bool audible) {
    if (part < audible_.size() && audible_[part] != audible) { audible_[part] = audible; repaint(); }
}

float WaveView::x_of(FrameCount f) const {
    return result_ && result_->frames ? static_cast<float>(static_cast<double>(getWidth()) * static_cast<double>(f)
                                                           / static_cast<double>(result_->frames)) : 0.0f;
}

FrameCount WaveView::frame_at(float x) const {
    if (!result_ || getWidth() == 0) return 0;
    const double p = juce::jlimit(0.0, 1.0, static_cast<double>(x) / getWidth());
    return static_cast<FrameCount>(p * static_cast<double>(result_->frames));
}

void WaveView::set_position(FrameCount p) {
    if (p == position_) return;
    const float a = x_of(position_), b = x_of(p);
    position_ = p;
    if (std::abs(a - b) < 0.25f) return;
    for (float x : {a, b}) repaint(juce::Rectangle<float>(x - 4.0f, 0.0f, 8.0f, static_cast<float>(getHeight())).getSmallestIntegerContainer());
}

void WaveView::set_loop(FrameCount b, FrameCount e, bool on) {
    if (dragging_ || (b == loop_begin_ && e == loop_end_ && on == loop_)) return; // the drag owns the selection
    loop_begin_ = b;
    loop_end_ = e;
    loop_ = on;
    repaint();
}

void WaveView::resized() {
    paths_.clear();
    if (!result_ || result_->peaks.empty() || getWidth() <= 0) return;
    // One scale for all parts, so that their relative loudness stays visible.
    float top = 1e-6f;
    for (auto& p : result_->peaks) for (float v : p) top = std::max(top, v);
    const auto area = waves();
    const float n = static_cast<float>(result_->peaks.size());
    const float row = (area.getHeight() - 6.0f * (n - 1.0f)) / n;
    const auto points = static_cast<std::size_t>(std::max(2, getWidth() / 4));
    const float dx = static_cast<float>(getWidth()) / static_cast<float>(points - 1);
    for (std::size_t i = 0; i < result_->peaks.size(); ++i) {
        const auto peaks = resize_peaks(result_->peaks[i], points);
        const float mid = area.getY() + static_cast<float>(i) * (row + 6.0f) + row / 2;
        auto half = [&](std::size_t k) { return std::max(1.0f, peaks[k] / top * (row / 2 - 2.0f)); };
        juce::Path p;
        p.startNewSubPath(0.0f, mid - half(0));
        auto side = [&](float sign, bool forward) {
            for (std::size_t j = 1; j < points; ++j) {
                const std::size_t k = forward ? j : points - 1 - j, prev = forward ? j - 1 : points - j;
                const float x0 = static_cast<float>(prev) * dx, x1 = static_cast<float>(k) * dx;
                const float y0 = mid + sign * half(prev), y1 = mid + sign * half(k);
                p.quadraticTo(x0, y0, (x0 + x1) / 2, (y0 + y1) / 2);
            }
            const std::size_t last = forward ? points - 1 : 0;
            p.lineTo(static_cast<float>(last) * dx, mid + sign * half(last));
        };
        side(-1.0f, true);
        p.lineTo(static_cast<float>(points - 1) * dx, mid + half(points - 1));
        side(1.0f, false);
        p.closeSubPath();
        paths_.push_back(std::move(p));
    }
    repaint();
}

void WaveView::paint(juce::Graphics& g) {
    if (!result_) return;
    for (std::size_t i = 0; i < paths_.size(); ++i) {
        g.setColour(part_colour(result_->set.label_to_file[i].first).withAlpha(audible_[i] ? 1.0f : 0.28f));
        g.fillPath(paths_[i]);
    }
}

void WaveView::paintOverChildren(juce::Graphics& g) {
    if (!result_) return;
    const float h = static_cast<float>(getHeight());
    if (loop_end_ > loop_begin_) {
        const float a = x_of(loop_begin_), b = x_of(loop_end_);
        g.setColour(col::cream.withAlpha(loop_ || dragging_ ? 1.0f : 0.35f));
        g.drawRoundedRectangle(juce::Rectangle<float>(a, 0.0f, std::max(4.0f, b - a), h).reduced(1.0f), 11.0f, 2.0f);
    }
    g.setColour(col::cream);
    const float x = juce::jlimit(0.0f, static_cast<float>(getWidth()) - 4.0f, x_of(position_) - 2.0f);
    g.fillRoundedRectangle(x, 0.0f, 4.0f, h, 2.0f);
    if (hasKeyboardFocus(false)) {
        g.setColour(col::mute);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 6.0f, 1.5f);
    }
}

void WaveView::mouseDown(const juce::MouseEvent& e) { down_x_ = e.position.x; dragging_ = false; }

void WaveView::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging_ && std::abs(e.position.x - down_x_) < 5.0f) return;
    dragging_ = true;
    loop_begin_ = frame_at(std::min(down_x_, e.position.x));
    loop_end_ = frame_at(std::max(down_x_, e.position.x));
    repaint();
}

void WaveView::mouseUp(const juce::MouseEvent& e) {
    if (!dragging_) {
        if (on_seek) on_seek(frame_at(e.position.x));
        return;
    }
    dragging_ = false;
    if (loop_end_ > loop_begin_ && on_loop) on_loop(loop_begin_, loop_end_);
}

bool WaveView::keyPressed(const juce::KeyPress& k) {
    if (!result_ || !on_seek) return false;
    const FrameCount step = result_->rate * 5;
    if (k == juce::KeyPress::leftKey) on_seek(position_ > step ? position_ - step : 0);
    else if (k == juce::KeyPress::rightKey) on_seek(std::min(result_->frames, position_ + step));
    else if (k == juce::KeyPress::homeKey) on_seek(0);
    else return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> WaveView::createAccessibilityHandler() {
    struct Value final : public juce::AccessibilityValueInterface {
        explicit Value(WaveView& w) : view(w) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override {
            return view.result_ && view.result_->rate ? static_cast<double>(view.position_) / static_cast<double>(view.result_->rate) : 0.0;
        }
        juce::String getCurrentValueAsString() const override { return juce::String(juce::roundToInt(getCurrentValue())) + " seconds"; }
        void setValue(double v) override {
            if (view.result_ && view.on_seek) view.on_seek(std::min(view.result_->frames, static_cast<FrameCount>(std::max(0.0, v) * static_cast<double>(view.result_->rate))));
        }
        void setValueAsString(const juce::String& s) override { setValue(s.getDoubleValue()); }
        AccessibleValueRange getRange() const override {
            const double end = view.result_ && view.result_->rate ? static_cast<double>(view.result_->frames) / static_cast<double>(view.result_->rate) : 1.0;
            return {{0.0, std::max(end, 0.1)}, 1.0};
        }
        WaveView& view;
    };
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::slider, juce::AccessibilityActions{},
                                                        juce::AccessibilityHandler::Interfaces{std::make_unique<Value>(*this)});
}

// ---- one mixer channel -------------------------------------------------------

class StemsScreen::Channel final : public juce::Component {
public:
    Channel(const std::string& label, std::function<void()> changed)
        : label_(label), title_(display_font(21), part_colour(label), 1.448f), db_(semi_font(17), col::cream),
          fader_(u8(part_title(label)), part_colour(label)),
          mute_("Mute", PillButton::Kind::secondary), solo_("Solo", PillButton::Kind::secondary) {
        title_.set_text(u8(part_title(label)));
        title_.set_max_lines(1);
        db_.set_justification(juce::Justification::right);
        for (auto* b : {&mute_, &solo_}) {
            b->setClickingTogglesState(true);
            b->setTitle(b->getButtonText() + " " + u8(part_title(label)));
            b->onClick = changed;
        }
        fader_.onValueChange = changed;
        for (juce::Component* c : {static_cast<juce::Component*>(&title_), static_cast<juce::Component*>(&fader_),
                                   static_cast<juce::Component*>(&db_), static_cast<juce::Component*>(&mute_),
                                   static_cast<juce::Component*>(&solo_)})
            addAndMakeVisible(c);
    }

    void store(AuditionMix& m) const {
        m.set_gain(label_, fader_.gain());
        m.set_mute(label_, mute_.getToggleState());
        m.set_solo(label_, solo_.getToggleState());
    }
    void show(bool audible) {
        fader_.set_audible(audible);
        db_.set_text(Fader::text(fader_.getValue()));
    }
    const std::string& label() const { return label_; }

    void paint(juce::Graphics& g) override {
        g.setColour(col::panel);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 18.0f);
    }
    void resized() override {
        if (getWidth() < 136) { resize_slim(); return; }
        title_.set_font(display_font(21));
        db_.set_justification(juce::Justification::right);
        auto r = getLocalBounds().reduced(18);
        title_.setBounds(r.removeFromTop(31));
        auto buttons = r.removeFromBottom(36);
        mute_.setBounds(buttons.removeFromLeft((buttons.getWidth() - 8) / 2));
        solo_.setBounds(buttons.withTrimmedLeft(8));
        const int h = juce::jlimit(80, 220, r.getHeight() - 52);
        auto mid = r.withSizeKeepingCentre(r.getWidth(), h);
        // The fader needs room for half a thumb above and below its track.
        fader_.setBounds(mid.getX(), mid.getY() - 12, 72, h + 24);
        const bool narrow = r.getWidth() < 156;
        db_.set_font(semi_font(narrow ? 15.0f : 17.0f));
        db_.setBounds(mid.getX() + 73, mid.getBottom() - 21, mid.getWidth() - 73, 21);
    }

private:
    // Six parts in a small window: everything in one column.
    void resize_slim() {
        title_.set_font(display_font(16));
        db_.set_font(semi_font(15));
        db_.set_justification(juce::Justification::horizontallyCentred);
        auto r = getLocalBounds().reduced(9, 14);
        title_.setBounds(r.removeFromTop(26));
        solo_.setBounds(r.removeFromBottom(32));
        r.removeFromBottom(6);
        mute_.setBounds(r.removeFromBottom(32));
        r.removeFromBottom(6);
        db_.setBounds(r.removeFromBottom(20));
        const int h = juce::jlimit(80, 220, r.getHeight() - 24);
        fader_.setBounds(r.withSizeKeepingCentre(juce::jmin(72, r.getWidth()), h + 24));
    }

    std::string label_;
    TextBlock title_, db_;
    Fader fader_;
    PillButton mute_, solo_;
};

// ---- StemsScreen -------------------------------------------------------------

StemsScreen::StemsScreen(AppController& c)
    : ctrl_(c),
      name_(display_font(20), col::cream, 1.448f), info_(body_font(16), col::mute),
      change_("Change model or parts", PillButton::Kind::secondary), new_("New recording", PillButton::Kind::secondary),
      play_("Play", PillButton::Kind::light), stop_("Stop", PillButton::Kind::secondary),
      time_(display_font(28), col::cream, 1.448f), loop_("Loop all", PillButton::Kind::secondary),
      transport_note_(body_font(14), col::mute),
      listen_label_(body_font(16), col::mute), listen_({"Original", "Mix"}, "Listen to"),
      export_title_(display_font(21), col::cream, 1.448f),
      format_label_(body_font(13), col::mute), depth_label_(body_font(13), col::mute), rate_label_(body_font(13), col::mute),
      folder_("Save in "), export_error_(body_font(13), col::alert),
      export_stems_("Export 4 stems", PillButton::Kind::primary, 17.0f), export_mix_("Export this mix", PillButton::Kind::outline, 17.0f),
      stems_caption_(body_font(13), col::mute), mix_caption_(body_font(13), col::mute) {
    name_.set_max_lines(1);
    info_.set_max_lines(1);
    transport_note_.set_max_lines(2);
    listen_label_.set_text("Listen to");
    listen_.select(1);
    export_title_.set_text("Export");
    format_label_.set_text("Format");
    depth_label_.set_text("Depth");
    rate_label_.set_text("Sample rate");
    stems_caption_.set_text("Original levels");
    export_error_.set_max_lines(3);
    for (auto* t : {&stems_caption_, &mix_caption_}) {
        t->set_justification(juce::Justification::horizontallyCentred);
        t->set_max_lines(1);
    }
    stop_.set_icon(Icon::stop, 15.0f);
    loop_.set_icon(Icon::loop, 16.0f);

    format_.setTitle("Format");
    depth_.setTitle("Depth");
    rate_.setTitle("Sample rate");
    format_.addItem("WAV", 1);
    format_.addItem("FLAC", 2);
    format_.setItemEnabled(2, flac_export_available());
    format_.setSelectedId(1, juce::dontSendNotification);
    depth_.addItem("16-bit", 1);
    depth_.addItem("24-bit", 2);
    depth_.addItem("32-bit float", 3);
    depth_.setSelectedId(2, juce::dontSendNotification);
    rate_.addItem("Match source", 1);
    for (int r : {44100, 48000, 88200, 96000}) {
        rate_.addItem(u8(rate_text(static_cast<std::uint64_t>(r))), r);
        rate_.setItemEnabled(r, rate_conversion_available());
    }
    rate_.setSelectedId(1, juce::dontSendNotification);
    for (auto* b : {&format_, &depth_, &rate_}) b->onChange = [this] { settings_changed(); };

    change_.onClick = [this] { if (on_change_split) on_change_split(); };
    new_.onClick = [this] { if (on_new_recording) on_new_recording(); };
    play_.onClick = [this] { toggle_play(); };
    stop_.onClick = [this] { if (player_) player_->stop(); refresh_transport(); };
    listen_.on_change = [this](int) { apply_mix(); };
    waves_.on_seek = [this](FrameCount f) { if (player_) player_->seek(f); refresh_transport(); };
    waves_.on_loop = [this](FrameCount b, FrameCount e) {
        loop_begin_ = b;
        loop_end_ = e;
        loop_on_ = true;
        player_->set_loop(b, e);
        refresh_transport();
    };
    loop_.onClick = [this] {
        if (!result_) return;
        if (loop_end_ == 0) loop_end_ = result_->frames; // nothing selected: everything
        loop_on_ = !loop_on_;
        if (loop_on_) player_->set_loop(loop_begin_, loop_end_);
        else player_->clear_loop();
        refresh_transport();
    };
    folder_.on_change = [this](const juce::String& f) { set_export_error({}); if (on_folder) on_folder(f); };
    export_stems_.onClick = [this] { if (on_export) on_export(OutputKind::raw, chosen_labels()); };
    export_mix_.onClick = [this] {
        if (exporting_) { cancelling_ = true; refresh_export(); if (on_cancel_export) on_cancel_export(); }
        else if (on_export) on_export(OutputKind::mix, {});
    };

    for (juce::Component* comp : std::initializer_list<juce::Component*>{
             &name_, &info_, &change_, &new_, &waves_, &play_, &stop_, &time_, &loop_, &transport_note_, &listen_label_,
             &listen_, &export_title_, &format_label_, &format_, &depth_label_, &depth_, &rate_label_, &rate_, &folder_,
             &export_error_, &export_stems_, &stems_caption_, &export_mix_, &mix_caption_})
        addAndMakeVisible(comp);
    setWantsKeyboardFocus(true);
}

StemsScreen::~StemsScreen() { output_.close(); }

void StemsScreen::set_result(std::shared_ptr<const StemResult> r) {
    if (r == result_) return;
    output_.close();
    player_.reset();
    result_ = std::move(r);
    channels_.clear();
    choices_.clear();
    audio_problem_ = {};
    loop_begin_ = loop_end_ = 0;
    loop_on_ = false;
    waves_.set_result(result_);
    export_error_.set_text({});
    if (!result_) { stopTimer(); return; }

    std::vector<std::filesystem::path> files;
    const int mixer_at = getIndexOfChildComponent(&export_title_);
    for (auto& lf : result_->set.label_to_file) {
        files.push_back(result_->dir / lf.second);
        addAndMakeVisible(channels_.add(new Channel(lf.first, [this] { apply_mix(); })), mixer_at + channels_.size());
    }
    for (auto& label : result_->labels()) {
        auto* box = choices_.add(new CheckBox(u8(part_title(label)), 16.0f, part_colour(label)));
        box->setTitle("Export " + u8(part_title(label)));
        box->setToggleState(true, juce::dontSendNotification);
        box->onClick = [this] { set_export_error({}); refresh_export(); };
        addAndMakeVisible(box, getIndexOfChildComponent(&format_label_));
    }
    files.push_back(result_->original); // the last track is the original
    player_ = std::make_unique<StemPlayer>(files.size(), result_->frames, read_f32_files(files));

    name_.set_text(u8(result_->source_name));
    info_.set_text(u8(duration_text(result_->frames, result_->rate)) + ", " + u8(rate_text(result_->rate)) + ", separated with "
                   + u8(result_->model_name) + " " + u8(result_->model_version)
                   + (!result_->device ? ""
                      : *result_->device == ComputeDevice::gpu ? " on the GPU"
                      : result_->requested_device == ComputeDevice::gpu ? " on the CPU, because the GPU failed"
                                                                        : " on the CPU"));
    listen_.select(1);
    apply_mix();
    settings_changed();
    resized();
    refresh_transport();
    startTimerHz(30);
}

void StemsScreen::set_folder(const juce::String& folder, const juce::String& default_folder) { folder_.set_folder(folder, default_folder); }

void StemsScreen::set_exporting(bool busy) { exporting_ = busy; cancelling_ = cancelling_ && busy; refresh_export(); }

void StemsScreen::set_export_error(const juce::String& message) {
    export_error_.set_text(message);
    export_error_.setTooltip(message);
    resized();
}

void StemsScreen::pause() { if (player_) player_->pause(); refresh_transport(); }

// ---- playback ----------------------------------------------------------------

void StemsScreen::toggle_play() {
    if (!player_) return;
    if (player_->playing()) {
        player_->pause();
    } else {
        audio_problem_ = output_.open(*player_, result_->rate);
        if (audio_problem_.isEmpty()) player_->play();
    }
    refresh_transport();
}

void StemsScreen::apply_mix() {
    if (!player_) return;
    auto& mix = ctrl_.audition();
    for (auto* c : channels_) c->store(mix);
    const bool original = listen_.selected() == 0;
    mix.set_compare_original(original);
    for (int i = 0; i < channels_.size(); ++i) {
        const auto part = static_cast<std::size_t>(i);
        const auto& label = channels_[i]->label();
        const bool audible = mix.audible(label);
        channels_[i]->show(audible);
        waves_.set_audible(part, audible);
        player_->set_gain(part, original || !audible ? 0.0f : mix.gain(label));
    }
    player_->set_gain(static_cast<std::size_t>(channels_.size()), original ? 1.0f : 0.0f);
    refresh_export();
}

void StemsScreen::timerCallback() {
    if (!isShowing()) return;
    if (player_ && player_->playing() && output_.lost()) {
        player_->pause();
        audio_problem_ = "The sound output was disconnected.";
    }
    refresh_transport();
}

void StemsScreen::refresh_transport() {
    if (!player_ || !result_) return;
    const bool playing = player_->playing();
    play_.set_icon(playing ? Icon::pause : Icon::play, 24.0f);
    play_.setTitle(playing ? "Pause" : "Play");
    const auto pos = player_->position();
    waves_.set_position(pos);
    waves_.set_loop(loop_begin_, loop_end_, loop_on_);
    const auto time = [&](FrameCount f) { return f < result_->rate ? juce::String("0:00") : u8(duration_text(f, result_->rate)); };
    const auto now = time(pos);
    const bool relayout = now.length() != time_.text().length();
    time_.set_text(now);

    const bool all = loop_begin_ == 0 && (loop_end_ == 0 || loop_end_ == result_->frames);
    const auto name = all ? juce::String("Loop all") : "Loop " + time(loop_begin_) + " to " + time(loop_end_);
    const bool renamed = name != loop_.getButtonText();
    if (renamed) loop_.setButtonText(name);
    loop_.set_kind(loop_on_ ? PillButton::Kind::outline : PillButton::Kind::secondary);
    loop_.setTitle(name + (loop_on_ ? ", on" : ", off"));

    juce::String note = loop_end_ == 0 ? "Drag across the waves to loop a part." : "";
    if (player_->read_failed()) note = "Some audio could not be read from the disk.";
    if (player_->buffering()) note = u8("Buffering…");
    if (audio_problem_.isNotEmpty()) note = audio_problem_;
    transport_note_.set_colour(audio_problem_.isNotEmpty() || player_->read_failed() ? col::alert : col::mute);
    const bool noted = note != transport_note_.text();
    transport_note_.set_text(note);
    if (relayout || renamed || noted) resized();
}

bool StemsScreen::keyPressed(const juce::KeyPress& k) {
    if (k != juce::KeyPress::spaceKey) return false;
    toggle_play();
    return true;
}

// ---- export ------------------------------------------------------------------

std::vector<std::string> StemsScreen::chosen_labels() const {
    std::vector<std::string> out;
    for (int i = 0; i < choices_.size(); ++i)
        if (choices_[i]->getToggleState()) out.push_back(channels_[i]->label());
    return out;
}

void StemsScreen::settings_changed() {
    // FLAC cannot carry 32-bit float: switching visibly resets to 24-bit.
    const bool flac = format_.getSelectedId() == 2;
    if (flac && depth_.getSelectedId() == 3) depth_.setSelectedId(2, juce::dontSendNotification);
    depth_.setItemEnabled(3, !flac);
    ExportSettings s;
    s.format = flac ? ExportFormat::flac : ExportFormat::wav;
    s.depth = depth_.getSelectedId() == 1 ? ExportDepth::bit16
            : depth_.getSelectedId() == 3 ? ExportDepth::bit32_float : ExportDepth::bit24;
    if (rate_.getSelectedId() > 1) s.target_rate = static_cast<FrameRate>(rate_.getSelectedId());
    if (result_) s.source_rate = result_->rate;
    ctrl_.set_settings(s);
    set_export_error({});
}

void StemsScreen::refresh_export() {
    const int n = static_cast<int>(chosen_labels().size());
    juce::StringArray heard, silent;
    bool solo = false;
    for (auto& ch : ctrl_.audition().channels()) solo = solo || ch.second.solo;
    for (auto* c : channels_) {
        const bool on = ctrl_.audition().audible(c->label()) && ctrl_.audition().gain(c->label()) > 0.0f;
        (on ? heard : silent).add(u8(c->label()));
    }
    export_stems_.setButtonText(exporting_ ? u8("Saving…") : "Export " + juce::String(n) + (n == 1 ? " stem" : " stems"));
    export_stems_.setEnabled(!exporting_ && n > 0);
    stems_caption_.set_text(n == 0 ? "Choose a stem" : "Original levels");
    export_mix_.setButtonText(cancelling_ ? u8("Cancelling…") : exporting_ ? "Cancel" : "Export this mix");
    export_mix_.setEnabled(!cancelling_ && (exporting_ || !heard.isEmpty()));
    mix_caption_.set_text(exporting_ ? juce::String()
                          : heard.isEmpty() ? juce::String("Everything is muted")
                          : silent.isEmpty() ? juce::String("As heard, all parts")
                          : heard.size() > 2 && silent.size() > 1
                              ? "As heard, " + juce::String(heard.size()) + " of " + juce::String(channels_.size()) + " parts"
                          : heard.size() == 1 ? "As heard, only " + heard[0]
                          : silent.size() == 1 && !solo ? "As heard, no " + silent[0]
                                                        : "As heard, " + heard.joinIntoString(" and "));
    for (auto* c : choices_) c->setEnabled(!exporting_);
    for (juce::Component* c : {static_cast<juce::Component*>(&format_), static_cast<juce::Component*>(&depth_),
                               static_cast<juce::Component*>(&rate_), static_cast<juce::Component*>(&folder_)})
        c->setEnabled(!exporting_);
    new_.setEnabled(!exporting_);
    change_.setEnabled(!exporting_);
}

// ---- layout ------------------------------------------------------------------

void StemsScreen::paint(juce::Graphics& g) {
    g.fillAll(col::ink);
    draw_small_monster(g, {32.0f, 19.0f, 46.0f, 38.0f});
    g.setColour(col::line);
    g.drawRoundedRectangle(export_area_.toFloat().reduced(1.0f), 17.0f, 2.0f);
}

void StemsScreen::resized() {
    if (getWidth() == 0 || !result_) return;
    auto r = getLocalBounds().reduced(32, 0);

    auto head = r.removeFromTop(76);
    new_.setBounds(head.removeFromRight(new_.ideal_width(16)).withSizeKeepingCentre(new_.ideal_width(16), 36));
    head.removeFromRight(14);
    change_.setBounds(head.removeFromRight(change_.ideal_width(16)).withSizeKeepingCentre(change_.ideal_width(16), 36));
    head.removeFromRight(14);
    auto names = head.withTrimmedLeft(60).withSizeKeepingCentre(head.getWidth() - 60, 49);
    name_.setBounds(names.removeFromTop(29));
    info_.setBounds(names);

    // Extra height goes to the waves first, then to the mixer.
    r.removeFromBottom(28);
    const int extra = juce::jmax(0, r.getHeight() - 80 - 266 - 322);
    auto bottom = r.removeFromBottom(322 + extra * 35 / 100);
    auto bar = r.removeFromBottom(80);
    waves_.setBounds(r.expanded(0, 4));

    auto mid = [](juce::Rectangle<int> a, int h) { return a.withSizeKeepingCentre(a.getWidth(), h); };
    play_.setBounds(mid(bar.removeFromLeft(52), 52));
    bar.removeFromLeft(14);
    stop_.setBounds(mid(bar.removeFromLeft(40), 40));
    bar.removeFromLeft(20);
    time_.setBounds(mid(bar.removeFromLeft(time_.text_width() + 4), 41));
    bar.removeFromLeft(18);
    loop_.setBounds(mid(bar.removeFromLeft(loop_.ideal_width(16)), 40));
    listen_.setBounds(mid(bar.removeFromRight(210), 40));
    bar.removeFromRight(14);
    listen_label_.setBounds(mid(bar.removeFromRight(listen_label_.text_width() + 1), 20));
    bar.removeFromRight(14);
    bar.removeFromLeft(14);
    transport_note_.setBounds(mid(bar, transport_note_.height_for(bar.getWidth())));

    export_area_ = bottom.removeFromRight(juce::jlimit(346, 376, getWidth() * 376 / 1280));
    const int n = channels_.size(), space = n > 4 ? 8 : 14;
    bottom.removeFromRight(14 - space);
    for (int i = 0; i < n; ++i) {
        channels_[i]->setBounds(bottom.removeFromLeft((bottom.getWidth() - space * (n - i)) / (n - i)));
        bottom.removeFromLeft(space);
    }

    // ---- export panel: spread the rows over the free height
    auto x = export_area_.reduced(20);
    const bool error = export_error_.text().isNotEmpty();
    const int eh = export_error_.height_for(x.getWidth());
    const int rows = 30 + 48 + 55 + 34 + (error ? eh + 48 : 69);
    const int gap = juce::jmax(4, (x.getHeight() - rows) / (error ? 5 : 4));
    export_title_.setBounds(x.removeFromTop(30));
    x.removeFromTop(gap);
    auto boxes = x.removeFromTop(48);
    const int columns = choices_.size() > 4 ? 3 : 2, wide = (boxes.getWidth() + 8) / columns;
    for (int i = 0; i < choices_.size(); ++i)
        choices_[i]->setBounds(boxes.getX() + (i % columns) * wide, boxes.getY() + (i / columns) * 28, wide - 8, 20);
    x.removeFromTop(gap);
    auto selects = x.removeFromTop(55);
    const float unit = static_cast<float>(selects.getWidth() - 16) / 3.2f;
    auto select = [&](TextBlock& label, juce::ComboBox& box, float share) {
        auto a = selects.removeFromLeft(share > 0 ? juce::roundToInt(unit * share) : selects.getWidth());
        selects.removeFromLeft(8);
        label.setBounds(a.removeFromTop(16));
        box.setBounds(a.withTrimmedTop(5));
    };
    select(format_label_, format_, 0.85f);
    select(depth_label_, depth_, depth_.getSelectedId() == 3 ? 1.25f : 0.95f);
    select(rate_label_, rate_, 0.0f);
    x.removeFromTop(gap);
    folder_.setBounds(x.removeFromTop(34));
    x.removeFromTop(gap);
    if (error) { export_error_.setBounds(x.removeFromTop(eh)); x.removeFromTop(gap); }
    export_error_.setVisible(error);
    stems_caption_.setVisible(!error);
    mix_caption_.setVisible(!error);
    auto left = x.removeFromLeft((x.getWidth() - 10) / 2), right = x.withTrimmedLeft(10);
    export_stems_.setBounds(left.removeFromTop(48));
    stems_caption_.setBounds(left.withTrimmedTop(5).withHeight(16));
    export_mix_.setBounds(right.removeFromTop(48));
    mix_caption_.setBounds(right.withTrimmedTop(5).withHeight(16));
    repaint(export_area_);
}

} // namespace mm::ui
