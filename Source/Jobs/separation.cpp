// separation.cpp - host-side separation orchestration (T029).
//
// Implementation notes:
//  - A child mm-worker process is spawned with a private working directory and
//    pipes for its stdin/stdout (protocol JSON) + stderr (diagnostics).
//  - The start request is serialized and written; events are read line by line
//    via parse_worker_event; progress is forwarded.
//  - On "complete", every declared stem file is verified present in work_dir
//    before building an immutable StemSet (never expose partial sets).
//  - Cancellation writes a cancel request; if it does not terminate within a
//    bounded grace, the child tree is terminated and reaped.
//
// POSIX implementation (macOS, Linux). A Windows port (CreateProcess + named
// pipes) is a follow-on; the orchstration state machine above is shared.
#include "Jobs/separation.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

#if defined(_WIN32)
#error "separation.cpp POSIX implementation requires a POSIX host; add Windows port"
#endif
#include <csignal>
#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>

namespace mm {
namespace {

// Simple line reader abstraction over an fd (child stdout). Buffers until '\n'.
class FdLineReader {
public:
    explicit FdLineReader(int fd) : fd_(fd) {}
    // Returns a complete line (without '\n') or std::nullopt on EOF/error.
    std::optional<std::string> next_line() {
        while (true) {
            if (!pending_.empty()) {
                auto nl = pending_.find('\n');
                if (nl != std::string::npos) {
                    std::string line = pending_.substr(0, nl);
                    pending_.erase(0, nl + 1);
                    return line;
                }
            }
            char buf[65536];
            ssize_t n = ::read(fd_, buf, sizeof buf);
            if (n <= 0) {
                // Remaining buffered partial line is treated as a failure
                // (premature EOF), matching worker.md.
                if (!pending_.empty()) return std::string();
                return std::nullopt;
            }
            pending_.append(buf, static_cast<std::size_t>(n));
        }
    }

private:
    int fd_ = -1;
    std::string pending_;
};

std::string serialize_start(const SeparationRequest& req) {
    std::ostringstream o;
    o << "{\"v\":1,\"type\":\"start\",\"job\":" << '"' << req.job_id << '"'
      << ",\"input\":" << '"' << req.input << '"'
      << ",\"frames\":\"" << req.frames << '"'
      << ",\"rate\":\"" << req.rate << '"'
      << ",\"model\":" << '"' << req.model_key << '"'
      << ",\"revision\":" << '"' << req.revision << '"'
      << ",\"mode\":" << req.mode
      << ",\"threads\":" << req.threads
      << ",\"shiftFrames\":\"" << req.shift_frames << "\"}\n";
    return o.str();
}

} // namespace

SeparationResult run_separation(const SeparationRequest& req,
                                const SeparationCallbacks& on_progress,
                                const std::function<bool()>& is_cancelled) {
    SeparationResult result;
    result.status = SeparationStatus::launch_failed;

    // ---- Spawn the worker with piped stdin/stdout + inherited stderr. --------
    int in_pipe[2] = {-1, -1};  // host->child stdin
    int out_pipe[2] = {-1, -1}; // child->host stdout
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0) {
        result.message = "pipe() failed";
        return result;
    }

    ::pid_t pid = ::fork();
    if (pid < 0) {
        result.message = "fork() failed";
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        return result;
    }

    if (pid == 0) {
        // ---- child ----
        ::dup2(in_pipe[0], 0);   // read start from host
        ::dup2(out_pipe[1], 1);  // write events to host
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        const char* model = req.model_root.c_str();
        ::execl(req.worker_path.c_str(), req.worker_path.c_str(),
                "--protocol", "1",
                "--work", req.work_dir.c_str(),
                "--model-root", model,
                static_cast<char*>(nullptr));
        // execl failure:
        std::cerr << "[mm-worker] exec failed\n";
        std::_Exit(127);
    }

    // ---- parent ----
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    int worker_stdin = in_pipe[1];
    int worker_stdout = out_pipe[0];

    FdLineReader reader(worker_stdout);
    result.status = SeparationStatus::running;

    // Write the start request; the worker requires it as its first message.
    {
        std::string start = serialize_start(req);
        ssize_t w = ::write(worker_stdin, start.data(), start.size());
        if (w != static_cast<ssize_t>(start.size())) {
            result.message = "failed to write start request";
            ::close(worker_stdin); ::close(worker_stdout);
            ::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0);
            result.status = SeparationStatus::launch_failed;
            return result;
        }
    }

    // Track whether we already sent a cancel.
    bool sent_cancel = false;

    while (true) {
        if (is_cancelled && is_cancelled() && !sent_cancel) {
            std::string cancel = "{\"v\":1,\"type\":\"cancel\",\"job\":\""
                                 + req.job_id + "\"}\n";
            ::write(worker_stdin, cancel.data(), cancel.size());
            sent_cancel = true;
        }

        auto line = reader.next_line();
        if (!line.has_value()) {
            // EOF on stdout == worker closed control stream == done/exited.
            break;
        }
        if (line->empty()) { // premature EOF on unterminated partial line
            result.message = "worker closed control stream mid-frame";
            result.code = FailureCode::inference_failed;
            break;
        }

        WorkerEvent ev;
        try {
            ev = parse_worker_event(*line);
        } catch (const std::invalid_argument&) {
            continue; // skip unparseable diagnostic line
        }

        switch (ev.kind) {
            case WorkerEvent::Kind::accepted:
            case WorkerEvent::Kind::unknown:
                break;
            case WorkerEvent::Kind::progress:
                if (on_progress && ev.progress)
                    on_progress(ev.progress->stage, ev.progress->done, ev.progress->total);
                break;
            case WorkerEvent::Kind::cancelled:
                result.status = SeparationStatus::cancelled;
                result.message = "cancelled";
                // fall through to terminate
                goto done;
            case WorkerEvent::Kind::failed:
                result.status = SeparationStatus::failed;
                result.code = ev.failed ? ev.failed->code : FailureCode::inference_failed;
                result.message = ev.failed ? ev.failed->stage : "separation failed";
                goto done;
            case WorkerEvent::Kind::complete: {
                if (!ev.complete) { result.message = "malformed complete"; break; }
                // Validate the return set before exposing (FR-012).
                std::filesystem::path wd(req.work_dir);
                StemSet set;
                set.job_id = req.job_id;
                set.model = req.model_key;
                set.revision = req.revision;
                set.common_start = 0;
                set.model_rate = ev.complete->rate;
                set.count = static_cast<int>(ev.complete->stems.labels.size());
                set.layout = "stereo";
                bool all_present = true;
                for (auto& lb : ev.complete->stems.labels) {
                    std::filesystem::path f = wd / lb.second;
                    if (!std::filesystem::is_regular_file(f)) { all_present = false; break; }
                    set.label_to_file.push_back(lb);
                }
                if (!all_present || !set.complete()) {
                    result.status = SeparationStatus::failed;
                    result.code = FailureCode::input_invalid;
                    result.message = "invalid stem set returned";
                    goto done;
                }
                set.immutable_after_validation = true;
                result.status = SeparationStatus::complete;
                result.stems = set;
                goto done;
            }
        }
    }

done:
    // Send cancel if we ended while running without a terminal event but the
    // job didn't finish, then reap the child.
    if (result.status == SeparationStatus::running) {
        result.status = SeparationStatus::cancelled;
        result.message = "worker exited without terminal event";
    }
    {
        const std::string cancel = "{\"v\":1,\"type\":\"cancel\",\"job\":\""
                                   + req.job_id + "\"}\n";
        ::write(worker_stdin, cancel.data(), cancel.size());
    }
    ::close(worker_stdin);
    ::close(worker_stdout);

    // Graceful reap: bounded wait, then SIGKILL if still alive.
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
    int status = 0;
    while (::waitpid(pid, &status, WNOHANG) == 0) {
        if (std::chrono::steady_clock::now() > deadline) {
            ::kill(pid, SIGKILL);
            ::waitpid(pid, &status, 0);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return result;
}

} // namespace mm