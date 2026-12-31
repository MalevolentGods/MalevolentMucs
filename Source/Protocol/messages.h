// messages.h - native separation worker protocol v1 message types.
//
// Mirrors contracts/worker.md: UTF-8 newline-delimited JSON over stdin/stdout,
// integer v, string type, matching opaque job, unsigned 64-bit counts as
// decimal strings. This header declares typed structs; serialization/validation
// lives in messages.cpp. Audio travels only through files, never in messages.
#ifndef MM_PROTOCOL_MESSAGES_H
#define MM_PROTOCOL_MESSAGES_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mm {

// Version we speak. (contracts/worker.md: "mm-worker --protocol 1")
inline constexpr int kProtocolVersion = 1;

// Maximum single NDJSON object size on the wire, including newline (64 KiB).
inline constexpr std::size_t kMaxLineBytes = 64 * 1024;

// Opaque application-generated job id referenced by the host and returned by
// the worker. No paths, URLs or media content ever travel in the protocol.
struct JobId {
    std::string id;
    bool operator==(const JobId& o) const { return id == o.id; }
};

enum class EngineFamily {
    balanced, demucs_fast, demucs_high_quality, demucs_extended,
    stem_fission_small, stem_fission_large
};

// Where the engine runs. Optional in both directions; absent means the CPU.
enum class ComputeDevice { cpu, gpu };
const char* compute_device_str(ComputeDevice d);

enum class MessageType { start, cancel, accepted, progress, complete, cancelled, failed };

// --- Requests (host -> worker) ---------------------------------------------
struct StartRequest {
    int v = kProtocolVersion;
    std::string type = "start";
    JobId job;
    std::string input;    // basename of headerless LE interleaved stereo f32
    std::uint64_t frames = 0;
    std::uint64_t rate = 0;
    std::string model;    // catalog key e.g. "balanced" / "stem-fission-v1-small"
    std::string revision; // verified installed model revision
    int mode = 4;         // model-advertised mode (2, 4 or, for Extended, 6)
    int threads = 1;      // positive bounded thread budget
    std::uint64_t shiftFrames = 0; // engine-specific shift (0-22050 for HTDemucs)
};

struct CancelRequest {
    int v = kProtocolVersion;
    std::string type = "cancel";
    JobId job;
};

// --- Events (worker -> host) ------------------------------------------------
struct AcceptedEvent { int v; std::string type = "accepted"; JobId job; };

struct ProgressEvent {
    int v; std::string type = "progress"; JobId job;
    std::string stage;      // "load" | "separate" | "finalize"
    std::uint64_t done = 0; // monotone within stage; finalized frames for separate
    std::uint64_t total = 0;
};

struct StemMap {
    // ordered label -> basename of written f32 file
    std::vector<std::pair<std::string, std::string>> labels;
};

struct CompleteEvent {
    int v; std::string type = "complete"; JobId job;
    std::uint64_t frames = 0;
    std::uint64_t rate = 0;
    int channels = 2;
    StemMap stems;
    std::optional<ComputeDevice> device; // what the engine actually used
};

// Exactly one terminal event allowed (complete | cancelled | failed).
enum class FailureCode {
    bad_request, model_invalid, input_invalid, resource_limit, io_error, inference_failed
};

struct FailedEvent {
    int v; std::string type = "failed"; JobId job;
    std::string stage;
    FailureCode code = FailureCode::inference_failed;
    bool retryable = false;
};

struct CancelledEvent { int v; std::string type = "cancelled"; JobId job; };

// --- Serialization (worker -> host). Returns a single newline-terminated line. --
std::string serialize_accepted(const AcceptedEvent&);
std::string serialize_progress(const ProgressEvent&);
std::string serialize_complete(const CompleteEvent&);
std::string serialize_cancelled(const CancelledEvent&);
const char* failure_code_str(FailureCode c);
std::string serialize_failed(const FailedEvent&);

// --- Wire validation (transport + host): strict v1 parsing helpers. ----------
// Throw std::invalid_argument on an unparseable/oversized/illegal object.
void validate_line_length(const std::string& line);
bool looks_like_start_request(const std::string& line); // true if contains start marker
bool looks_like_cancel_request(const std::string& line);
std::uint64_t parse_decimal_u64(const std::string& s, const char* what);

// Parse a protocol v1 start request into typed fields (contracts/worker.md
// Requests). Throws std::invalid_argument on missing/malformed fields, an
// unsupported version, escape paths/links, invalid lengths or duplicate keys.
// Only catalog-approved model keys are accepted.
struct ParsedStart {
    JobId job;
    std::string input;
    std::uint64_t frames = 0;
    std::uint64_t rate = 0;
    std::string model;
    std::string revision;
    int mode = 4;
    int threads = 1;
    std::uint64_t shift_frames = 0;
    ComputeDevice device = ComputeDevice::cpu;
};
ParsedStart parse_start_request(const std::string& line);

// Parse one worker event line (accepted|progress|complete|cancelled|failed).
// The host client uses this to drive separation orchestration (T029).
struct WorkerEvent {
    enum class Kind { accepted, progress, complete, cancelled, failed, unknown } kind = Kind::unknown;
    JobId job;
    std::optional<ProgressEvent> progress;
    std::optional<CompleteEvent> complete;
    std::optional<FailedEvent> failed;
};
WorkerEvent parse_worker_event(const std::string& line);

} // namespace mm

#endif // MM_PROTOCOL_MESSAGES_H