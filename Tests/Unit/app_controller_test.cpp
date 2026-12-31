// app_controller_test.cpp - offline-capable desktop workflow controller.
//
// Non-UI tests of the AppController: catalog build, setup/model availability,
// offline Balanced install, import rejection paths (no media), and export error
// handling without requiring a completed separation. Separation and FFmpeg
// decode are exercised by the integration/unit suites; here we assert the
// orchestration invariants that keep the UI honest.
#include "App/app_controller.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    // ---- windows split at once: memory, then cores, then eight --------------
    constexpr std::uint64_t GiB = 1ull << 30;
    CHECK(AppController::windows_at_once(8 * GiB, 16) == 2);
    CHECK(AppController::windows_at_once(16 * GiB, 4) == 2);
    CHECK(AppController::windows_at_once(64 * GiB, 16) == 8);
    CHECK(AppController::windows_at_once(256 * GiB, 64) == 8);
    CHECK(AppController::windows_at_once(0, 0) == 1);

    // ---- catalog + setup model ---------------------------------------------
    AppController c;
    c.setup_catalog();
    CHECK(c.catalog().size() >= 3); // balanced + 2 stem fission
    CHECK(c.balanced_installed() == false);

    auto sm = c.setup_model();
    CHECK(!sm.models.empty());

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
    std::string reason = c.ensure_balanced_available();
    CHECK(reason.empty());
    CHECK(c.balanced_installed() == true);
    std::string install = c.install_balanced();
    CHECK(install.empty());

    auto sm2 = c.setup_model();
    CHECK(sm2.models[0].installed == true);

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