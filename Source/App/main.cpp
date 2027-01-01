// main.cpp - Malevolent Mucs desktop app (T017).
#include "App/main_window.h"
#include "Audio/decode.h"
#include "Platform/platform.h"

#include <filesystem>

namespace {

mm::AppPaths prepare_paths() {
    auto p = mm::resolve_app_paths(mm::current_executable(), mm::home_dir());
    std::error_code ec;
    std::filesystem::create_directories(p.cache_dir, ec);
    std::filesystem::create_directories(p.scratch_dir, ec);
    mm::remove_stale_jobs(p.scratch_dir);
    return p;
}

// `--self-test <report.json>` checks an installed app without opening a window:
// its parts are beside it, and its FFmpeg libraries load and decode.
// build_support/release.py runs it from each finished package.
bool self_test(const juce::File& report) {
    const auto exe = mm::current_executable();
    const auto paths = mm::resolve_app_paths(exe, mm::home_dir());
    juce::Array<juce::var> steps;
    bool all = true;
    const auto step = [&](const char* name, bool passed) {
        auto* s = new juce::DynamicObject();
        s->setProperty("name", name);
        s->setProperty("passed", passed);
        steps.add(s);
        all = all && passed;
    };

    std::error_code ec;
    step("worker", std::filesystem::is_regular_file(paths.worker_path, ec));
#if JUCE_MAC
    const auto files = exe.parent_path().parent_path() / "Resources";
#else
    const auto files = exe.parent_path();
#endif
    bool complete = true;
    for (const char* f : {"stem_fission_worker.py", "stem_fission_requirements.txt", "demucs_gpu_worker.py",
                          "demucs_gpu_requirements.txt", "demucs_gpu_amd_requirements.txt", "Licences.txt"})
        complete = complete && std::filesystem::is_regular_file(files / f, ec);
    step("files", complete);

    const juce::TemporaryFile wav(".wav"); // one second of 16-bit mono silence
    {
        constexpr int kRate = 44100;
        juce::MemoryOutputStream out;
        out << "RIFF";
        out.writeInt(36 + kRate * 2);
        out << "WAVEfmt ";
        out.writeInt(16);
        out.writeShort(1);
        out.writeShort(1);
        out.writeInt(kRate);
        out.writeInt(kRate * 2);
        out.writeShort(2);
        out.writeShort(16);
        out << "data";
        out.writeInt(kRate * 2);
        out.writeRepeatedByte(0, kRate * 2);
        wav.getFile().replaceWithData(out.getData(), out.getDataSize());
        const auto track = mm::decode_media(
            std::filesystem::path(wav.getFile().getFullPathName().toStdString()));
        step("decode", track.ok && track.frames == kRate && track.rate == kRate);
    }

    auto* result = new juce::DynamicObject();
    result->setProperty("version", MM_VERSION);
    result->setProperty("steps", steps);
    return report.replaceWithText(juce::JSON::toString(juce::var(result))) && all;
}

class MucsApp final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Malevolent Mucs"; }
    const juce::String getApplicationVersion() override { return MM_VERSION; }
    bool moreThanOneInstanceAllowed() override { return getCommandLineParameterArray().contains("--self-test"); }

    void initialise(const juce::String&) override {
        const auto args = getCommandLineParameterArray();
        if (const int at = args.indexOf("--self-test"); at >= 0) {
            setApplicationReturnValue(
                self_test(juce::File::getCurrentWorkingDirectory().getChildFile(args[at + 1].unquoted())) ? 0 : 1);
            quit();
            return;
        }
        controller_ = std::make_unique<mm::AppController>();
        controller_->set_paths(prepare_paths());
        controller_->setup_catalog();
        window_ = std::make_unique<mm::MainWindow>(*controller_);
        window_->content().on_quit = [] { quit(); };
        window_->setVisible(true);
#if JUCE_MAC
        juce::PopupMenu about;
        about.addItem("About Malevolent Mucs", [this] { if (window_) window_->content().show_about(); });
        juce::MenuBarModel::setMacMainMenu(&menu_, &about);
#endif
    }
    void shutdown() override {
#if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu(nullptr);
#endif
        window_.reset();
        controller_.reset(); // cancels and joins running jobs
    }
    // Closing during a job asks first (FR-007).
    void systemRequestedQuit() override {
        if (!window_ || window_->content().request_close()) quit();
    }

private:
#if JUCE_MAC
    struct NoMenus final : juce::MenuBarModel { // only the menu with the app's name
        juce::StringArray getMenuBarNames() override { return {}; }
        juce::PopupMenu getMenuForIndex(int, const juce::String&) override { return {}; }
        void menuItemSelected(int, int) override {}
    } menu_;
#endif
    std::unique_ptr<mm::AppController> controller_;
    std::unique_ptr<mm::MainWindow> window_;
};

} // namespace

START_JUCE_APPLICATION(MucsApp)
