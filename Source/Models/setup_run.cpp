// setup_run.cpp - see setup_run.h.
#include "Models/setup_run.h"

#include <fstream>
#include <iterator>

namespace mm {
namespace fs = std::filesystem;
namespace {

#if defined(_WIN32)
constexpr const char* kUvName = "uv.exe";
#else
constexpr const char* kUvName = "uv";
#endif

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

} // namespace

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

bool write_text(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << text;
    return f.good();
}

fs::path SetupRun::python() const {
#if defined(_WIN32)
    return root / "env" / "Scripts" / "python.exe";
#else
    return root / "env" / "bin" / "python";
#endif
}

void SetupRun::report(SetupStep step, std::uint64_t done, std::uint64_t total) {
    now = {step, done, total};
    if (on_progress) on_progress(now);
}

bool SetupRun::fail(std::string message, bool with_log) {
    if (!keep_going()) { result.cancelled = true; result.message = "Setup stopped."; return false; }
    result.message = std::move(message);
    if (with_log) {
        auto log = read_text(root / "setup.log");
        result.details = log.size() > 1500 ? log.substr(log.size() - 1500) : log;
    }
    return false;
}

ProgramResult SetupRun::run(std::vector<std::string> argv, std::map<std::string, std::string> env,
                            const std::function<void()>& tick) {
    ProcessSpec spec;
    spec.argv = std::move(argv);
    spec.env = std::move(env);
    // The user's own Python and uv settings must not leak in.
    spec.drop_env = {"UV_", "PIP_", "PYTHON", "VIRTUAL_ENV", "CONDA_"};
    spec.log = root / "setup.log";
    return run_process(spec, [&] { if (tick) tick(); return keep_going(); });
}

ProgramResult SetupRun::uv(std::vector<std::string> args, const std::function<void()>& tick) {
    args.insert(args.begin(), path_utf8(root / "tools" / kUvName));
    return run(std::move(args), {{"UV_CACHE_DIR", path_utf8(root / "cache")},
                                 {"UV_PYTHON_INSTALL_DIR", path_utf8(root / "python")},
                                 {"UV_PYTHON_INSTALL_BIN", "0"},      // nothing on the user's PATH
                                 {"UV_PYTHON_INSTALL_REGISTRY", "0"}, // nor in the Windows registry
                                 {"UV_NO_CONFIG", "1"},
                                 {"UV_NO_PROGRESS", "1"}}, tick);
}

bool SetupRun::download(const Download& file, SetupStep step, std::uint64_t before, std::uint64_t total) {
    const auto r = download_file(file, root / "setup.log",
                                 [&](std::uint64_t n) { report(step, before + n, total); }, [this] { return keep_going(); });
    return r.ok || fail(r.message, r.from_curl);
}

bool SetupRun::prepare(bool create) {
    const auto& s = sources;
    std::error_code ec;
    const fs::path tools = root / "tools";
    fs::create_directories(tools, ec);
    const fs::path archive = tools / (s.uv_url.ends_with(".zip") ? "uv.zip" : "uv.tar.gz");
    report(SetupStep::python, 0, 0);
    if (!download({s.uv_url, archive, s.uv_bytes, s.uv_sha256, "the Python installer"}, SetupStep::python, 0, 0))
        return false;
    std::vector<std::string> unpack{system_tool("tar"), "-xf", path_utf8(archive), "-C", path_utf8(tools)};
    if (archive.extension() == ".gz") unpack.push_back("--strip-components=1");
    if (!run(unpack, {}).ok()) return fail("Could not unpack the Python installer.");
    if (!create) return true;

    if (!uv({"python", "install", s.python_version}).ok())
        return fail("Could not download Python. Check the internet connection, then try again.");
    if (!uv({"venv", "--clear", "--managed-python", "--python", s.python_version, path_utf8(root / "env")}).ok())
        return fail("Could not set up Python.");
    return true;
}

bool SetupRun::pip(std::vector<std::string> args) {
    // The size is unknown up front, so report what has arrived.
    const auto arrived = [this] {
        const auto t = std::chrono::steady_clock::now();
        if (t - last_report < std::chrono::seconds(1)) return;
        last_report = t;
        report(SetupStep::packages, folder_size(root / "cache"), 0);
    };
    args.insert(args.begin(), {"pip", "install", "--python", path_utf8(python())});
    return uv(std::move(args), arrived).ok();
}

} // namespace mm
