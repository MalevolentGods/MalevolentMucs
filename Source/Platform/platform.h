// platform.h - the few operating system calls the shared code needs.
//
// Text is UTF-8 everywhere. On Windows the programs carry a manifest that makes
// UTF-8 their code page, so std::string paths work there as on macOS.
#ifndef MM_PLATFORM_PLATFORM_H
#define MM_PLATFORM_PLATFORM_H

#include <filesystem>
#include <system_error>

namespace mm {

// The user's home folder, or the temporary folder when there is none.
std::filesystem::path home_dir();

long process_id();
bool process_alive(long pid);

// Renames a folder. Windows refuses while a virus scanner still reads a new file
// in it, so there this tries again for a few seconds.
void rename_folder(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec);

} // namespace mm

#endif // MM_PLATFORM_PLATFORM_H
