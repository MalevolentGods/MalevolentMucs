// verify_export.h - pre-publication verification (T031, FR-012).
#ifndef MM_EXPORT_VERIFY_EXPORT_H
#define MM_EXPORT_VERIFY_EXPORT_H

#include "Export/raw_export.h"

#include <filesystem>
#include <string>
#include <vector>

namespace mm {

// Not named VerifyResult: Models/verify.h already defines mm::VerifyResult.
struct ExportVerifyResult {
    bool ok = false;
    std::string message;        // reason when !ok
    std::uint64_t frames = 0;   // decoded frame count (must match expected)
};

// Reopen and decode every staged file, checking:
//   - the file exists and is a supported WAV/RF64 or FLAC
//   - sample rate matches expected
//   - decoded frame count matches `expected_frames` exactly
//   - all samples are finite
//   - every requested label is covered by exactly one file
//   - channel layout is stereo (2)
// Returns ok=false (never publishes) on any mismatch/incompleteness, or when cancelled.
ExportVerifyResult verify_export(const std::vector<RawTarget>& targets,
                           FrameRate expected_rate,
                           std::uint64_t expected_frames,
                           int expected_channels,
                           CancelFlag cancel = nullptr);

} // namespace mm

#endif // MM_EXPORT_VERIFY_EXPORT_H
