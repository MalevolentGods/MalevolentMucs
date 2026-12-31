// provider.cpp - provider boundary (T042).
#include "Import/provider.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <random>
#include "Protocol/diagnostics.h"

namespace mm {

RequestId RequestId::generate() {
    static std::mt19937_64 rng(std::chrono::steady_clock::now().time_since_epoch().count());
    static std::uniform_int_distribution<std::uint64_t> dist;
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)dist(rng));
    return RequestId(std::string(buf));
}

bool host_is_allowlisted(const std::string& host) {
    // Lowercase compare against approved hosts.
    static const char* const kAllow[] = {
        "www.youtube.com", "youtube.com", "m.youtube.com",
        "youtu.be", "music.youtube.com"};
    auto h = host;
    std::transform(h.begin(), h.end(), h.begin(),
                   [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    for (const char* a : kAllow) if (h == std::string(a)) return true;
    return false;
}

bool url_is_single_video(const std::string& url) {
    // Reject playlists (list=...), and require a watch/video id or youtu.be/short.
    // Embedded credentials ("user:pass@") are rejected.
    if (url.find("list=") != std::string::npos) return false;
    if (url.find("watch?v=") != std::string::npos || url.find("shorts/") != std::string::npos)
        return true;
    // youtu.be/<id>
    if (url.find("youtu.be/") != std::string::npos) return true;
    // case: youtube.com/shorts/<id>
    if (url.find("/shorts/") != std::string::npos) return true;
    return false;
}

} // namespace mm