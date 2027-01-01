// adapters.h - per-engine native separation adapters.
//
// Each adapter takes a headerless little-endian interleaved stereo float32
// input file, writes per-part output files (same encoding) to an output dir,
// and reports progress on a finalized-frame basis. The engine implementations
// are gated on vendored dependencies (see cmake/deps/lock.json); the header
// and stubs exist so the worker shell and its headless contract tests can be
// built and exercised without the inference engines present.
#ifndef MM_WORKER_ADAPTERS_H
#define MM_WORKER_ADAPTERS_H

#include "Protocol/messages.h"

#include <cstdint>
#include <functional>
#include <string>

namespace mm {

struct EngineRequest {
    EngineFamily family;
    std::string input_path;       // basename in working dir (headerless f32)
    std::uint64_t frames = 0;
    std::uint64_t rate = 0;
    int mode = 4;                 // must be an advertised mode
    int threads = 1; // on the CPU, Balanced splits this many windows at the same time
    std::uint64_t shift_frames = 0;
    std::string output_dir;       // private working directory for outputs
    std::string model_root;       // read-only verified model root
    ComputeDevice device = ComputeDevice::cpu; // requested; see run_engine
};

// Progress callback: (stage, doneFrames, totalFrames). Returns true to continue,
// false to request cancellation. An empty stage only checks for cancellation.
using ProgressCb = std::function<bool(const std::string& stage, std::uint64_t done, std::uint64_t total)>;

// Performs separation. On success fills `stems` with ordered label->basename
// (output filename inside output_dir) and returns true. On failure returns false
// and reason is populated with a safe FailureCode. `used` reports the device: an
// engine that cannot use the GPU, or loses it midway, continues on the CPU.
bool run_engine(const EngineRequest& req, const ProgressCb& progress,
                StemMap& stems, FailureCode& reason, ComputeDevice& used);

// Map a catalog model key (e.g. "balanced", "demucs-fast") to an EngineFamily. Returns false
// for unknown keys (worker.md: resolve only catalog-approved keys).
bool engine_family_from_key(const std::string& model_key, EngineFamily& out);

} // namespace mm

#endif // MM_WORKER_ADAPTERS_H