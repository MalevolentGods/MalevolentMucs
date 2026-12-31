// youtube_provider.h - YouTube retrieval (T045; contracts/acquisition.md
// YouTube provider). 
//
// Orchestrates fetching a rights-confirmed, host-allowlisted, single-video URL
// into a private, closed staging file with byte-progress and cancellation, then
// returns ONLY a safe ProviderResult (never URLs, creds, media, raw errors).
// The actual bytes move over HTTPS via a pluggable Transporter: libcurl is the
// real implementation; tests inject a local test double.
#ifndef MM_IMPORT_YOUTUBE_PROVIDER_H
#define MM_IMPORT_YOUTUBE_PROVIDER_H

#include "Import/provider.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace mm {

// --- Transporter: the narrow network seam ----------------------------------
enum class HttpStatus {
    ok,
    http_error,          // non-2xx
    denied,              // 403 / 401
    rate_limited,        // 429
    network,             // connect/dns/timeout
    io,                  // local write failure
    cancelled,
    invalid_url,
};

struct DownloadResult {
    HttpStatus status = HttpStatus::network;
    std::uint64_t bytes = 0;
    // For rate_limited: seconds the server asked us to wait (retry-after).
    std::optional<std::uint64_t> retry_after_seconds;
    // Safe descriptor; never echo the URL/creds/raw error body.
    std::string safe_error;
};

// Abstract byte-transfer engine. fetch() stores a private file at `dest` and
// reports progress; `cancelled` is polled between chunks to stop and delete.
class Transporter {
public:
    virtual ~Transporter() = default;
    virtual DownloadResult fetch(const std::string& url,
                                 const std::filesystem::path& dest,
                                 const std::atomic<bool>& cancelled) = 0;
    // Provider name for diagnostics (e.g. "libcurl"); sanitized only.
    virtual const char* name() const = 0;
};

// libcurl-backed real implementation (HTTPS, normal cert validation,
// allowlisted URL enforced by caller; bounded transfer).
std::unique_ptr<Transporter> make_libcurl_transporter(std::uint64_t max_bytes = 0);

// --- Retrieval orchestrator -------------------------------------------------
struct YouTubeRetrievalRequest {
    std::string url;                 // confirmed, allowlisted, single video
    std::string request_id;          // opaque (sanitized), threaded via UI
    std::string display_hint;        // optional pre-fetched title hint
    std::filesystem::path dest;      // private staging destination (closed file)
    std::atomic<bool>* cancelled = nullptr; // null => never cancelled
    std::uint64_t max_bytes = 0;     // 0 => bounded default
};

struct YouTubeRetrievalResult {
    ProviderResult provider;         // safe categories
    std::uint64_t bytes = 0;
    std::filesystem::path staged;    // valid when provider.outcome==ok
    // On failure, `staged` is deleted (partial removed) by the provider.
    bool staged_exists = false;
};

// Fetch a single video's media. On ANY failure the partially written staging
// file is deleted and offer_local_import is true (acquisition.md Failure).
// Requiring rights confirmation + allowlist/single-video is enforced by the
// caller before calling (T043/T042); this function performs the transfer.
YouTubeRetrievalResult retrieve_youtube_media(
    const YouTubeRetrievalRequest& req,
    const std::function<void(std::uint64_t bytes)>& on_progress,
    Transporter& transport);

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_PROVIDER_H