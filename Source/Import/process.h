// process.h - run one command line tool, read its output line by line, and stop
// it together with everything it started.
#ifndef MM_IMPORT_PROCESS_H
#define MM_IMPORT_PROCESS_H

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace mm {

struct ProcessRequest {
    std::filesystem::path program;
    std::vector<std::string> args;       // UTF-8, without the program itself
    std::filesystem::path working_dir;
    std::filesystem::path temp_dir;      // the tool's temporary folder, and Deno's cache
    std::function<void(const std::string& line)> on_line; // stdout and stderr
    std::function<bool()> cancelled;
};

struct ProcessResult {
    bool started = false;
    bool cancelled = false;
    int exit_code = -1;
};

ProcessResult run_process(const ProcessRequest& req);

std::string path_utf8(const std::filesystem::path& p);

} // namespace mm

#endif // MM_IMPORT_PROCESS_H
