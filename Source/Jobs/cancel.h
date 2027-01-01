// cancel.h - cancellation flow (T036; FR-007, worker.md Cancellation).
#ifndef MM_JOBS_CANCEL_H
#define MM_JOBS_CANCEL_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace mm {

enum class CancelPhase { idle, requesting, awaiting, terminating, done };

// Host-side cancellation controller. On cancel: acknowledge immediately (≤1 s
// per FR-007), send the cancel request, wait up to `grace_ms` for the worker to
// exit, then force-terminate the owned child tree and clean private scratch.
class CancelController {
public:
    // `send_cancel` writes the cancel request; `child_alive` reports whether the
    // worker process is still running; `terminate` force-kills the child tree;
    // `cleanup` removes private scratch. Returns the final phase.
    struct Hooks {
        std::function<bool()> send_cancel;
        std::function<bool()> child_alive;
        std::function<void()> terminate;
        std::function<void()> cleanup;
    };

    CancelController(Hooks h) : hooks_(std::move(h)) {}

    // Returns true if cancellation was requested.
    bool requested() const { return phase_ != CancelPhase::idle; }

    void request() {
        if (phase_ == CancelPhase::idle) {
            phase_ = CancelPhase::requesting;
            ack_latency_ns_ = 0; // ack recorded by caller
        }
    }

    // Poll: drive the state machine forward. Returns true when finished.
    bool pump(std::uint64_t elapsed_ms) {
        switch (phase_) {
            case CancelPhase::idle: return false;
            case CancelPhase::requesting:
                if (hooks_.send_cancel && !hooks_.send_cancel()) {
                    phase_ = CancelPhase::terminating; // couldn't send => force
                    break;
                }
                phase_ = CancelPhase::awaiting;
                deadline_ms_ = elapsed_ms + grace_ms_;
                break;
            case CancelPhase::awaiting:
                if (!hooks_.child_alive || !hooks_.child_alive()) { phase_ = CancelPhase::done; break; }
                if (elapsed_ms >= deadline_ms_) { phase_ = CancelPhase::terminating; break; }
                break;
            case CancelPhase::terminating:
                if (hooks_.terminate) hooks_.terminate();
                if (hooks_.cleanup) hooks_.cleanup();
                phase_ = CancelPhase::done;
                break;
            case CancelPhase::done: return true;
        }
        return phase_ == CancelPhase::done;
    }

    CancelPhase phase() const { return phase_; }

    void set_grace_ms(std::uint64_t g) { grace_ms_ = g; }

private:
    Hooks hooks_;
    CancelPhase phase_ = CancelPhase::idle;
    std::uint64_t grace_ms_ = 5000; // worker.md: 5s then terminate
    std::uint64_t deadline_ms_ = 0;
    std::uint64_t ack_latency_ns_ = 0;
};

} // namespace mm

#endif // MM_JOBS_CANCEL_H