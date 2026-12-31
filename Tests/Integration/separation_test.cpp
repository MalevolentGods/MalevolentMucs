// separation_test.cpp - host-side separation orchestration (T029).
//
// Integration test: spawns the real mm-worker via run_separation() and checks
// the complete / failed / cancelled outcome paths. Requires the worker binary
// path (MM_WORKER_PATH via compile definition) and an input file + model root.
// When the engine build (MM_HAVE_DEMUCS) is present AND a model file exists in
// the model root, a real separation must complete; otherwise the worker reports
// a safe failure. This validates the orchestration state machine, validation,
// and process lifecycle regardless of engine availability.
#include "Jobs/separation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef MM_WORKER_PATH
#define MM_WORKER_PATH "mm-worker"
#endif

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

namespace {
// Energy of one returned stem.
double energy(const std::filesystem::path& file) {
    std::ifstream f(file, std::ios::binary);
    double e = 0;
    for (float v; f.read(reinterpret_cast<char*>(&v), sizeof v);) e += static_cast<double>(v) * v;
    return e;
}

// Three seconds of a bass guitar-like line. Its sound must end up in "bass".
std::vector<float> make_bass_line() {
    std::vector<float> s;
    for (int i = 0; i < 3 * 44100; ++i) {
        const double t = (i % 22050) / 44100.0;
        double v = 0;
        for (int h = 1; h < 6; ++h) v += std::sin(2 * 3.14159265358979 * 55.0 * h * t) / h;
        s.insert(s.end(), 2, static_cast<float>(0.3 * v * std::exp(-3 * t)));
    }
    return s;
}

std::vector<float> make_signal() {
    std::vector<float> s;
    for (int i = 0; i < 44100; ++i) {
        s.push_back(0.4f * std::sin(0.03f * i));
        s.push_back(0.3f * std::sin(0.02f * i));
    }
    return s;
}
} // namespace

int main() {
    // ---- Prepare a scratch work dir with a 44100-frame stereo input ---------
    std::filesystem::path wd = std::filesystem::temp_directory_path() / "mm_sep_test";
    std::error_code ec;
    std::filesystem::remove_all(wd, ec);
    std::filesystem::create_directories(wd / "in", ec);
    {
        auto sig = make_signal();
        std::ofstream f(wd / "in" / "input.f32", std::ios::binary);
        f.write(reinterpret_cast<const char*>(sig.data()),
                static_cast<std::streamsize>(sig.size() * sizeof(float)));
    }

    // Model root: engine model if present (env MM_MODEL_ROOT), else empty.
    const char* model_root = std::getenv("MM_MODEL_ROOT");
    std::string root_opt = model_root ? std::string(model_root) : std::string();

    // ---- Case 1: complete (or safe-fail) with a valid input -----------------
    {
        SeparationRequest req;
        req.worker_path = MM_WORKER_PATH;
        req.work_dir = (wd / "in").string();
        req.model_root = root_opt.empty() ? "/nonexistent" : root_opt;
        req.job_id = "sep1";
        req.input = "input.f32";
        req.frames = 44100;
        req.rate = 44100;
        req.model_key = "balanced";
        req.revision = "r1";
        req.mode = 4;
        req.threads = 1;

        std::uint64_t last_done = 0;
        auto res = run_separation(req,
            [&](const std::string&, std::uint64_t d, std::uint64_t) { last_done = d; },
            []() { return false; });

        if (!root_opt.empty()) {
            // Engine mode: must complete with a validated set.
            CHECK(res.status == SeparationStatus::complete);
            CHECK(res.stems.has_value());
            CHECK(res.stems->complete());
            CHECK(res.stems->label_to_file.size() == 4);
            // Stem files present in work dir.
            for (auto& lb : res.stems->label_to_file)
                CHECK(std::filesystem::is_regular_file(wd / "in" / lb.second));
        } else {
            // Safe-fail mode (no model): engine reports a failure, not a crash.
            CHECK(res.status == SeparationStatus::failed ||
                  res.status == SeparationStatus::launch_failed);
        }
    }

    // ---- Each stem carries the sound its name says (real model only) --------
    if (!root_opt.empty()) {
        auto sig = make_bass_line();
        std::filesystem::create_directories(wd / "bass", ec);
        std::ofstream(wd / "bass" / "input.f32", std::ios::binary)
            .write(reinterpret_cast<const char*>(sig.data()), static_cast<std::streamsize>(sig.size() * sizeof(float)));
        SeparationRequest req;
        req.worker_path = MM_WORKER_PATH;
        req.work_dir = (wd / "bass").string();
        req.model_root = root_opt;
        req.job_id = "sepb";
        req.input = "input.f32";
        req.frames = sig.size() / 2; req.rate = 44100;
        req.model_key = "balanced"; req.revision = "r1";
        auto res = run_separation(req, nullptr, []() { return false; });
        CHECK(res.status == SeparationStatus::complete);
        const double bass = energy(wd / "bass" / "bass.f32");
        for (const char* other : {"vocals.f32", "drums.f32", "other.f32"})
            CHECK(bass > 4 * energy(wd / "bass" / other));

        // The GPU path returns the same stems as the CPU, or says it fell back.
        std::filesystem::create_directories(wd / "gpu", ec);
        std::filesystem::copy_file(wd / "bass" / "input.f32", wd / "gpu" / "input.f32", ec);
        req.work_dir = (wd / "gpu").string();
        req.device = ComputeDevice::gpu;
        CHECK(res.device == ComputeDevice::cpu);
        res = run_separation(req, nullptr, []() { return false; });
        CHECK(res.status == SeparationStatus::complete && res.device.has_value());
        std::printf("GPU request ran on the %s\n", compute_device_str(*res.device));
        for (const char* name : {"vocals.f32", "drums.f32", "bass.f32", "other.f32"}) {
            std::ifstream a(wd / "bass" / name, std::ios::binary), b(wd / "gpu" / name, std::ios::binary);
            float worst = 0, x = 0, y = 0;
            while (a.read(reinterpret_cast<char*>(&x), 4) && b.read(reinterpret_cast<char*>(&y), 4))
                worst = std::max(worst, std::abs(x - y));
            CHECK(worst < 1e-4f); // -80 dBFS
        }
    }

    // ---- Case 2: missing input -> worker rejects, host surfaces failure -----
    {
        SeparationRequest req;
        req.worker_path = MM_WORKER_PATH;
        req.work_dir = (wd / "in").string();
        req.model_root = root_opt.empty() ? "/nonexistent" : root_opt;
        req.job_id = "sep2";
        req.input = "missing.f32";
        req.frames = 44100; req.rate = 44100;
        req.model_key = "balanced"; req.revision = "r1"; req.mode = 4; req.threads = 1;
        auto res = run_separation(req, nullptr, []() { return false; });
        CHECK(res.status == SeparationStatus::failed);
    }

    // ---- Case 3: optimistic cancellation ------------------------------------
    {
        SeparationRequest req;
        req.worker_path = MM_WORKER_PATH;
        req.work_dir = (wd / "in").string();
        req.model_root = root_opt.empty() ? "/nonexistent" : root_opt;
        req.job_id = "sep3";
        req.input = "input.f32";
        req.frames = 44100; req.rate = 44100;
        req.model_key = "balanced"; req.revision = "r1"; req.mode = 4; req.threads = 1;
        auto res = run_separation(req, nullptr, []() { return true; }); // always cancel
        CHECK(res.status == SeparationStatus::cancelled);
    }

    std::filesystem::remove_all(wd, ec);
    std::puts("separation_test: OK");
    return 0;
}