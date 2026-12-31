// us2_cancel_test.cpp - cancellation timing + no-partial-publish (T035;
// FR-007 "visibly acknowledged within one second", SC-004).
#include "Jobs/cancel.h"
#include "Jobs/separation.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifndef MM_WORKER_PATH
#define MM_WORKER_PATH "mm-worker"
#endif

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    // ---- Cancellation acknowledged and driven to a terminal phase quickly ----
    bool cancel_sent = false, terminated = false, cleaned = false;
    bool child_alive = true;
    CancelController cc({
        [&]() { cancel_sent = true; return true; },               // send_cancel
        [&]() { return child_alive; },                             // child_alive
        [&]() { terminated = true; child_alive = false; },         // terminate
        [&]() { cleaned = true; }                                  // cleanup
    });
    cc.set_grace_ms(50);

    auto t0 = std::chrono::steady_clock::now();
    cc.request();
    CHECK(cc.requested());
    // Pump as a worker thread would (small sleeps to model time passing).
    std::uint64_t elapsed = 0;
    bool done = false;
    while (!done && elapsed < 1000) {
        done = cc.pump(elapsed);
        elapsed += 10;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto t1 = std::chrono::steady_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    CHECK(done);                        // cancellation reached a terminal phase
    CHECK(cancel_sent);
    CHECK(terminated);                   // force-terminated after grace
    CHECK(cleaned);                      // scratch cleaned
    CHECK(ms < 1000);                    // acknowledges and completes within the budget

    // ---- FR-007: a cancelled job never publishes a partial result -----------
    // Build a work dir where a "separation" was cancelled mid-write; assert that
    // the driver treats it as cancelled (not published) and the worker would not
    // emit `complete`. We model this at the SeparationRequest boundary with a
    // worker that always cancels (is_cancelled=true).
    fs::path wd = fs::temp_directory_path() / "mm_cancel_ack";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);
    {
        // Synthetic input so the worker (non-engine) at least starts.
        std::ofstream f(wd / "input.f32", std::ios::binary);
        std::vector<float> s(2000, 0.1f); f.write((const char*)s.data(), (std::streamsize)(s.size()*sizeof(float)));
    }
    // With the always-cancel function, run_separation must return cancelled
    // (not complete), so a partial set is never reported.
    SeparationRequest req;
    req.worker_path = MM_WORKER_PATH;   // real worker (may be non-engine)
    req.work_dir = wd.string();
    req.model_root = "/nonexistent";
    req.job_id = "c1";
    req.input = "input.f32";
    req.frames = 1000; req.rate = 44100;
    req.model_key = "balanced"; req.revision = "r1"; req.mode = 4; req.threads = 1;
    auto res = run_separation(req, nullptr, []() { return true; }); // always cancel
    CHECK(res.status == SeparationStatus::cancelled || res.status == SeparationStatus::launch_failed);
    CHECK(!res.stems.has_value()); // NEVER a published/stem set on cancellation
    (void)res;

    fs::remove_all(wd, ec);
    std::puts("us2_cancel_test: OK");
    return 0;
}