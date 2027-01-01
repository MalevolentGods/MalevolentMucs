// stem_fission_setup.h - optional Python runtime and weights for Stem Fission
// (FR-006, FR-016; contracts/acquisition.md Model delivery).
//
// Stem Fission runs on Python and PyTorch. The user installs neither: after they
// agree, the app downloads its own copy of both into one private folder, with uv
// (https://docs.astral.sh/uv). Nothing outside that folder changes, and the rest
// of the app never needs it. Small and Large share the runtime.
//
//   <root>/tools/uv          the installer, pinned and verified
//   <root>/python, env       private Python and its packages
//   <root>/env-ready         names the finished runtime
//   <root>/models/<id>/      verified weights, device.txt, and `ready` when usable
//   <root>/setup.log         output of the last step
#ifndef MM_MODELS_STEM_FISSION_SETUP_H
#define MM_MODELS_STEM_FISSION_SETUP_H

#include "Models/catalog.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace mm {

// ---- what a computer needs ---------------------------------------------------

enum class HostOs { macos, windows, other };

enum class GpuVendor { nvidia, amd, intel, other };

struct GpuCard {
    std::string name;   // as Windows shows it
    GpuVendor vendor = GpuVendor::other;
    std::string driver; // the maker's own number: "581.42", "26.8.1"; may be empty
};

struct HostSystem {
    HostOs os = HostOs::other;
    std::string os_version;           // "15.2"; Windows: "10" or "11"
    bool supported_cpu = false;       // Apple silicon, or x64 on Windows
    std::uint64_t memory_bytes = 0;   // 0 when unknown
    std::uint64_t free_disk_bytes = 0;
    bool has_vc_runtime = true;       // Windows: PyTorch needs Microsoft's Visual C++ runtime
    std::vector<GpuCard> gpus;        // Windows only
    std::uint64_t available_memory_bytes = 0; // free right now, Windows only; 0 when unknown
};
// free space is measured where `root` is or will be.
HostSystem detect_host(const std::filesystem::path& root);

struct SetupCheck {
    enum class State { ok, info, warning, problem };
    State state = State::info;
    std::string label; // "Memory"
    std::string text;
    std::string link;  // where the user gets what is missing, or empty
};

struct SetupPlan {
    std::string about;                // what the model is, above the checks
    std::string footer;               // what stays afterwards, below them
    bool weights_only = false;        // a plain download, nothing to set up
    std::vector<SetupCheck> checks;   // in display order
    std::uint64_t download_bytes = 0; // what is still missing
    std::uint64_t disk_bytes = 0;     // free space needed during setup
    bool can_install = false;
};

// ---- installation --------------------------------------------------------------

// Where everything comes from. Tests replace it with local files.
struct StemFissionSources {
    std::string uv_url, uv_sha256;
    std::uint64_t uv_bytes = 0;
    std::string python_version;
    std::string package_url;    // stem-fission at a pinned commit
    std::string runtime_id;     // changes whenever the runtime must be rebuilt
    static StemFissionSources for_host(HostOs os);
};

enum class SetupStep { python, packages, model, check };

struct SetupProgress {
    SetupStep step = SetupStep::python;
    std::uint64_t done = 0, total = 0; // bytes; total is 0 when unknown
    bool weights_only = false;         // the model step is all there is
};

struct SetupResult {
    bool ok = false;
    bool cancelled = false;
    std::string message; // for the user
    std::string details; // the end of the failed program's output
};

class StemFissionSetup {
public:
    // `worker_dir` holds stem_fission_worker.py and stem_fission_requirements.txt.
    StemFissionSetup(std::filesystem::path root, std::filesystem::path worker_dir);

    void set_sources(StemFissionSources s) { sources_ = std::move(s); }

    SetupPlan plan(const ModelEntry& model, const HostSystem& host) const;
    bool installed(const ModelEntry& model) const;
    bool runtime_installed() const;
    bool gpu_works(const ModelEntry& model) const; // as found by the check during setup

    // Blocks. Safe to repeat: finished parts are kept, and downloads continue
    // where they stopped.
    SetupResult install(const ModelEntry& model, const HostSystem& host,
                        const std::function<void(const SetupProgress&)>& on_progress,
                        const std::function<bool()>& cancelled) const;

    // Deletes the model, and the runtime too when no other model uses it.
    // Returns "" or an error.
    std::string remove(const ModelEntry& model) const;

    const std::filesystem::path& root() const { return root_; }
    std::filesystem::path python() const;
    std::filesystem::path worker_script() const;
    std::filesystem::path model_dir(const ModelEntry& model) const;

private:
    struct Run;
    std::filesystem::path root_, worker_dir_;
    StemFissionSources sources_;
};

} // namespace mm

#endif // MM_MODELS_STEM_FISSION_SETUP_H
