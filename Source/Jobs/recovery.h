// recovery.h - crash recovery journal + on-launch cleanup (T037;
// data-model.md Session; FR-008).
//
// A crash journal records ONLY owned temporary handles and job ids. On next
// launch, abandoned staging is removed after checking ownership, live locks and
// path containment; never follows links and never removes a published folder.
// Installed models and user exports are preserved.
#ifndef MM_JOBS_RECOVERY_H
#define MM_JOBS_RECOVERY_H

#include <filesystem>
#include <string>

namespace mm {

struct RecoveryPaths {
    std::filesystem::path journal;     // crash journal file (per app data dir)
    std::filesystem::path scratch_root;// root under which owned temp dirs live
};

// Options for safe cleanup.
struct CleanupOptions {
    bool check_live_locks = true;
    bool require_path_containment = true; // never remove outside scratch_root
    bool never_follow_links = true;
};

// Records one owned temporary handle + job id in the journal (append). Returns
// false on I/O error (best-effort; a crash journal must not block core work).
bool journal_record(const RecoveryPaths& paths, const std::string& job_id,
                    const std::filesystem::path& owned_handle);

// Removes the journal entry for a completed/cancelled job (single line).
bool journal_clear(const RecoveryPaths& paths, const std::string& job_id);

// On next launch: remove all abandoned staging handles recorded in the journal
// that are still owned (not live-locked) and safely contained under
// scratch_root. Preserves published folders, models and exports. Returns the
// number of handles removed.
int recover_abandoned_staging(const RecoveryPaths& paths,
                              const CleanupOptions& opts);

// True if `p` is contained inside `root` (path-containment guard).
bool is_contained(const std::filesystem::path& root, const std::filesystem::path& p);

} // namespace mm

#endif // MM_JOBS_RECOVERY_H