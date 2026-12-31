// installer.h - model install/download flow (T057; spec FR-006,
// contracts/acquisition.md Model delivery).
#ifndef MM_MODELS_INSTALLER_H
#define MM_MODELS_INSTALLER_H

#include "Models/catalog.h"
#include "Models/installation.h"

#include <filesystem>
#include <optional>
#include <string>

namespace mm {

struct InstallRequest {
    std::string model_key;            // exact catalog id to install
    std::string version;              // catalog version
    std::filesystem::path staging_dir;// private working dir for download+verify
    std::filesystem::path model_dir;  // immutable version install root
    // Offline/local source: directory already containing the artifact files by
    // catalog basename. The real networked fetch is gated on the TLS/FFmpeg
    // media path (constitution IV) and is not yet linked; this source lets the
    // whole install/verify/activate flow be exercised offline.
    std::filesystem::path local_source;

    std::uint16_t transfer_rate_bytes_per_s = 0; // 0 = unlimited (progress pacing)
};

struct InstallResult {
    bool ok = false;
    std::string message;
    // On complete, the active (installed) version.
    std::optional<VerifiedFileSet> active;
};

// Installs one catalog model: on-request only (caller requests via install
// state machine), stages files, verifies per-role length + SHA-256 against the
// catalog record, then activates (publishes immutable version dir and swaps the
// active pointer) only on full success. A failed/cancelled/corrupt install
// leaves any prior active version accessible and the failed choice offers a
// recovery action (FR-006). Never auto-fetches.
//
// `current` is the pre-call Installation for the same model key; prior valid
// version is preserved on failure.
InstallResult run_install(const Catalog& catalog, const InstallRequest& req,
                          const Installation& current);

} // namespace mm

#endif // MM_MODELS_INSTALLER_H