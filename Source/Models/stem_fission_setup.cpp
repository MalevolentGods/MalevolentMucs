// stem_fission_setup.cpp - optional Python runtime and weights for Stem Fission.
#include "Models/stem_fission_setup.h"

#include "Models/verify.h"
#include "Platform/process.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace mm {
namespace fs = std::filesystem;
namespace {

constexpr std::uint64_t kMB = 1000 * 1000, kGB = 1000 * kMB;
constexpr const char* kStemFissionCommit = "68b464ecb92f6d6b60747e52a46279b77e401db5";

#if defined(_WIN32)
constexpr HostOs kThisOs = HostOs::windows;
constexpr const char* kUvName = "uv.exe";
#elif defined(__APPLE__)
constexpr HostOs kThisOs = HostOs::macos;
constexpr const char* kUvName = "uv";
#else
constexpr HostOs kThisOs = HostOs::other;
constexpr const char* kUvName = "uv";
#endif

// Python, PyTorch and uv. Measured from the pinned macOS files. PyTorch on
// Windows is similar without an NVIDIA card and gigabytes larger with one.
constexpr std::uint64_t kRuntimeDownload = 190 * kMB;
constexpr std::uint64_t kRuntimeDisk = 1500 * kMB;       // with room for unpacking
constexpr std::uint64_t kWindowsRuntimeDisk = 10 * kGB;

// Installed memory for a separation and the system. Measured on an Apple GPU:
// Small peaks at 9 to 10 GB and Large at 13 GB.
std::uint64_t memory_needed(const ModelEntry& m) {
    return m.family == EngineFamily::stem_fission_large ? 24 * kGB : 16 * kGB;
}

std::string gb(std::uint64_t bytes) {
    char buf[32];
    if (bytes < kGB) std::snprintf(buf, sizeof buf, "%.0f MB", static_cast<double>(bytes) / 1e6);
    else std::snprintf(buf, sizeof buf, "%.1f GB", static_cast<double>(bytes) / 1e9);
    return buf;
}

int major(const std::string& version) { return std::atoi(version.c_str()); }

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

bool write_text(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
    return f.good();
}

std::uint64_t size_of(const fs::path& p) {
    std::error_code ec;
    const auto n = fs::file_size(p, ec);
    return ec ? 0 : static_cast<std::uint64_t>(n);
}

std::uint64_t folder_size(const fs::path& dir) {
    std::uint64_t total = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && !it->is_symlink(e2)) total += size_of(it->path());
    }
    return total;
}

bool same_digest(const fs::path& p, const std::string& sha256, const std::function<bool()>& keep_going) {
    const auto r = sha256_of_file(p, keep_going);
    return r.ok && r.sha256 == sha256;
}

// curl and tar are part of macOS and of Windows 10 and newer.
std::string system_tool(const char* name) {
#if defined(_WIN32)
    wchar_t dir[MAX_PATH];
    const UINT n = ::GetSystemDirectoryW(dir, MAX_PATH);
    return path_utf8(fs::path(std::wstring(dir, n)) / (std::string(name) + ".exe"));
#else
    return std::string("/usr/bin/") + name;
#endif
}

std::string download_problem(int curl_exit, const std::string& what) {
    switch (curl_exit) {
        case 5: case 6: case 7: case 28: case 35: case 52: case 55: case 56: case 92:
            return "Could not download " + what + ". Check the internet connection, then try again.";
        case 23:
            return "Could not save " + what + ". Check the free disk space, then try again.";
        case 60:
            return "Could not download " + what + " securely. A network filter or proxy may be in the way.";
        default:
            return "Could not download " + what + ". The server may be busy. Try again later.";
    }
}

} // namespace

// ---- host --------------------------------------------------------------------

HostSystem detect_host(const fs::path& root) {
    HostSystem h;
    h.os = kThisOs;
#if defined(__APPLE__)
    char version[64] = {};
    std::size_t size = sizeof version;
    if (::sysctlbyname("kern.osproductversion", version, &size, nullptr, 0) == 0) h.os_version = version;
    int arm = 0;
    size = sizeof arm;
    h.supported_cpu = ::sysctlbyname("hw.optional.arm64", &arm, &size, nullptr, 0) == 0 && arm == 1;
    std::uint64_t memory = 0;
    size = sizeof memory;
    if (::sysctlbyname("hw.memsize", &memory, &size, nullptr, 0) == 0) h.memory_bytes = memory;
#elif defined(_WIN32)
    SYSTEM_INFO si{};
    ::GetNativeSystemInfo(&si);
    h.supported_cpu = si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64;
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    if (::GlobalMemoryStatusEx(&ms)) h.memory_bytes = ms.ullTotalPhys;
    wchar_t build[16] = {};
    DWORD bytes = sizeof build;
    if (::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber",
                       RRF_RT_REG_SZ, nullptr, build, &bytes) == ERROR_SUCCESS) {
        const long n = std::wcstol(build, nullptr, 10);
        h.os_version = n >= 22000 ? "11" : n >= 17763 ? "10" : "8";
    }
    // The newest of the runtime files that PyTorch loads.
    wchar_t dir[MAX_PATH];
    const UINT n = ::GetSystemDirectoryW(dir, MAX_PATH);
    std::error_code found;
    h.has_vc_runtime = fs::exists(fs::path(std::wstring(dir, n)) / "msvcp140_atomic_wait.dll", found);
#endif
    // The folder may not exist yet: ask about the nearest one that does.
    std::error_code ec;
    for (fs::path p = root; !p.empty(); p = p.parent_path()) {
        const auto space = fs::space(p, ec);
        if (!ec) { h.free_disk_bytes = space.available; break; }
        if (p == p.parent_path()) break;
    }
    return h;
}

// ---- sources -----------------------------------------------------------------

StemFissionSources StemFissionSources::for_host(HostOs os) {
    StemFissionSources s;
    const std::string uv = "https://github.com/astral-sh/uv/releases/download/0.11.32/";
    if (os == HostOs::macos) {
        s.uv_url = uv + "uv-aarch64-apple-darwin.tar.gz";
        s.uv_sha256 = "ed336d0ba49db8ef89b2b41fffa372ce63bd032f22a56f001c265891aec32829";
        s.uv_bytes = 22510462;
    } else if (os == HostOs::windows) {
        s.uv_url = uv + "uv-x86_64-pc-windows-msvc.zip";
        s.uv_sha256 = "acfde570451cfdb8689fa159a138ee805ba4e241c466432750302c86254b0984";
        s.uv_bytes = 25726255;
    }
    s.python_version = "3.12.13";
    s.package_url = std::string("https://github.com/facebookresearch/stem-fission/archive/") + kStemFissionCommit + ".zip";
    s.runtime_id = std::string("python-3.12.13 torch-2.16.0 stem-fission-") + kStemFissionCommit;
    return s;
}

// ---- paths -------------------------------------------------------------------

StemFissionSetup::StemFissionSetup(fs::path root, fs::path worker_dir)
    : root_(std::move(root)), worker_dir_(std::move(worker_dir)), sources_(StemFissionSources::for_host(kThisOs)) {}

fs::path StemFissionSetup::python() const {
#if defined(_WIN32)
    return root_ / "env" / "Scripts" / "python.exe";
#else
    return root_ / "env" / "bin" / "python";
#endif
}

fs::path StemFissionSetup::worker_script() const { return worker_dir_ / "stem_fission_worker.py"; }
fs::path StemFissionSetup::model_dir(const ModelEntry& m) const { return root_ / "models" / m.id; }

bool StemFissionSetup::runtime_installed() const {
    std::error_code ec;
    return fs::exists(python(), ec) && read_text(root_ / "env-ready") == sources_.runtime_id;
}

bool StemFissionSetup::installed(const ModelEntry& m) const {
    const auto dir = model_dir(m);
    if (!runtime_installed() || read_text(dir / "ready") != m.version) return false;
    return std::all_of(m.files.begin(), m.files.end(),
                       [&](const CatalogFile& f) { return size_of(dir / f.name) == f.bytes; });
}

bool StemFissionSetup::gpu_works(const ModelEntry& m) const {
    return read_text(model_dir(m) / "device.txt") != "cpu";
}

// ---- requirements --------------------------------------------------------------

SetupPlan StemFissionSetup::plan(const ModelEntry& m, const HostSystem& h) const {
    using State = SetupCheck::State;
    SetupPlan p;
    const bool windows = h.os == HostOs::windows;
    const bool runtime = runtime_installed();
    const std::string computer = windows ? "PC" : "Mac";

    std::uint64_t model_left = 0;
    for (auto& f : m.files) {
        const auto have = std::max(size_of(model_dir(m) / f.name), size_of(model_dir(m) / (f.name + ".part")));
        model_left += f.bytes - std::min(have, f.bytes);
    }
    p.download_bytes = model_left + (runtime ? 0 : kRuntimeDownload);
    p.disk_bytes = model_left + (runtime ? 200 * kMB : windows ? kWindowsRuntimeDisk : kRuntimeDisk);

    bool ok = true;
    auto add = [&](State s, std::string label, std::string text) {
        if (s == State::problem) ok = false;
        p.checks.push_back({s, std::move(label), std::move(text), {}});
    };

    const bool version_ok = windows ? major(h.os_version) >= 10 : h.os == HostOs::macos && major(h.os_version) >= 14;
    add(version_ok && h.supported_cpu ? State::ok : State::problem, "System",
        windows ? "Windows 10 or 11 on a 64-bit Intel or AMD processor."
                : "macOS 14 or newer on Apple silicon." + (h.os_version.empty() ? "" : " This Mac has macOS " + h.os_version + "."));

    add(State::ok, "Python", runtime ? "Already set up." : "Python 3.12 and PyTorch, added for you in the app’s own folder.");

    if (windows && !h.has_vc_runtime) {
        add(State::problem, "Visual C++", "PyTorch needs Microsoft’s free Visual C++ runtime. Install it, then open this again.");
        p.checks.back().link = "https://aka.ms/vs/17/release/vc_redist.x64.exe";
    } else if (windows) {
        add(State::ok, "Visual C++", "Microsoft’s Visual C++ runtime. This PC has it.");
    }

    std::string download = gb(p.download_bytes) + (runtime ? " from Hugging Face. No account needed." : " from GitHub, PyPI and Hugging Face. No account needed.");
    if (windows && !runtime)
        download = gb(p.download_bytes) + " from GitHub, PyPI, pytorch.org and Hugging Face, plus a few GB with an NVIDIA card. No account needed.";
    add(State::ok, "Download", download);

    add(h.free_disk_bytes >= p.disk_bytes ? State::ok : State::problem, "Disk space",
        gb(p.disk_bytes) + " free during setup. This " + computer + " has " + gb(h.free_disk_bytes) + ".");

    const auto memory = memory_needed(m);
    // Installed memory is counted in binary units: a "16 GB" machine has 17.2e9 bytes.
    std::string mem = std::to_string(memory / kGB) + " GB or more.";
    if (h.memory_bytes) mem += " This " + computer + " has " + std::to_string(h.memory_bytes >> 30) + " GB.";
    const bool enough = h.memory_bytes == 0 || (h.memory_bytes >> 30) >= memory / kGB;
    if (!enough) mem += " Splitting may be very slow or fail.";
    add(enough ? State::ok : State::warning, "Memory", mem);

    // Measured with a 4-minute song on an M5 Ultra with 80 GPU cores: Small 9 s, Large 9 min.
    const bool large = m.family == EngineFamily::stem_fission_large;
    add(State::ok, "Speed",
        windows ? "Fastest with an NVIDIA card. Much slower without one."
        : large ? "About 10 minutes for a 4-minute song on an M5 Ultra. Much longer on smaller chips."
                : "About 10 seconds for a 4-minute song on an M5 Ultra. Longer on smaller chips.");

    p.can_install = ok;
    return p;
}

// ---- installation --------------------------------------------------------------

// One installation run. Each step returns false after filling in `result`.
struct StemFissionSetup::Run {
    const StemFissionSetup& setup;
    const std::function<void(const SetupProgress&)>& on_progress;
    const std::function<bool()>& cancelled;
    SetupResult result;
    SetupProgress now;
    std::chrono::steady_clock::time_point last_report{};

    bool keep_going() const { return !cancelled || !cancelled(); }

    void report(SetupStep step, std::uint64_t done, std::uint64_t total) {
        now = {step, done, total};
        if (on_progress) on_progress(now);
    }

    bool fail(std::string message, bool with_log = true) {
        if (!keep_going()) { result.cancelled = true; result.message = "Setup stopped."; return false; }
        result.message = std::move(message);
        if (with_log) {
            auto log = read_text(setup.root_ / "setup.log");
            result.details = log.size() > 1500 ? log.substr(log.size() - 1500) : log;
        }
        return false;
    }

    ProgramResult run(std::vector<std::string> argv, std::map<std::string, std::string> env,
                      const std::function<void()>& tick = {}) {
        ProcessSpec spec;
        spec.argv = std::move(argv);
        spec.env = std::move(env);
        // The user's own Python and uv settings must not leak in.
        spec.drop_env = {"UV_", "PIP_", "PYTHON", "VIRTUAL_ENV", "CONDA_"};
        spec.log = setup.root_ / "setup.log";
        return run_process(spec, [&] { if (tick) tick(); return keep_going(); });
    }

    ProgramResult uv(std::vector<std::string> args, const std::function<void()>& tick = {}) {
        args.insert(args.begin(), path_utf8(setup.root_ / "tools" / kUvName));
        return run(std::move(args), {{"UV_CACHE_DIR", path_utf8(setup.root_ / "cache")},
                                     {"UV_PYTHON_INSTALL_DIR", path_utf8(setup.root_ / "python")},
                                     {"UV_PYTHON_INSTALL_BIN", "0"},      // nothing on the user's PATH
                                     {"UV_PYTHON_INSTALL_REGISTRY", "0"}, // nor in the Windows registry
                                     {"UV_NO_CONFIG", "1"},
                                     {"UV_NO_PROGRESS", "1"}}, tick);
    }

    // Downloads into `target`.part, continuing an earlier attempt, and moves it
    // into place once its size and SHA-256 match.
    bool download(const std::string& url, const fs::path& target, std::uint64_t bytes, const std::string& sha256,
                  const std::string& what, SetupStep step, std::uint64_t before, std::uint64_t total) {
        std::error_code ec;
        if (size_of(target) == bytes && same_digest(target, sha256, [this] { return keep_going(); })) return true;
        if (!keep_going()) return fail({});
        fs::path part = target;
        part += ".part";
        if (size_of(part) > bytes) fs::remove(part, ec);
        if (size_of(part) < bytes) {
            const auto r = run({system_tool("curl"), "-q", "-fL", "-sS", "--retry", "3", "--connect-timeout", "20",
                                "--speed-limit", "1", "--speed-time", "60", "-C", "-", "-o", path_utf8(part), url}, {},
                               [&] { report(step, before + std::min(size_of(part), bytes), total); });
            if (!r.ok()) return fail(download_problem(r.exit_code, what));
        }
        if (size_of(part) != bytes || !same_digest(part, sha256, [this] { return keep_going(); })) {
            if (!keep_going()) return fail({});
            fs::remove(part, ec);
            return fail("The download of " + what + " was damaged. Try again.", false);
        }
        fs::rename(part, target, ec);
        if (ec) return fail("Could not save " + what + ": " + ec.message(), false);
        return true;
    }

    bool runtime() {
        const auto& s = setup.sources_;
        const auto& root = setup.root_;
        std::error_code ec;
        fs::remove(root / "env-ready", ec);

        const fs::path tools = root / "tools";
        fs::create_directories(tools, ec);
        const fs::path archive = tools / (s.uv_url.ends_with(".zip") ? "uv.zip" : "uv.tar.gz");
        report(SetupStep::python, 0, 0);
        if (!download(s.uv_url, archive, s.uv_bytes, s.uv_sha256, "the Python installer", SetupStep::python, 0, 0))
            return false;
        std::vector<std::string> unpack{system_tool("tar"), "-xf", path_utf8(archive), "-C", path_utf8(tools)};
        if (archive.extension() == ".gz") unpack.push_back("--strip-components=1");
        if (!run(unpack, {}).ok()) return fail("Could not unpack the Python installer.");

        if (!uv({"python", "install", s.python_version}).ok())
            return fail("Could not download Python. Check the internet connection, then try again.");
        if (!uv({"venv", "--clear", "--managed-python", "--python", s.python_version, path_utf8(root / "env")}).ok())
            return fail("Could not set up Python.");

        // PyTorch. The size is unknown up front, so report what has arrived.
        report(SetupStep::packages, 0, 0);
        const auto arrived = [this, &root] {
            const auto t = std::chrono::steady_clock::now();
            if (t - last_report < std::chrono::seconds(1)) return;
            last_report = t;
            report(SetupStep::packages, folder_size(root / "cache"), 0);
        };
        std::vector<std::string> packages{"pip", "install", "--python", path_utf8(setup.python()), "-r",
                                          path_utf8(setup.worker_dir_ / "stem_fission_requirements.txt")};
#if defined(_WIN32)
        // Picks PyTorch's build for the graphics card. It is a different file for
        // each card, so only the versions are pinned, not the hashes.
        packages.insert(packages.end(), {"--no-verify-hashes", "--torch-backend", "auto"});
#else
        packages.push_back("--require-hashes");
#endif
        if (!uv(packages, arrived).ok())
            return fail("Could not install PyTorch. Check the internet connection and disk space, then try again.");
        if (!uv({"pip", "install", "--python", path_utf8(setup.python()), "--no-deps", s.package_url}, arrived).ok())
            return fail("Could not install Stem Fission. Check the internet connection, then try again.");

        fs::remove_all(root / "cache", ec);
        fs::remove_all(tools, ec);
        if (!write_text(root / "env-ready", s.runtime_id)) return fail("Could not finish the Python setup.", false);
        return true;
    }

    bool model(const ModelEntry& m) {
        const auto dir = setup.model_dir(m);
        std::error_code ec;
        fs::create_directories(dir, ec);
        fs::remove(dir / "ready", ec);
        std::uint64_t before = 0;
        for (auto& f : m.files) {
            report(SetupStep::model, before, m.total_bytes);
            if (!download(m.download_reference + f.name, dir / f.name, f.bytes, f.sha256, "the model",
                          SetupStep::model, before, m.total_bytes))
                return false;
            before += f.bytes;
        }
        return true;
    }

    bool check(const ModelEntry& m) {
        report(SetupStep::check, 0, 0);
        const auto dir = setup.model_dir(m);
        const auto r = run({path_utf8(setup.python()), "-I", path_utf8(setup.worker_script()), "--model-root",
                            path_utf8(dir), "--self-test", m.id}, {});
        if (!r.ok()) return fail("Everything is downloaded, but Stem Fission did not start on this computer.");
        if (!write_text(dir / "ready", m.version)) return fail("Could not finish the setup.", false);
        return true;
    }
};

SetupResult StemFissionSetup::install(const ModelEntry& m, const HostSystem& host,
                                      const std::function<void(const SetupProgress&)>& on_progress,
                                      const std::function<bool()>& cancelled) const {
    Run run{*this, on_progress, cancelled, {}, {}, {}};
    for (auto& c : plan(m, host).checks)
        if (c.state == SetupCheck::State::problem) {
            run.result.message = "This computer can’t run it yet. " + c.label + ": " + c.text;
            return run.result;
        }
    std::error_code ec;
    fs::create_directories(root_, ec);
    if (ec) { run.result.message = "Could not create " + path_utf8(root_) + "."; return run.result; }
    run.result.ok = (runtime_installed() || run.runtime()) && run.model(m) && run.check(m);
    return run.result;
}

std::string StemFissionSetup::remove(const ModelEntry& m) const {
    std::error_code ec, first;
    auto drop = [&](const fs::path& p) { fs::remove_all(p, ec); if (ec && !first) first = ec; };
    // Without its marker, a half-removed model is never offered as installed.
    fs::remove(model_dir(m) / "ready", ec);
    drop(model_dir(m));
    fs::remove(root_ / "models", ec); // only when empty
    if (!fs::exists(root_ / "models", ec)) {
        for (const char* name : {"env-ready", "env", "python", "cache", "tools", "setup.log"}) drop(root_ / name);
        fs::remove(root_, ec);
    }
    return first ? "Some files could not be removed from " + path_utf8(root_) + ": " + first.message() : "";
}

} // namespace mm
