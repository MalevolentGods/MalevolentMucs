// panel_screens.h - the screens with the monster on the left and one message on
// the right: first run, separating, failed, exported and closing.
#ifndef MM_APP_UI_PANEL_SCREENS_H
#define MM_APP_UI_PANEL_SCREENS_H

#include "App/app_controller.h"
#include "App/ui/monster.h"
#include "App/ui/widgets.h"

namespace mm::ui {

class PanelScreen : public juce::Component {
public:
    explicit PanelScreen(Mood mood);
    void paint(juce::Graphics&) override;
    void resized() override;

protected:
    TextBlock heading_;
    // Lays out from top to bottom, vertically centred. Zero-height items and
    // their gap are left out.
    void add(juce::Component& c, std::function<int(int width)> height);
    void add(TextBlock& t);
    // Buttons side by side, wrapping when they do not fit.
    void add_buttons(std::vector<PillButton*> buttons, int height = 48, int padding = 24);
    int panel_width() const;

private:
    struct Item {
        juce::Component* component = nullptr;
        std::vector<PillButton*> buttons;
        int button_height = 0, padding = 0;
        std::function<int(int)> height;
    };
    int place(const Item& item, juce::Rectangle<int> area, bool apply) const;

    Monster monster_;
    std::vector<Item> items_;
};

// No usable model yet (FR-006).
class FirstRunScreen final : public PanelScreen {
public:
    explicit FirstRunScreen(const juce::String& model_folder);
    std::function<void()> on_download, on_check, on_later;
    void set_message(const juce::String& m) { problem_.set_text(m); resized(); }

private:
    class Card;
    TextBlock intro_, reason_, problem_, optional_;
    std::unique_ptr<juce::Component> card_;
    PillButton download_, check_, later_;
};

// Asks before the first YouTube import downloads yt-dlp and Deno.
class YouTubeSetupScreen final : public PanelScreen {
public:
    explicit YouTubeSetupScreen(const juce::String& folder);
    std::function<void()> on_accept, on_later;

private:
    TextBlock what_, size_, updates_, folder_;
    PillButton accept_, later_;
};

class SeparatingScreen final : public PanelScreen {
public:
    SeparatingScreen();
    ~SeparatingScreen() override;
    void start(const juce::String& description, bool has_result);
    void set_progress(const AppProgress& p);
    void set_cancelling();
    std::function<void()> on_cancel;

private:
    class StatusRow;
    class Steps;
    TextBlock intro_, kept_;
    std::unique_ptr<StatusRow> status_;
    ProgressBar bar_;
    std::unique_ptr<Steps> steps_;
    PillButton cancel_;
    bool cancelling_ = false;
};

class FailedScreen final : public PanelScreen {
public:
    FailedScreen();
    void set_failure(const AppProgress& at, const juce::String& details, bool has_result);
    std::function<void()> on_retry, on_choose, on_back;

private:
    TextBlock what_, safe_, details_;
    PillButton retry_, choose_, back_, show_details_;
};

class ExportedScreen final : public PanelScreen {
public:
    ExportedScreen();
    ~ExportedScreen() override;
    void set_outcome(const ExportOutcome& o);
    std::function<void()> on_reveal, on_back;

private:
    class Files;
    TextBlock where_, summary_;
    std::unique_ptr<Files> files_;
    PillButton reveal_, back_;
};

// Shown when the window is closed during a job (FR-007).
class CloseScreen final : public PanelScreen {
public:
    CloseScreen();
    void set_job(const juce::String& what, bool show_progress);
    void set_percent(int p) { bar_.set_percent(p); }
    void set_stopping();
    std::function<void()> on_stay, on_stop;

private:
    TextBlock what_;
    ProgressBar bar_;
    bool show_progress_ = true;
    PillButton stay_, stop_;
};

} // namespace mm::ui

#endif // MM_APP_UI_PANEL_SCREENS_H
