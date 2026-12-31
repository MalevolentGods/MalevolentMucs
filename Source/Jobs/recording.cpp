// recording.cpp - Recording entity helpers.
#include "Jobs/recording.h"

#include <filesystem>

namespace mm {

bool has_valid_original_cache(const Recording& r) {
    if (r.original_cache.empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(r.original_cache, ec);
}

} // namespace mm