// https.h - bounded HTTPS downloads from GitHub, used to install and update the
// YouTube tools. Follows redirects only between GitHub's own hosts.
#ifndef MM_IMPORT_HTTPS_H
#define MM_IMPORT_HTTPS_H

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace mm {

enum class HttpStatus { ok, network, refused, disk, cancelled };

struct HttpRequest {
    std::string url;
    std::filesystem::path file;    // empty: keep the body in memory
    bool follow_redirects = true;  // false: report the first one instead
    std::uint64_t max_bytes = 1 << 20;
    std::function<void(std::uint64_t done, std::uint64_t total)> on_progress;
    std::function<bool()> cancelled;
};

struct HttpResponse {
    HttpStatus status = HttpStatus::network;
    std::string body;
    std::string redirect; // only without follow_redirects
};

using HttpGet = std::function<HttpResponse(const HttpRequest&)>;

HttpResponse https_get(const HttpRequest& req);

} // namespace mm

#endif // MM_IMPORT_HTTPS_H
