// setup_run.h - steps shared by the optional Python installs: the private
// Python (Stem Fission), and graphics card support (gpu_support.h).
#ifndef MM_MODELS_SETUP_RUN_H
#define MM_MODELS_SETUP_RUN_H

#include "Models/download.h"
#include "Models/stem_fission_setup.h"
#include "Platform/process.h"

#include <chrono>
#include <map>

namespace mm {

// One installation run in `root`. Each step returns false after filling in `result`.
struct SetupRun {
    std::filesystem::path root;
    const StemFissionSources& sources;
    const std::function<void(const SetupProgress&)>& on_progress;
    const std::function<bool()>& cancelled;
    SetupResult result{};
    SetupProgress now{};
    std::chrono::steady_clock::time_point last_report{};

    std::filesystem::path python() const; // of the environment in `root`
    bool keep_going() const { return !cancelled || !cancelled(); }
    void report(SetupStep step, std::uint64_t done, std::uint64_t total);
    bool fail(std::string message, bool with_log = true);
    ProgramResult run(std::vector<std::string> argv, std::map<std::string, std::string> env,
                      const std::function<void()>& tick = {});
    ProgramResult uv(std::vector<std::string> args, const std::function<void()>& tick = {});
    bool download(const Download& file, SetupStep step, std::uint64_t before, std::uint64_t total);
    // Gets uv. With `create`, also a private Python and an empty environment.
    bool prepare(bool create);
    // `uv pip install` into the environment, reporting what has arrived.
    bool pip(std::vector<std::string> args);
};

std::string read_text(const std::filesystem::path& p);
bool write_text(const std::filesystem::path& p, const std::string& text);

} // namespace mm

#endif // MM_MODELS_SETUP_RUN_H
