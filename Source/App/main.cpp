// main.cpp - Malevolent Mucs desktop app (T017).
#include "App/main_window.h"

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
    mm::remove_stale_jobs(p.scratch_dir);
    return p;
}

class MucsApp final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Malevolent Mucs"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String&) override {
        controller_ = std::make_unique<mm::AppController>();
        controller_->set_paths(prepare_paths());
        controller_->setup_catalog();
        window_ = std::make_unique<mm::MainWindow>(*controller_);
        window_->content().on_quit = [] { quit(); };
        window_->setVisible(true);
    }
    void shutdown() override {
        window_.reset();
        controller_.reset(); // cancels and joins running jobs
    }
    // Closing during a job asks first (FR-007).
    void systemRequestedQuit() override {
        if (!window_ || window_->content().request_close()) quit();
    }

private:
    std::unique_ptr<mm::AppController> controller_;
    std::unique_ptr<mm::MainWindow> window_;
};

} // namespace

START_JUCE_APPLICATION(MucsApp)
