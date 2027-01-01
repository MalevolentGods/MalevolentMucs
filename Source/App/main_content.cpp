// main_content.cpp - desktop workflow host.
#include "App/main_content.h"

#include "App/ui/native_support.h"

namespace mm {

using ui::u8;

namespace {
constexpr AppScreen kScreens[] = {AppScreen::first_run, AppScreen::youtube_setup, AppScreen::setup, AppScreen::separating,
                                  AppScreen::failed, AppScreen::stems, AppScreen::exported, AppScreen::closing, AppScreen::about};

juce::String model_version(const AppController& c) {
    const auto* e = c.catalog().find_id(c.selected_model());
    return e ? u8(version_text(e->id, e->version)) : juce::String();
}

juce::String stage_text(const ImportProgress& p) {
    const auto percent = p.total ? ", " + juce::String(p.percent()) + "%" : u8("…");
    if (p.stage == "yt-dlp") return "Getting yt-dlp" + percent;
    if (p.stage == "deno") return "Getting Deno" + percent;
    if (p.stage == "find") return u8("Finding it on YouTube…");
    if (p.stage == "download") return "Downloading the audio" + percent;
    return u8("Tasting it…");
}
} // namespace

MainContent::MainContent(AppController& ctrl)
    : ctrl_(ctrl), first_run_(u8((ctrl.paths().models_dir / "balanced").string())),
      youtube_setup_(u8(ctrl.paths().youtube_dir.string())), stems_(ctrl) {
    for (auto s : kScreens)
        addChildComponent(component(s));
    addChildComponent(dialog_);

    gpu_available_ = ui::gpu_supported();
    if (gpu_available_ || ctrl_.gpu_support_installed()) ctrl_.set_device(ComputeDevice::gpu);

    // ---- first run
    first_run_.on_download = [this] { open_model("balanced"); };
    first_run_.on_check = [this] {
        const auto err = ctrl_.ensure_balanced_available();
        first_run_.set_message(err.empty() ? juce::String() : u8(err));
        if (err.empty()) show(AppScreen::setup);
    };
    first_run_.on_later = [this] { ctrl_.defer_setup(); show(AppScreen::setup); };

    // ---- setup
    setup_.on_choose = [this] { choose_file(); };
    setup_.on_use_damaged = [this] { use_damaged(); };
    setup_.on_cancel_import = [this] { ctrl_.cancel_import(); };
    setup_.on_separate = [this] { begin_separation(); };
    setup_.on_back = [this] { show(AppScreen::stems); };
    setup_.on_about = [this] { show_about(); };
    about_.on_back = [this] { show(before_about_); };
    setup_.on_model = [this](const std::string& id) { open_model(id); };
    setup_.on_remove_model = [this](const std::string& id) {
        dialog_model_ = id;
        const auto* e = ctrl_.catalog().find_id(id);
        setup_.setEnabled(false);
        dialog_.set_gpu_support(false);
        dialog_.show_remove(u8(AppController::model_name(id)), e ? e->total_bytes : 0);
    };
    setup_.on_parts = [this](int n) { ctrl_.set_mode(n); refresh_setup(); };
    setup_.on_device = [this](bool gpu) {
        // Choosing the GPU on Windows first offers to get what it needs.
        if (gpu && ctrl_.gpu_support_offered() && !ctrl_.gpu_support_installed()) {
            open_model(AppController::kGpuSupportId);
            return;
        }
        ctrl_.set_device(gpu ? ComputeDevice::gpu : ComputeDevice::cpu);
        refresh_setup();
    };
    setup_.on_remove_gpu = [this] {
        dialog_model_ = AppController::kGpuSupportId;
        setup_.setEnabled(false);
        dialog_.set_gpu_support(true);
        dialog_.show_remove(u8(AppController::model_name(dialog_model_)), 0);
    };
    setup_.on_youtube = [this](const RightsConfirmation& r) {
        youtube_rights_ = r;
        if (ctrl_.youtube_ready()) import_youtube();
        else show(AppScreen::youtube_setup);
    };
    youtube_setup_.on_accept = [this] { import_youtube(); };
    youtube_setup_.on_later = [this] { show(AppScreen::setup); };
    setup_.on_unlimited = [this](bool on) {
        unlimited_ = on;
        ctrl_.set_unlimited(on);
        if (on && over_limit_youtube_ && setup_.youtube_rights().video_id() == youtube_rights_.video_id()) import_youtube();
        else if (on && over_limit_path_.isNotEmpty()) import_file(over_limit_path_);
        else refresh_setup();
    };
    setup_.on_folder = [this](const juce::String& f) { ctrl_.set_destination(f.toStdString()); refresh_setup(); };

    // ---- model popup
    dialog_.on_install = [this] {
        ctrl_.start_model_setup(dialog_model_);
        dialog_.show_running(u8(AppController::model_name(dialog_model_)), ctrl_.setup_progress());
        refresh_setup();
    };
    dialog_.on_stop = [this] { dialog_.set_stopping(); ctrl_.cancel_model_setup(); };
    dialog_.on_use = [this] {
        if (dialog_model_ == AppController::kGpuSupportId) ctrl_.set_device(ComputeDevice::gpu);
        else ctrl_.select_model(dialog_model_);
        dialog_.close();
    };
    dialog_.on_remove = [this] {
        notice_ = u8(ctrl_.remove_model(dialog_model_));
        dialog_.close();
    };
    dialog_.on_closed = [this] {
        setup_.setEnabled(true);
        first_run_.setEnabled(true);
        // Once a model is there or on its way, the first screen has done its job.
        if (screen_ == AppScreen::first_run && (ctrl_.setting_up() || any_model())) show(AppScreen::setup);
        else if (screen_ == AppScreen::setup) refresh_setup();
    };

    // ---- job
    separating_.on_cancel = [this] { separating_.set_cancelling(); ctrl_.cancel(); };
    failed_.on_retry = [this] { begin_separation(); };
    failed_.on_choose = [this] { show(AppScreen::setup); choose_file(); };
    failed_.on_back = [this] { show(AppScreen::stems); };

    // ---- stems and export
    stems_.on_change_split = [this] { notice_ = {}; show(AppScreen::setup); };
    stems_.on_new_recording = [this] {
        ctrl_.clear_recording();
        notice_ = import_error_ = over_limit_path_ = {};
        damaged_ = {};
        over_limit_youtube_ = false;
        show(AppScreen::setup);
    };
    stems_.on_folder = [this](const juce::String& f) { ctrl_.set_destination(f.toStdString()); };
    stems_.on_export = [this](OutputKind kind, std::vector<std::string> labels) {
        stems_.set_export_error({});
        ctrl_.start_export(ctrl_.make_export(kind, std::move(labels), ctrl_.review().destination));
        stems_.set_exporting(true);
    };
    stems_.on_cancel_export = [this] { ctrl_.cancel_export(); };
    exported_.on_reveal = [this] { juce::File(u8(exported_folder_)).revealToUser(); };
    exported_.on_back = [this] { show(AppScreen::stems); };

    // ---- closing
    closing_.on_stay = [this] { show(before_closing_); };
    closing_.on_stop = [this] {
        stopping_ = true;
        closing_.set_stopping();
        ctrl_.cancel();
        ctrl_.cancel_export();
        ctrl_.cancel_import();
        ctrl_.cancel_model_setup();
        close_if_stopping();
    };

    // The window may be closed before a queued callback runs: hold it weakly.
    juce::Component::SafePointer<MainContent> self(this);
    ctrl_.on_imported = [self](std::shared_ptr<LocalImportResult> r) {
        juce::MessageManager::callAsync([self, r] { if (self) self->imported(*r); });
    };
    ctrl_.on_import_progress = [self](const ImportProgress& p) {
        juce::MessageManager::callAsync([self, p] {
            if (!self || self->importing_.isEmpty()) return;
            self->import_stage_ = stage_text(p);
            if (self->screen_ == AppScreen::setup) self->refresh_setup();
        });
    };
    ctrl_.on_progress = [self](const AppProgress& p) {
        juce::MessageManager::callAsync([self, p] {
            if (!self || !self->ctrl_.separating()) return;
            self->separating_.set_progress(p);
            self->closing_.set_percent(p.stage == "load" ? 0 : p.percent());
        });
    };
    ctrl_.on_setup_progress = [self](const SetupProgress& p) {
        juce::MessageManager::callAsync([self, p] {
            if (!self || !self->ctrl_.setting_up()) return;
            self->dialog_.set_progress(p);
            if (self->screen_ == AppScreen::setup) self->refresh_setup();
        });
    };
    ctrl_.on_setup_done = [self](const std::string& id, const SetupResult& r) {
        juce::MessageManager::callAsync([self, id, r] { if (self) self->setup_done(id, r); });
    };
    ctrl_.on_terminated = [self](bool ok, const std::string& msg) {
        juce::MessageManager::callAsync([self, ok, m = u8(msg)] { if (self) self->separation_ended(ok, m); });
    };
    ctrl_.on_exported = [self](const ExportOutcome& o) {
        juce::MessageManager::callAsync([self, o] { if (self) self->export_ended(o); });
    };

    show(any_model() ? AppScreen::setup : AppScreen::first_run);
}

bool MainContent::any_model() {
    if (ctrl_.model_installed(ctrl_.selected_model())) return true;
    for (auto& id : ctrl_.catalog().ids())
        if (ctrl_.select_model(id)) return true;
    return false;
}

MainContent::~MainContent() {
    ctrl_.on_imported = nullptr;
}

juce::Component& MainContent::component(AppScreen s) {
    switch (s) {
        case AppScreen::first_run:  return first_run_;
        case AppScreen::youtube_setup: return youtube_setup_;
        case AppScreen::separating: return separating_;
        case AppScreen::failed:     return failed_;
        case AppScreen::stems:      return stems_;
        case AppScreen::exported:   return exported_;
        case AppScreen::closing:    return closing_;
        case AppScreen::about:      return about_;
        case AppScreen::setup:      break;
    }
    return setup_;
}

void MainContent::show(AppScreen s) {
    screen_ = s;
    if (s != AppScreen::setup) dialog_.close(); // a running setup goes on
    if (s == AppScreen::setup) refresh_setup();
    if (s == AppScreen::stems) {
        stems_.set_folder(u8(ctrl_.review().destination), u8(ctrl_.paths().export_dir.string()));
        stems_.set_result(ctrl_.result());
        stems_.set_exporting(ctrl_.exporting());
    } else {
        stems_.pause();
    }
    for (auto other : kScreens)
        component(other).setVisible(other == s);
}

void MainContent::resized() {
    for (auto s : kScreens)
        component(s).setBounds(getLocalBounds());
    dialog_.setBounds(getLocalBounds());
}

void MainContent::show_about() {
    if (screen_ == AppScreen::about || screen_ == AppScreen::closing) return;
    before_about_ = screen_;
    show(AppScreen::about);
}

// ---- models --------------------------------------------------------------------

void MainContent::open_model(const std::string& id) {
    const bool gpu = id == AppController::kGpuSupportId;
    if (!gpu && ctrl_.select_model(id)) { refresh_setup(); return; }
    const auto name = u8(AppController::model_name(id));
    notice_ = {};
    setup_.setEnabled(false); // keeps the keyboard and screen readers in the popup
    first_run_.setEnabled(false);
    if (ctrl_.setting_up()) { // one at a time: show the one that runs
        dialog_model_ = ctrl_.setup_model_id();
        dialog_.set_gpu_support(dialog_model_ == AppController::kGpuSupportId);
        dialog_.show_running(u8(AppController::model_name(dialog_model_)), ctrl_.setup_progress());
        return;
    }
    dialog_model_ = id;
    dialog_.set_gpu_support(gpu);
    dialog_.show_requirements(name, ctrl_.model_plan(id));
}

void MainContent::setup_done(const std::string& id, const SetupResult& r) {
    if (close_if_stopping()) return;
    const auto name = u8(AppController::model_name(id));
    if (dialog_.view() == ui::ModelDialog::View::running) {
        if (r.ok) dialog_.show_ready(name);
        else if (r.cancelled) dialog_.close();
        else dialog_.show_failed(name, r);
    } else {
        notice_ = r.ok ? name + " is ready to use." : r.cancelled ? juce::String() : name + ": " + u8(r.message);
    }
    if (r.ok && id == AppController::kGpuSupportId) ctrl_.set_device(ComputeDevice::gpu);
    else if (r.ok) any_model(); // the first one is chosen without asking
    leave_closing();
    if (screen_ == AppScreen::setup) refresh_setup();
}

void MainContent::refresh_setup() {
    ui::SetupState s;
    s.review = ctrl_.review();
    s.review.unlimited = unlimited_;
    s.review.default_destination = ctrl_.paths().export_dir.string();
    if (s.review.destination.empty()) {
        s.review.destination = s.review.default_destination;
        ctrl_.set_destination(s.review.destination);
    }
    s.models = ctrl_.setup_model();
    s.setup_percent = ui::setup_percent(ctrl_.setup_progress());
    s.has_result = ctrl_.has_stems();
    const bool offered = ctrl_.gpu_support_offered(), installed = offered && ctrl_.gpu_support_installed();
    s.gpu_available = gpu_available_ || offered;
    s.gpu_removable = installed;
    s.use_gpu = ctrl_.device() == ComputeDevice::gpu && (gpu_available_ || installed);
    s.importing = importing_;
    s.import_stage = import_stage_;
    s.import_error = import_error_;
    s.damaged = damaged_.state == LocalImportState::damaged;
    s.notice = notice_;
    setup_.set_state(s);
}

// ---- import ------------------------------------------------------------------

void MainContent::choose_file() {
    chooser_ = std::make_unique<juce::FileChooser>(
        "Choose a recording", juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.flac;*.mp3;*.mp4;*.m4a;*.mov");
    juce::Component::SafePointer<MainContent> self(this);
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [self](const juce::FileChooser& fc) {
                              if (self && fc.getResult() != juce::File()) self->import_file(fc.getResult().getFullPathName());
                          });
}

void MainContent::import_file(const juce::String& path) {
    if (busy() || importing_.isNotEmpty()) return;
    importing_ = juce::File(path).getFileName();
    import_stage_ = u8("Tasting it…");
    import_error_ = notice_ = {};
    damaged_ = {};
    over_limit_path_ = path; // cleared unless the limit stops it
    from_youtube_ = over_limit_youtube_ = false;
    show(AppScreen::setup);
    ctrl_.start_import(path.toStdString(), unlimited_);
}

void MainContent::import_youtube() {
    if (busy() || importing_.isNotEmpty()) return;
    importing_ = "YouTube video";
    import_stage_ = u8("Getting ready…");
    import_error_ = notice_ = over_limit_path_ = {};
    damaged_ = {};
    from_youtube_ = true;
    over_limit_youtube_ = false;
    show(AppScreen::setup);
    ctrl_.start_youtube_import(youtube_rights_, unlimited_);
}

void MainContent::imported(LocalImportResult& r) {
    const auto name = from_youtube_ && !r.display_name.empty() ? u8(r.display_name) : importing_;
    importing_ = {};
    if (close_if_stopping()) return;
    if (r.state != LocalImportState::over_default_limit) over_limit_path_ = {};
    if (r.ok) {
        ctrl_.accept_import(std::move(r), unlimited_);
        if (from_youtube_) setup_.clear_youtube_link();
    } else if (r.state == LocalImportState::over_default_limit) {
        import_error_ = name + " lasts " + u8(duration_text(r.decoded_frames.value_or(0), r.sample_rate.value_or(0)))
                      + ". Tick " + u8("“Allow recordings over 120 minutes”") + " to use it.";
        over_limit_youtube_ = from_youtube_;
    } else if (r.state == LocalImportState::damaged) {
        const auto rate = r.sample_rate.value_or(0);
        const auto readable = u8(duration_text(r.decoded_frames.value_or(0), rate));
        const auto stated = u8(duration_text(r.expected_frames.value_or(0), rate));
        import_error_ = name + " is damaged or cut off. "
                      + (r.expected_frames && stated != readable ? "Only " + readable + " of " + stated + " can be read."
                                                                 : juce::String("Parts of it are missing."));
        damaged_ = std::move(r);
    } else if (from_youtube_ && r.state != LocalImportState::cancelled) {
        import_error_ = u8(r.reason).upToFirstOccurrenceOf(" (", false, false);
    } else if (r.state != LocalImportState::cancelled) {
        // The part in brackets is the decoder's own wording.
        import_error_ = name + ": " + u8(r.reason).upToFirstOccurrenceOf(" (", false, false);
    }
    leave_closing();
    if (screen_ == AppScreen::setup) refresh_setup();
}

void MainContent::use_damaged() {
    if (busy() || damaged_.state != LocalImportState::damaged) return;
    accept_damaged(damaged_);
    ctrl_.accept_import(std::move(damaged_), unlimited_);
    damaged_ = {};
    import_error_ = {};
    if (from_youtube_) setup_.clear_youtube_link();
    refresh_setup();
}

bool MainContent::isInterestedInFileDrag(const juce::StringArray& files) {
    return files.size() == 1 && !busy() && importing_.isEmpty() && !dialog_.isVisible() && screen_ != AppScreen::closing;
}

void MainContent::fileDragEnter(const juce::StringArray&, int, int) { setup_.set_drag_over(true); }
void MainContent::fileDragExit(const juce::StringArray&) { setup_.set_drag_over(false); }

void MainContent::filesDropped(const juce::StringArray& files, int, int) {
    setup_.set_drag_over(false);
    import_file(files[0]);
}

// ---- separation --------------------------------------------------------------

void MainContent::begin_separation() {
    if (busy() || !ctrl_.has_recording()) return;
    notice_ = import_error_ = {};
    damaged_ = {};
    const auto& r = ctrl_.review();
    separating_.start(u8(r.source_name) + ", " + u8(r.duration_text()) + ". Splitting into " + juce::String(r.mode)
                          + " parts with " + u8(AppController::model_name(r.model_key)) + " " + model_version(ctrl_) + " on the "
                          + (ctrl_.job_device() == ComputeDevice::gpu ? "GPU." : "CPU."), ctrl_.has_stems());
    show(AppScreen::separating);
    ctrl_.start_separation();
}

void MainContent::separation_ended(bool ok, const juce::String& message) {
    if (close_if_stopping()) return;
    if (ok) { show(AppScreen::stems); return; }
    if (ctrl_.last_outcome() == JobOutcome::cancelled) {
        notice_ = "Cancelled. Nothing was saved from that attempt.";
        show(AppScreen::setup);
        return;
    }
    failed_.set_failure(ctrl_.last_progress(), message, ctrl_.has_stems());
    show(AppScreen::failed);
}

// ---- export ------------------------------------------------------------------

void MainContent::export_ended(const ExportOutcome& o) {
    if (close_if_stopping()) return;
    stems_.set_exporting(false);
    if (o.ok) {
        exported_folder_ = o.folder;
        exported_.set_outcome(o);
        show(AppScreen::exported);
        return;
    }
    stems_.set_export_error(u8(o.error));
    show(AppScreen::stems);
}

// ---- closing -----------------------------------------------------------------

juce::String MainContent::closing_text() const {
    juce::StringArray stops;
    if (ctrl_.exporting()) stops.add("the export");
    if (ctrl_.separating()) stops.add("the separation of " + u8(ctrl_.review().source_name));
    if (importing_.isNotEmpty()) stops.add(from_youtube_ ? juce::String("the YouTube import") : "opening " + importing_);
    const bool lost = !stops.isEmpty();
    if (ctrl_.setting_up()) stops.add("getting " + u8(AppController::model_name(ctrl_.setup_model_id())));
    return "Closing now stops " + stops.joinIntoString(" and ") + "."
         + (lost ? (busy() ? " Nothing from this attempt is kept." : " Nothing from it is kept.") : "")
         + (ctrl_.setting_up() ? juce::String(lost ? " The download" : " It") + " can go on the next time you open the app." : juce::String());
}

bool MainContent::close_if_stopping() {
    if (!stopping_) return false;
    if (!working() && on_quit) on_quit();
    return true;
}

void MainContent::leave_closing() {
    if (screen_ != AppScreen::closing) return;
    if (working()) { closing_.set_job(closing_text(), ctrl_.separating()); return; }
    show(before_closing_ == AppScreen::first_run && any_model() ? AppScreen::setup : before_closing_);
}

bool MainContent::request_close() {
    if (!working()) return true;
    if (screen_ != AppScreen::closing) {
        before_closing_ = screen_;
        closing_.set_job(closing_text(), ctrl_.separating());
        show(AppScreen::closing);
    }
    return false;
}

} // namespace mm
