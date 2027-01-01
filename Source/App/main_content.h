// main_content.h - desktop workflow host: owns the screens and connects them to
// the non-UI AppController. Controller callbacks arrive on worker threads and
// are bounced onto the message thread (constitution III).
#ifndef MM_APP_MAIN_CONTENT_H
#define MM_APP_MAIN_CONTENT_H

#include "App/app_controller.h"
#include "App/ui/about_screen.h"
#include "App/ui/panel_screens.h"
#include "App/ui/setup_screen.h"
#include "App/ui/model_dialog.h"
#include "App/ui/stems_screen.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm {

enum class AppScreen { first_run, youtube_setup, setup, separating, failed, stems, exported, closing, about };

class MainContent final : public juce::Component,
                          public juce::FileDragAndDropTarget {
public:
    static constexpr int kMinWidth = 1120, kMinHeight = 692;

    explicit MainContent(AppController& ctrl);
    ~MainContent() override;

    // True when the app may quit now. Otherwise shows the closing screen;
    // on_quit follows once the user stops the job.
    bool request_close();
    std::function<void()> on_quit;

    AppScreen screen() const { return screen_; }
    void show(AppScreen s);
    void import_file(const juce::String& path);
    void show_about();

    void resized() override;

    // Accept one file by drop (desktop.md).
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    juce::Component& component(AppScreen s);
    bool busy() const { return ctrl_.separating() || ctrl_.exporting(); }
    // Something that closing the app would stop.
    bool working() const { return busy() || ctrl_.setting_up() || importing_.isNotEmpty(); }
    juce::String closing_text() const;
    bool close_if_stopping();  // after a job ended; true when the app is closing
    void leave_closing();      // the jobs that the closing screen asked about are done
    void refresh_setup();
    bool any_model(); // whether one is installed; chooses it if the current one is not
    void open_model(const std::string& id);
    void setup_done(const std::string& id, const SetupResult& r);
    void choose_file();
    void import_youtube();
    void imported(LocalImportResult& r);
    void use_damaged();
    void begin_separation();
    void separation_ended(bool ok, const juce::String& message);
    void export_ended(const ExportOutcome& o);

    AppController& ctrl_;
    AppScreen screen_ = AppScreen::setup;

    ui::FirstRunScreen first_run_;
    ui::YouTubeSetupScreen youtube_setup_;
    ui::SetupScreen setup_;
    ui::SeparatingScreen separating_;
    ui::FailedScreen failed_;
    ui::StemsScreen stems_;
    ui::ExportedScreen exported_;
    ui::CloseScreen closing_;
    ui::AboutScreen about_;
    ui::ModelDialog dialog_;
    std::string dialog_model_;

    AppScreen before_closing_ = AppScreen::setup, before_about_ = AppScreen::setup;
    bool stopping_ = false;
    juce::String importing_, import_stage_, import_error_, notice_;
    RightsConfirmation youtube_rights_;
    bool from_youtube_ = false;       // the running or last import
    bool over_limit_youtube_ = false; // retried when the limit is lifted
    juce::String over_limit_path_; // retried when the limit is lifted
    LocalImportResult damaged_; // waits for the user to use it anyway
    bool unlimited_ = false;
    bool gpu_available_ = false;
    std::string exported_folder_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace mm

#endif // MM_APP_MAIN_CONTENT_H
