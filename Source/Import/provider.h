// provider.h - external access provider boundary (T042;
// contracts/acquisition.md External access + YouTube provider).
//
// All external access follows an explicit user request. This header defines the
// narrow seam between the host and any network provider: opaque request IDs,
// allowlisted hosts, bounded transfers, isolated sessions, and sanitized logs.
// No uploads, ambient sessions, telemetry or automatic retries. Real HTTPS is
// not linked yet; the boundary + eligibility/confirmation logic in this module
// are testable offline.
#ifndef MM_IMPORT_PROVIDER_H
#define MM_IMPORT_PROVIDER_H

#include <cstdint>
#include <optional>
#include <string>

namespace mm {

// Opaque request id threaded through the UI (no sensitive info conveyed).
class RequestId {
public:
    static RequestId generate();
    const std::string& str() const { return id_; }

private:
    explicit RequestId(std::string id) : id_(std::move(id)) {}
    std::string id_;
};

// Safe, bounded outcome categories a provider may return (acquisition.md).
// Raw service errors / credentials / media are never exposed in a result.
enum class ProviderOutcome {
    ok,
    unavailable_method,       // provider path not available
    missing_rights_confirmation,
    invalid_url,
    denied_access,
    rate_limited,
    network_interruption,
    invalid_media,
    insufficient_space,
    cancelled,
};

struct ProviderResult {
    ProviderOutcome outcome = ProviderOutcome::invalid_url;
    // Optional non-negative wait (seconds) to honor a provider retry delay.
    std::optional<std::uint64_t> retry_after_seconds;
    // Safe disposition: always offer local import on failure.
    bool offer_local_import = true;
    // On ok: display title (validated) + optional duration hint. Never URLs,
    // creds, media bytes or raw errors.
    std::string display_title;
    std::optional<std::uint64_t> duration_hint_ms;
};

// Host is checked against an allowlist; non-listed hosts are rejected locally.
bool host_is_allowlisted(const std::string& host);

// Reject playlists, non-video URLs and embedded credentials locally.
bool url_is_single_video(const std::string& url);

} // namespace mm

#endif // MM_IMPORT_PROVIDER_H