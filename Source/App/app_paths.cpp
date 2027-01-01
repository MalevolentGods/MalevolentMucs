// app_paths.cpp - locate the worker, model and user folders at runtime.
#include "App/app_paths.h"

#include <cstdint>
#include <cstdlib>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace mm {
namespace fs = std::filesystem;

fs::path current_executable() {
    std::error_code ec;
#if defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buf(size + 1, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    return fs::weakly_canonical(buf.data(), ec);
#elif defined(_WIN32)
    std::vector<wchar_t> buf(32768); // the longest path Windows has
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return n == 0 || n == buf.size() ? fs::path() : fs::weakly_canonical(fs::path(buf.data()), ec);
#else
    return fs::read_symlink("/proc/self/exe", ec);
#endif
}

AppPaths resolve_app_paths(const fs::path& executable, const fs::path& home) {
    AppPaths p;
    const fs::path bin = executable.parent_path();

#if defined(_WIN32)
    constexpr const char* kWorker = "mm-worker.exe";
    const fs::path shipped_models = bin / "models" / "balanced";
#else
    constexpr const char* kWorker = "mm-worker";
    const fs::path shipped_models = bin.parent_path() / "Resources" / "models" / "balanced";
#endif
    const char* worker = std::getenv("MM_WORKER_PATH");
    p.worker_path = worker && *worker ? std::string(worker) : (bin / kWorker).string();

#if defined(_WIN32)
    const fs::path user_data = home / "AppData" / "Local" / "Malevolent Mucs";
#else
    const fs::path user_data = home / "Library" / "Application Support" / "Malevolent Mucs";
#endif
    p.youtube_dir = user_data / "youtube";
    const fs::path user_models = user_data / "models" / "balanced";
    p.models_dir = user_data / "models";
    const char* model = std::getenv("MM_MODEL_ROOT");
    if (model && *model) {
        p.model_root = model;
    } else {
        p.model_root = user_models.string();
        std::vector<fs::path> candidates{shipped_models, user_models};
#if defined(MM_SOURCE_MODEL_ROOT)
        candidates.emplace_back(MM_SOURCE_MODEL_ROOT);
#endif
        std::error_code ec;
        for (const auto& c : candidates)
            if (fs::is_regular_file(c / "demucs.ggml", ec)) { p.model_root = c.string(); break; }
    }

    fs::path support = home / "Library" / "Application Support";
#if defined(_WIN32)
    if (const wchar_t* local = ::_wgetenv(L"LOCALAPPDATA"); local && *local) support = local;
#endif
    p.stem_fission_dir = support / "Malevolent Mucs" / "stem-fission";
    p.worker_dir = bin.parent_path() / "Resources";
    std::vector<fs::path> worker_dirs{p.worker_dir, bin};
#if defined(MM_SOURCE_WORKER_DIR)
    worker_dirs.emplace_back(MM_SOURCE_WORKER_DIR);
#endif
    std::error_code ec;
    for (const auto& d : worker_dirs)
        if (fs::is_regular_file(d / "stem_fission_worker.py", ec)) { p.worker_dir = d; break; }

    p.cache_dir = home / ".mm" / "cache";
    p.scratch_dir = home / ".mm" / "scratch";
    p.export_dir = home / "Music" / "Malevolent Mucs";
    return p;
}

} // namespace mm
