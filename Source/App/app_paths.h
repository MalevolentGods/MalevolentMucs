// app_paths.h - locate the worker, model and user folders at runtime.
#ifndef MM_APP_APP_PATHS_H
#define MM_APP_APP_PATHS_H

#include <filesystem>
#include <string>

namespace mm {

// Resolved runtime paths for the offline workflow.
struct AppPaths {
    std::string worker_path;            // absolute path to mm-worker executable
    std::string model_root;             // verified model root (contains demucs.ggml etc.)
    std::filesystem::path user_model_dir; // where a user can add the Balanced model
    std::filesystem::path cache_dir;    // host-owned decoded timeline cache
    std::filesystem::path scratch_dir;  // private working dir for one job
    std::filesystem::path export_dir;   // proposed export destination
    std::filesystem::path youtube_dir;  // yt-dlp and Deno, once the user adds them
};

std::filesystem::path current_executable();

// Pure path selection, independent of the working directory:
//   worker: MM_WORKER_PATH, else mm-worker(.exe) beside the executable.
//   model:  MM_MODEL_ROOT, else the first folder that holds the Balanced model
//           of <bundle>/Resources/models/balanced (on Windows,
//           models/balanced beside the executable), the per-user model folder,
//           and the source tree this build came from.
AppPaths resolve_app_paths(const std::filesystem::path& executable,
                           const std::filesystem::path& home);

} // namespace mm

#endif // MM_APP_APP_PATHS_H
