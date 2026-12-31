// youtube_tools.cpp - install and update yt-dlp and Deno.
#include "Import/youtube_tools.h"

#include "Import/process.h"
#include "Models/verify.h"
#include "Platform/platform.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace mm {
namespace fs = std::filesystem;

struct YouTubeTools::Tool {
    std::string name;     // key in the state file, folder name and progress stage
    std::string title;
    std::string releases; // GitHub releases page
    std::string asset;    // file to download, "" when there is none for this system
    std::string sums;     // file with its SHA-256
    std::string program;  // executable name
    bool zipped;
};

namespace {

constexpr std::int64_t kCheckSeconds = 24 * 60 * 60;
constexpr std::int64_t kDenoSeconds = 180LL * 24 * 60 * 60; // yt-dlp raises its minimum now and then
constexpr std::uint64_t kMaxToolBytes = 300'000'000;

#if defined(__APPLE__) && defined(__aarch64__)
constexpr const char *kYtDlpAsset = "yt-dlp_macos", *kDenoAsset = "deno-aarch64-apple-darwin.zip", *kExe = "";
#elif defined(__APPLE__)
constexpr const char *kYtDlpAsset = "yt-dlp_macos", *kDenoAsset = "deno-x86_64-apple-darwin.zip", *kExe = "";
#elif defined(_M_ARM64)
constexpr const char *kYtDlpAsset = "yt-dlp_arm64.exe", *kDenoAsset = "deno-aarch64-pc-windows-msvc.zip", *kExe = ".exe";
#elif defined(_WIN32)
constexpr const char *kYtDlpAsset = "yt-dlp.exe", *kDenoAsset = "deno-x86_64-pc-windows-msvc.zip", *kExe = ".exe";
#else
constexpr const char *kYtDlpAsset = "", *kDenoAsset = "", *kExe = "";
#endif

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

// Release tags become folder names and parts of links.
bool valid_tag(const std::string& t) {
    return !t.empty() && t.size() <= 40 && std::isalnum(static_cast<unsigned char>(t[0]))
        && std::all_of(t.begin(), t.end(), [](unsigned char c) {
               return (c < 128 && std::isalnum(c)) || c == '.' || c == '-' || c == '_';
           });
}

// Windows 10 and later, and macOS, both ship a tar that reads zip files.
fs::path system_tar() {
#if defined(_WIN32)
    const wchar_t* root = _wgetenv(L"SystemRoot");
    return fs::path(root ? root : L"C:\\Windows") / "System32" / "tar.exe";
#else
    return "/usr/bin/tar";
#endif
}

struct TempFolder {
    fs::path dir;
    ~TempFolder() { std::error_code ec; fs::remove_all(dir, ec); }
};

} // namespace

std::string published_sha256(const std::string& text, const std::string& asset) {
    // Either "hash  name" lines, or the output of PowerShell's Get-FileHash for
    // one file, which holds a single hash.
    std::istringstream lines(text);
    std::string line, only;
    int hashes = 0;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string word, hash;
        while (words >> word) {
            if (!word.empty() && word[0] == '*') word.erase(0, 1);
            if (word.size() == 64 && std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isxdigit(c); })) {
                std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                hash = only = word;
                ++hashes;
            } else if (!hash.empty() && word == asset) {
                return hash;
            }
        }
    }
    return hashes == 1 && text.find(asset) != std::string::npos ? only : "";
}

const YouTubeTools::Tool& YouTubeTools::yt_dlp_tool() {
    static const Tool t{"yt-dlp", "yt-dlp", "https://github.com/yt-dlp/yt-dlp/releases", kYtDlpAsset, "SHA2-256SUMS",
                        std::string("yt-dlp") + kExe, false};
    return t;
}

const YouTubeTools::Tool& YouTubeTools::deno_tool() {
    static const Tool t{"deno", "Deno", "https://github.com/denoland/deno/releases", kDenoAsset,
                        std::string(kDenoAsset) + ".sha256sum", std::string("deno") + kExe, true};
    return t;
}

YouTubeTools::YouTubeTools(fs::path dir, HttpGet get) : dir_(std::move(dir)), get_(std::move(get)) { load(); }

bool YouTubeTools::supported() { return !yt_dlp_tool().asset.empty(); }

// ---- state file: "key=value" lines ------------------------------------------

std::string YouTubeTools::value(const std::string& key) const {
    const auto it = state_.find(key);
    return it == state_.end() ? "" : it->second;
}

std::int64_t YouTubeTools::time_of(const std::string& key) const {
    return std::strtoll(value(key).c_str(), nullptr, 10);
}

void YouTubeTools::load() {
    std::ifstream f(dir_ / "installed.txt");
    for (std::string line; std::getline(f, line);)
        if (const auto eq = line.find('='); eq != std::string::npos) state_[line.substr(0, eq)] = line.substr(eq + 1);
    for (const char* tool : {"yt-dlp", "deno"})
        if (!valid_tag(value(tool))) state_.erase(tool);
}

bool YouTubeTools::save() const {
    const fs::path next = dir_ / "installed.txt.new";
    {
        std::ofstream f(next, std::ios::trunc);
        for (auto& [k, v] : state_) f << k << '=' << v << '\n';
        f.close();
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(next, dir_ / "installed.txt", ec);
    return !ec;
}

// ---- installed programs ------------------------------------------------------

fs::path YouTubeTools::program(const Tool& t) const { return dir_ / t.name / value(t.name) / t.program; }
fs::path YouTubeTools::yt_dlp() const { return program(yt_dlp_tool()); }
fs::path YouTubeTools::deno() const { return program(deno_tool()); }

bool YouTubeTools::present(const Tool& t) const {
    std::error_code ec;
    return !value(t.name).empty() && fs::is_regular_file(program(t), ec);
}

bool YouTubeTools::installed() const { return present(yt_dlp_tool()) && present(deno_tool()); }

void YouTubeTools::check_next_time() {
    state_.erase("checked");
    save();
}

// ---- install and update ------------------------------------------------------

std::string YouTubeTools::newest_tag(const Tool& t, const ImportHooks& hooks) const {
    HttpRequest req;
    req.url = t.releases + "/latest"; // redirects to .../releases/tag/<tag>
    req.follow_redirects = false;
    req.cancelled = hooks.cancelled;
    const auto res = get_(req);
    const std::string prefix = t.releases + "/tag/";
    if (res.status != HttpStatus::ok || res.redirect.rfind(prefix, 0) != 0) return "";
    const std::string tag = res.redirect.substr(prefix.size());
    return valid_tag(tag) ? tag : "";
}

std::string YouTubeTools::install(const Tool& t, const std::string& tag, const ImportHooks& hooks) {
    const std::string base = t.releases + "/download/" + tag + "/";
    const std::string unreachable = "Couldn’t download " + t.title + " from GitHub. Check your internet connection, then try again.";
    const std::string no_room = "Couldn’t save " + t.title + ". Check the free disk space, then try again.";
    std::error_code ec;
    const TempFolder staging{dir_ / ("new-" + t.name)};
    fs::remove_all(staging.dir, ec);
    fs::create_directories(staging.dir / "tool", ec);
    fs::create_directories(staging.dir / "tmp", ec);
    if (ec) return no_room;

    HttpRequest req;
    req.url = base + t.sums;
    req.cancelled = hooks.cancelled;
    if (hooks.on_progress) hooks.on_progress({t.name, 0, 0});
    const auto sums = get_(req);
    if (sums.status != HttpStatus::ok) return unreachable;
    const std::string expected = published_sha256(sums.body, t.asset);

    const fs::path file = staging.dir / (t.zipped ? fs::path("download.zip") : fs::path("tool") / t.program);
    req.url = base + t.asset;
    req.file = file;
    req.max_bytes = kMaxToolBytes;
    req.on_progress = [&](std::uint64_t done, std::uint64_t total) {
        if (hooks.on_progress) hooks.on_progress({t.name, done, total});
    };
    const auto got = get_(req);
    if (got.status == HttpStatus::disk) return no_room;
    if (got.status != HttpStatus::ok) return unreachable;
    const auto actual = sha256_of_file(file);
    if (expected.empty() || !actual.ok || actual.sha256 != expected)
        return "The " + t.title + " download didn’t match its published checksum, so it was deleted. Try again.";

    ProcessRequest run;
    run.working_dir = staging.dir;
    run.temp_dir = staging.dir / "tmp";
    run.cancelled = hooks.cancelled;
    if (t.zipped) {
        run.program = system_tar();
        run.args = {"-xf", "download.zip", "-C", "tool", t.program};
        if (run_process(run).exit_code != 0) return "Couldn’t unpack " + t.title + ". Check the free disk space, then try again.";
    }
    const fs::path program = staging.dir / "tool" / t.program;
    fs::permissions(program, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec
                                 | fs::perms::others_read | fs::perms::others_exec, ec);

    // Only a version that starts on this computer replaces the current one.
    run.program = program;
    run.args = {"--version"};
    if (run_process(run).exit_code != 0) return t.title + " " + tag + " doesn’t run on this computer.";

    const fs::path target = dir_ / t.name / tag;
    fs::create_directories(target.parent_path(), ec);
    fs::remove_all(target, ec);
    rename_folder(staging.dir / "tool", target, ec);
    if (ec) return no_room;
    const auto before = state_;
    state_[t.name] = tag;
    state_[t.name + "_since"] = std::to_string(now());
    if (!save()) { state_ = before; return no_room; }

    std::vector<fs::path> old;
    for (auto& e : fs::directory_iterator(target.parent_path(), ec))
        if (e.path().filename() != tag) old.push_back(e.path());
    for (auto& p : old) fs::remove_all(p, ec);
    return "";
}

YouTubeTools::Prepared YouTubeTools::prepare(const ImportHooks& hooks) {
    Prepared out;
    auto stop = [&] { return out.cancelled = hooks.cancelled && hooks.cancelled(); };
    if (!supported()) { out.error = "YouTube import isn’t available on this system."; return out; }

    const auto age = [&](const char* key) { return now() - time_of(key); };
    const auto due = [&](const char* key, std::int64_t limit) { return age(key) < 0 || age(key) > limit; };
    const bool check = !installed() || due("checked", kCheckSeconds);
    for (const Tool* t : {&yt_dlp_tool(), &deno_tool()}) {
        const bool have = present(*t), main = t == &yt_dlp_tool();
        if (have && (!check || (!main && !due("deno_since", kDenoSeconds)))) continue;

        const std::string tag = newest_tag(*t, hooks);
        if (stop()) return out;
        std::string err;
        if (tag.empty()) err = "Couldn’t reach GitHub to get " + t->title + ". Check your internet connection, then try again.";
        else if (!have || tag != value(t->name)) err = install(*t, tag, hooks);
        if (stop()) return out;
        if (!err.empty() && !have) { out.error = err; return out; }
        if (err.empty() && main) out.newest = true;
    }
    if (out.newest) {
        state_["checked"] = std::to_string(now());
        save();
    }
    return out;
}

} // namespace mm
