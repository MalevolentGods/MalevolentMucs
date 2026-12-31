// demucs_adapter.h - Balanced (HTDemucs 4-source) native adapter (T016).
//
// Interfaces with demucs.cpp (vendored, MIT code) implemented in demucs_adapter.cpp.
// When the engine is not compiled (no MM_HAVE_DEMUCS) a stub reports a safe,
// non-retryable MODEL_INVALID failure so the worker contract remains exercisable
// headlessly without model weights.
#ifndef MM_WORKER_DEMUCS_ADAPTER_H
#define MM_WORKER_DEMUCS_ADAPTER_H

#include "Protocol/messages.h"
#include "Worker/adapters.h"

#include <cstdint>
#include <string>

namespace mm {

// Runs Balanced separation on a headerless LE interleaved stereo float32 file.
//   out maps ordered label -> basename created in req.output_dir.
bool run_balanced(const EngineRequest& req, const ProgressCb& progress,
                  StemMap& out, FailureCode& reason, ComputeDevice& used);

} // namespace mm

#endif // MM_WORKER_DEMUCS_ADAPTER_H