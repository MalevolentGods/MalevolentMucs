// demucs_adapter.h - native adapter for every Demucs model (T016).
//
// Interfaces with demucs.cpp (vendored, MIT code) implemented in demucs_adapter.cpp.
// When the engine is not compiled (no MM_HAVE_DEMUCS) a stub reports a safe,
// non-retryable MODEL_INVALID failure so the worker contract remains exercisable
// headlessly without model weights.
#ifndef MM_WORKER_DEMUCS_ADAPTER_H
#define MM_WORKER_DEMUCS_ADAPTER_H

#include "Models/demucs_models.h"
#include "Protocol/messages.h"
#include "Worker/adapters.h"

#include <cstdint>
#include <string>

namespace mm {

// Separates a headerless LE interleaved stereo float32 file with `spec`, whose
// files are read from req.model_root.
//   out maps ordered label -> basename created in req.output_dir.
bool run_demucs(const DemucsModel& spec, const EngineRequest& req, const ProgressCb& progress,
                StemMap& out, FailureCode& reason, ComputeDevice& used);

} // namespace mm

#endif // MM_WORKER_DEMUCS_ADAPTER_H