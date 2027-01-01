// youtube_test.cpp - YouTube links, tool installation and import (US5, FR-013).
// GitHub is a map of links to files here, and yt-dlp and Deno are shell scripts.
#include "App/app_controller.h"
#include "Import/process.h"
#include "Import/rights_confirm.h"
#include "Import/youtube_provider.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Tests/Support/script.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

namespace {

void write(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// The files the app downloads on this system.
#if defined(_WIN32)
const std::string kYtDlp = "yt-dlp.exe", kDeno = "deno.exe", kDenoAsset = "deno-x86_64-pc-windows-msvc.zip";
#elif defined(__aarch64__)
const std::string kYtDlp = "yt-dlp_macos", kDeno = "deno", kDenoAsset = "deno-aarch64-apple-darwin.zip";
#else
const std::string kYtDlp = "yt-dlp_macos", kDeno = "deno", kDenoAsset = "deno-x86_64-apple-darwin.zip";
#endif

// Stands in for GitHub.
struct FakeGitHub {
    fs::path tmp;
    std::map<std::string, std::string> files, latest;
    int requests = 0;
    bool offline = false;

    void release(const std::string& repo, const std::string& tag, const std::string& asset,
                 const std::string& sums, const std::string& content) {
        const std::string base = "https://github.com/" + repo + "/releases";
        latest[base + "/latest"] = base + "/tag/" + tag;
        files[base + "/download/" + tag + "/" + asset] = content;
        write(tmp / "hash", content);
        files[base + "/download/" + tag + "/" + sums] =
            std::string(64, '0') + "  other\n" + sha256_of_file(tmp / "hash").sha256 + "  " + asset + "\n";
    }
    void yt_dlp(const std::string& tag, const std::string& body) {
        release("yt-dlp/yt-dlp", tag, kYtDlp, "SHA2-256SUMS",
                test::script_bytes("if [ \"$1\" = --version ]; then echo " + tag + "; exit 0; fi\n" + body));
    }
    void deno(const std::string& tag) {
        fs::create_directories(tmp / "zip");
        test::write_script(tmp / "zip" / kDeno, "echo deno\n");
        fs::remove(tmp / "deno.zip");
        ProcessRequest zip;
        zip.working_dir = tmp / "zip";
        zip.temp_dir = tmp;
#if defined(_WIN32)
        zip.program = "C:/Windows/System32/tar.exe";
        zip.args = {"-a", "-cf", "../deno.zip", kDeno};
#else
        zip.program = "/usr/bin/zip";
        zip.args = {"-q", "../deno.zip", kDeno};
#endif
        if (run_process(zip).exit_code != 0) std::abort();
        const std::string asset = kDenoAsset;
        release("denoland/deno", tag, asset, asset + ".sha256sum", read(tmp / "deno.zip"));
    }
    HttpResponse get(const HttpRequest& r) {
        ++requests;
        HttpResponse out;
        if (offline) return out;
        out.status = HttpStatus::refused;
        if (auto l = latest.find(r.url); l != latest.end() && !r.follow_redirects) {
            out.status = HttpStatus::ok;
            out.redirect = l->second;
        } else if (auto f = files.find(r.url); f != files.end()) {
            out.status = HttpStatus::ok;
            if (r.file.empty()) out.body = f->second;
            else write(r.file, f->second);
            if (r.on_progress) r.on_progress(f->second.size(), f->second.size());
        }
        return out;
    }
};

std::string wav(unsigned rate, unsigned frames) {
    std::string s = "RIFF";
    const auto put = [&s](unsigned v, int n) { while (n--) { s.push_back(static_cast<char>(v & 255)); v >>= 8; } };
    put(36 + frames * 2, 4); s += "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2); put(rate, 4); put(rate * 2, 4); put(2, 2); put(16, 2);
    s += "data"; put(frames * 2, 4);
    for (unsigned i = 0; i < frames; ++i) put(i % 100 * 50, 2);
    return s;
}

bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Changes one line of the tools' state file.
void set_state(const fs::path& dir, const std::string& key, const std::string& value) {
    std::ifstream f(dir / "installed.txt");
    std::string all;
    for (std::string line; std::getline(f, line);) if (line.rfind(key + "=", 0) != 0) all += line + "\n";
    f.close();
    write(dir / "installed.txt", all + key + "=" + value + "\n");
}

int links() {
    const std::string id = "9N-I-tYHqDA";
    for (const char* ok : {"https://www.youtube.com/watch?v=9N-I-tYHqDA", "  https://youtu.be/9N-I-tYHqDA?si=abc \n",
                           "youtube.com/watch?v=9N-I-tYHqDA", "HTTPS://M.YouTube.com/watch?app=desktop&v=9N-I-tYHqDA#t=3",
                           "https://music.youtube.com/watch?v=9N-I-tYHqDA&list=RDAMVM", "https://www.youtube.com/shorts/9N-I-tYHqDA/",
                           "https://www.youtube.com/live/9N-I-tYHqDA?feature=share",
                           "https://www.youtube.com/watch?v=9N-I-tYHqDA&list=PLabc&index=2"})
        CHECK(youtube_video_id(ok) == id);
    for (const char* bad : {"", "   ", "https://www.youtube.com/", "https://www.youtube.com/playlist?list=PLabc",
                            "https://www.youtube.com/@channel", "https://www.youtube.com/watch?v=short",
                            "https://www.youtube.com/watch?list=PL&vv=9N-I-tYHqDA", "https://example.com/watch?v=9N-I-tYHqDA",
                            "https://user:pass@youtube.com/watch?v=9N-I-tYHqDA", "https://youtube.com@evil.example/watch?v=9N-I-tYHqDA",
                            "https://evil.example/?u=youtube.com/watch?v=9N-I-tYHqDA", "file:///youtube.com/watch?v=9N-I-tYHqDA",
                            "https://youtu.be/--exec=evil;", "https://youtube.com.evil.example/watch?v=9N-I-tYHqDA"})
        CHECK(youtube_video_id(bad).empty());

    RightsConfirmation r;
    CHECK(!r.confirmed() && !r.confirm("https://example.com") && !r.confirmed());
    CHECK(r.confirm("https://youtu.be/9N-I-tYHqDA") && r.video_id() == id);
    r.on_link_edited();
    CHECK(!r.confirmed() && r.video_id().empty());
    return 0;
}

int errors() {
    using O = YouTubeOutcome;
    const std::pair<const char*, O> cases[] = {
        {"ERROR: [youtube] AAAAAAAAAAA: This video is unavailable", O::unavailable},
        {"ERROR: [youtube] x: Private video. Sign in if you've been granted access to this video.", O::needs_sign_in},
        {"ERROR: [youtube] x: Sign in to confirm your age. This video may be inappropriate for some users.", O::needs_sign_in},
        {"ERROR: [youtube] x: Sign in to confirm you’re not a bot.", O::rate_limited},
        {"ERROR: [youtube] x: Video unavailable. This content isn't available, try again later. The current session has been "
         "rate-limited by YouTube for up to an hour.", O::rate_limited},
        {"ERROR: [youtube] x: Join this channel to get access to members-only content", O::needs_sign_in},
        {"ERROR: [youtube] x: The uploader has not made this video available in your country", O::unavailable},
        {"ERROR: [youtube] x: Unable to download API page: Failed to resolve 'www.youtube.com'", O::network},
        {"ERROR: unable to write data: [Errno 28] No space left on device", O::disk},
        {"ERROR: unable to download video data: HTTP Error 403: Forbidden", O::changed},
        {"ERROR: [youtube] x: Requested format is not available.", O::changed},
        {"", O::changed}};
    for (auto& [text, want] : cases) CHECK(classify_youtube_error(text) == want);

    const std::string h(64, 'a');
    CHECK(published_sha256(h + "  yt-dlp_macos.zip\n" + std::string(64, 'B') + "  yt-dlp_macos\n", "yt-dlp_macos") == std::string(64, 'b'));
    CHECK(published_sha256(h + "  one\n" + h + "  two\n", "three").empty());
    CHECK(published_sha256("\r\nAlgorithm : SHA256\r\nHash      : " + std::string(64, 'C') + "\r\nPath      : C:\\a\\deno-x.zip\r\n", "deno-x.zip")
          == std::string(64, 'c'));
    CHECK(published_sha256("Not Found", "deno-x.zip").empty());
    return 0;
}

int tools(const fs::path& tmp) {
    FakeGitHub hub{tmp, {}, {}, 0, false};
    const auto get = [&hub](const HttpRequest& r) { return hub.get(r); };
    const fs::path dir = tmp / "tools";
    std::vector<std::string> stages;
    ImportHooks hooks;
    hooks.on_progress = [&](const ImportProgress& p) { if (stages.empty() || stages.back() != p.stage) stages.push_back(p.stage); };

    // ---- nothing installed, no network
    hub.offline = true;
    { YouTubeTools t(dir, get); CHECK(contains(t.prepare(hooks).error, "internet connection") && !t.installed()); }
    hub.offline = false;

    // ---- a download that does not match its checksum is never kept
    hub.yt_dlp("2026.01.01", "exit 0\n");
    hub.deno("v2.9.0");
    auto& asset = hub.files["https://github.com/yt-dlp/yt-dlp/releases/download/2026.01.01/" + kYtDlp];
    const std::string good = asset;
    asset += "# tampered\n";
    { YouTubeTools t(dir, get); CHECK(contains(t.prepare(hooks).error, "checksum") && !t.installed()); }
    CHECK(!fs::exists(dir / "yt-dlp") && !fs::exists(dir / "new-yt-dlp"));
    asset = good;

    // ---- first install
    stages.clear();
    {
        YouTubeTools t(dir, get);
        const auto r = t.prepare(hooks);
        if (!r.error.empty()) std::fprintf(stderr, "%s\n", r.error.c_str());
        CHECK(r.error.empty() && r.newest && t.installed() && t.version() == "2026.01.01");
        CHECK(stages == (std::vector<std::string>{"yt-dlp", "deno"}));
        CHECK(fs::is_regular_file(t.deno()) && !fs::exists(dir / "new-deno"));
    }

    // ---- checked today: no requests. Next day: one, and nothing to download
    int before = hub.requests;
    { YouTubeTools t(dir, get); CHECK(t.installed() && t.prepare(hooks).error.empty()); }
    CHECK(hub.requests == before);
    set_state(dir, "checked", "1000");
    { YouTubeTools t(dir, get); CHECK(t.prepare(hooks).newest); }
    CHECK(hub.requests == before + 1);

    // ---- a newer version replaces the old one
    hub.yt_dlp("2026.02.02", "exit 0\n");
    {
        YouTubeTools t(dir, get);
        t.check_next_time();
        CHECK(t.prepare(hooks).newest && t.version() == "2026.02.02" && t.installed());
        CHECK(!fs::exists(dir / "yt-dlp/2026.01.01"));
    }

    // ---- an update that does not run, or no network: keep the working version
    hub.release("yt-dlp/yt-dlp", "2026.03.03", kYtDlp, "SHA2-256SUMS", test::script_bytes("exit 1\n"));
    for (bool offline : {false, true}) {
        hub.offline = offline;
        YouTubeTools t(dir, get);
        t.check_next_time();
        const auto r = t.prepare(hooks);
        CHECK(r.error.empty() && !r.newest && t.installed() && t.version() == "2026.02.02");
    }
    hub.offline = false;

    // ---- a release name that is no folder name is refused
    hub.latest["https://github.com/yt-dlp/yt-dlp/releases/latest"] = "https://github.com/yt-dlp/yt-dlp/releases/tag/../../evil";
    { YouTubeTools t(dir, get); t.check_next_time(); CHECK(!t.prepare(hooks).newest && t.version() == "2026.02.02"); }

    // ---- cancelling
    hooks.cancelled = [] { return true; };
    { YouTubeTools t(tmp / "other", get); const auto r = t.prepare(hooks); CHECK(r.cancelled && !t.installed()); }
    return 0;
}

struct ImportRun { LocalImportResult result; double seconds = 0; std::vector<std::string> stages; };

ImportRun import_video(AppController& c, bool unlimited = false, double cancel_after = -1) {
    ImportRun run;
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    c.on_import_progress = [&](const ImportProgress& p) {
        std::lock_guard l(m);
        run.stages.push_back(p.stage + " " + std::to_string(p.percent()));
    };
    c.on_imported = [&](std::shared_ptr<LocalImportResult> r) {
        std::lock_guard l(m);
        run.result = std::move(*r);
        done = true;
        cv.notify_all();
    };
    RightsConfirmation rights;
    rights.confirm("https://youtu.be/9N-I-tYHqDA");
    const auto start = std::chrono::steady_clock::now();
    c.start_youtube_import(rights, unlimited);
    if (cancel_after >= 0) {
        std::this_thread::sleep_for(std::chrono::duration<double>(cancel_after));
        c.cancel_import();
    }
    std::unique_lock l(m);
    cv.wait_for(l, std::chrono::seconds(20), [&] { return done; });
    run.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return run;
}

int imports(const fs::path& tmp) {
    FakeGitHub hub{tmp, {}, {}, 0, false};
    write(tmp / "song.wav", wav(48000, 24000));
    hub.deno("v2.9.0");
    AppController c;
    c.setup_catalog();
    AppPaths p;
    p.scratch_dir = tmp / "scratch";
    p.youtube_dir = tmp / "import tools"; // a space, as in "Application Support"
    p.export_dir = tmp / "out";
    fs::create_directories(p.scratch_dir);
    c.set_paths(p);
    c.set_http([&hub](const HttpRequest& r) { return hub.get(r); });

    const auto use = [&](const std::string& body) {
        static int n = 0;
        hub.yt_dlp("2026.05." + std::to_string(++n), body);
        if (c.youtube_ready()) YouTubeTools(p.youtube_dir).check_next_time();
    };

    // ---- without a confirmation nothing happens at all
    use("exit 0\n");
    c.start_youtube_import(RightsConfirmation{}, false);
    CHECK(hub.requests == 0 && !c.youtube_ready());

    // ---- first import: get the tools, then the audio
    use("printf '%s\\n' \"$@\" > '" + (tmp / "args").string() + "'\n"
        "echo 'MM-LIVE not_live'\necho 'MM-TITLE Mr. Brightside / Näıve?'\necho 'MM-SECONDS 1'\n"
        "echo 'MM-BYTES 50 NA'\necho 'MM-BYTES 50 100.0'\necho 'MM-BYTES 100 100'\ncp '" + (tmp / "song.wav").string() + "' audio.wav\n");
    auto r = import_video(c);
    if (!r.result.ok) std::fprintf(stderr, "%s\n", r.result.reason.c_str());
    CHECK(r.result.ok && c.youtube_ready());
    CHECK(r.result.display_name == "Mr. Brightside / Näıve?");
    CHECK(r.result.sample_rate == 48000u && r.result.decoded_frames == 24000u);
    CHECK(r.stages.front() == "yt-dlp 0" && r.stages.back() == "read 0");
    CHECK(std::count(r.stages.begin(), r.stages.end(), "download 50") == 1);
    const auto only_recording = [&] { // the downloaded file is gone
        std::vector<fs::path> files;
        for (auto& e : fs::recursive_directory_iterator(p.scratch_dir)) if (e.is_regular_file()) files.push_back(e.path().filename());
        return files == std::vector<fs::path>{"original.f32"};
    };
    CHECK(only_recording());
    const std::string args = read(tmp / "args");
    CHECK(contains(args, "\n--\nhttps://www.youtube.com/watch?v=9N-I-tYHqDA\n") && contains(args, "--ignore-config\n"));
    CHECK(contains(args, "deno:" + p.youtube_dir.string()) && !contains(args, "--cookies"));
    CHECK(c.accept_import(std::move(r.result), false).empty() && c.review().source_name == "Mr. Brightside / Näıve?");

    // ---- failures say what to do, without yt-dlp's own words
    use("echo 'ERROR: [youtube] 9N-I-tYHqDA: Private video. Sign in'\nexit 1\n");
    r = import_video(c);
    CHECK(!r.result.ok && contains(r.result.reason, "private") && !contains(r.result.reason, "9N-I-tYHqDA"));
    CHECK(c.review().source_name == "Mr. Brightside / Näıve?"); // the last recording stays

    use("echo 'MM-LIVE is_live'\nsleep 30\n");
    r = import_video(c);
    CHECK(!r.result.ok && contains(r.result.reason, "live stream") && r.seconds < 5);

    // ---- over 120 minutes: stopped before the download, allowed when asked for
    use("echo 'MM-TITLE Long'\necho 'MM-SECONDS 7201'\n[ -e '" + (tmp / "wait").string() + "' ] && sleep 30\ncp '" + (tmp / "song.wav").string() + "' audio.wav\n");
    write(tmp / "wait", "");
    r = import_video(c);
    CHECK(r.result.state == LocalImportState::over_default_limit && r.result.decoded_frames == 7201u && r.result.display_name == "Long" && r.seconds < 5);
    fs::remove(tmp / "wait");
    CHECK(import_video(c, true).result.ok);

    // ---- YouTube changed: a failed update check leads to one at the next try
    const std::string broken = "echo 'ERROR: unable to download video data: HTTP Error 403: Forbidden'\nexit 1\n";
    use(broken);
    r = import_video(c);
    CHECK(contains(r.result.reason, "newest yt-dlp"));
    set_state(p.youtube_dir, "checked", std::to_string(std::time(nullptr))); // checked earlier today
    r = import_video(c);
    CHECK(contains(r.result.reason, "Import again"));
    hub.yt_dlp("2026.06.06", "echo 'MM-TITLE Fixed'\ncp '" + (tmp / "song.wav").string() + "' audio.wav\n");
    r = import_video(c);
    CHECK(r.result.ok && r.result.display_name == "Fixed");

    // ---- cancel stops yt-dlp and everything it started, at once
    use("(sleep 2; touch '" + (tmp / "survived").string() + "') &\necho 'MM-BYTES 1 100'\nsleep 30\n");
    CHECK(YouTubeTools(p.youtube_dir, [&hub](const HttpRequest& q) { return hub.get(q); }).prepare({}).error.empty());
    r = import_video(c, false, 0.5);
    CHECK(r.result.state == LocalImportState::cancelled && r.seconds < 2 && only_recording());
    std::this_thread::sleep_for(std::chrono::seconds(3));
    CHECK(!fs::exists(tmp / "survived"));

    // ---- a program that is missing is reported, not waited for
    ProcessRequest missing;
    missing.program = tmp / "nothing";
    missing.working_dir = missing.temp_dir = tmp;
    CHECK(!run_process(missing).started);
    return 0;
}

} // namespace

int main() {
#if defined(__APPLE__) || defined(_M_X64)
    const fs::path tmp = fs::temp_directory_path() / ("mm_youtube_" + std::to_string(process_id()));
    fs::create_directories(tmp);
    const int failed = links() || errors() || tools(tmp) || imports(tmp);
    fs::remove_all(tmp);
#else
    const int failed = links() || errors(); // the scripted tools are macOS and Windows x64 downloads
#endif
    if (failed) return 1;
    std::puts("youtube_test: OK");
    return 0;
}
