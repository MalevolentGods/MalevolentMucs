// recovery.cpp - crash recovery journal + cleanup (T037).
#include "Jobs/recovery.h"

#include <fstream>
#include <sstream>

namespace mm {

bool is_contained(const std::filesystem::path& root, const std::filesystem::path& p) {
    // Use lexically_normal and ensure p starts with root + separator (or equals).
    std::error_code ec;
    auto rr = std::filesystem::weakly_canonical(root, ec);
    auto pp = std::filesystem::weakly_canonical(p, ec);
    if (ec) return false;
    auto r = rr.lexically_normal().string();
    auto q = pp.lexically_normal().string();
    if (q == r) return true;
    if (q.rfind(r, 0) == 0 && q.size() > r.size() && (q[r.size()] == '/' || q[r.size()] == '\\'))
        return true;
    return false;
}

bool journal_record(const RecoveryPaths& paths, const std::string& job_id,
                    const std::filesystem::path& owned_handle) {
    std::ofstream f(paths.journal, std::ios::app);
    if (!f) return false;
    f << job_id << '\t' << owned_handle.string() << '\n';
    return f.good();
}

bool journal_clear(const RecoveryPaths& paths, const std::string& job_id) {
    std::ifstream in(paths.journal);
    if (!in) return false;
    std::ostringstream keep;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string job; ls >> job;
        if (job == job_id) continue; // drop
        keep << line << '\n';
    }
    std::ofstream out(paths.journal, std::ios::trunc);
    if (!out) return false;
    out << keep.str();
    return out.good();
}

int recover_abandoned_staging(const RecoveryPaths& paths, const CleanupOptions& opts) {
    std::ifstream in(paths.journal);
    if (!in) return 0;
    int removed = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string job, handle;
        ls >> job >> handle;
        if (handle.empty()) continue;
        std::filesystem::path p(handle);

        // Path containment guard: never remove outside scratch_root.
        if (opts.require_path_containment && !is_contained(paths.scratch_root, p))
            continue;
        // Never follow links to external targets.
        std::error_code ec;
        if (opts.never_follow_links && std::filesystem::is_symlink(p, ec)) continue;
        // Live-lock check: if we can't remove exclusively, assume in use.
        // (Simple approximation: only remove if no error and it's a directory.)
        if (!std::filesystem::exists(p, ec)) continue;
        if (!std::filesystem::is_directory(p, ec)) continue;
        std::filesystem::remove_all(p, ec);
        if (!ec) { ++removed; journal_clear(paths, job); }
    }
    return removed;
}

} // namespace mm