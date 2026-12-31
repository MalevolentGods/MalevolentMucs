// demucs_setup.h - downloads and removes the Demucs weights (FR-006;
// contracts/acquisition.md Model delivery). No Python: the native worker reads
// the files as they are.
//
//   <root>/<key>/*.ggml       verified weights. A file gets its final name only
//                             after its size and SHA-256 match.
//   <root>/<key>/*.part       an unfinished download
#ifndef MM_MODELS_DEMUCS_SETUP_H
#define MM_MODELS_DEMUCS_SETUP_H

#include "Models/demucs_models.h"
#include "Models/stem_fission_setup.h" // HostSystem, SetupPlan, SetupProgress, SetupResult

#include <filesystem>
#include <functional>
#include <string>

namespace mm {

class DemucsSetup {
public:
    explicit DemucsSetup(std::filesystem::path root) : root_(std::move(root)) {}

    void set_source(std::string base_url) { source_ = std::move(base_url); } // for tests

    SetupPlan plan(const DemucsModel& model, const HostSystem& host) const;
    bool installed(const DemucsModel& model) const;

    // Blocks. Safe to repeat: finished files are kept, and downloads continue
    // where they stopped.
    SetupResult install(const DemucsModel& model, const HostSystem& host,
                        const std::function<void(const SetupProgress&)>& on_progress,
                        const std::function<bool()>& cancelled) const;

    // Deletes the model's own files and nothing else. Returns "" or an error.
    std::string remove(const DemucsModel& model) const;

    const std::filesystem::path& root() const { return root_; }
    std::filesystem::path model_dir(const DemucsModel& model) const { return root_ / model.key; }

private:
    std::filesystem::path root_;
    std::string source_ = demucs_source();
};

} // namespace mm

#endif // MM_MODELS_DEMUCS_SETUP_H
