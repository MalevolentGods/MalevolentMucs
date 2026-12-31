// main.cpp - Malevolent Mucs JUCE application (T017 GUI host + wired workflow).
//
// Hosts the offline-capable desktop workflow (setup -> import -> review ->
// separate -> export) via AppController + MainContent, driving the shared
// mm_core and the vendored AGPLv3 JUCE 8.
#include <juce_gui_basics/juce_gui_basics.h>

#include "App/app_controller.h"
#include "App/app_paths.h"
#include "App/main_content.h"

#include <cstdlib>
#include <filesystem>

namespace {

mm::AppPaths prepare_paths() {
    const char* home = std::getenv("HOME");
    auto p = mm::resolve_app_paths(mm::current_executable(),
                                   home ? std::filesystem::path(home)
                                        : std::filesystem::temp_directory_path());
    std::error_code ec;
    std::filesystem::create_directories(p.cache_dir, ec);
    std::filesystem::create_directories(p.scratch_dir, ec);
    return p;
}

} // namespace

class MmApp final : public juce::JUCEApplication {
public:
    MmApp() = default;
    const juce::String getApplicationName() override { return "Malevolent Mucs"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String&) override {
        mainWindow.reset(new MainWindow("Malevolent Mucs"));
    }
    void shutdown() override { mainWindow = nullptr; }

    class MainWindow final : public juce::DocumentWindow {
    public:
        explicit MainWindow(juce::String name)
            : DocumentWindow(name, juce::Colours::darkgrey,
                             DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            controller.set_paths(prepare_paths());
            controller.setup_catalog();
            content.reset(new mm::MainContent(controller));
            setContentOwned(content.get(), true);
            centreWithSize(720, 460);
            setVisible(true);
        }
        void closeButtonPressed() override {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        mm::AppController controller;
        std::unique_ptr<mm::MainContent> content;
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(MmApp)