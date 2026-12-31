// export_retry.cpp - export retry/revert (T038).
#include "Export/export_retry.h"

#include <filesystem>

namespace mm {

ExportRetryDecision decide_retry(const Export& export_,
                                 bool was_cancelled,
                                 bool conflict_or_failure,
                                 bool staging_discarded_ok) {
    ExportRetryDecision d;
    // A cancellation or failure before the exclusive rename prevents publication;
    // on conflict/failure the staging is discarded and we return to ready so the
    // user can choose another destination (data-model.md Export transitions).
    if (conflict_or_failure || was_cancelled) {
        d.action = ExportRetryDecision::Action::discard_staging_and_ready;
        d.message = conflict_or_failure ? "export failed; discarding staging"
                                        : "export cancelled; discarding staging";
        return d;
    }
    // Otherwise the same stem set may be re-exported in-session without new
    // inference (FR-008). The previous ready result is retained.
    d.action = ExportRetryDecision::Action::retry_same_set;
    d.message = "retry same set";
    (void)export_; (void)staging_discarded_ok;
    return d;
}

bool discard_staging(const std::filesystem::path& staging, std::string& err) {
    std::error_code ec;
    if (!std::filesystem::exists(staging, ec)) return true; // nothing to discard
    // Never remove a published folder; only a private staging dir.
    if (!std::filesystem::is_directory(staging, ec)) { err = "staging is not a directory"; return false; }
    // Symbolic link guard: refuse to remove through a link.
    if (std::filesystem::is_symlink(staging, ec)) { err = "staging is a symlink; refusing"; return false; }
    std::filesystem::remove_all(staging, ec);
    if (ec) { err = "failed to discard staging: " + ec.message(); return false; }
    return true;
}

} // namespace mm