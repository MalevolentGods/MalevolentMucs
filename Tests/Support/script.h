// script.h - test programs written as shell scripts.
//
// Windows starts only real programs, so there a script is a copy of
// mm_script_host.exe with the text behind it (see script_host.cpp).
#ifndef MM_TESTS_SUPPORT_SCRIPT_H
#define MM_TESTS_SUPPORT_SCRIPT_H

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace mm::test {

constexpr const char* kScriptMark = "\n--mm-test-script--\n";

// The bytes of a program that runs `body` with sh.
inline std::string script_bytes(const std::string& body) {
#if defined(_WIN32)
    std::ifstream f(MM_SCRIPT_HOST, std::ios::binary);
    const std::string host{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    return host + kScriptMark + body;
#else
    return "#!/bin/sh\n" + body;
#endif
}

inline std::string write_script(const std::filesystem::path& p, const std::string& body) {
    std::ofstream(p, std::ios::binary) << script_bytes(body);
    std::filesystem::permissions(p, std::filesystem::perms::owner_all);
    return p.string();
}

// A stand-in for mm-worker: $work is its folder, $start the request it got.
inline std::string worker_script(const std::filesystem::path& p, const std::string& body) {
    return write_script(p, "work=\"$4\"\nread start\n" + body);
}

} // namespace mm::test

#endif // MM_TESTS_SUPPORT_SCRIPT_H
