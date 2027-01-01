// main_window.h - the app window.
#ifndef MM_APP_MAIN_WINDOW_H
#define MM_APP_MAIN_WINDOW_H

#include "App/main_content.h"
#include "App/ui/look.h"
#include "App/ui/native_support.h"

namespace mm {

class MainWindow final : public juce::DocumentWindow {
public:
    explicit MainWindow(AppController& controller)
        : DocumentWindow("Malevolent Mucs", ui::col::ink, DocumentWindow::allButtons), content_(controller) {
        setLookAndFeel(&look_);
        juce::LookAndFeel::setDefaultLookAndFeel(&look_); // pop-up menus and tooltips
        setUsingNativeTitleBar(true);
        setContentNonOwned(&content_, false);
        setResizable(true, false);
        // 1280 x 800 with the title bar, or what the screen has room for.
        const int bar = getPeer() ? getPeer()->getFrameSize().getTop() : 28;
        setResizeLimits(MainContent::kMinWidth, MainContent::kMinHeight, 10000, 10000);
        centreWithSize(1280, 800 - bar);
        ui::style_title_bar(*this); // last: the calls above may recreate the native window
        tooltips_.setLookAndFeel(&look_);
    }
    ~MainWindow() override {
        clearContentComponent();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        setLookAndFeel(nullptr);
        tooltips_.setLookAndFeel(nullptr);
    }
    void closeButtonPressed() override { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); }
    MainContent& content() { return content_; }

private:
    ui::Look look_;
    MainContent content_;
    juce::TooltipWindow tooltips_{nullptr, 600};
};

} // namespace mm

#endif // MM_APP_MAIN_WINDOW_H
