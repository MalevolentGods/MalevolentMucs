// model_identity.h - model identity labeling + replace-preserve (T065; FR-017).
#ifndef MM_JOBS_MODEL_IDENTITY_H
#define MM_JOBS_MODEL_IDENTITY_H

#include "Jobs/stem_set.h"

#include <optional>
#include <string>

namespace mm {

// Decorate a StemSet with the producing model + revision (data-model.md Stem
// set). Enforces that a result is never relabeled or silently substituted.
StemSet label_model_identity(StemSet set, const std::string& model_key,
                             const std::string& revision);
// A holder that keeps the last complete set until a replacement SUCCEEDS or the
// user discards it (FR-017). `current` is exposed until replaced.
class ModelResultHolder {
public:
    // Set a new candidate; only adopts it if `set.complete()`.
    bool adopt_or_keep(StemSet candidate) {
        if (!candidate.complete()) return false; // keep previous
        current_ = std::move(candidate);
        return true;
    }
    void discard() { current_.reset(); }
    bool has_result() const { return current_.has_value(); }
    const StemSet& result() const { return *current_; }

private:
    std::optional<StemSet> current_;
};

} // namespace mm

#endif // MM_JOBS_MODEL_IDENTITY_H