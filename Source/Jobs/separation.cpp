// separation.cpp - host-side separation orchestration (T029).
//
// Implementation notes:
//  - A child mm-worker process is spawned with a private working directory and
//    pipes for its stdin/stdout (protocol JSON); stderr is inherited.
//  - The start request is serialized and written; events are read line by line
//    via parse_worker_event; progress is forwarded.
//  - On "complete", every declared stem file is verified present in work_dir
//    before building an immutable StemSet (never expose partial sets).
//  - Cancellation writes a cancel request; if it does not terminate within a
//    bounded grace, the child is terminated and reaped.
//
// POSIX implementation (macOS, Linux). A Windows port (CreateProcess + named
// pipes) is a follow-on; the orchstration state machine above is shared.
#include "Jobs/separation.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#error "separation.cpp POSIX implementation requires a POSIX host; add Windows port"
#endif
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

namespace mm {
namespace {

// Line reader over the child's stdout. Waits are bounded so the caller can poll
// for cancellation while the worker is busy and silent.
class FdLineReader {
public:
    enum class Status { line, timeout, eof };
    explicit FdLineReader(int fd) : fd_(fd) {}

    Status next_line(std::string& line, int timeout_ms) {
        while (true) {
            auto nl = pending_.find('\n');
            if (nl != std::string::npos) {
                line = pending_.substr(0, nl);
                pending_.erase(0, nl + 1);
                return Status::line;
            }
            pollfd p{fd_, POLLIN, 0};
            int ready = ::poll(&p, 1, timeout_ms);
            if (ready == 0) return Status::timeout;
            if (ready < 0) {
                if (errno == EINTR) continue;
                return Status::eof;
            }
            char buf[65536];
            ssize_t n = ::read(fd_, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return Status::eof;
            pending_.append(buf, static_cast<std::size_t>(n));
        }
    }

private:
    int fd_ = -1;
    std::string pending_;
};

// Writes to a worker that has already exited must fail with EPIPE. The default
// SIGPIPE action would kill the whole app instead.
void disable_sigpipe(int fd) {
#if defined(F_SETNOSIGPIPE)
    ::fcntl(fd, F_SETNOSIGPIPE, 1);
#else
    (void)fd;
    std::signal(SIGPIPE, SIG_IGN);
#endif
}

bool write_all(int fd, const std::string& data) {
    std::size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

void close_fd(int& fd) {
    if (fd >= 0) ::close(fd);
    fd = -1;
}

void close_pipe(int (&p)[2]) { close_fd(p[0]); close_fd(p[1]); }

bool open_pipe(int (&p)[2]) {
    if (::pipe(p) != 0) return false;
    ::fcntl(p[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(p[1], F_SETFD, FD_CLOEXEC);
    return true;
}

// Waits up to `grace` for the child to exit, then kills and reaps it.
void reap_child(::pid_t pid, std::chrono::milliseconds grace) {
    const auto deadline = std::chrono::steady_clock::now() + grace;
    int status = 0;
    while (true) {
        ::pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR)) return;
        if (std::chrono::steady_clock::now() > deadline) {
            ::kill(pid, SIGKILL);
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

constexpr int kPollMs = 100;
constexpr std::chrono::milliseconds kCancelGrace{5000}; // contracts/worker.md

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
      << ",\"shiftFrames\":\"" << req.shift_frames << '"'
      << ",\"device\":\"" << compute_device_str(req.device) << "\"}\n";
    return o.str();
}

} // namespace

SeparationResult run_separation(const SeparationRequest& req,
                                const SeparationCallbacks& on_progress,
                                const std::function<bool()>& is_cancelled) {
    SeparationResult result;
    result.status = SeparationStatus::launch_failed;

    // ---- Spawn the worker with piped stdin/stdout + inherited stderr. --------
    int in_pipe[2] = {-1, -1};   // host->child stdin
    int out_pipe[2] = {-1, -1};  // child->host stdout
    int exec_pipe[2] = {-1, -1}; // child->host errno when exec fails
    if (!open_pipe(in_pipe) || !open_pipe(out_pipe) || !open_pipe(exec_pipe)) {
        close_pipe(in_pipe); close_pipe(out_pipe); close_pipe(exec_pipe);
        result.message = "The separation engine could not be started (no pipes available).";
        return result;
    }

    std::vector<std::string> args{req.worker_path};
    args.insert(args.end(), req.worker_args.begin(), req.worker_args.end());
    args.insert(args.end(), {"--protocol", "1", "--work", req.work_dir, "--model-root", req.model_root});
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    ::pid_t pid = ::fork();
    if (pid < 0) {
        close_pipe(in_pipe); close_pipe(out_pipe); close_pipe(exec_pipe);
        result.message = "The separation engine could not be started.";
        return result;
    }

    if (pid == 0) {
        // ---- child ---- async-signal-safe calls only.
        ::dup2(in_pipe[0], 0);
        ::dup2(out_pipe[1], 1);
        ::execv(argv[0], argv.data());
        int err = errno;
        (void)!::write(exec_pipe[1], &err, sizeof err);
        ::_exit(127);
    }

    // ---- parent ----
    close_fd(in_pipe[0]);
    close_fd(out_pipe[1]);
    close_fd(exec_pipe[1]);
    disable_sigpipe(in_pipe[1]);

    // The exec pipe closes on a successful exec; otherwise it carries errno.
    int exec_errno = 0;
    ssize_t got;
    do { got = ::read(exec_pipe[0], &exec_errno, sizeof exec_errno); }
    while (got < 0 && errno == EINTR);
    close_fd(exec_pipe[0]);
    if (got > 0) {
        close_pipe(in_pipe); close_pipe(out_pipe);
        reap_child(pid, kCancelGrace);
        result.message = "The separation engine (mm-worker) could not be started: "
                       + std::string(std::strerror(exec_errno)) + ".";
        return result;
    }

    FdLineReader reader(out_pipe[0]);
    result.status = SeparationStatus::running;

    // A failed write means the worker already exited; the read loop below sees
    // EOF and reports it.
    write_all(in_pipe[1], serialize_start(req));

    const std::string cancel_line =
        "{\"v\":1,\"type\":\"cancel\",\"job\":\"" + req.job_id + "\"}\n";
    bool sent_cancel = false;
    std::chrono::steady_clock::time_point cancel_deadline{};

    while (result.status == SeparationStatus::running) {
        if (!sent_cancel && is_cancelled && is_cancelled()) {
            write_all(in_pipe[1], cancel_line);
            sent_cancel = true;
            cancel_deadline = std::chrono::steady_clock::now() + kCancelGrace;
        }
        if (sent_cancel && std::chrono::steady_clock::now() > cancel_deadline) break;

        std::string line;
        auto st = reader.next_line(line, kPollMs);
        if (st == FdLineReader::Status::timeout) continue;
        if (st == FdLineReader::Status::eof) break;

        WorkerEvent ev;
        try {
            ev = parse_worker_event(line);
        } catch (const std::invalid_argument&) {
            continue; // engine library chatter, not a protocol event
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
                break;
            case WorkerEvent::Kind::failed:
                result.status = SeparationStatus::failed;
                result.code = ev.failed ? ev.failed->code : FailureCode::inference_failed;
                result.message = std::string("Separation failed (")
                               + failure_code_str(result.code) + ").";
                break;
            case WorkerEvent::Kind::complete: {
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
                const std::uint64_t expected_bytes = req.frames * 2 * sizeof(float);
                bool valid = true;
                for (auto& lb : ev.complete->stems.labels) {
                    std::error_code ec;
                    std::filesystem::path f = wd / lb.second;
                    if (!std::filesystem::is_regular_file(f, ec) ||
                        std::filesystem::file_size(f, ec) != expected_bytes) {
                        valid = false;
                        break;
                    }
                    set.label_to_file.push_back(lb);
                }
                if (!valid || !set.complete()) {
                    result.status = SeparationStatus::failed;
                    result.code = FailureCode::inference_failed;
                    result.message = "The separation engine returned incomplete stems.";
                    break;
                }
                set.immutable_after_validation = true;
                result.status = SeparationStatus::complete;
                result.stems = set;
                result.device = ev.complete->device;
                break;
            }
        }
    }

    // A cancelled job never becomes ready through a late terminal event.
    if (sent_cancel) {
        result.status = SeparationStatus::cancelled;
        result.stems.reset();
    } else if (result.status == SeparationStatus::running) {
        result.status = SeparationStatus::failed;
        result.code = FailureCode::inference_failed;
        result.message = "The separation engine stopped unexpectedly.";
    }
    if (result.status == SeparationStatus::cancelled) result.message = "Separation cancelled.";

    // Closing stdin tells the worker to exit.
    close_fd(in_pipe[1]);
    close_fd(out_pipe[0]);
    auto grace = kCancelGrace;
    if (sent_cancel) {
        grace = std::chrono::duration_cast<std::chrono::milliseconds>(
            cancel_deadline - std::chrono::steady_clock::now());
        if (grace.count() < 0) grace = std::chrono::milliseconds(0);
    }
    reap_child(pid, grace);
    return result;
}

} // namespace mm
