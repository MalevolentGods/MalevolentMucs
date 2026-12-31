// file_url.h - a local file or folder as a URL for curl.
#ifndef MM_TESTS_SUPPORT_FILE_URL_H
#define MM_TESTS_SUPPORT_FILE_URL_H

#include "Platform/process.h"

#include <algorithm>
#include <filesystem>
#include <string>

namespace mm::test {

// curl does not accept spaces in a URL.
inline std::string file_url(const std::filesystem::path& p) {
    std::string out = "file://", path = path_utf8(p);
    if (path[0] != '/') out += '/';
    std::replace(path.begin(), path.end(), '\\', '/');
    for (char c : path) c == ' ' ? out += "%20" : out += c;
    return out;
}

} // namespace mm::test

#endif // MM_TESTS_SUPPORT_FILE_URL_H
