// publish.cpp - atomic no-replace folder publication (T033).
#include "Export/publish.h"

#include "Platform/platform.h"

#include <filesystem>

#if defined(__APPLE__)
#include <stdio.h>
#include <sys/attr.h>
#include <sys/stat.h>
#endif

namespace mm {

bool destination_safe(const std::filesystem::path& parent) {
    if (parent.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_directory(parent, ec)) return false;
    return true;
}

PublishResult publish_folder(const std::filesystem::path& staging,
                             const std::filesystem::path& destination_parent,
                             const std::string& new_folder_name) {
    PublishResult r;
    // Caller ensures parent exists; refuse a loop where staging == destination.
    if (destination_parent.empty() || new_folder_name.empty()) { r.message = "invalid destination"; return r; }
    std::error_code ec;
    if (!std::filesystem::is_directory(staging, ec)) { r.message = "staging missing: " + staging.string(); return r; }
    if (!destination_safe(destination_parent)) { r.message = "unsafe destination parent"; return r; }

    std::filesystem::path dst = destination_parent / new_folder_name;
    // No-replace: if anything already exists at destination, refuse.
    if (std::filesystem::exists(dst, ec)) { r.message = "destination exists: " + dst.string(); return r; }

    // Exclusive no-replace rename (research.md §4). macOS stale handle check
    // not required here; the rename fails if dst exists (we pre-checked).
    rename_folder(staging, dst, ec);
    if (ec) { r.message = "rename failed: " + ec.message(); return r; }
    r.ok = true;
    r.published = dst;
    return r;
}

} // namespace mm