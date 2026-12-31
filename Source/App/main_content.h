// main_content.h - desktop workflow host (wires AppController to JUCE views).
//
// Drives the offline path end-to-end using the non-UI AppController:
//   first-run setup (SetupView) -> local import (picker/drop) -> ReviewView ->
//   separation (background) -> audition (mixer) -> export (stems/mix).
// All controller callbacks are bounced onto the message thread so the UI stays
// responsive while mm-worker runs (constitution III).
#ifndef MM_APP_MAIN_CONTENT_H
#define MM_APP_MAIN_CONTENT_H

#include "App/app_controller.h"
#include "App/review_view.h"
#include "App/setup_view.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm {

enum class AppScreen { setup, import, review, separating, result };

class MainContent final : public juce::Component,
                          public juce::FileDragAndDropTarget {
public:
    explicit MainContent(AppController& ctrl);
    ~MainContent() override;

    // JUCE
    void resized() override;
    void paint(juce::Graphics& g) override;

    // Drag-and-drop local import (desktop.md: accept one file by drop).
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    AppController& ctrl_;
    AppScreen screen_ = AppScreen::setup;

    // Views
    SetupView setupView_;
    ReviewView reviewView_;

    // Import banner
    juce::TextButton importButton_;
    juce::Label dropHint_;
    juce::Label status_;

    // Separation progress UI
    juce::Label stage_;
    juce::TextButton cancelButton_;

    // Result / audition
    juce::Label resultMsg_;
    juce::TextButton exportStemsButton_;
    juce::TextButton exportMixButton_;
    juce::Label presetLabel_;
    juce::ComboBox formatCombo_;
    juce::ComboBox depthCombo_;
    juce::TextEditor destEditor_;
    juce::Label auditionHint_;

    void resizeForScreen();
    void refreshForScreen();
    void handleImport(const juce::String& path);
    void beginSeparation();
    void goToImport();

    // Sorted refresh of audition mixer gains change -> nothing interactive here;
    // mixer interaction is text-editable below (kept simple).
    void refreshSettingsControls();
    ExportSettings uiSettings() const;
};

} // namespace mm

#endif // MM_APP_MAIN_CONTENT_H