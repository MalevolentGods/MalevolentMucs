// win_launch.h - start a child process on Windows.
#ifndef MM_PLATFORM_WIN_LAUNCH_H
#define MM_PLATFORM_WIN_LAUNCH_H
#if defined(_WIN32)

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

namespace mm::win {

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { close(); }
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
    void close() { if (*this) CloseHandle(h); h = nullptr; }
};

std::wstring widen(const std::string& utf8);

// NUL, opened so that a child can inherit it.
bool open_null(Handle& out);

struct Child {
    Handle process;
    Handle job; // closing it ends the child and everything the child started
};

// Runs `program` with exactly these three standard handles and no console
// window. The child inherits no other handle, so that two children started at
// the same time do not keep each other's pipes open. Returns 0 or the Windows
// error code.
DWORD launch(const std::filesystem::path& program, const std::vector<std::string>& args,
             HANDLE in, HANDLE out, HANDLE err, Child& child,
             const std::filesystem::path& working_dir = {}, std::wstring environment = {});

} // namespace mm::win

#endif
#endif // MM_PLATFORM_WIN_LAUNCH_H
