// app_controller_test.cpp - offline-capable desktop workflow controller.
//
// Non-UI tests of the AppController: catalog build, setup/model availability,
// offline Balanced install, import rejection paths (no media), and export error
// handling without requiring a completed separation. Separation and FFmpeg
// decode are exercised by the integration/unit suites; here we assert the
// orchestration invariants that keep the UI honest.
#include "App/app_controller.h"

#include "Models/verify.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    // ---- windows split at once: memory, free memory, cores, eight -----------
    constexpr std::uint64_t GiB = 1ull << 30;
    CHECK(AppController::windows_at_once(8 * GiB, 16) == 1);
    CHECK(AppController::windows_at_once(16 * GiB, 16) == 2);
    CHECK(AppController::windows_at_once(16 * GiB - GiB / 5, 16) == 2); // as a PC reports it
    CHECK(AppController::windows_at_once(32 * GiB - GiB / 5, 16) == 6);
    CHECK(AppController::windows_at_once(64 * GiB, 4) == 2);
    CHECK(AppController::windows_at_once(64 * GiB, 16, 40 * GiB) == 8);
    CHECK(AppController::windows_at_once(64 * GiB, 16, 9 * GiB) == 3);
    CHECK(AppController::windows_at_once(16 * GiB, 16, GiB) == 1);
    CHECK(AppController::windows_at_once(64 * GiB, 16) == 8);
    CHECK(AppController::windows_at_once(256 * GiB, 64) == 8);
    CHECK(AppController::windows_at_once(0, 0) == 1);

    // ---- catalog + setup model ---------------------------------------------
    AppController c;
    c.setup_catalog();
    CHECK(c.catalog().size() == 6); // 4 Demucs + 2 Stem Fission
    CHECK(c.balanced_installed() == false);

    auto sm = c.setup_model();
    CHECK(!sm.models.empty());
    CHECK(sm.models[0].version == "r1");
    CHECK(version_text("stem-fission-v1-small", "ae009a93") == "v1" && version_text("x", "2") == "2");

    // ---- offline Balanced install from a local model root --------------------
    fs::path tmp = fs::temp_directory_path() / "mm_app_ctrl_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "model", ec);
    fs::create_directories(tmp / "work", ec);
    fs::create_directories(tmp / "cache", ec);
    {
        std::ofstream f(tmp / "model" / "demucs.ggml");
        f << "dummy model (size/digest not verified in this offline path)";
    }

    AppPaths p;
    p.worker_path = "mm-worker";
    p.model_root = (tmp / "model").string();
    p.cache_dir = tmp / "cache";
    p.scratch_dir = tmp / "work";
    c.set_paths(p);

    // ensure + install offline should succeed (local source).
    const auto trust = [&](const fs::path& file) { c.set_balanced_file(fs::file_size(file), sha256_of_file(file).sha256); };
    std::string reason = c.ensure_balanced_available(); // the name alone is not enough
    CHECK(reason.find("isn’t the Balanced model") != std::string::npos && !c.balanced_installed() && !c.select_model("balanced"));
    trust(tmp / "model" / "demucs.ggml");
    reason = c.ensure_balanced_available();
    CHECK(reason.empty());
    { // the same size with other contents
        std::fstream f(tmp / "model" / "demucs.ggml", std::ios::in | std::ios::out);
        f << "D";
    }
    fs::last_write_time(tmp / "model" / "demucs.ggml", fs::file_time_type::clock::now() + std::chrono::seconds(5));
    CHECK(!c.balanced_installed());
    trust(tmp / "model" / "demucs.ggml");
    CHECK(c.balanced_installed() == true);
    CHECK(!c.model_removable("balanced")); // not downloaded by the app
    CHECK(!c.remove_model("balanced").empty() && fs::exists(tmp / "model" / "demucs.ggml"));

    auto sm2 = c.setup_model();
    CHECK(sm2.models[0].installed == true);

    // ---- the other Demucs models: only complete files count ------------------
    p.models_dir = tmp / "models";
    c.set_paths(p);
    CHECK(!c.model_installed("demucs-extended") && !c.select_model("demucs-extended"));
    const auto place = [&](const DemucsModel& m) {
        fs::create_directories(tmp / "models" / m.key);
        for (auto& f : m.files) {
            std::ofstream(tmp / "models" / m.key / f.name) << "x";
            fs::resize_file(tmp / "models" / m.key / f.name, f.bytes); // sparse
        }
    };
    place(*find_demucs_model(EngineFamily::demucs_extended));
    CHECK(c.model_installed("demucs-extended") && c.model_removable("demucs-extended"));
    CHECK(c.select_model("demucs-extended") && c.review().mode == 6);
    CHECK(c.review().expected_parts == (std::vector<std::string>{"vocals", "drums", "bass", "guitar", "piano", "other"}));
    c.set_mode(2);
    CHECK(c.select_model("balanced") && c.review().mode == 2); // the choice of two parts stays
    c.set_mode(4);
    CHECK(c.review().mode == 4 && c.review().expected_parts.size() == 4);
    CHECK(c.select_model("demucs-extended") && c.review().mode == 6);
    // The GPU is used as chosen, except on Windows before GPU support is set up.
    c.set_device(ComputeDevice::gpu);
    c.set_gpu_host({HostOs::macos, "15.2", true, 0, 0, true, {}});
    CHECK(c.job_device() == ComputeDevice::gpu);
    c.set_gpu_host({HostOs::windows, "11", true, 0, 0, true, {}});
    CHECK(c.job_device() == ComputeDevice::cpu);
    CHECK(c.remove_model("demucs-extended").empty() && !fs::exists(tmp / "models" / "demucs-extended"));
    CHECK(c.selected_model() == "balanced" && c.review().mode == 4);

    // A Balanced model that the app downloaded can go again.
    fs::remove(tmp / "model" / "demucs.ggml");
    CHECK(!c.balanced_installed());
    place(*find_demucs_model(EngineFamily::balanced));
    CHECK(!c.balanced_installed()); // the right size, but empty
    trust(tmp / "models" / "balanced" / "demucs.ggml");
    CHECK(c.balanced_installed() && c.model_removable("balanced") && c.remove_model("balanced").empty());
    CHECK(!c.balanced_installed() && !c.ensure_balanced_available().empty());

    // ---- import rejection: nonexistent file gives a specific reason ----------
    std::string err = c.import_local((tmp / "nope.wav").string(), false);
    CHECK(!err.empty()); // inaccessible specific reason
    CHECK(c.has_recording() == false);

    // ---- source with model root missing --------------------------------------
    AppController c2;
    c2.setup_catalog();
    AppPaths bad;
    bad.worker_path = "mm-worker";
    bad.model_root = (tmp / "missing").string();
    bad.cache_dir = tmp / "cache";
    bad.scratch_dir = tmp / "work";
    c2.set_paths(bad);
    std::string r2 = c2.ensure_balanced_available();
    CHECK(!r2.empty()); // model not found -> specific reason

    // ---- separation without a recording is refused ---------------------------
    AppController c3;
    c3.setup_catalog();
    c3.set_paths(p);
    c3.start_separation(); // no recording -> should refuse harmlessly
    CHECK(c3.separating() == false);

    // ---- export errors are specific ------------------------------------------
    AppController c4;
    c4.setup_catalog();
    c4.set_paths(p);
    std::string exErr = c4.export_stems(tmp.string());
    CHECK(!exErr.empty()); // no stems yet

    fs::remove_all(tmp, ec);
    return 0;
}