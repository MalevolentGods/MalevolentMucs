// process.cpp - run one helper program to completion.
#include "Platform/process.h"

#include <chrono>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace mm {

std::string path_utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

std::filesystem::path utf8_path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

namespace {

constexpr int kPollMs = 200;

bool dropped(const std::string& entry, const ProcessSpec& spec) {
    const std::string name = entry.substr(0, entry.find('=', 1));
    if (spec.env.count(name)) return true; // replaced
    for (auto& prefix : spec.drop_env)
        if (name.compare(0, prefix.size(), prefix) == 0) return true;
    return false;
}

#if defined(_WIN32)

std::wstring wide(const std::string& s) { return utf8_path(s).wstring(); }

// Quoting rules of CommandLineToArgvW.
std::wstring quoted(const std::wstring& arg) {
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(2 * slashes, L'\\');
    return out + L"\"";
}

std::wstring environment(const ProcessSpec& spec) {
    std::wstring block;
    if (wchar_t* all = ::GetEnvironmentStringsW()) {
        for (const wchar_t* e = all; *e; e += std::wcslen(e) + 1) {
            const std::wstring entry(e);
            if (dropped(path_utf8(std::filesystem::path(entry)), spec)) continue;
            block += entry;
            block += L'\0';
        }
        ::FreeEnvironmentStringsW(all);
    }
    for (auto& [name, value] : spec.env) {
        block += wide(name + "=" + value);
        block += L'\0';
    }
    block += L'\0';
    return block;
}

#endif

} // namespace

#if defined(_WIN32)

ProcessResult run_process(const ProcessSpec& spec, const std::function<bool()>& keep_going) {
    ProcessResult r;
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE log = ::CreateFileW(spec.log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE nul = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                               OPEN_EXISTING, 0, nullptr);
    // Closing the job kills the program and everything it started.
    HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    ::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    std::wstring command;
    for (auto& a : spec.argv) command += (command.empty() ? L"" : L" ") + quoted(wide(a));
    std::wstring env = environment(spec);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = si.hStdError = log;
    PROCESS_INFORMATION pi{};
    if (log != INVALID_HANDLE_VALUE &&
        ::CreateProcessW(wide(spec.argv[0]).c_str(), command.data(), nullptr, nullptr, TRUE,
                         CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, env.data(), nullptr,
                         &si, &pi)) {
        r.started = true;
        ::AssignProcessToJobObject(job, pi.hProcess);
        ::ResumeThread(pi.hThread);
        while (::WaitForSingleObject(pi.hProcess, kPollMs) == WAIT_TIMEOUT)
            if (keep_going && !keep_going()) {
                r.stopped = true;
                ::TerminateJobObject(job, 1);
                ::WaitForSingleObject(pi.hProcess, INFINITE);
            }
        DWORD code = 1;
        ::GetExitCodeProcess(pi.hProcess, &code);
        r.exit_code = static_cast<int>(code);
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
    }
    ::CloseHandle(job);
    if (nul != INVALID_HANDLE_VALUE) ::CloseHandle(nul);
    if (log != INVALID_HANDLE_VALUE) ::CloseHandle(log);
    return r;
}

#else

ProcessResult run_process(const ProcessSpec& spec, const std::function<bool()>& keep_going) {
    ProcessResult r;
    // Everything the child needs is prepared here: after fork, only
    // async-signal-safe calls are allowed.
    std::vector<std::string> env;
    for (char** e = environ; *e; ++e)
        if (!dropped(*e, spec)) env.emplace_back(*e);
    for (auto& [name, value] : spec.env) env.push_back(name + "=" + value);
    std::vector<char*> argv, envp;
    for (auto& a : spec.argv) argv.push_back(const_cast<char*>(a.c_str()));
    for (auto& e : env) envp.push_back(e.data());
    argv.push_back(nullptr);
    envp.push_back(nullptr);

    const int log = ::open(spec.log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const int null = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    int failed[2] = {-1, -1}; // closes on a successful exec
    if (log >= 0 && null >= 0 && ::pipe(failed) == 0) {
        ::fcntl(failed[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(failed[1], F_SETFD, FD_CLOEXEC);
        const ::pid_t pid = ::fork();
        if (pid == 0) {
            ::setpgid(0, 0); // so that its children can be killed too
            ::dup2(null, 0);
            ::dup2(log, 1);
            ::dup2(log, 2);
            ::execve(argv[0], argv.data(), envp.data());
            (void)!::write(failed[1], "x", 1);
            ::_exit(127);
        }
        ::close(failed[1]);
        failed[1] = -1;
        if (pid > 0) {
            char byte;
            ssize_t got;
            do { got = ::read(failed[0], &byte, 1); } while (got < 0 && errno == EINTR);
            r.started = got == 0;
            int status = 0;
            auto next = std::chrono::steady_clock::now();
            while (true) {
                const ::pid_t w = ::waitpid(pid, &status, WNOHANG);
                if (w == pid) { r.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); break; }
                if (w < 0 && errno != EINTR) break;
                if (!r.stopped && std::chrono::steady_clock::now() >= next) {
                    next += std::chrono::milliseconds(kPollMs);
                    if (keep_going && !keep_going()) {
                        r.stopped = true;
                        ::kill(-pid, SIGKILL);
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        }
    }
    for (int fd : {log, null, failed[0], failed[1]}) if (fd >= 0) ::close(fd);
    return r;
}

#endif

} // namespace mm
