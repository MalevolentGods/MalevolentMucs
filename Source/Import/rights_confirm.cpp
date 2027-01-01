// rights_confirm.cpp - YouTube links and the per-video rights confirmation.
#include "Import/rights_confirm.h"

#include <algorithm>
#include <cctype>

namespace mm {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string valid_id(const std::string& s) {
    const bool ok = s.size() == 11 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c < 128 && std::isalnum(c)) || c == '-' || c == '_';
    });
    return ok ? s : std::string();
}

} // namespace

std::string youtube_video_id(const std::string& link) {
    const auto first = link.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    std::string s = link.substr(first, link.find_last_not_of(" \t\r\n") - first + 1);
    if (const auto scheme = s.find("://"); scheme != std::string::npos) {
        const std::string name = lower(s.substr(0, scheme));
        if (name != "https" && name != "http") return "";
        s.erase(0, scheme + 3);
    }
    s = s.substr(0, s.find('#'));
    const auto end = s.find_first_of("/?");
    const std::string host = lower(s.substr(0, end));
    std::string path = end == std::string::npos ? "" : s.substr(end);
    std::string query;
    if (const auto q = path.find('?'); q != std::string::npos) {
        query = "&" + path.substr(q + 1);
        path.erase(q);
    }
    while (!path.empty() && path.back() == '/') path.pop_back();

    if (host == "youtu.be") return path.empty() ? "" : valid_id(path.substr(1));
    if (host != "youtube.com" && host != "www.youtube.com" && host != "m.youtube.com" && host != "music.youtube.com")
        return "";
    if (path == "/watch") {
        const auto v = query.find("&v=");
        if (v == std::string::npos) return "";
        return valid_id(query.substr(v + 3, query.find('&', v + 3) - v - 3));
    }
    for (const std::string prefix : {"/shorts/", "/live/", "/embed/"})
        if (path.rfind(prefix, 0) == 0) return valid_id(path.substr(prefix.size()));
    return "";
}

bool RightsConfirmation::confirm(const std::string& link) {
    video_id_ = youtube_video_id(link);
    return confirmed();
}

} // namespace mm
