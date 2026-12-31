// stem_fission_dialog.h - popup that explains what Stem Fission needs, sets it
// up after the user agrees, and removes it again (FR-006, FR-016).
#ifndef MM_APP_UI_STEM_FISSION_DIALOG_H
#define MM_APP_UI_STEM_FISSION_DIALOG_H

#include "App/ui/widgets.h"
#include "Models/stem_fission_setup.h"

namespace mm::ui {

// Whole setup, 0 to 100. The model download takes most of the time.
int setup_percent(const SetupProgress& p);

class StemFissionDialog final : public juce::Component {
public:
    enum class View { hidden, requirements, running, failed, ready, remove };

    StemFissionDialog();
    ~StemFissionDialog() override;

    void show_requirements(const juce::String& model, const SetupPlan& plan, bool large);
    void show_running(const juce::String& model, const SetupProgress& p);
    void set_progress(const SetupProgress& p); // only while running
    void set_stopping();
    void show_failed(const juce::String& model, const SetupResult& r);
    void show_ready(const juce::String& model);
    void show_remove(const juce::String& model, std::uint64_t bytes);
    void close();
    View view() const { return view_; }

    std::function<void()> on_install, on_stop, on_use, on_remove, on_closed;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& k) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class CheckRow;
    void open(View v, const juce::String& heading, const juce::String& text);

    View view_ = View::hidden;
    juce::Rectangle<int> panel_;
    TextBlock heading_, text_, problem_, details_, step_, footer_;
    juce::OwnedArray<CheckRow> rows_;
    ProgressBar bar_;
    PillButton primary_, secondary_, show_details_, get_;
    juce::String link_;
};

} // namespace mm::ui

#endif // MM_APP_UI_STEM_FISSION_DIALOG_H
