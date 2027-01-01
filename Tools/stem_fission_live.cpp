// stem_fission_live.cpp - set up Stem Fission with the real downloads, then
// split one recording with it. By hand only: this downloads gigabytes.
//
// Usage: mm_stem_fission_live ROOT WORKER_DIR [MODEL_ID [WORK_DIR]]
// ROOT receives Python and the models, WORKER_DIR holds stem_fission_worker.py.
// WORK_DIR/input.f32 is interleaved stereo float at 44.1 kHz; the parts go beside it.
#include "Jobs/separation.h"
#include "Models/catalog_sf.h"
#include "Models/stem_fission_setup.h"
#include "Platform/process.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

int main(int argc, char** argv) {
    using namespace mm;
    if (argc < 3) { std::fputs("usage: mm_stem_fission_live ROOT WORKER_DIR [MODEL_ID [WORK_DIR]]\n", stderr); return 2; }
    Catalog catalog;
    add_stem_fission_entries(catalog);
    const ModelEntry* model = catalog.find_id(argc > 3 ? argv[3] : "stem-fission-v1-small");
    if (!model) { std::puts("unknown model"); return 2; }

    const StemFissionSetup setup(utf8_path(argv[1]), utf8_path(argv[2]));
    const HostSystem host = detect_host(setup.root());
    for (auto& c : setup.plan(*model, host).checks)
        std::printf("%s [%s] %s\n", c.label.c_str(), c.state == SetupCheck::State::ok ? "ok" : c.state == SetupCheck::State::problem ? "problem" : "note", c.text.c_str());

    const auto start = std::chrono::steady_clock::now();
    const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    if (!setup.installed(*model)) {
        int last = -1;
        const auto r = setup.install(*model, host, [&](const SetupProgress& p) {
            const int now = static_cast<int>(p.step) * 1000 + static_cast<int>(p.total ? 10 * p.done / p.total : p.done / 100000000);
            if (now == last) return;
            last = now;
            std::printf("%.0f s: step %d, %llu MB\n", seconds(), static_cast<int>(p.step) + 1, static_cast<unsigned long long>(p.done / 1000000));
            std::fflush(stdout);
        }, {});
        if (!r.ok) { std::printf("failed: %s\n%s\n", r.message.c_str(), r.details.c_str()); return 1; }
    }
    std::printf("%.0f s: installed, gpu %s\n", seconds(), setup.gpu_works(*model) ? "yes" : "no");
    if (argc < 5) return 0;

    SeparationRequest req;
    req.worker_path = path_utf8(setup.python());
    req.worker_args = {"-I", path_utf8(setup.worker_script())};
    req.work_dir = argv[4];
    req.model_root = path_utf8(setup.model_dir(*model));
    req.job_id = "live";
    req.input = "input.f32";
    req.frames = std::filesystem::file_size(utf8_path(argv[4]) / "input.f32") / 8;
    req.rate = 44100;
    req.model_key = model->id;
    req.revision = model->version;
    req.threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    req.device = setup.gpu_works(*model) ? ComputeDevice::gpu : ComputeDevice::cpu;
    const double before = seconds();
    const auto r = run_separation(req, {}, {});
    if (r.status != SeparationStatus::complete) { std::printf("failed: %s\n", r.message.c_str()); return 1; }
    std::printf("split %.1f s of audio in %.1f s\n", static_cast<double>(req.frames) / 44100, seconds() - before);
    return 0;
}
