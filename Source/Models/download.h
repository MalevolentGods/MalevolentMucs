// download.h - verified, resumable downloads with the system's curl.
#ifndef MM_MODELS_DOWNLOAD_H
#define MM_MODELS_DOWNLOAD_H

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace mm {

struct Download {
    std::string url;
    std::filesystem::path target;
    std::uint64_t bytes = 0;
    std::string sha256;
    std::string what; // "the model", used in messages
};

struct DownloadResult {
    bool ok = false;
    std::string message;   // for the user; empty when it was stopped
    bool from_curl = false; // curl's own output explains more
};

// Downloads into `target`.part, continuing an earlier attempt, and moves it into
// place once its size and SHA-256 match. A finished file is not fetched again.
// `on_bytes` gets how much of the file has arrived. Blocks.
DownloadResult download_file(const Download& file, const std::filesystem::path& log,
                             const std::function<void(std::uint64_t)>& on_bytes,
                             const std::function<bool()>& keep_going);

// How much of the file still has to be fetched.
std::uint64_t bytes_missing(const std::filesystem::path& target, std::uint64_t bytes);

std::uint64_t size_of(const std::filesystem::path& p); // 0 when there is no file
std::string size_words(std::uint64_t bytes);           // "84 MB", "1.8 GB"
std::string system_tool(const char* name);             // curl and tar

} // namespace mm

#endif // MM_MODELS_DOWNLOAD_H
