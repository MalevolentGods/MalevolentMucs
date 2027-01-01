// recovery_test.cpp - US2 recovery (T036-T039; FR-007/008).
#include "Export/export_retry.h"
#include "Jobs/cancel.h"
#include "Jobs/recovery.h"
#include "Jobs/storage_check.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_recovery_test";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // ---- T039 storage preflight -------------------------------------------
    {
        bool known = false; std::uint64_t free = 0;
        // /tmp is a volume; need only 0 bytes => passes.
        CHECK(storage_preflight(wd, 0, known, free));
        CHECK(known);
        CHECK(free > 0);
    }
    StorageBudget b;
    b.source_download = 1000; b.decoded_float = 1000; b.model_streams = 1024;
    CHECK(!b.totals_overflow());
    b.source_download = UINT64_MAX; b.decoded_float = 1;
    CHECK(b.totals_overflow());

    // ---- T036 cancellation state machine ----------------------------------
    {
        bool cancel_sent = false;
        bool child_dead = false;
        bool terminated = false, cleaned = false;
        CancelController cc({[&](){ cancel_sent=true; return true; },
                             [&](){ return !child_dead; },
                             [&](){ terminated=true; child_dead=true; },
                             [&](){ cleaned=true; }});
        cc.set_grace_ms(50);
        cc.request();
        CHECK(cc.requested());
        // requesting -> awaiting (send succeeds, child alive)
        CHECK(!cc.pump(0));
        CHECK(cancel_sent);
        // child alive past grace => terminate on a subsequent pump
        CHECK(!cc.pump(100)); // awaiting -> terminating (> deadline)
        // termination + cleanup run on the terminating pass (may need one more)
        cc.pump(110);
        CHECK(terminated && cleaned);
        CHECK(cc.pump(150));
        CHECK(cc.phase() == CancelPhase::done);
    }

    // ---- T037 crash recovery journal --------------------------------------
    RecoveryPaths paths;
    paths.journal = wd / "journal.txt";
    paths.scratch_root = wd / "scratch";
    fs::create_directories(paths.scratch_root, ec);

    fs::path owned1 = paths.scratch_root / "job1";
    fs::path owned2 = paths.scratch_root / "job2";
    fs::create_directories(owned1, ec); fs::create_directories(owned2, ec);
    // A path OUTSIDE the scratch root must never be cleaned (containment).
    fs::path outside = wd / "outside";
    fs::create_directories(outside, ec);

    CHECK(journal_record(paths, "job1", owned1));
    CHECK(journal_record(paths, "job2", owned2));
    CHECK(journal_record(paths, "outside-job", outside));

    CHECK(is_contained(paths.scratch_root, owned1));
    CHECK(!is_contained(paths.scratch_root, outside));

    CleanupOptions opts;
    int removed = recover_abandoned_staging(paths, opts);
    CHECK(removed >= 2); // job1, job2 removed; outside-job blocked by containment
    CHECK(!fs::exists(owned1));
    CHECK(!fs::exists(owned2));
    CHECK(fs::exists(outside)); // untouched (containment + published guard)

    // --- symlink guard ---
    fs::path link = paths.scratch_root / "linkdir";
    fs::create_directory_symlink(outside, link, ec);
    CHECK(journal_record(paths, "linkjob", link));
    int removed2 = recover_abandoned_staging(paths, opts);
    CHECK(fs::exists(outside)); // link target not followed/removed
    (void)removed2;

    // ---- T038 export retry -------------------------------------------------
    Export ex;
    ex.state = ExportState::verifying;
    // conflict/failure => discard staging, return to ready (no new inference needed for retry)
    auto d = decide_retry(ex, /*cancelled*/false, /*conflict*/true, /*ok*/true);
    CHECK(d.action == ExportRetryDecision::Action::discard_staging_and_ready);
    // cancelled before rename => discard
    auto d2 = decide_retry(ex, /*cancelled*/true, /*conflict*/false, /*ok*/true);
    CHECK(d2.action == ExportRetryDecision::Action::discard_staging_and_ready);
    // success => same set can be re-exported without new inference
    auto d3 = decide_retry(ex, false, false, true);
    CHECK(d3.action == ExportRetryDecision::Action::retry_same_set);

    fs::remove_all(wd, ec);
    std::puts("recovery_test: OK");
    return 0;
}