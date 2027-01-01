// process.cpp - run one helper program to completion.
#include "Platform/process.h"

#include <chrono>
#include <thread>

#if defined(_WIN32)
#include "Platform/win_launch.h"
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
        block += win::widen(name + "=" + value);
        block += L'\0';
    }
    block += L'\0';
    return block;
}

#endif

} // namespace

#if defined(_WIN32)

ProgramResult run_process(const ProcessSpec& spec, const std::function<bool()>& keep_going) {
    ProgramResult r;
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    win::Handle log, null_in;
    win::Child child;
    log.h = CreateFileW(spec.log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!log || !win::open_null(null_in)) return r;
    if (win::launch(utf8_path(spec.argv[0]), {spec.argv.begin() + 1, spec.argv.end()}, null_in.h, log.h, log.h,
                    child, {}, environment(spec)) != 0)
        return r;
    r.started = true;
    while (WaitForSingleObject(child.process.h, kPollMs) == WAIT_TIMEOUT)
        if (keep_going && !keep_going()) {
            r.stopped = true;
            TerminateJobObject(child.job.h, 1);
            WaitForSingleObject(child.process.h, INFINITE);
        }
    DWORD code = 1;
    GetExitCodeProcess(child.process.h, &code);
    r.exit_code = static_cast<int>(code);
    return r;
}

#else

ProgramResult run_process(const ProcessSpec& spec, const std::function<bool()>& keep_going) {
    ProgramResult r;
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
