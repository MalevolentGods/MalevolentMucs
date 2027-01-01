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
// WorkerProcess holds the platform part (POSIX or Windows); the orchestration
// below it is shared.
#include "Jobs/separation.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include "Platform/win_launch.h"
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace mm {
namespace {

constexpr int kPollMs = 100;
constexpr std::chrono::milliseconds kCancelGrace{5000}; // contracts/worker.md

enum class ReadStatus { line, timeout, eof };

std::vector<std::string> worker_args(const SeparationRequest& req) {
    std::vector<std::string> args = req.worker_args;
    args.insert(args.end(), {"--protocol", "1", "--work", req.work_dir, "--model-root", req.model_root});
    return args;
}

// Splits the worker's output into lines.
class LineBuffer {
public:
    void add(const char* data, std::size_t n) { pending_.append(data, n); }
    bool take(std::string& line) {
        const auto nl = pending_.find('\n');
        if (nl == std::string::npos) return false;
        line = pending_.substr(0, nl);
        pending_.erase(0, nl + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    }

private:
    std::string pending_;
};

// The mm-worker child with pipes for its stdin and stdout; stderr is inherited.
//   start()     "" or why it could not start
//   write()     false when the worker has already exited
//   next_line() waits at most timeout_ms, so that the caller can poll for
//               cancellation while the worker is busy and silent
//   stop()      closes the pipes, which tells the worker to exit, waits up to
//               `grace`, then ends it by force
#if defined(_WIN32)

class WorkerProcess {
public:
    std::string start(const SeparationRequest& req) {
        SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
        win::Handle child_in, child_out, child_err;
        if (!CreatePipe(&child_in.h, &in_.h, &inherit, 0) || !CreatePipe(&out_.h, &child_out.h, &inherit, 0))
            return "no pipes available";
        SetHandleInformation(in_.h, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_.h, HANDLE_FLAG_INHERIT, 0);
        // A windowed app has no stderr to pass on.
        const HANDLE err = GetStdHandle(STD_ERROR_HANDLE), self = GetCurrentProcess();
        if (!err || err == INVALID_HANDLE_VALUE
            || !DuplicateHandle(self, err, self, &child_err.h, 0, TRUE, DUPLICATE_SAME_ACCESS))
            if (!win::open_null(child_err)) return "no pipes available";
        const DWORD error = win::launch(std::filesystem::path(req.worker_path), worker_args(req), child_in.h,
                                        child_out.h, child_err.h, child_);
        return error == 0 ? "" : std::system_category().message(static_cast<int>(error));
    }

    bool write(const std::string& data) {
        DWORD sent = 0;
        return WriteFile(in_.h, data.data(), static_cast<DWORD>(data.size()), &sent, nullptr) && sent == data.size();
    }

    ReadStatus next_line(std::string& line, int timeout_ms) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!lines_.take(line)) {
            DWORD ready = 0, got = 0;
            if (!PeekNamedPipe(out_.h, nullptr, 0, nullptr, &ready, nullptr)) return ReadStatus::eof;
            if (ready == 0) { // an anonymous pipe cannot be waited on
                if (std::chrono::steady_clock::now() >= deadline) return ReadStatus::timeout;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            char buf[65536];
            if (!ReadFile(out_.h, buf, sizeof buf, &got, nullptr) || got == 0) return ReadStatus::eof;
            lines_.add(buf, got);
        }
        return ReadStatus::line;
    }

    void stop(std::chrono::milliseconds grace) {
        in_.close();
        out_.close();
        if (WaitForSingleObject(child_.process.h, static_cast<DWORD>(grace.count())) != WAIT_OBJECT_0) {
            TerminateJobObject(child_.job.h, 1);
            WaitForSingleObject(child_.process.h, INFINITE);
        }
    }

private:
    win::Handle in_, out_;
    win::Child child_;
    LineBuffer lines_;
};

#else

class WorkerProcess {
public:
    ~WorkerProcess() { close_fd(in_); close_fd(out_); }

    std::string start(const SeparationRequest& req) {
        int in_pipe[2] = {-1, -1};   // host->child stdin
        int out_pipe[2] = {-1, -1};  // child->host stdout
        int exec_pipe[2] = {-1, -1}; // child->host errno when exec fails
        const auto close_all = [&] { close_pipe(in_pipe); close_pipe(out_pipe); close_pipe(exec_pipe); };
        if (!open_pipe(in_pipe) || !open_pipe(out_pipe) || !open_pipe(exec_pipe)) {
            close_all();
            return "no pipes available";
        }
        const auto args = worker_args(req);
        std::vector<char*> argv{const_cast<char*>(req.worker_path.c_str())};
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);

        pid_ = ::fork();
        if (pid_ < 0) {
            const int err = errno;
            close_all();
            return std::strerror(err);
        }
        if (pid_ == 0) {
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
        in_ = in_pipe[1];
        out_ = out_pipe[0];
        disable_sigpipe(in_);

        // The exec pipe closes on a successful exec; otherwise it carries errno.
        int exec_errno = 0;
        ssize_t got;
        do { got = ::read(exec_pipe[0], &exec_errno, sizeof exec_errno); }
        while (got < 0 && errno == EINTR);
        close_fd(exec_pipe[0]);
        if (got <= 0) return "";
        stop(kCancelGrace);
        return std::strerror(exec_errno);
    }

    bool write(const std::string& data) {
        std::size_t off = 0;
        while (off < data.size()) {
            ssize_t n = ::write(in_, data.data() + off, data.size() - off);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            off += static_cast<std::size_t>(n);
        }
        return true;
    }

    ReadStatus next_line(std::string& line, int timeout_ms) {
        while (!lines_.take(line)) {
            pollfd p{out_, POLLIN, 0};
            int ready = ::poll(&p, 1, timeout_ms);
            if (ready == 0) return ReadStatus::timeout;
            if (ready < 0) {
                if (errno == EINTR) continue;
                return ReadStatus::eof;
            }
            char buf[65536];
            ssize_t n = ::read(out_, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return ReadStatus::eof;
            lines_.add(buf, static_cast<std::size_t>(n));
        }
        return ReadStatus::line;
    }

    void stop(std::chrono::milliseconds grace) {
        close_fd(in_);
        close_fd(out_);
        const auto deadline = std::chrono::steady_clock::now() + grace;
        int status = 0;
        while (true) {
            ::pid_t r = ::waitpid(pid_, &status, WNOHANG);
            if (r == pid_ || (r < 0 && errno != EINTR)) return;
            if (std::chrono::steady_clock::now() > deadline) {
                ::kill(pid_, SIGKILL);
                while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

private:
    static void close_fd(int& fd) {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
    static void close_pipe(int (&p)[2]) { close_fd(p[0]); close_fd(p[1]); }
    static bool open_pipe(int (&p)[2]) {
        if (::pipe(p) != 0) return false;
        ::fcntl(p[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(p[1], F_SETFD, FD_CLOEXEC);
        return true;
    }
    // Writes to a worker that has already exited must fail with EPIPE. The default
    // SIGPIPE action would kill the whole app instead.
    static void disable_sigpipe(int fd) {
#if defined(F_SETNOSIGPIPE)
        ::fcntl(fd, F_SETNOSIGPIPE, 1);
#else
        (void)fd;
        std::signal(SIGPIPE, SIG_IGN);
#endif
    }

    ::pid_t pid_ = -1;
    int in_ = -1, out_ = -1;
    LineBuffer lines_;
};

#endif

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

    WorkerProcess worker;
    if (const std::string problem = worker.start(req); !problem.empty()) {
        result.message = "The separation engine (mm-worker) could not be started: " + problem + ".";
        return result;
    }
    result.status = SeparationStatus::running;

    // A failed write means the worker already exited; the read loop below sees
    // EOF and reports it.
    worker.write(serialize_start(req));

    const std::string cancel_line =
        "{\"v\":1,\"type\":\"cancel\",\"job\":\"" + req.job_id + "\"}\n";
    bool sent_cancel = false;
    std::chrono::steady_clock::time_point cancel_deadline{};

    while (result.status == SeparationStatus::running) {
        if (!sent_cancel && is_cancelled && is_cancelled()) {
            worker.write(cancel_line);
            sent_cancel = true;
            cancel_deadline = std::chrono::steady_clock::now() + kCancelGrace;
        }
        if (sent_cancel && std::chrono::steady_clock::now() > cancel_deadline) break;

        std::string line;
        auto st = worker.next_line(line, kPollMs);
        if (st == ReadStatus::timeout) continue;
        if (st == ReadStatus::eof) break;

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

    auto grace = kCancelGrace;
    if (sent_cancel) {
        grace = std::chrono::duration_cast<std::chrono::milliseconds>(
            cancel_deadline - std::chrono::steady_clock::now());
        if (grace.count() < 0) grace = std::chrono::milliseconds(0);
    }
    worker.stop(grace);
    return result;
}

} // namespace mm
