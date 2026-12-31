// installation.h - model Installation state machine (data-model.md: Installation).
//
// States: unavailable(no clearance) -> available -> requested -> downloading ->
// verifying -> installed (active). At most one active version per model id; an
// active job pins its verified version until exit. Cancellation/failure discards
// staging and restores the last valid version.
#ifndef MM_MODELS_INSTALLATION_H
#define MM_MODELS_INSTALLATION_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mm {

enum class InstallState { unavailable, available, requested, downloading, verifying, installed };

struct VerifiedFileSet {
    std::string version;
    // Each entry: name in the immutable version dir + verified digest we accepted.
    std::vector<std::pair<std::string, std::string>> files;
};

struct Installation {
    std::string model_key;                   // catalog model id
    InstallState state = InstallState::unavailable;
    std::string private_staging_handle;      // ephemeral, owning any partial work
    std::optional<VerifiedFileSet> active;   // at most one active version per id
    std::string error;                       // actionable reason when not usable

    bool is_active() const { return state == InstallState::installed && active.has_value(); }
};

// Transitions. Each returns the new Installation or leaves it unchanged and
// sets an error reason.
namespace install {
    // available: clearance documented (catalog entry has a clearance record).
    Installation mark_available(const Installation& cur, std::string clearance);
    // A user explicitly requests an install (never automatic).
    Installation request(const Installation& cur);
    Installation begin_download(const Installation& cur, std::string staging_handle);
    // verification of the staged, downloaded file set succeeds/fails.
    Installation begin_verify(const Installation& cur);
    Installation verify_ok(const Installation& cur, VerifiedFileSet verified);
    Installation verify_fail(const Installation& cur, std::string reason); // restores prior active
    Installation cancelled(const Installation& cur);                        // discards staging
} // namespace install

} // namespace mm

#endif // MM_MODELS_INSTALLATION_H