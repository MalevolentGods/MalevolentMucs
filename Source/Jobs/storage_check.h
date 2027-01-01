// storage_check.h - per-volume storage preflight (T039; data-model.md
// Time,storage; FR-008).
#ifndef MM_JOBS_STORAGE_CHECK_H
#define MM_JOBS_STORAGE_CHECK_H

#include "Protocol/frames.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace mm {

// Requested space budget categories (data-model.md Time,storage): source
// download, decoded float, model input/output streams, caches, scratch,
// retained sets and staged outputs incl. headers.
struct StorageBudget {
    std::uint64_t source_download = 0;  // bytes
    std::uint64_t decoded_float = 0;    // N*channels*4
    std::uint64_t model_streams = 0;    // model frames *8 per simultaneous stream
    std::uint64_t caches = 0;
    std::uint64_t scratch = 0;
    std::uint64_t retained_sets = 0;
    std::uint64_t staged_outputs = 0;
    // Encoder/conversion overhead + conservative compressed bound.
    std::uint64_t conversion_overhead = 0;

    std::uint64_t total_bytes() const {
        return source_download + decoded_float + model_streams + caches +
               scratch + retained_sets + staged_outputs + conversion_overhead;
    }
    // Refuse arithmetic overflow when summing.
    bool totals_overflow() const;
};

// Preflight a single volume: returns true if at least `need` bytes are free.
// Uses available space on the filesystem containing `path`; reports capacity in
// `free_bytes`. On error (missing volume) returns false.
bool storage_preflight(const std::filesystem::path& path, std::uint64_t need,
                       bool& free_bytes_known, std::uint64_t& free_bytes);

// Streaming recheck: after writing `written` bytes to `path`, confirm the
// volume still has headroom; return false when space is lost mid-write.
bool storage_recheck_during_write(const std::filesystem::path& path,
                                  std::uint64_t headroom_keep);

} // namespace mm

#endif // MM_JOBS_STORAGE_CHECK_H