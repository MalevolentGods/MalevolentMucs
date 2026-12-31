// main.cpp - Malevolent Mucs JUCE application (T017 GUI host + wired workflow).
//
// Hosts the offline-capable desktop workflow (setup -> import -> review ->
// separate -> export) via AppController + MainContent, driving the shared
// mm_core and the vendored AGPLv3 JUCE 8.
#include <juce_gui_basics/juce_gui_basics.h>

#include "App/app_controller.h"
#include "App/main_content.h"

#include <filesystem>

namespace {

// Resolve runtime paths for the offline workflow. The worker binary and model
// root may be provided by env var (MM_WORKER_PATH / MM_MODEL_ROOT) or defaulted
// to a sibling build/ directory, mirroring the test-harness conventions.
mm::AppPaths resolve_paths() {
    mm::AppPaths p;
    // Worker: env MM_WORKER_PATH, else a sibling `mm-worker` in the CWD tree.
    if (const char* w = std::getenv("MM_WORKER_PATH"); w && *w) {
        p.worker_path = w;
    } else {
        p.worker_path = "mm-worker"; // assume deployed beside the app on PATH
    }
    if (const char* m = std::getenv("MM_MODEL_ROOT"); m && *m) {
        p.model_root = m;
    } else {
        // Default: <cwd>/models/balanced
        p.model_root = (std::filesystem::current_path() / "models" / "balanced").string();
    }
    const char* home = std::getenv("HOME");
    std::filesystem::path base = home ? std::filesystem::path(home) : std::filesystem::temp_directory_path();
    p.cache_dir = base / ".mm" / "cache";
    p.scratch_dir = base / ".mm" / "scratch";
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
            controller.set_paths(resolve_paths());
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