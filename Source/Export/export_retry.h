// export_retry.h - export retry/revert (T038; data-model.md Export transitions).
#ifndef MM_EXPORT_EXPORT_RETRY_H
#define MM_EXPORT_EXPORT_RETRY_H

#include "Export/export.h"

#include <filesystem>
#include <string>

namespace mm {

// Retry decision for an export that failed, was cancelled, or hit a conflict:
//   - same-session re-export uses the SAME retained stem set (no new inference)
//   - on conflict/failure/earlier cancellation, discard the staging folder and
//     return to ready so the user can pick a new destination.
struct ExportRetryDecision {
    enum class Action { retry_same_set, discard_staging_and_ready } action =
        Action::discard_staging_and_ready;
    std::string message;
};

// Given the export state and outcome, returns the retry policy.
ExportRetryDecision decide_retry(const Export& export_,
                                 bool was_cancelled,
                                 bool conflict_or_failure,
                                 bool staging_discarded_ok);

// Discard a staging folder (private sibling dir) if it exists and is safe to
// remove; leaves a published folder untouched. Returns false on error.
bool discard_staging(const std::filesystem::path& staging,
                     std::string& err);

} // namespace mm

#endif // MM_EXPORT_EXPORT_RETRY_H