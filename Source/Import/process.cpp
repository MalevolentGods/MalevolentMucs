// process.cpp - run one command line tool (macOS, Linux and Windows).
#include "Import/process.h"

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace mm {
namespace {

constexpr int kPollMs = 50;

// Splits output into lines; a carriage return also ends one.
class Lines {
public:
    explicit Lines(const std::function<void(const std::string&)>& f) : f_(f) {}
    ~Lines() { flush(); }
    void add(const char* data, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            if (data[i] == '\n' || data[i] == '\r') flush();
            else if (line_.size() < 65536) line_.push_back(data[i]);
        }
    }

private:
    void flush() {
        if (!line_.empty() && f_) f_(line_);
        line_.clear();
    }
    const std::function<void(const std::string&)>& f_;
    std::string line_;
};

} // namespace

std::string path_utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

#if defined(_WIN32)
namespace {

struct Handle {
    HANDLE h = nullptr;
    ~Handle() { close(); }
    void close() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); h = nullptr; }
};

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Quoting rules of CommandLineToArgvW.
std::wstring quoted(const std::wstring& arg) {
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(2 * slashes, L'\\');
    return out + L"\"";
}

// This process's environment with the temporary folders replaced.
std::wstring environment(const std::filesystem::path& temp) {
    std::wstring out;
    if (wchar_t* all = GetEnvironmentStringsW()) {
        for (const wchar_t* e = all; *e; e += wcslen(e) + 1)
            if (_wcsnicmp(e, L"TEMP=", 5) != 0 && _wcsnicmp(e, L"TMP=", 4) != 0 && _wcsnicmp(e, L"DENO_DIR=", 9) != 0)
                out.append(e).push_back(L'\0');
        FreeEnvironmentStringsW(all);
    }
    out.append(L"TEMP=" + temp.wstring()).push_back(L'\0');
    out.append(L"TMP=" + temp.wstring()).push_back(L'\0');
    out.append(L"DENO_DIR=" + (temp / "deno").wstring()).push_back(L'\0');
    out.push_back(L'\0');
    return out;
}

} // namespace

ProcessResult run_process(const ProcessRequest& req) {
    ProcessResult result;
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    Handle out_read, out_write, null_in, job, process, thread;
    if (!CreatePipe(&out_read.h, &out_write.h, &inherit, 0)) return result;
    SetHandleInformation(out_read.h, HANDLE_FLAG_INHERIT, 0);
    null_in.h = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

    // Closing the job ends the tool and everything it started.
    job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limit, sizeof limit);

    std::wstring command = quoted(req.program.wstring());
    for (auto& a : req.args) command += L" " + quoted(widen(a));
    std::wstring env = environment(req.temp_dir);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = null_in.h;
    si.hStdOutput = si.hStdError = out_write.h;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(req.program.wstring().c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, env.data(),
                        req.working_dir.wstring().c_str(), &si, &pi))
        return result;
    process.h = pi.hProcess;
    thread.h = pi.hThread;
    AssignProcessToJobObject(job.h, process.h);
    ResumeThread(thread.h);
    out_write.close();
    result.started = true;

    {
        Lines lines(req.on_line);
        char buf[16384];
        while (true) {
            if (req.cancelled && req.cancelled()) { result.cancelled = true; break; }
            DWORD ready = 0, got = 0;
            if (!PeekNamedPipe(out_read.h, nullptr, 0, nullptr, &ready, nullptr)) break; // all writers are gone
            if (ready == 0) { Sleep(kPollMs); continue; }
            if (!ReadFile(out_read.h, buf, sizeof buf, &got, nullptr) || got == 0) break;
            lines.add(buf, got);
        }
    }
    if (result.cancelled) TerminateJobObject(job.h, 1);
    WaitForSingleObject(process.h, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.h, &code);
    result.exit_code = static_cast<int>(code);
    return result;
}

#else

ProcessResult run_process(const ProcessRequest& req) {
    ProcessResult result;

    // Everything the child needs is built before fork(): afterwards it may only
    // make async-signal-safe calls.
    const std::string program = req.program.string(), dir = req.working_dir.string();
    std::vector<char*> argv{const_cast<char*>(program.c_str())};
    for (auto& a : req.args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    std::string temp = "TMPDIR=" + req.temp_dir.string(), deno = "DENO_DIR=" + (req.temp_dir / "deno").string();
    std::vector<char*> env;
    for (char** e = environ; *e; ++e)
        if (const std::string v = *e; v.rfind("TMPDIR=", 0) != 0 && v.rfind("DENO_DIR=", 0) != 0) env.push_back(*e);
    env.push_back(temp.data());
    env.push_back(deno.data());
    env.push_back(nullptr);

    int out[2], failed[2];
    if (::pipe(out) != 0) return result;
    if (::pipe(failed) != 0) { ::close(out[0]); ::close(out[1]); return result; }
    for (int fd : {out[0], out[1], failed[0], failed[1]}) ::fcntl(fd, F_SETFD, FD_CLOEXEC);

    const ::pid_t pid = ::fork();
    if (pid == 0) {
        ::setpgid(0, 0); // its own group, so that its children stop with it
        const int in = ::open("/dev/null", O_RDONLY);
        ::dup2(in, 0);
        ::dup2(out[1], 1);
        ::dup2(out[1], 2);
        if (::chdir(dir.c_str()) == 0) ::execve(program.c_str(), argv.data(), env.data());
        const char bad = 1;
        (void)!::write(failed[1], &bad, 1);
        ::_exit(127);
    }
    ::close(out[1]);
    ::close(failed[1]);
    if (pid < 0) { ::close(out[0]); ::close(failed[0]); return result; }
    ::setpgid(pid, pid); // also here: the child may not have got to it yet

    char bad = 0;
    ssize_t n;
    do { n = ::read(failed[0], &bad, 1); } while (n < 0 && errno == EINTR);
    ::close(failed[0]);
    result.started = n == 0; // the pipe closes unused when exec succeeds

    {
        Lines lines(req.on_line);
        char buf[16384];
        while (result.started) {
            if (req.cancelled && req.cancelled()) { result.cancelled = true; break; }
            pollfd p{out[0], POLLIN, 0};
            const int ready = ::poll(&p, 1, kPollMs);
            if (ready == 0 || (ready < 0 && errno == EINTR)) continue;
            n = ::read(out[0], buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            lines.add(buf, static_cast<std::size_t>(n));
        }
    }
    ::close(out[0]);
    if (result.cancelled) ::kill(-pid, SIGKILL);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) result.exit_code = WEXITSTATUS(status);
    return result;
}

#endif
} // namespace mm
