// model_identity.cpp - model identity labeling (T065; FR-017).
#include "Jobs/model_identity.h"

namespace mm {

StemSet label_model_identity(StemSet set, const std::string& model_key,
                             const std::string& revision) {
    // Bind the producing model + revision; never relabels or silently swaps a
    // model (FR-017) — the caller is the only authority for what ran.
    set.model = model_key;
    set.revision = revision;
    return set;
}

} // namespace mm
