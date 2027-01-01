// win_launch.cpp - start a child process on Windows.
#include "Platform/win_launch.h"

#if defined(_WIN32)
#include <algorithm>

namespace mm::win {
namespace {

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

struct AttributeList {
    std::vector<unsigned char> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~AttributeList() { if (list) DeleteProcThreadAttributeList(list); }
    bool init(std::vector<HANDLE>& handles) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        storage.resize(size);
        auto* l = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(l, 1, 0, &size)) return false;
        list = l;
        return UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(),
                                         handles.size() * sizeof(HANDLE), nullptr, nullptr) != 0;
    }
};

} // namespace

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

bool open_null(Handle& out) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    out.h = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                        OPEN_EXISTING, 0, nullptr);
    return static_cast<bool>(out);
}

DWORD launch(const std::filesystem::path& program, const std::vector<std::string>& args,
             HANDLE in, HANDLE out, HANDLE err, Child& child,
             const std::filesystem::path& working_dir, std::wstring environment) {
    child.job.h = CreateJobObjectW(nullptr, nullptr);
    if (!child.job) return GetLastError();
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(child.job.h, JobObjectExtendedLimitInformation, &limit, sizeof limit)) return GetLastError();

    std::vector<HANDLE> handles{in, out, err}; // the list may not name a handle twice
    std::sort(handles.begin(), handles.end());
    handles.erase(std::unique(handles.begin(), handles.end()), handles.end());
    AttributeList attributes;
    if (!attributes.init(handles)) return GetLastError();

    std::wstring command = quoted(program.wstring());
    for (auto& a : args) command += L" " + quoted(widen(a));
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in;
    si.StartupInfo.hStdOutput = out;
    si.StartupInfo.hStdError = err;
    si.lpAttributeList = attributes.list;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program.wstring().c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                        environment.empty() ? nullptr : environment.data(),
                        working_dir.empty() ? nullptr : working_dir.wstring().c_str(), &si.StartupInfo, &pi))
        return GetLastError();
    child.process.h = pi.hProcess;
    Handle thread;
    thread.h = pi.hThread;
    if (!AssignProcessToJobObject(child.job.h, child.process.h)) { // then nothing could stop its children
        const DWORD error = GetLastError();
        TerminateProcess(child.process.h, 1);
        return error;
    }
    ResumeThread(thread.h);
    return 0;
}

} // namespace mm::win
#endif
