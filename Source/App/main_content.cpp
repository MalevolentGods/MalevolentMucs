// main_content.cpp - desktop workflow host.
#include "App/main_content.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm {

MainContent::MainContent(AppController& ctrl) : ctrl_(ctrl) {
    addAndMakeVisible(setupView_);
    addAndMakeVisible(reviewView_);
    addAndMakeVisible(importButton_);
    addAndMakeVisible(dropHint_);
    addAndMakeVisible(status_);
    addAndMakeVisible(stage_);
    addAndMakeVisible(cancelButton_);
    addAndMakeVisible(resultMsg_);
    addAndMakeVisible(exportStemsButton_);
    addAndMakeVisible(exportMixButton_);
    addAndMakeVisible(presetLabel_);
    addAndMakeVisible(formatCombo_);
    addAndMakeVisible(depthCombo_);
    addAndMakeVisible(destEditor_);
    addAndMakeVisible(auditionHint_);

    importButton_.setButtonText("Choose a local file...");
    importButton_.onClick = [this] {
        juce::FileChooser fc("Import audio or video",
                             juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                             "*.wav;*.flac;*.mp3;*.mp4;*.mov;*.m4a");
        if (fc.browseForFileToOpen()) handleImport(fc.getResult().getFullPathName());
    };

    dropHint_.setText("or drop a WAV / FLAC / MP3 / MP4 here",
                      juce::dontSendNotification);

    cancelButton_.setButtonText("Cancel");
    cancelButton_.onClick = [this] {
        ctrl_.cancel();
        cancelButton_.setEnabled(false);
        stage_.setText("Cancelling...", juce::dontSendNotification);
    };

    exportStemsButton_.setButtonText("Export Stems");
    exportStemsButton_.onClick = [this] {
        std::string err = ctrl_.export_stems(destEditor_.getText().toStdString());
        resultMsg_.setText(err.empty() ? ("Published: " + ctrl_.last_published()) : err,
                           juce::dontSendNotification);
    };
    exportMixButton_.setButtonText("Export Mix");
    exportMixButton_.onClick = [this] {
        std::string err = ctrl_.export_mix(destEditor_.getText().toStdString());
        resultMsg_.setText(err.empty() ? ("Published: " + ctrl_.last_published()) : err,
                           juce::dontSendNotification);
    };

    reviewView_.on_start([this] {
        ctrl_.set_destination(reviewView_.destination_text());
        beginSeparation();
    });

    setupView_.set_model(ctrl_.setup_model());
    setupView_.on_install([this](const std::string&) {
        std::string err = ctrl_.install_balanced();
        if (!err.empty()) status_.setText(err, juce::dontSendNotification);
        goToImport();
    });
    setupView_.on_later([this] { ctrl_.defer_setup(); goToImport(); });

    formatCombo_.addItem("WAV", 1);
    formatCombo_.addItem("FLAC", 2);
    depthCombo_.addItem("16-bit int", 1);
    depthCombo_.addItem("24-bit int", 2);
    depthCombo_.addItem("32-bit float", 3);
    formatCombo_.setSelectedId(1, juce::dontSendNotification);
    depthCombo_.setSelectedId(2, juce::dontSendNotification);
    refreshSettingsControls();
    formatCombo_.onChange = [this] { refreshSettingsControls(); };
    depthCombo_.onChange  = [this] { refreshSettingsControls(); };

    // Async callbacks: bounce onto the message thread. The window may be closed
    // before a queued callback runs, so hold it weakly.
    juce::Component::SafePointer<MainContent> self(this);
    ctrl_.on_progress = [self](const AppProgress& p) {
        juce::MessageManager::callAsync([self, p] {
            if (self && self->screen_ == AppScreen::separating && self->cancelButton_.isEnabled())
                self->stage_.setText("Stage: " + juce::String(p.stage) + "   " +
                               juce::String(p.total ? (int)(100 * p.done / p.total) : 0) + "%",
                               juce::dontSendNotification);
        });
    };
    ctrl_.on_terminated = [self](bool ok, const std::string& msg) {
        juce::MessageManager::callAsync([self, ok, msg] {
            if (!self) return;
            self->screen_ = ok ? AppScreen::result : AppScreen::review;
            self->status_.setText(msg, juce::dontSendNotification);
            self->refreshForScreen();
        });
    };

    if (ctrl_.balanced_installed()) screen_ = AppScreen::import;
    else screen_ = AppScreen::setup;
    refreshForScreen();
}

MainContent::~MainContent() = default;

bool MainContent::isInterestedInFileDrag(const juce::StringArray& files) {
    return files.size() == 1;
}
void MainContent::fileDragEnter(const juce::StringArray&, int, int) {}
void MainContent::fileDragExit(const juce::StringArray&) {}
void MainContent::filesDropped(const juce::StringArray& files, int, int) {
    if (!files.isEmpty()) handleImport(files[0]);
}

void MainContent::handleImport(const juce::String& path) {
    std::string err = ctrl_.import_local(path.toStdString(), false);
    if (!err.empty()) {
        status_.setText(err, juce::dontSendNotification);
        return;
    }
    status_.setText("", juce::dontSendNotification);
    reviewView_.set_model(ctrl_.review());
    screen_ = AppScreen::review;
    refreshForScreen();
}

void MainContent::beginSeparation() {
    status_.setText("Starting separation...", juce::dontSendNotification);
    stage_.setText("Preparing...", juce::dontSendNotification);
    cancelButton_.setEnabled(true);
    resultMsg_.setText("", juce::dontSendNotification);
    screen_ = AppScreen::separating;
    refreshForScreen();
    ctrl_.start_separation();
}

void MainContent::goToImport() { screen_ = AppScreen::import; refreshForScreen(); }

ExportSettings MainContent::uiSettings() const {
    ExportSettings s;
    s.format = formatCombo_.getSelectedId() == 2 ? ExportFormat::flac : ExportFormat::wav;
    s.source_rate = ctrl_.review().sample_rate;
    s.target_rate = std::nullopt; // Match Source
    switch (depthCombo_.getSelectedId()) {
        case 1: s.depth = ExportDepth::bit16; break;
        case 3: s.depth = ExportDepth::bit32_float; break;
        default: s.depth = ExportDepth::bit24; break;
    }
    return s;
}

void MainContent::refreshSettingsControls() {
    bool flac = formatCombo_.getSelectedId() == 2;
    if (flac && depthCombo_.getSelectedId() == 3)
        depthCombo_.setSelectedId(2); // FLAC cannot carry 32-bit float
    ctrl_.set_settings(uiSettings());
}

void MainContent::refreshForScreen() {
    const bool showSetup  = (screen_ == AppScreen::setup);
    const bool showReview = (screen_ == AppScreen::review);
    const bool showImport = (screen_ == AppScreen::import);
    const bool showSep    = (screen_ == AppScreen::separating);
    const bool showResult = (screen_ == AppScreen::result);

    setupView_.setVisible(showSetup);
    reviewView_.setVisible(showReview);
    importButton_.setVisible(showImport);
    dropHint_.setVisible(showImport);
    stage_.setVisible(showSep);
    cancelButton_.setVisible(showSep);
    resultMsg_.setVisible(showResult);
    exportStemsButton_.setVisible(showResult);
    exportMixButton_.setVisible(showResult);
    presetLabel_.setVisible(showResult);
    formatCombo_.setVisible(showResult);
    depthCombo_.setVisible(showResult);
    destEditor_.setVisible(showResult);
    auditionHint_.setVisible(showResult);
    status_.setVisible(showImport || showReview || showResult || showSep);

    if (showResult) {
        destEditor_.setText(ctrl_.review().destination, juce::dontSendNotification);
        auditionHint_.setText("Raw stems export is independent of mixer state "
                              "(FR-010/FR-011). Mixer controls are a later screen.",
                              juce::dontSendNotification);
    }
    resizeForScreen();
}

void MainContent::resizeForScreen() {
    auto b = getLocalBounds();
    status_.setBounds(b.removeFromBottom(44).reduced(12, 0));
    auto r = b.reduced(12);
    auto row = [&](int h) { auto rr = juce::Rectangle<int>(r.getX(), r.getY(), r.getWidth(), h);
                            r.removeFromTop(h + 6); return rr; };

    switch (screen_) {
        case AppScreen::setup:     setupView_.setBounds(b); return;
        case AppScreen::review:    reviewView_.setBounds(b); return;
        case AppScreen::separating:
            stage_.setBounds(row(24));
            cancelButton_.setBounds(row(26));
            return;
        case AppScreen::import:
            importButton_.setBounds(row(30));
            dropHint_.setBounds(row(22));
            return;
        case AppScreen::result:
            resultMsg_.setBounds(row(60));
            exportStemsButton_.setBounds(row(28));
            exportMixButton_.setBounds(row(28));
            presetLabel_.setBounds(row(18));
            formatCombo_.setBounds(row(24));
            depthCombo_.setBounds(row(24));
            destEditor_.setBounds(row(26));
            auditionHint_.setBounds(row(40));
            return;
    }
}

void MainContent::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::darkgrey);
}

void MainContent::resized() { resizeForScreen(); }

} // namespace mm