// gpu_support.h - optional PyTorch that lets the Demucs models use a graphics
// card on Windows. The built-in engine only has a CPU path there.
//
// Like Stem Fission, the app downloads a private Python after the user agrees.
// The build of PyTorch depends on the card:
//
//   NVIDIA  PyTorch's CUDA build       shares Stem Fission's folder and environment
//   Intel   PyTorch's XPU build        the same
//   AMD     AMD's ROCm build, 2.9.1    its own folder, as Stem Fission pins 2.16
//
// Splitting reads the same weight files as the built-in engine.
//
// On AMD it also runs Stem Fission, whose own PyTorch has no AMD build. Its
// weights and its CPU path stay with Stem Fission. On NVIDIA, Stem Fission
// finds the card by itself.
#ifndef MM_MODELS_GPU_SUPPORT_H
#define MM_MODELS_GPU_SUPPORT_H

#include "Models/stem_fission_setup.h"

namespace mm {

struct GpuChoice {
    GpuVendor vendor = GpuVendor::other; // of the card that would be used
    GpuCard card;
    bool ok = false;
    std::string reason; // why not, for the user
    std::string link;   // where to get what is missing, or empty
};
// The best card that PyTorch can use on this computer.
GpuChoice choose_gpu(const HostSystem& host);
// The display adapters that Windows lists; empty elsewhere.
std::vector<GpuCard> detect_gpus();

class GpuSupport {
public:
    // `stem_fission_root` is shared with Stem Fission where the versions allow it.
    GpuSupport(std::filesystem::path stem_fission_root, std::filesystem::path worker_dir);

    void set_sources(StemFissionSources s) { sources_ = std::move(s); } // for tests

    SetupPlan plan(const HostSystem& host) const;
    bool installed(const HostSystem& host) const;
    // Stem Fission can run on the card: only AMD needs this. A setup made before
    // it could has to be run once more.
    bool runs_stem_fission(const HostSystem& host) const;
    SetupResult install(const HostSystem& host, const std::function<void(const SetupProgress&)>& on_progress,
                        const std::function<bool()>& cancelled) const;
    // Keeps what Stem Fission needs. Returns "" or an error.
    std::string remove(const HostSystem& host) const;

    std::filesystem::path root(GpuVendor vendor) const;
    std::filesystem::path python(GpuVendor vendor) const;
    std::filesystem::path worker_script() const;

private:
    std::filesystem::path base_, worker_dir_;
    StemFissionSources sources_;
};

} // namespace mm

#endif // MM_MODELS_GPU_SUPPORT_H
