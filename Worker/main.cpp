// main.cpp - mm-worker headless entry point (contracts/worker.md).
//
// Usage: mm-worker --protocol 1 --work DIR --model-root DIR
//   reads protocol v1 NDJSON over stdin, writes events to stdout, redacted
//   diagnostics to stderr. Audio moves only through files in `--work`.
//
// Lifecycle: on a validated `start`, emit `accepted`, run the engine in a
// background thread, forward `progress`, then exactly one terminal event
// (complete | failed | cancelled). A `cancel` or closed control pipe cancels.
#include "Protocol/diagnostics.h"
#include "Protocol/messages.h"
#include "Worker/adapters.h"
#include "Worker/transport.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace {
using namespace mm;

struct Options {
    int protocol = 1;
    std::filesystem::path work_dir;
    std::filesystem::path model_root;
};

bool parse_args(int argc, char** argv, Options& opt) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* {
            if (i + 1 >= argc) return nullptr;
            return argv[++i];
        };
        if (a == "--protocol") { auto v = next(); if (!v) return false; opt.protocol = std::atoi(v); }
        else if (a == "--work")   { auto v = next(); if (!v) return false; opt.work_dir = v; }
        else if (a == "--model-root") { auto v = next(); if (!v) return false; opt.model_root = v; }
        else return false; // unknown option -> reject
    }
    return opt.protocol == 1 && !opt.work_dir.empty() && !opt.model_root.empty();
}

bool input_file_exists(const Options& opt, const std::string& input) {
    std::error_code ec;
    auto p = opt.work_dir / input;
    return std::filesystem::is_regular_file(p, ec);
}
} // namespace

int main(int argc, char** argv) {
    using namespace mm;

#if defined(_WIN32)
    // Protocol lines end in a bare LF, and a crash must end the process instead
    // of opening a dialog that nobody sees.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif

    Options opt;
    if (!parse_args(argc, argv, opt)) { std::cerr << "usage: mm-worker --protocol 1 --work DIR --model-root DIR\n"; return 1; }

    std::error_code ec;
    if (!std::filesystem::exists(opt.work_dir, ec)) {
        std::cerr << "work dir missing\n";
        return 1;
    }

    std::cout << std::unitbuf;

    // Cancellation flag is shared with the run thread.
    std::atomic<bool> cancel_requested{false};
    std::thread run_thread;

    // The run thread state so we can wait on it at terminal.
    bool running = false;

    // The control loop and the run thread both emit events.
    std::mutex emit_mutex;
    auto emit = [&](const std::string& serialized) {
        std::lock_guard<std::mutex> lock(emit_mutex);
        write_event(std::cout, serialized);
    };

    // Terminate the background run thread cleanly (joins; never detaches).
    auto shutdown_thread = [&]() {
        if (running && run_thread.joinable()) run_thread.join();
        running = false;
    };

    NdjsonReader reader;
    reader.read(std::cin,
        [&](const std::string& line) {
            if (running && looks_like_cancel_request(line)) {
                // The run thread emits the single terminal event once it stops.
                cancel_requested.store(true);
                return;
            }
            if (running) {
                // Only cancel is allowed after start (worker.md Requests).
                std::cerr << mm::redact("ignoring message during active job") << "\n";
                return;
            }
            if (looks_like_start_request(line)) {
                ParsedStart req;
                try {
                    req = parse_start_request(line);
                } catch (const std::invalid_argument& e) {
                    emit(serialize_failed(FailedEvent{
                        kProtocolVersion, "failed", {"x"}, "load",
                        FailureCode::bad_request, false}));
                    std::cerr << mm::redact(std::string("bad request: ") + e.what()) << "\n";
                    return;
                }
                if (!input_file_exists(opt, req.input)) {
                    emit(serialize_failed(FailedEvent{
                        kProtocolVersion, "failed", req.job, "load",
                        FailureCode::input_invalid, false}));
                    return;
                }
                EngineFamily family;
                if (!engine_family_from_key(req.model, family)) {
                    emit(serialize_failed(FailedEvent{
                        kProtocolVersion, "failed", req.job, "load",
                        FailureCode::model_invalid, false}));
                    return;
                }

                cancel_requested.store(false);
                emit(serialize_accepted(AcceptedEvent{kProtocolVersion, "accepted", req.job}));

                // Capture request by value into the worker thread.
                EngineRequest ereq;
                ereq.family = family;
                ereq.input_path = req.input;
                ereq.frames = req.frames;
                ereq.rate = req.rate;
                ereq.mode = req.mode;
                ereq.threads = req.threads > 0 ? req.threads : 1;
                ereq.shift_frames = req.shift_frames;
                ereq.device = req.device;
                ereq.output_dir = opt.work_dir.string();
                ereq.model_root = opt.model_root.string();

                running = true;
                run_thread = std::thread([&, ereq, job = req.job]() mutable {
                    StemMap stems;
                    FailureCode code = FailureCode::inference_failed;
                    ComputeDevice used = ComputeDevice::cpu;
                    bool ok = run_engine(ereq,
                        [&](const std::string& stage, std::uint64_t done, std::uint64_t total) {
                            if (cancel_requested.load()) return false;
                            if (stage.empty()) return true; // cancellation check only
                            emit(serialize_progress(ProgressEvent{
                                kProtocolVersion, "progress", job, stage, done, total}));
                            return true;
                        },
                        stems, code, used);

                    if (cancel_requested.load()) {
                        emit(serialize_cancelled(CancelledEvent{kProtocolVersion, "cancelled", job}));
                        return;
                    }
                    if (!ok) {
                        emit(serialize_failed(FailedEvent{
                            kProtocolVersion, "failed", job, "separate", code, false}));
                        return;
                    }
                    emit(serialize_complete(CompleteEvent{
                        kProtocolVersion, "complete", job, ereq.frames, ereq.rate, 2, stems, used}));
                });
            } else if (looks_like_cancel_request(line)) {
                // Cancellation before any start is not meaningful.
                std::cerr << mm::redact("cancel before start") << "\n";
            } else {
                emit(serialize_failed(FailedEvent{
                    kProtocolVersion, "failed", {"u"}, "load",
                    FailureCode::bad_request, false}));
            }
        },
        [&](const std::string& err) {
            std::cerr << mm::redact("framing error: " + err) << "\n";
            cancel_requested.store(true);
        });

    // End of control stream == closed pipe == cancellation for an active job.
    if (running) {
        cancel_requested.store(true);
        shutdown_thread();
    } else if (run_thread.joinable()) {
        run_thread.join();
    }
    return 0;
}