// ui_screens_test.cpp - drives the real app window through every screen.
//
// Uses AppController with scripted workers, presses the real buttons, checks
// that nothing is clipped or overlaps at the default and the smallest window
// size, and saves a PNG of the whole window for each screen.
//
// Usage: mm_ui_screens OUTPUT_DIR
#if defined(__APPLE__)
#import <AppKit/AppKit.h>
#endif

#include "App/main_window.h"
#include "Export/raw_export.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Tests/Support/script.h"

#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace mm;

namespace {

int failures = 0;
#define EXPECT(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

#if defined(__APPLE__)
NSWindow* native(juce::Component& c) { return [(__bridge NSView*) c.getPeer()->getNativeHandle() window]; }

void save_window(juce::Component& window, const fs::path& file) {
    NSView* frame = native(window).contentView.superview;
    const auto size = frame.bounds.size;
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nullptr pixelsWide:(NSInteger) size.width pixelsHigh:(NSInteger) size.height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    rep.size = size;
    [frame cacheDisplayInRect:frame.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[NSString stringWithUTF8String:file.c_str()] atomically:YES];
}
#else
void save_window(juce::Component& window, const fs::path& file) { // without the title bar
    juce::File png(juce::String::fromUTF8(file.string().c_str()));
    png.deleteFile();
    juce::FileOutputStream out(png);
    juce::PNGImageFormat().writeImageToStream(window.createComponentSnapshot(window.getLocalBounds()), out);
}
#endif

template <typename T> T* find(juce::Component& root, const std::function<bool(T&)>& match) {
    for (auto* c : root.getChildren()) {
        if (!c->isVisible()) continue;
        if (auto* t = dynamic_cast<T*>(c); t && match(*t)) return t;
        if (auto* t = find<T>(*c, match)) return t;
    }
    return nullptr;
}

juce::String name_of(juce::Component& c) {
    if (auto* b = dynamic_cast<juce::Button*>(&c)) return "button '" + b->getButtonText() + "'";
    return "'" + c.getTitle() + "'";
}

void check_layout(juce::Component& root, const juce::String& where) {
    const auto fail = [&](const juce::String& what) {
        std::fprintf(stderr, "LAYOUT %s: %s\n", where.toRawUTF8(), what.toRawUTF8());
        ++failures;
    };
    auto shown = [](juce::Component* c) {
        auto* t = dynamic_cast<ui::TextBlock*>(c);
        return c->isVisible() && !(t && t->text().isEmpty()) && !dynamic_cast<ui::Monster*>(c);
    };
    for (int i = 0; i < root.getNumChildComponents(); ++i) {
        auto* a = root.getChildComponent(i);
        if (!shown(a)) continue;
        if (a->getWidth() <= 0 || a->getHeight() <= 0) fail(name_of(*a) + " has no size");
        if (!root.getLocalBounds().contains(a->getBounds())) fail(name_of(*a) + " leaves its parent");
        if (auto* t = dynamic_cast<ui::TextBlock*>(a))
            if (t->height_for(t->getWidth()) > t->getHeight() + 2) fail(name_of(*a) + " is cut off");
        if (auto* p = dynamic_cast<ui::PillButton*>(a); p && p->getWidth() != p->getHeight() && p->ideal_width(4) > p->getWidth())
            fail(name_of(*a) + " is too narrow");
        for (int j = i + 1; j < root.getNumChildComponents(); ++j) {
            auto* b = root.getChildComponent(j);
            if (dynamic_cast<ui::ModelDialog*>(b)) continue; // a popup covers the screen
            if (shown(b) && a->getBounds().intersects(b->getBounds()))
                fail(name_of(*a) + " overlaps " + name_of(*b));
        }
        if (!dynamic_cast<juce::ComboBox*>(a) && !dynamic_cast<juce::TextEditor*>(a)) check_layout(*a, where);
    }
}

std::string progress(int percent) {
    return "echo '{\"v\":1,\"type\":\"progress\",\"job\":\"app-1\",\"stage\":\"separate\",\"done\":" + std::to_string(percent)
         + ",\"total\":100}'\n";
}

} // namespace

class ScreensApp final : public juce::JUCEApplication, private juce::Timer {
public:
    const juce::String getApplicationName() override { return "mm_ui_screens"; }
    const juce::String getApplicationVersion() override { return "1"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String&) override {
        out_ = getCommandLineParameterArray()[0].toStdString();
        fs::create_directories(out_);
        tmp_ = fs::temp_directory_path() / ("mm_ui_" + std::to_string(process_id()));
        fs::create_directories(tmp_ / "scratch");
        make_audio();

        ctrl_ = std::make_unique<AppController>();
        paths_.scratch_dir = tmp_ / "scratch";
        paths_.export_dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName().toStdString() + "/Music/Malevolent Mucs";
        paths_.models_dir = "/Users/you/Library/Application Support/Malevolent Mucs/models"; // shown only; replaced below
        paths_.model_root = (tmp_ / "none").string();
        paths_.stem_fission_dir = tmp_ / "stem-fission";
        paths_.youtube_dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName().toStdString()
                           + "/Library/Application Support/Malevolent Mucs/youtube"; // shown only; replaced below
        ctrl_->set_paths(paths_);
        ctrl_->setup_catalog();
        window_ = std::make_unique<MainWindow>(*ctrl_);
        // The screens above show the real folder. Import must never use the tools in it.
        paths_.youtube_dir = tmp_ / "no-tools";
        paths_.models_dir = tmp_ / "models";
        ctrl_->set_paths(paths_);
        content().on_quit = [this] { quit_asked_ = true; };
        window_->setAlpha(0.0f); // do not disturb the desktop
        window_->setVisible(true);
        default_size_ = {content().getWidth(), content().getHeight()};
        EXPECT(window_->getPeer()->getFrameSize().getTop() + content().getHeight() == 800 && content().getWidth() == 1280);
        plan();
        startTimer(30);
    }
    void shutdown() override {
        window_.reset();
        ctrl_.reset();
        std::error_code ec;
        fs::remove_all(tmp_, ec);
    }

private:
    MainContent& content() { return window_->content(); }

    // ---- script --------------------------------------------------------------
    void step(std::function<void()> f) { steps_.push_back(std::move(f)); }
    void wait(const char* what, std::function<bool()> f) {
        steps_.push_back([this, what, f] {
            if (f()) return;
            if (++waited_ > 1000) { std::fprintf(stderr, "FAIL timeout: %s\n", what); ++failures; finish(); return; }
            again_ = true;
        });
    }
    void wait_screen(AppScreen s, const char* what) { wait(what, [this, s] { return content().screen() == s; }); }
    void click(const char* text) {
        step([this, text] {
            auto* b = find<juce::Button>(content(), [&](juce::Button& x) {
                return x.isEnabled() && (x.getButtonText() == ui::u8(text) || x.getTitle() == ui::u8(text));
            });
            if (!b) { std::fprintf(stderr, "FAIL no enabled button '%s'\n", text); ++failures; return; }
            b->triggerClick();
        });
        pause(3);
    }
    void pause(int ticks) { for (int i = 0; i < ticks; ++i) step([] {}); }
    // Default size, smallest size and a large size; screenshots of the first two.
    void shoot(const char* name) {
        const auto size = [this](int w, int h) { return [this, w, h] { window_->setSize(w, h); }; };
        step([this] { window_->setSize(default_size_.x, default_size_.y); });
        pause(3);
        step([this, name] { check(name, "", ""); });
        step(size(MainContent::kMinWidth, MainContent::kMinHeight));
        pause(3);
        step([this, name] { check(name, "-min", " (smallest)"); });
        step(size(1900, 1100));
        step([this, name] { check_layout(content(), juce::String(name) + " (large)"); });
        step([this] { window_->setSize(default_size_.x, default_size_.y); });
        pause(2);
    }
    void check(const char* name, const char* suffix, const char* note) {
        check_layout(content(), juce::String(name) + note);
        save_window(*window_, out_ / (std::string(name) + suffix + ".png"));
    }
    void worker(const std::string& name, const std::string& body) {
        paths_.worker_path = test::worker_script(tmp_ / name, body);
        ctrl_->set_paths(paths_);
    }
    bool has_text(const char* part) {
        return find<ui::TextBlock>(content(), [&](ui::TextBlock& t) { return t.text().contains(ui::u8(part)); }) != nullptr;
    }

    // ---- YouTube: a scripted yt-dlp in a private folder, no network ------------
    void youtube_tool(const std::string& body) {
        const fs::path dir = tmp_ / "youtube";
        fs::create_directories(dir / "yt-dlp/1");
        fs::create_directories(dir / "deno/1");
        std::ofstream(dir / "installed.txt") << "yt-dlp=1\ndeno=1\ndeno_since=" << std::time(nullptr) << "\nchecked=" << std::time(nullptr) << "\n";
#if defined(_WIN32)
        const std::string exe = ".exe";
#else
        const std::string exe;
#endif
        std::ofstream(dir / "deno/1" / ("deno" + exe)) << "x";
        test::write_script(dir / "yt-dlp/1" / ("yt-dlp" + exe), body);
        paths_.youtube_dir = dir;
        ctrl_->set_paths(paths_);
    }
    void type_link(const char* link) {
        step([this, link] {
            auto* e = find<juce::TextEditor>(content(), [](juce::TextEditor& t) { return t.getTitle() == "YouTube link"; });
            EXPECT(e && e->isEnabled());
            if (e) e->setText(link);
        });
        pause(3);
    }
    bool can_import() {
        auto* b = find<juce::Button>(content(), [](juce::Button& x) { return x.getButtonText() == "Import"; });
        return b && b->isEnabled();
    }
    void plan_youtube() {
        const char* rights = "I have the rights to download and process this video";
        type_link("https://example.com/watch?v=9N-I-tYHqDA");
        step([this] { EXPECT(has_text("a link to one YouTube video") && !can_import()); });
        shoot("Setup-youtube-bad-link");
        type_link("https://youtu.be/9N-I-tYHqDA");
        step([this] { EXPECT(!can_import()); });
        click(rights);
        step([this] { EXPECT(can_import()); });
        type_link("https://youtu.be/9N-I-tYHqDB"); // an edit takes the confirmation back
        step([this] { EXPECT(!can_import()); });
        click(rights);
        shoot("Setup-youtube-ready");
        click("Import");
        wait_screen(AppScreen::youtube_setup, "YouTube setup");
        shoot("YouTubeSetup");
        click("Not now");
        step([this] {
            EXPECT(content().screen() == AppScreen::setup && can_import());
            youtube_tool("echo 'ERROR: [youtube] x: Private video. Sign in if you have been granted access to this video'\nexit 1\n");
        });
        click("Import");
        wait("private video", [this] { return has_text("This video is private or needs a sign-in"); });
        shoot("Setup-youtube-error");
        step([this] { youtube_tool("echo 'MM-TITLE Ten hours of rain'\necho 'MM-SECONDS 36000'\nsleep 30\n"); });
        click("Import");
        wait("too long", [this] { return has_text("Ten hours of rain lasts 10:00:00"); });
        shoot("Setup-youtube-too-long");
        step([this] {
            youtube_tool("echo 'MM-TITLE Mr. Muck, live at the swamp'\necho 'MM-SECONDS 222'\necho 'MM-BYTES 45 100'\n"
                         "while [ ! -e '" + (tmp_ / "go").string() + "' ]; do sleep 0.1; done\n"
                         "cp '" + (tmp_ / "rehearsal-take-3.wav").string() + "' audio.wav\n");
        });
        click("Import");
        wait("download", [this] { return has_text("Downloading the audio, 45%"); });
        shoot("Setup-youtube-downloading");
        step([this] { EXPECT(!content().request_close() && has_text("Closing now stops the YouTube import. Nothing from it is kept.")); });
        shoot("Close-import");
        click("Keep working");
        step([this] { EXPECT(content().screen() == AppScreen::setup && has_text("Downloading the audio, 45%")); });
        click("Cancel");
        wait("cancelled", [this] { return !has_text("Downloading") && has_text("Drop a file here"); });
        click("Import");
        wait("download again", [this] { return has_text("Downloading the audio, 45%"); });
        step([this] { std::ofstream(tmp_ / "go") << "x"; });
        wait("import from YouTube", [this] { return has_text("Mr. Muck, live at the swamp") && has_text("3:42, stereo, 48 kHz"); });
        step([this] { EXPECT(!can_import() && std::distance(fs::directory_iterator(tmp_ / "scratch"), fs::directory_iterator()) == 1); });
        shoot("Setup-youtube-done");
    }

    void plan() {
        // ---- no model
        wait_screen(AppScreen::first_run, "first run");
        shoot("FirstRun");
        click("Check again");
        step([this] { EXPECT(content().screen() == AppScreen::first_run && has_text("was not found")); });
        shoot("FirstRun-still-missing");
        step([this] {
            fs::create_directories(tmp_ / "none");
            std::ofstream(tmp_ / "none" / "demucs.ggml") << "another model";
        });
        click("Check again");
        step([this] { EXPECT(content().screen() == AppScreen::first_run && has_text("isn’t the Balanced model")); });
        shoot("FirstRun-wrong-file");
        step([this] { fs::remove(tmp_ / "none" / "demucs.ggml"); });
        click("Download Balanced");
        step([this] {
            EXPECT(has_text("Download Balanced") && has_text("Hugging Face") && has_text("terms for the weights are unclear"));
            EXPECT(!ctrl_->setting_up() && !fs::exists(paths_.models_dir)); // nothing moves before a yes
        });
        shoot("FirstRun-download");
        click("Not now");
        step([this] { EXPECT(content().screen() == AppScreen::first_run); });
        click("Later");
        shoot("Setup-no-model");
        step([this] {
            std::ofstream(tmp_ / "none" / "demucs.ggml") << "x";
            ctrl_->set_balanced_file(1, sha256_of_file(tmp_ / "none" / "demucs.ggml").sha256);
        });
        click("Balanced. Demucs. 2 or 4 parts. Not installed."); // finds the copy that appeared
        shoot("Setup-empty");
        click("About");
        step([this] { EXPECT(content().screen() == AppScreen::about && has_text("GNU Affero General Public License")); });
        shoot("About");
        step([this] {
            auto* box = find<juce::ComboBox>(content(), [](juce::ComboBox&) { return true; });
            auto* text = find<juce::TextEditor>(content(), [](juce::TextEditor& t) { return t.getTitle() == "Licence text"; });
            EXPECT(box && text && box->getNumItems() == 10 && text->getText().contains("Remote Network Interaction"));
            for (int i = 0; box && text && i < box->getNumItems(); ++i) {
                box->setSelectedItemIndex(i, juce::sendNotificationSync);
                EXPECT(text->getText().length() > 500 && !text->getText().contains("####"));
            }
        });
        click("Back");
        step([this] { EXPECT(content().screen() == AppScreen::setup); });

        plan_youtube();

        // ---- import: an unusable file, then a good one
        step([this] { std::ofstream(tmp_ / "notes.wav") << "this is not audio"; content().import_file((tmp_ / "notes.wav").string()); });
        wait("import error", [this] { return has_text("notes.wav: "); });
        shoot("Setup-bad-file");
        step([this] {
            fs::copy_file(tmp_ / "rehearsal-take-3.wav", tmp_ / "cut-short.wav", fs::copy_options::overwrite_existing);
            fs::resize_file(tmp_ / "cut-short.wav", 44 + (fs::file_size(tmp_ / "cut-short.wav") - 44) / 2);
            content().import_file((tmp_ / "cut-short.wav").string());
        });
        wait("damaged file", [this] { return has_text("cut-short.wav is damaged or cut off. Only 1:51 of 3:42 can be read."); });
        shoot("Setup-damaged-file");
        click("Use it anyway");
        step([this] { EXPECT(has_text("1:51, stereo, 48 kHz") && !has_text("damaged")); });
        step([this] { content().import_file((tmp_ / "rehearsal-take-3.wav").string()); });
        wait("import", [this] { return has_text("3:42, stereo, 48 kHz"); });
        shoot("Setup");

        // ---- Stem Fission: the popup asks first, and a failed setup changes nothing
        click("Stem Fission Small. Meta. 2 or 4 parts. Uses Python.");
        step([this] {
            #if defined(_WIN32)
            const char *kSystem = "Windows 10 or 11", *kSpeed = "NVIDIA";
#else
            const char *kSystem = "macOS 14 or newer", *kSpeed = "4-minute song";
#endif
            EXPECT(has_text("Set up Stem Fission Small") && has_text(kSystem) && has_text("Hugging Face") && has_text(kSpeed));
            EXPECT(!fs::exists(paths_.stem_fission_dir) && !ctrl_->setting_up());
            for (const char* behind : {"Run on: CPU", "Split into: 2 parts", "Choose file", "Separate into 4 parts"}) {
                if (!ui::gpu_supported() && juce::String(behind).startsWith("Run on")) continue; // not shown
                auto* b = find<juce::Button>(content(), [&](juce::Button& x) { return x.getButtonText() == behind || x.getTitle() == behind; });
                EXPECT(b && !b->isEnabled()); // nothing behind the popup can be used
            }
            auto* link = find<juce::TextEditor>(content(), [](juce::TextEditor& t) { return t.getTitle() == "YouTube link"; });
            EXPECT(link && !link->isEnabled());
            auto s = StemFissionSources::for_host(HostOs::macos);
            s.uv_url = "file:///missing/uv.tar.gz";
            ctrl_->set_setup_sources(s);
        });
        shoot("StemFission");
        click("Download and set up");
        wait("setup failure", [this] { return has_text("Stem Fission Small isn’t ready"); });
        click("Show details");
        shoot("StemFission-failed");
        click("Close");
        step([this] { EXPECT(ctrl_->selected_model() == "balanced"); });
        click("Stem Fission Large. Meta. 2 or 4 parts. Uses Python.");
        shoot("StemFission-large");
        click("Not now");
        step([this] { EXPECT(!has_text("Set up Stem Fission Large")); });
        // ---- Extended: a failed download, then the model and its six parts
        click("Extended. Demucs. 2 or 6 parts. Not installed.");
        step([this] { EXPECT(has_text("Download Extended") && has_text("The piano part is weak") && has_text("non-commercial"));
            ctrl_->set_demucs_source("file:///missing/"); // set_paths brings back the real one
        });
        shoot("Extended");
        click("Download");
        wait("download failure", [this] { return has_text("Extended isn’t ready"); });
        shoot("Extended-failed");
        click("Close");
        click("High quality. Demucs. 2 or 4 parts. Not installed.");
        shoot("HighQuality");
        click("Not now");
        step([this] { place_extended(); ctrl_->set_paths(paths_); content().show(AppScreen::setup); });
        click("Extended. Demucs. 2 or 6 parts. Works offline.");
        step([this] { EXPECT(ctrl_->review().mode == 6 && has_text("Guitar") && has_text("Piano")); });
        shoot("Setup-extended");
        click("Remove Extended");
        shoot("Extended-remove");
        click("Keep it");
        click("Balanced. Demucs. 2 or 4 parts. Works offline.");
        click("Split into: 2 parts");
        step([this] { EXPECT(ctrl_->review().mode == 2 && has_text("Accompaniment")); });
        click("Split into: 4 parts");
        if (ui::gpu_supported()) {
            step([this] { EXPECT(ctrl_->device() == ComputeDevice::gpu); }); // the default where there is one
            click("Run on: CPU");
            step([this] { EXPECT(ctrl_->device() == ComputeDevice::cpu); });
            shoot("Setup-cpu");
            click("Run on: GPU");
        }

        // ---- GPU support, as on a Windows PC: choosing the GPU asks first
        const auto pc = [](const char* card) {
            return HostSystem{HostOs::windows, "11", true, 64ULL << 30, 500000000000ULL, true, {{card, GpuVendor::amd, "26.8.1"}}};
        };
        step([this, pc] {
            ctrl_->set_gpu_host(pc("AMD Radeon RX 7900 XTX"));
            ctrl_->set_device(ComputeDevice::cpu);
            content().show(AppScreen::setup);
        });
        click("Run on: GPU");
        step([this] {
            EXPECT(has_text("Set up GPU support") && has_text("7900 XTX") && has_text("2.3 GB"));
            EXPECT(!ctrl_->setting_up() && ctrl_->device() == ComputeDevice::cpu);
        });
        shoot("GpuSupport");
        click("Not now");
        step([this, pc] { ctrl_->set_gpu_host(pc("AMD Radeon RX 6600")); content().show(AppScreen::setup); });
        click("Run on: GPU");
        step([this] { EXPECT(has_text("doesn’t support the AMD Radeon RX 6600")); });
        shoot("GpuSupport-unsupported");
        click("Close");
        step([this, pc] { // as after a finished setup
            ctrl_->set_gpu_host(pc("AMD Radeon RX 7900 XTX"));
            const auto root = GpuSupport(paths_.stem_fission_dir, {}).root(GpuVendor::amd);
            const auto python = GpuSupport(paths_.stem_fission_dir, {}).python(GpuVendor::amd);
            fs::create_directories(python.parent_path());
            std::ofstream(python) << "x";
            std::ofstream(root / "graphics") << "amd torch-2.9.1+rocm7.2.1 demucs-4.1.0";
            content().show(AppScreen::setup);
        });
        click("Run on: GPU");
        step([this] { EXPECT(ctrl_->job_device() == ComputeDevice::gpu); });
        shoot("Setup-gpu-support");
        click("Remove GPU files");
        shoot("GpuSupport-remove");
        click("Remove");
        step([this] {
            EXPECT(!ctrl_->gpu_support_installed() && ctrl_->job_device() == ComputeDevice::cpu);
            ctrl_->set_gpu_host({HostOs::macos, "15.2", true, 64ULL << 30, 500000000000ULL, true, {}});
            if (ui::gpu_supported()) ctrl_->set_device(ComputeDevice::gpu);
            content().show(AppScreen::setup);
        });

        // ---- a job that crashes at 46%
        step([this] { worker("crash.sh", progress(46) + "sleep 1\nkill -SEGV $$\n"); });
        click("Separate into 4 parts");
        wait_screen(AppScreen::failed, "failed");
        step([this] { EXPECT(has_text("at 46%") && !has_text("last result")); });
        click("Show details");
        shoot("Failed-details");

        // ---- retry succeeds
        step([this] {
            worker("good.sh", progress(46) + "sleep 1\nfor s in vocals drums bass other; do cp '" + tmp_.string() + "/'$s.f32 \"$work/\"; done\n"
                "n=$(printf '%s' \"$start\" | sed 's/.*\"frames\":\"\\([0-9]*\\)\".*/\\1/')\n"
                "echo '{\"v\":1,\"type\":\"complete\",\"job\":\"app-1\",\"frames\":'$n',\"rate\":44100,\"channels\":2,"
                "\"stems\":{\"vocals\":\"vocals.f32\",\"drums\":\"drums.f32\",\"bass\":\"bass.f32\",\"other\":\"other.f32\"},\"device\":\"cpu\"}'\n");
        });
        click("Try again");
        wait_screen(AppScreen::stems, "stems");
        if (ui::gpu_supported()) step([this] { EXPECT(has_text("on the CPU, because the GPU failed")); });
        shoot("Stems-initial");
        click("Mute Vocals");
        step([this] {
            set_fader("Drums level", -4.5);
            set_fader("Other level", -2.0);
        });
        // Drag from 1:21 to 2:12, then click at 1:41, with mouse events.
        step([this] { wave_view()->mouseDown(mouse_at(81.3, 81.3)); });
        for (double t : {90.0, 110.0, 132.3}) step([this, t] { wave_view()->mouseDrag(mouse_at(t, 81.3)); });
        pause(3); // the 30 Hz refresh must leave a drag alone
        step([this] { wave_view()->mouseUp(mouse_at(132.3, 81.3)); });
        pause(4);
        step([this] { EXPECT(find<juce::Button>(content(), [](juce::Button& b) { return b.getButtonText() == "Loop 1:21 to 2:12"; })); });
        step([this] {
            wave_view()->mouseDown(mouse_at(101.3, 101.3));
            wave_view()->mouseUp(mouse_at(101.3, 101.3));
        });
        pause(4);
        step([this] {
            EXPECT(has_text("As heard, no vocals") && has_text("1:41"));
            EXPECT(ctrl_->audition().channels().at("vocals").mute && !ctrl_->audition().audible("vocals"));
        });
        shoot("Stems");
        click("Listen to: Original");
        step([this] { EXPECT(has_text("1:41") && ctrl_->audition().comparing_original() && ctrl_->audition().channels().at("vocals").mute); });
        click("Listen to: Mix");

        // ---- export problem shown in the panel, then both exports
        step([this] { ctrl_->set_destination((tmp_ / "missing").string()); });
        click("Export 4 stems");
        wait("export error", [this] { return has_text("does not exist"); });
        shoot("Stems-export-error");
        step([this] {
            fs::create_directories(tmp_ / "Stems");
            ctrl_->set_destination((tmp_ / "Stems").string());
        });
        click("Export 4 stems");
        wait_screen(AppScreen::exported, "exported");
        step([this] { EXPECT(has_text("4 stems saved") && fs::exists(tmp_ / "Stems/rehearsal-take-3-stems/rehearsal-take-3-vocals.wav")); });
        shoot("Exported");
        click("Back to stems");
        click("Export Bass");
        click("Export 3 stems");
        wait_screen(AppScreen::exported, "exported three");
        step([this] { EXPECT(has_text("3 stems saved")); });
        click("Back to stems");
        // Cancel answers at once, whatever the export is doing (SC-004).
        step([this] {
            auto slow = before_cancel_ = ctrl_->settings();
            slow.target_rate = 96000;
            ctrl_->set_settings(slow);
            auto* b = find<juce::Button>(content(), [](juce::Button& x) { return x.getButtonText() == "Export this mix"; });
            EXPECT(b && b->isEnabled());
            if (!b) return;
            b->onClick();
            EXPECT(b->getButtonText() == "Cancel" && b->isEnabled());
            b->onClick();
            EXPECT(b->getButtonText() == ui::u8("Cancelling…") && !b->isEnabled());
        });
        wait("export cancelled", [this] { return has_text("Export cancelled. Nothing was saved."); });
        step([this] {
            EXPECT(content().screen() == AppScreen::stems && !fs::exists(tmp_ / "Stems/rehearsal-take-3-mix"));
            ctrl_->set_settings(before_cancel_);
        });
        click("Export this mix");
        wait_screen(AppScreen::exported, "exported mix");
        step([this] { EXPECT(has_text("Mix saved")); });
        shoot("Exported-mix");
        click("Back to stems");

        // ---- six parts in the mixer and the export
        click("Change model or parts");
        click("Extended. Demucs. 2 or 6 parts. Works offline.");
        step([this] {
            worker("six.sh", "for s in vocals drums bass other; do cp '" + tmp_.string() + "/'$s.f32 \"$work/\"; done\n"
                "cp '" + tmp_.string() + "/other.f32' \"$work/guitar.f32\"; cp '" + tmp_.string() + "/drums.f32' \"$work/piano.f32\"\n"
                "n=$(printf '%s' \"$start\" | sed 's/.*\"frames\":\"\\([0-9]*\\)\".*/\\1/')\n"
                "echo '{\"v\":1,\"type\":\"complete\",\"job\":\"app-1\",\"frames\":'$n',\"rate\":44100,\"channels\":2,"
                "\"stems\":{\"drums\":\"drums.f32\",\"bass\":\"bass.f32\",\"other\":\"other.f32\",\"vocals\":\"vocals.f32\","
                "\"guitar\":\"guitar.f32\",\"piano\":\"piano.f32\"},\"device\":\"gpu\"}'\n");
        });
        click("Separate into 6 parts");
        wait_screen(AppScreen::stems, "six stems");
        click("Mute Piano");
        step([this] { EXPECT(has_text("As heard, no piano") && has_text("separated with Extended r1 on the GPU")); });
        shoot("Stems-six");
        click("Mute Guitar");
        step([this] { EXPECT(has_text("As heard, 4 of 6 parts")); });
        click("Export 6 stems");
        wait_screen(AppScreen::exported, "exported six");
        step([this] { EXPECT(has_text("6 stems saved") && has_text("All six start")); });
        shoot("Exported-six");
        click("Back to stems");
        click("Change model or parts");
        click("Remove Extended");
        click("Remove");
        step([this] { EXPECT(ctrl_->selected_model() == "balanced" && ctrl_->review().mode == 4); });
        step([this] { paths_.worker_path = (tmp_ / "good.sh").string(); ctrl_->set_paths(paths_); });
        click("Separate into 4 parts");
        wait_screen(AppScreen::stems, "four stems again");
        click("Mute Vocals");

        // ---- another job keeps the result: cancel, crash, close prompt
        click("Change model or parts");
        step([this] { worker("slow.sh", progress(46) + "read cancel\necho '{\"v\":1,\"type\":\"cancelled\",\"job\":\"app-1\"}'\n"); });
        click("Separate into 4 parts");
        wait("46%", [this] { return ctrl_->last_progress().percent() == 46; });
        pause(4);
        shoot("Separating");
        click("Cancel");
        wait_screen(AppScreen::setup, "setup after cancel");
        step([this] { EXPECT(has_text("Cancelled. Nothing was saved") && ctrl_->has_stems()); });
        shoot("Setup-cancelled");
        click("Back to stems");
        step([this] { EXPECT(content().screen() == AppScreen::stems && ctrl_->audition().channels().at("vocals").mute); });
        click("Change model or parts");
        step([this] { worker("crash.sh", progress(46) + "kill -SEGV $$\n"); });
        click("Separate into 4 parts");
        wait_screen(AppScreen::failed, "failed again");
        step([this] { EXPECT(has_text("your last result are safe")); });
        shoot("Failed");
        step([this] { EXPECT(content().request_close()); }); // nothing is running
        step([this] { paths_.worker_path = (tmp_ / "slow.sh").string(); ctrl_->set_paths(paths_); });
        click("Try again");
        wait("46% again", [this] { return ctrl_->last_progress().percent() == 46 && ctrl_->separating(); });
        step([this] { EXPECT(!content().request_close() && content().screen() == AppScreen::closing); });
        pause(4);
        shoot("Close");
        click("Keep working");
        step([this] { EXPECT(content().screen() == AppScreen::separating && ctrl_->separating()); });
        step([this] { content().request_close(); });
        click("Stop and close");
        wait("quit", [this] { return quit_asked_; });
        step([this] { EXPECT(!ctrl_->separating() && ctrl_->has_stems()); });
    }

    ui::WaveView* wave_view() { return find<ui::WaveView>(content(), [](ui::WaveView&) { return true; }); }
    // Straight to the component: window events depend on what covers this window.
    juce::MouseEvent mouse_at(double seconds, double down_seconds) {
        auto* w = wave_view();
        const auto at = [w](double t) { return juce::Point<float>(static_cast<float>(w->getWidth() * t / 222.0), 60.0f); };
        const auto now = juce::Time::getCurrentTime();
        return {juce::Desktop::getInstance().getMainMouseSource(), at(seconds), juce::ModifierKeys::leftButtonModifier,
                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, w, w, now, at(down_seconds), now, 1, seconds != down_seconds};
    }
    void set_fader(const char* title, double db) {
        auto* f = find<juce::Slider>(content(), [&](juce::Slider& s) { return s.getTitle() == title; });
        EXPECT(f != nullptr);
        if (f) f->setValue(db, juce::sendNotificationSync);
    }

    void timerCallback() override {
        if (next_ >= steps_.size()) { finish(); return; }
        again_ = false;
        steps_[next_]();
        if (!again_) { ++next_; waited_ = 0; }
    }
    void finish() {
        stopTimer();
        std::printf("ui_screens_test: %s\n", failures ? "FAILED" : "OK");
        setApplicationReturnValue(failures ? 1 : 0);
        quit();
    }

    void place_extended() { // the right size is what counts as installed
        const auto& m = *find_demucs_model(EngineFamily::demucs_extended);
        fs::create_directories(paths_.models_dir / m.key);
        std::ofstream(paths_.models_dir / m.key / m.files[0].name) << "x";
        fs::resize_file(paths_.models_dir / m.key / m.files[0].name, m.files[0].bytes);
    }

    // ---- sample audio: a 3:42 recording and four different stems ---------------
    void make_audio() {
        const auto shape = [](int part, double t) {
            const double fade = std::min(1.0, (222.0 - t) / 12.0);
            switch (part) {
                case 0: return t < 17 ? 0.0 : 0.34 * std::pow(std::max(0.0, std::sin(t * 0.21)), 0.5) * fade;
                case 1: return t < 10 ? 0.0 : (0.10 + 0.09 * std::exp(-std::fmod(t, 9.0) * 0.4)) * fade;
                case 2: return t < 17 ? 0.0 : (0.17 + 0.05 * std::sin(t * 0.4)) * fade;
                default: return (0.14 + 0.05 * std::sin(t * 0.03)) * fade;
            }
        };
        const double hz[4] = {330, 190, 80, 510};
        const int rate = 44100, n = 222 * rate;
        for (int p = 0; p < 4; ++p) {
            std::vector<float> s(static_cast<std::size_t>(n) * 2);
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / rate;
                s[2 * static_cast<std::size_t>(i)] = s[2 * static_cast<std::size_t>(i) + 1] = static_cast<float>(shape(p, t) * std::sin(6.2831853 * hz[p] * t));
            }
            std::ofstream(tmp_ / (std::string(std::array{"vocals", "drums", "bass", "other"}[static_cast<std::size_t>(p)]) + ".f32"), std::ios::binary)
                .write(reinterpret_cast<const char*>(s.data()), static_cast<std::streamsize>(s.size() * sizeof(float)));
        }
        ChannelData in;
        in.samples.assign(static_cast<std::size_t>(222 * 48000) * 2, 0.01f);
        std::string err;
        EXPECT(write_one_wav(in, 48000, ExportDepth::bit16, tmp_ / "rehearsal-take-3.wav", err));
    }

    fs::path out_, tmp_;
    AppPaths paths_;
    std::unique_ptr<AppController> ctrl_;
    std::unique_ptr<MainWindow> window_;
    juce::Point<int> default_size_;
    ExportSettings before_cancel_;
    std::vector<std::function<void()>> steps_;
    std::size_t next_ = 0;
    int waited_ = 0;
    bool again_ = false, quit_asked_ = false;
};

START_JUCE_APPLICATION(ScreensApp)
