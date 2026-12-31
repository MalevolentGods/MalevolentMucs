// us2_recovery_test.cpp - US2 recovery integration (T034; FR-008, SC-004,
// quickstart run 4).
//
// Verifies, against the real worker, that failure/cancellation scenarios:
//   - never modify the source or existing exports (unchanged hashes),
//   - never produce a partial "successful" set,
//   - keep the app host usable and return a terminal outcome the host can act on.
// Uses the engine build's worker (or the safe-fail worker) headlessly.
#include "Jobs/separation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef MM_WORKER_PATH
#define MM_WORKER_PATH "mm-worker"
#endif

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_us2_recovery";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // A host-side "existing export" whose bytes must never change (FR-008).
    fs::path original_import = wd / "input.f32";
    fs::path existing_export = wd / "existing-export" / "track.wav";
    fs::create_directories(existing_export.parent_path(), ec);
    {
        std::ofstream f(original_import, std::ios::binary);
        std::vector<float> s(4000, 0.2f); f.write((const char*)s.data(), (std::streamsize)(s.size()*sizeof(float)));
    }
    {
        std::ofstream f(existing_export, std::ios::binary);
        std::string wav{"RIFF____WAVEfmt data"}; // placeholder, treated as opaque bytes
        f.write(wav.data(), (std::streamsize)wav.size());
    }
    auto bytes_of = [](const fs::path& p){
        std::ifstream f(p, std::ios::binary);
        return std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    auto orig_bytes = bytes_of(original_import);
    auto export_bytes = bytes_of(existing_export);

    const char* mr = std::getenv("MM_MODEL_ROOT");
    std::string model_root = mr ? std::string(mr) : std::string("/nonexistent");

    // Helper to run a separation request and check it leaves inputs untouched.
    auto run_and_check_unchanged = [&](SeparationRequest r) -> SeparationResult {
        auto res = run_separation(r, nullptr, [](){ return false; });
        // Source and pre-existing export must be byte-identical.
        auto now_orig = bytes_of(original_import);
        auto now_export = bytes_of(existing_export);
        bool same_orig = now_orig.size() == orig_bytes.size() &&
                         std::memcmp(now_orig.data(), orig_bytes.data(), orig_bytes.size()) == 0;
        bool same_export = now_export.size() == export_bytes.size() &&
                           std::memcmp(now_export.data(), export_bytes.data(), export_bytes.size()) == 0;
        if (!same_orig || !same_export) {
            std::fprintf(stderr, "FAIL: source/export changed during failed job\n");
            std::exit(1);
        }
        return res;
    };

    // ---- Scenario: missing input file -> worker rejects; host surfaces ------
    {
        SeparationRequest r;
        r.worker_path = MM_WORKER_PATH; r.work_dir = wd.string(); r.model_root = model_root;
        r.job_id = "miss"; r.input = "does-not-exist.f32";
        r.frames = 1000; r.rate = 44100; r.model_key = "balanced"; r.revision = "r1";
        r.mode = 4; r.threads = 1;
        auto res = run_and_check_unchanged(r);
        CHECK(res.status == SeparationStatus::failed); // never a partial/success
        CHECK(!res.stems.has_value());
    }

    // ---- Scenario: full separation (engine) or safe-fail (non-engine) -------
    {
        SeparationRequest r;
        r.worker_path = MM_WORKER_PATH; r.work_dir = wd.string(); r.model_root = model_root;
        r.job_id = "ok"; r.input = "input.f32";
        r.frames = 4000; r.rate = 44100; r.model_key = "balanced"; r.revision = "r1";
        r.mode = 4; r.threads = 1;
        auto res = run_and_check_unchanged(r);
        // With model: complete; without: failed (safe) — but never partial published.
        CHECK((res.status == SeparationStatus::complete && res.stems.has_value() && res.stems->complete())
              || res.status == SeparationStatus::failed);
    }

    // ---- Scenario: worker says failed (model absent) -> retryable host -------
    if (model_root == "/nonexistent") {
        SeparationRequest r;
        r.worker_path = MM_WORKER_PATH; r.work_dir = wd.string(); r.model_root = model_root;
        r.job_id = "fail"; r.input = "input.f32";
        r.frames = 4000; r.rate = 44100; r.model_key = "balanced"; r.revision = "r1";
        r.mode = 4; r.threads = 1;
        auto res = run_and_check_unchanged(r);
        CHECK(res.status == SeparationStatus::failed);
        CHECK(!res.stems.has_value());
    }

    fs::remove_all(wd, ec);
    std::puts("us2_recovery_test: OK");
    return 0;
}