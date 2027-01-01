// sf_dispatch.h - Stem Fission dispatch (T064; worker.md Stem Fission).
#ifndef MM_JOBS_SF_DISPATCH_H
#define MM_JOBS_SF_DISPATCH_H

#include "Protocol/messages.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mm {

// Resolve which Stem Fission variant a catalog key binds to, enforcing the
// contract: only modes the model advertises (2/4) and zero shift; Small uses the
// medium profile and Large the highest. Nonzero shift, unadvertised mode or an
// unknown variant is rejected with no fallback.
struct SfBinding {
    bool ok = false;
    enum class Active { none, small, large } variant = Active::none;
    std::string quality_profile;  // "medium" | "highest"
    FailureCode reason = FailureCode::inference_failed;
};
SfBinding bind_stem_fission(const std::string& model_key, int mode,
                            std::uint64_t shift_frames);

// Ordered output labels for a Stem Fission separation of `mode`. Four-part:
//   Small -> drums,bass,other,vocals (the joint separator's own order)
//   Large -> vocals,drums,bass,other (+ residual "other" computed by caller)
// Two-part: vocals + accompaniment (drums+bass+other). Returns empty on unsupported.
std::vector<std::string> stem_fission_labels(bool is_large, int mode);

// Compute two-part "accompaniment" = drums+bass+other for the given 4-part sums.
float accompaniment_sample(float drums, float bass, float other);

// Compute Large's residual "other" from the aligned estimates:
//   other = input − (vocals + drums + bass)
float large_residual(float input_mix, float vocals, float drums, float bass);

} // namespace mm

#endif // MM_JOBS_SF_DISPATCH_H