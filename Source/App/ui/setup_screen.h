// setup_screen.h - import and review (FR-002..FR-005, desktop.md Setup).
#ifndef MM_APP_UI_SETUP_SCREEN_H
#define MM_APP_UI_SETUP_SCREEN_H

#include "App/models.h"
#include "App/ui/monster.h"
#include "App/ui/widgets.h"
#include "Import/rights_confirm.h"
#include "Import/youtube_tools.h"

namespace mm::ui {

// What the setup screen shows. The host rebuilds it after every change.
struct SetupState {
    ReviewModel review;
    SetupModel models;
    int setup_percent = 0;        // of the model that is being set up
    bool has_result = false;      // offers the way back to the last stems
    bool gpu_available = false;   // offers the choice between GPU and CPU
    bool use_gpu = false;
    bool gpu_removable = false;   // GPU support is set up and can be removed
    juce::String importing;       // file being read, or empty
    juce::String import_stage;    // what the import is doing
    juce::String import_error;    // shown in the monster's mouth
    bool damaged = false;         // offers to use the readable part of the file
    juce::String notice;          // shown above the Separate button
};

class ModelCard;

class SetupScreen final : public juce::Component {
public:
    SetupScreen();
    ~SetupScreen() override;
    void set_state(const SetupState& s);
    void set_drag_over(bool over);
    void clear_youtube_link();
    const RightsConfirmation& youtube_rights() const { return rights_; }

    std::function<void()> on_choose, on_use_damaged, on_cancel_import, on_separate, on_back, on_about;
    std::function<void(const std::string& model_id)> on_model, on_remove_model;
    std::function<void()> on_remove_gpu;
    std::function<void(int)> on_parts;
    std::function<void(bool)> on_unlimited, on_device; // on_device: true for the GPU
    std::function<void(const juce::String&)> on_folder;
    std::function<void(const RightsConfirmation&)> on_youtube;

    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void refresh();
    int left_width() const;

    SetupState s_;
    bool drag_over_ = false;

    TextBlock title_;
    PillButton about_, back_;
    Monster monster_{Mood::open};
    TextBlock file_, info_, hint_;
    PillButton choose_, use_damaged_;

    TextBlock youtube_title_;
    juce::TextEditor youtube_link_;
    PillButton youtube_import_;
    CheckBox youtube_rights_;
    RightsConfirmation rights_;
    TextBlock youtube_note_;

    TextBlock model_title_;
    juce::OwnedArray<ModelCard> cards_;
    juce::String shown_models_;
    TextBlock split_title_;
    Segmented parts_;
    TextBlock device_title_;
    Segmented device_;
    PillButton remove_gpu_;
    juce::OwnedArray<TextBlock> part_names_;
    TextBlock bleed_note_;
    TextBlock folder_label_;
    FolderButton folder_;
    CheckBox unlimited_;
    TextBlock notice_;
    PillButton separate_;
};

} // namespace mm::ui

#endif // MM_APP_UI_SETUP_SCREEN_H
