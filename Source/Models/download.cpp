// download.cpp - verified, resumable downloads with the system's curl.
#include "Models/download.h"

#include "Models/verify.h"
#include "Platform/process.h"

#include <algorithm>
#include <cstdio>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace mm {
namespace fs = std::filesystem;
namespace {

std::string download_problem(int curl_exit, const std::string& what) {
    switch (curl_exit) {
        case 5: case 6: case 7: case 28: case 35: case 52: case 55: case 56: case 92:
            return "Could not download " + what + ". Check the internet connection, then try again.";
        case 23:
            return "Could not save " + what + ". Check the free disk space, then try again.";
        case 60:
            return "Could not download " + what + " securely. A network filter or proxy may be in the way.";
        default:
            return "Could not download " + what + ". The server may be busy. Try again later.";
    }
}

fs::path part_of(const fs::path& target) {
    fs::path part = target;
    part += ".part";
    return part;
}

} // namespace

std::uint64_t size_of(const fs::path& p) {
    std::error_code ec;
    const auto n = fs::file_size(p, ec);
    return ec ? 0 : static_cast<std::uint64_t>(n);
}

std::string size_words(std::uint64_t bytes) {
    char buf[32];
    if (bytes < 1000000000ULL) std::snprintf(buf, sizeof buf, "%.0f MB", static_cast<double>(bytes) / 1e6);
    else std::snprintf(buf, sizeof buf, "%.1f GB", static_cast<double>(bytes) / 1e9);
    return buf;
}

// curl and tar are part of macOS and of Windows 10 and newer.
std::string system_tool(const char* name) {
#if defined(_WIN32)
    wchar_t dir[MAX_PATH];
    const UINT n = ::GetSystemDirectoryW(dir, MAX_PATH);
    return path_utf8(fs::path(std::wstring(dir, n)) / (std::string(name) + ".exe"));
#else
    return std::string("/usr/bin/") + name;
#endif
}

std::uint64_t bytes_missing(const fs::path& target, std::uint64_t bytes) {
    return bytes - std::min(std::max(size_of(target), size_of(part_of(target))), bytes);
}

DownloadResult download_file(const Download& d, const fs::path& log, const std::function<void(std::uint64_t)>& on_bytes,
                             const std::function<bool()>& keep_going) {
    const auto going = [&] { return !keep_going || keep_going(); };
    const auto matches = [&](const fs::path& p) {
        if (size_of(p) != d.bytes) return false;
        const auto r = sha256_of_file(p, going);
        return r.ok && r.sha256 == d.sha256;
    };
    std::error_code ec;
    if (matches(d.target)) return {true, {}, false};
    if (!going()) return {};
    const fs::path part = part_of(d.target);
    if (size_of(part) > d.bytes) fs::remove(part, ec);
    if (size_of(part) < d.bytes) {
        ProcessSpec spec;
        spec.argv = {system_tool("curl"), "-q", "-fL", "-sS", "--retry", "3", "--connect-timeout", "20",
                     "--speed-limit", "1", "--speed-time", "60", "-C", "-", "-o", path_utf8(part), d.url};
        spec.log = log;
        const auto r = run_process(spec, [&] {
            if (on_bytes) on_bytes(std::min(size_of(part), d.bytes));
            return going();
        });
        if (!going()) return {};
        if (!r.ok()) return {false, download_problem(r.exit_code, d.what), true};
    }
    if (!matches(part)) {
        if (!going()) return {};
        fs::remove(part, ec);
        return {false, "The download of " + d.what + " was damaged. Try again.", false};
    }
    fs::rename(part, d.target, ec);
    if (ec) return {false, "Could not save " + d.what + ": " + ec.message(), false};
    return {true, {}, false};
}

} // namespace mm
