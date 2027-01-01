// us_balanced_gate_test.cpp - Balanced performance gate (T019; SC-005).
//
// On each target, three four-minute Balanced runs must have a median time from
// Start to playable stems <= 240 s. On a miss, the maintainer must record a
// trade-off review decision before Balanced becomes the default (plan.md
// performance goals). This is a QUALIFICATION test and is intentionally NOT run
// on every ctest invocation: it requires a 4-minute fixture and the Balanced
// model. Enable with:
//   MM_MODEL_ROOT=models/balanced MM_RUN_PERF_GATE=1 <binary>
//   MM_4MIN_INPUT=<path to a 4-minute headerless stereo f32>
// It reports a PASS, or on a miss writes a "trade-off review required" marker.
#include "Jobs/separation.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef MM_WORKER_PATH
#define MM_WORKER_PATH "mm-worker"
#endif

using namespace mm;
namespace fs = std::filesystem;

static constexpr std::uint64_t kRate = 44100;
static constexpr double kMedianTargetSecs = 240.0; // SC-005

int main() {
    const char* mr = std::getenv("MM_MODEL_ROOT");
    const char* inp = std::getenv("MM_4MIN_INPUT");
    const char* gate = std::getenv("MM_RUN_PERF_GATE");
    if (!mr || !inp || !gate || std::string(gate) != "1") {
        std::printf("us_balanced_gate_test: SKIPPED (set MM_MODEL_ROOT and MM_4MIN_INPUT and MM_RUN_PERF_GATE=1)\n");
        return 0;
    }
    if (!fs::is_regular_file(std::string(inp))) {
        std::printf("us_balanced_gate_test: SKIPPED (MM_4MIN_INPUT missing)\n");
        return 0;
    }
    std::uint64_t frames = fs::file_size(std::string(inp)) / 8;

    // Run three timed separations.
    std::vector<double> times;
    std::vector<std::string> notes;
    for (int i = 0; i < 3; ++i) {
        fs::path wd = fs::temp_directory_path() / ("mm_gate_" + std::to_string(i));
        std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);
        fs::copy(std::string(inp), wd / "input.f32", fs::copy_options::overwrite_existing, ec);

        SeparationRequest req;
        req.worker_path = MM_WORKER_PATH;
        req.work_dir = wd.string();
        req.model_root = mr;
        req.job_id = "gate" + std::to_string(i);
        req.input = "input.f32";
        req.frames = frames;
        req.rate = kRate;
        req.model_key = "balanced";
        req.revision = "r1";
        req.mode = 4;
        req.threads = 4;
        req.shift_frames = 0;

        auto t0 = std::chrono::steady_clock::now();
        auto res = run_separation(req, nullptr, [](){ return false; });
        auto t1 = std::chrono::steady_clock::now();
        double s = std::chrono::duration<double>(t1 - t0).count();

        if (res.status != SeparationStatus::complete) {
            std::printf("us_balanced_gate_test: run %d FAILED (%s)\n", i, res.message.c_str());
            notes.push_back("failed");
        } else {
            times.push_back(s);
            notes.push_back("ok");
        }
        fs::remove_all(wd, ec);
    }

    if (times.empty()) {
        std::printf("us_balanced_gate_test: each run failed; no measurable median (gate not established)\n");
        return 1; // a miss requires review
    }
    std::sort(times.begin(), times.end());
    double median = times[times.size() / 2];

    std::printf("us_balanced_gate_test: 3x 4-min runs: median=%.1fs (target <=%.0fs) runs=[",
                median, kMedianTargetSecs);
    for (auto& t : times) std::printf("%.1f ", t);
    std::printf("]\n");

    if (median <= kMedianTargetSecs) {
        std::printf("us_balanced_gate_test: PASS (median within <=240s target)\n");
        return 0;
    }
    // Miss => record trade-off review required before Balanced can be default.
    std::printf("us_balanced_gate_test: FAIL (median %.1fs > %.0fs). TRADE-OFF REVIEW REQUIRED "
                "before Balanced is made default per plan.md / SC-005.\n", median, kMedianTargetSecs);
    return 1;
}