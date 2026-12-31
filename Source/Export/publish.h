// publish.h - atomic no-replace folder publication (T033, desktop.md Export).
#ifndef MM_EXPORT_PUBLISH_H
#define MM_EXPORT_PUBLISH_H

#include <filesystem>
#include <string>

namespace mm {

struct PublishResult {
    bool ok = false;
    std::string message;
    std::filesystem::path published; // final destination folder on success
};

// Commit the complete staging folder to destination_parent/new_folder_name via
// an exclusive, no-replace rename. Fails (leaving staging + destination intact)
// if a file/dir with that name already exists or the destination cannot be
// published. Uses platform atomic rename (renamex_np on macOS / MoveFileExW no
// replace on Windows) where available; returns false otherwise.
PublishResult publish_folder(const std::filesystem::path& staging,
                             const std::filesystem::path& destination_parent,
                             const std::string& new_folder_name);

// Reject a destination whose parent lacks safe publication or is itself the
// staging folder (loop guard). Kept minimal for clarity.
bool destination_safe(const std::filesystem::path& parent);

} // namespace mm

#endif // MM_EXPORT_PUBLISH_H
