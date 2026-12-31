// separation.h - host-side separation orchestration (T029, spec FR-007).
//
// Spawns mm-worker as a child process with a private working directory, sends
// the protocol-v1 start request, forwards progress, and on completion validates
// the returned stem set before exposing it. One active separation at a time;
// cancellation asks the worker to cancel and reaps the child cleanly.
#ifndef MM_JOBS_SEPARATION_H
#define MM_JOBS_SEPARATION_H

#include "Jobs/stem_set.h"
#include "Protocol/messages.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace mm {

enum class SeparationStatus { running, complete, failed, cancelled, launch_failed };

struct SeparationRequest {
    std::string worker_path;       // path to mm-worker executable, or an interpreter
    std::vector<std::string> worker_args; // before the protocol options, e.g. a script
    std::string work_dir;          // private scratch dir (host-owned)
    std::string model_root;        // read-only verified model root

    // Start fields (protocol v1). Input must be a basename already staged in
    // work_dir as headerless LE interleaved stereo f32.
    std::string job_id;
    std::string input;
    std::uint64_t frames = 0;
    std::uint64_t rate = 0;
    std::string model_key;
    std::string revision;
    int mode = 4;
    int threads = 1;
    std::uint64_t shift_frames = 0;
    ComputeDevice device = ComputeDevice::cpu; // the engine falls back to the CPU
};

struct SeparationResult {
    SeparationStatus status = SeparationStatus::failed;
    // Filled when complete + validated.
    std::optional<StemSet> stems;
    std::optional<ComputeDevice> device; // what the engine used, if it said so
    FailureCode code = FailureCode::inference_failed;
    std::string message;
};

using SeparationCallbacks = std::function<void(
    const std::string& stage, std::uint64_t done, std::uint64_t total)>;

// Runs one separation to completion (blocks until termination). on_progress is
// invoked on each progress event. is_cancelled (if provided) is polled between
// progress events and during validation to request cancellation.
SeparationResult run_separation(const SeparationRequest& req,
                                const SeparationCallbacks& on_progress,
                                const std::function<bool()>& is_cancelled);

} // namespace mm

#endif // MM_JOBS_SEPARATION_H