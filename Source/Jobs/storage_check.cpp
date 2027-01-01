// storage_check.cpp - per-volume storage preflight (T039).
#include "Jobs/storage_check.h"

#include <filesystem>
#include <system_error>

#if defined(__APPLE__)
#include <sys/mount.h>
#include <unistd.h>
#elif defined(__linux__)
#include <sys/statvfs.h>
#endif

namespace mm {

bool StorageBudget::totals_overflow() const {
    std::uint64_t s = 0;
    for (std::uint64_t v : {source_download,decoded_float,model_streams,caches,
                            scratch,retained_sets,staged_outputs,conversion_overhead}) {
        if (v > UINT64_MAX - s) return true;
        s += v;
    }
    return false;
}

bool storage_preflight(const std::filesystem::path& path, std::uint64_t need,
                       bool& free_bytes_known, std::uint64_t& free_bytes) {
    free_bytes_known = false;
    free_bytes = 0;
    std::error_code ec;
    // Find the volume by probing the nearest existing ancestor.
    std::filesystem::path probe = path;
    while (!std::filesystem::exists(probe, ec)) {
        const auto parent = probe.parent_path();
        if (parent == probe) return false; // an empty path, or a drive that is not there
        probe = parent;
    }

#if defined(__APPLE__)
    struct statfs st{};
    if (::statfs(probe.c_str(), &st) != 0) return false;
    free_bytes = static_cast<std::uint64_t>(st.f_bavail) * static_cast<std::uint64_t>(st.f_bsize);
    free_bytes_known = true;
#elif defined(__linux__)
    struct statvfs st{};
    if (::statvfs(probe.c_str(), &st) != 0) return false;
    free_bytes = static_cast<std::uint64_t>(st.f_bavail) * static_cast<std::uint64_t>(st.f_frsize);
    free_bytes_known = true;
#else
    const auto space = std::filesystem::space(probe, ec);
    if (ec) return false;
    free_bytes = space.available;
    free_bytes_known = true;
#endif
    return free_bytes >= need;
}

bool storage_recheck_during_write(const std::filesystem::path& path,
                                  std::uint64_t headroom_keep) {
    bool known = false;
    std::uint64_t free_bytes = 0;
    // Keep a small safety margin.
    if (!storage_preflight(path, 0, known, free_bytes)) return true; // unknown -> allow
    if (!known) return true;
    return free_bytes > headroom_keep;
}

} // namespace mm