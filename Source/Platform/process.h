// process.h - run one helper program to completion (macOS, Linux, Windows).
#ifndef MM_PLATFORM_PROCESS_H
#define MM_PLATFORM_PROCESS_H

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace mm {

struct ProcessSpec {
    std::vector<std::string> argv;           // argv[0] is an absolute path; UTF-8
    std::map<std::string, std::string> env;  // set on top of the inherited environment
    std::vector<std::string> drop_env;       // inherited variables to leave out, by prefix
    std::filesystem::path log;               // receives stdout and stderr
};

struct ProcessResult {
    bool started = false;
    bool stopped = false; // keep_going returned false
    int exit_code = -1;
    bool ok() const { return started && !stopped && exit_code == 0; }
};

// Blocks until the program ends. keep_going is polled a few times a second; when
// it returns false, the program and everything it started are killed.
ProcessResult run_process(const ProcessSpec& spec, const std::function<bool()>& keep_going);

std::string path_utf8(const std::filesystem::path& p);
std::filesystem::path utf8_path(const std::string& s);

} // namespace mm

#endif // MM_PLATFORM_PROCESS_H
