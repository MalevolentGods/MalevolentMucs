// platform.cpp - the few operating system calls the shared code needs.
#include "Platform/platform.h"

#include <cstdlib>

#if defined(_WIN32)
#include <windows.h>

#include <chrono>
#include <thread>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace mm {
namespace fs = std::filesystem;

#if defined(_WIN32)

fs::path home_dir() {
    const wchar_t* home = _wgetenv(L"USERPROFILE");
    return home && *home ? fs::path(home) : fs::temp_directory_path();
}

long process_id() { return static_cast<long>(GetCurrentProcessId()); }

bool process_alive(long pid) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!h) return GetLastError() != ERROR_INVALID_PARAMETER; // that error means there is no such process
    const bool alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}

void rename_folder(const fs::path& from, const fs::path& to, std::error_code& ec) {
    for (int attempt = 0;; ++attempt) {
        fs::rename(from, to, ec);
        const bool busy = ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION;
        std::error_code ignored;
        if (!busy || attempt == 30 || fs::exists(to, ignored)) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

#else

fs::path home_dir() {
    const char* home = std::getenv("HOME");
    return home ? fs::path(home) : fs::temp_directory_path();
}

long process_id() { return static_cast<long>(::getpid()); }

bool process_alive(long pid) { return ::kill(static_cast<::pid_t>(pid), 0) == 0 || errno != ESRCH; }

void rename_folder(const fs::path& from, const fs::path& to, std::error_code& ec) { fs::rename(from, to, ec); }

#endif
} // namespace mm
