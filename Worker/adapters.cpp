// adapters.cpp - per-engine adapter dispatch.
//
// The real demucs/stem-fission engines link only when their vendored deps are
// enabled (cmake/deps/lock.json). In the always-buildable configuration these
// calls report MODEL_INVALID / inference-not-available. The adapter interface,
// mode validation and residual/label math below are engine-independent and are
// always compiled so the protocol contract can be exercised headlessly.
#include "Worker/adapters.h"

#include "Worker/demucs_adapter.h"

#include <algorithm>
#include <stdexcept>

namespace mm {
namespace {

// Validate that the requested mode is one a given family advertises.
// (data-model.md label set; worker.md Stem Fission dispatch.)
bool mode_advertised(EngineFamily f, int mode) {    switch (f) {
        case EngineFamily::balanced:            return mode == 2 || mode == 4;
        case EngineFamily::stem_fission_small:  return mode == 2 || mode == 4;
        case EngineFamily::stem_fission_large:  return mode == 2 || mode == 4;
    }
    return false;
}

} // namespace

bool engine_family_from_key(const std::string& model_key, EngineFamily& out) {
    if (model_key == "balanced")                 { out = EngineFamily::balanced; return true; }
    if (model_key == "stem-fission-v1-small")   { out = EngineFamily::stem_fission_small; return true; }
    if (model_key == "stem-fission-v1-large")   { out = EngineFamily::stem_fission_large; return true; }
    return false;
}

bool run_engine(const EngineRequest& req, const ProgressCb& progress,
                StemMap& stems, FailureCode& reason, ComputeDevice& used) {
    used = ComputeDevice::cpu;
    // Mode must be advertised by the selected model (never invented).
    if (!mode_advertised(req.family, req.mode)) {
        reason = FailureCode::bad_request;
        return false;
    }
    // shift_frames policy: HTDemucs allows 0..22050; Stem Fission requires 0.
    if (req.family == EngineFamily::stem_fission_small ||
        req.family == EngineFamily::stem_fission_large) {
        if (req.shift_frames != 0) { reason = FailureCode::bad_request; return false; }
    } else if (req.shift_frames > 22050) { reason = FailureCode::bad_request; return false; }

    if (req.frames == 0 || req.rate == 0) { reason = FailureCode::input_invalid; return false; }

    // Emit a load progress tick (contracts/worker.md: progress within load).
    if (progress) progress("load", 0, 1);

    // Dispatch to the Balanced engine adapter (T016). The Stem Fission adapter
    // (T062) is added here once its vendored weights/adapter are available.
    if (req.family == EngineFamily::balanced)
        return run_balanced(req, progress, stems, reason, used);

    reason = FailureCode::model_invalid; // engine family not linked/available
    return false;
}

} // namespace mm