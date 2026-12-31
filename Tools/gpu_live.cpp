// gpu_live.cpp - splits with GPU support through the app's own code, on a real
// graphics card (Windows). Run by hand, never by ctest.
//
//   mm_gpu_live ROOT WORKER_DIR MM_WORKER MODELS RECORDING [MODEL]
//
// ROOT is the app's stem-fission folder, with GPU support set up next to it;
// WORKER_DIR holds the two GPU workers' scripts; MODELS holds one folder per model.
// Without MODEL, every Demucs model; a Stem Fission model has to be named.
#include "App/app_controller.h"

#include <chrono>
#include <cstdio>
#include <thread>

using namespace mm;
namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc != 6 && argc != 7) { std::fprintf(stderr, "usage: mm_gpu_live ROOT WORKER_DIR MM_WORKER MODELS RECORDING [MODEL]\n"); return 2; }
    AppPaths p;
    p.stem_fission_dir = argv[1];
    p.worker_dir = argv[2];
    p.worker_path = argv[3];
    p.models_dir = argv[4];
    p.model_root = (fs::path(argv[4]) / "balanced").string();
    p.scratch_dir = fs::temp_directory_path() / "mm_gpu_live";
    AppController c;
    c.set_paths(p);
    c.setup_catalog();
    c.set_device(ComputeDevice::gpu);
    const std::string only = argc == 7 ? argv[6] : "";
    if (!only.empty() && !c.select_model(only)) { std::fprintf(stderr, "%s is not installed\n", only.c_str()); return 1; }
    if (!c.gpu_support_installed()) { std::fprintf(stderr, "GPU support is not set up in %s\n", argv[1]); return 1; }
    if (const auto err = c.import_local(argv[5], false); !err.empty()) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    for (const auto& id : c.catalog().ids()) {
        if (only.empty() ? id.rfind("stem-fission", 0) == 0 : id != only) continue;
        if (!c.select_model(id)) continue;
        const auto start = std::chrono::steady_clock::now();
        c.start_separation();
        while (c.separating()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
        const auto r = c.result();
        if (c.last_outcome() != JobOutcome::complete || !r) { std::printf("%s: FAILED %s\n", id.c_str(), c.last_error().c_str()); return 1; }
        std::printf("%s: %d parts in %.1f s, asked for the %s, made on the %s\n", id.c_str(), r->set.count, took.count(),
                    r->requested_device == ComputeDevice::gpu ? "GPU" : "CPU",
                    !r->device ? "?" : *r->device == ComputeDevice::gpu ? "GPU" : "CPU");
        std::fflush(stdout);
    }
    return 0;
}
