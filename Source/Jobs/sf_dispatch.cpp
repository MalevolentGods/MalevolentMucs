// sf_dispatch.cpp - Stem Fission dispatch (T064).
#include "Jobs/sf_dispatch.h"

namespace mm {

SfBinding bind_stem_fission(const std::string& model_key, int mode,
                            std::uint64_t shift_frames) {
    SfBinding b;
    // Contract: both variants are 2/4, zero shift, rebound profiles.
    if (mode != 2 && mode != 4) { b.reason = FailureCode::bad_request; return b; }
    if (shift_frames != 0) { b.reason = FailureCode::bad_request; return b; }

    if (model_key == "stem-fission-v1-small") {
        b.ok = true; b.variant = SfBinding::Active::small; b.quality_profile = "medium";
        return b;
    }
    if (model_key == "stem-fission-v1-large") {
        b.ok = true; b.variant = SfBinding::Active::large; b.quality_profile = "highest";
        return b;
    }
    b.reason = FailureCode::model_invalid; // unapproved variant, no fallback
    return b;
}

std::vector<std::string> stem_fission_labels(bool is_large, int mode) {
    if (mode == 2) return {"vocals", "accompaniment"};
    if (mode == 4) {
        if (is_large) return {"vocals", "drums", "bass", "other"};
        return {"drums", "bass", "other", "vocals"}; // Small joint order
    }
    return {};
}

float accompaniment_sample(float drums, float bass, float other) {
    return drums + bass + other;
}

float large_residual(float input_mix, float vocals, float drums, float bass) {
    // Worker.md: Large computes "other" as the residual on the common timeline.
    return input_mix - (vocals + drums + bass);
}

} // namespace mm