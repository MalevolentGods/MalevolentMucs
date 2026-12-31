// youtube_provider.cpp - YouTube retrieval (T045).
#include "Import/youtube_provider.h"

#include <cstdio>
#include <vector>

namespace mm {

namespace {
// Map libcurl-style outcomes to safe categories. Kept separate so the
// orchestrator never leaks a raw curl error string or the URL.
} // namespace

// ---------------------------------------------------------------------------
// libcurl-backed Transporter
// ---------------------------------------------------------------------------
#if defined(MM_HAVE_LIBCURL)
#include <curl/curl.h>
#endif

namespace {

class LibcurlTransporter final : public Transporter {
public:
    explicit LibcurlTransporter(std::uint64_t max_bytes) : max_bytes_(max_bytes) {}
    const char* name() const override { return "libcurl"; }

    DownloadResult fetch(const std::string& url,
                         const std::filesystem::path& dest,
                         const std::atomic<bool>& cancelled) override {
#if !defined(MM_HAVE_LIBCURL)
        DownloadResult r; r.status = HttpStatus::network;
        r.safe_error = "libcurl not linked"; return r;
#else
        struct Ctx {
            std::uint64_t bytes = 0;
            std::uint64_t max = 0;
            const std::atomic<bool>* cancelled = nullptr;
            bool limit_hit = false;
            bool cancelled_seen = false;
            std::FILE* f = nullptr;
        } ctx;
        ctx.max = max_bytes_;
        ctx.cancelled = &cancelled;

        CURL* h = curl_easy_init();
        if (!h) { DownloadResult r; r.status = HttpStatus::network; return r; }
        std::FILE* out = std::fopen(dest.string().c_str(), "wb");
        if (!out) { curl_easy_cleanup(h); DownloadResult r; r.status = HttpStatus::io; return r; }
        ctx.f = out;

        curl_easy_setopt(h, CURLOPT_URL, url.c_str());
        curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(h, CURLOPT_MAXREDIRS, 3L);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h, CURLOPT_MAX_RECV_SPEED_LARGE, (curl_off_t)0);
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L); // normal cert validation
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, +[](
            char* ptr, size_t sz, size_t nmemb, void* userdata) -> size_t {
            auto* c = static_cast<Ctx*>(userdata);
            size_t n = sz * nmemb;
            if (c->cancelled && c->cancelled->load(std::memory_order_relaxed)) {
                c->cancelled_seen = true; return 0; // abort => CURLE_WRITE_ERROR / ABORT
            }
            if (c->max && c->bytes + n > c->max) { c->limit_hit = true; return 0; }
            if (c->f) { std::fwrite(ptr, 1, n, c->f); c->bytes += n; }
            return n;
        });
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);

        CURLcode rc = curl_easy_perform(h);
        long http_code = 0;
        curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &http_code);
        curl_easy_cleanup(h);
        std::fclose(out);

        DownloadResult r;
        r.bytes = ctx.bytes;
        if (ctx.cancelled_seen || cancelled.load(std::memory_order_relaxed)) {
            r.status = HttpStatus::cancelled;
        } else if (ctx.limit_hit || rc == CURLE_WRITE_ERROR) {
            r.status = HttpStatus::io; r.safe_error = "transfer size limit reached";
        } else if (rc != CURLE_OK) {
            r.status = HttpStatus::network; r.safe_error = "network error";
        } else if (http_code == 401 || http_code == 403) {
            r.status = HttpStatus::denied;
        } else if (http_code == 429) {
            r.status = HttpStatus::rate_limited;
            // retry-after not parsed here (safe); caller may supply wait time.
        } else if (http_code < 200 || http_code >= 300) {
            r.status = HttpStatus::http_error; r.safe_error = "server error";
        } else {
            r.status = HttpStatus::ok;
        }
        return r;
#endif
    }

private:
    std::uint64_t max_bytes_ = 0;
};

} // namespace

std::unique_ptr<Transporter> make_libcurl_transporter(std::uint64_t max_bytes) {
    return std::unique_ptr<Transporter>(new LibcurlTransporter(max_bytes));
}

// ---------------------------------------------------------------------------
// Retrieval orchestrator
// ---------------------------------------------------------------------------
YouTubeRetrievalResult retrieve_youtube_media(
    const YouTubeRetrievalRequest& req,
    const std::function<void(std::uint64_t)>& on_progress,
    Transporter& transport) {

    YouTubeRetrievalResult out;
    out.staged = req.dest;
    out.provider.offer_local_import = true;

    if (req.url.empty()) {
        out.provider.outcome = ProviderOutcome::invalid_url;
        return out;
    }
    std::atomic<bool> cancel_fallback(false);
    const std::atomic<bool>& cancelled = req.cancelled ? *req.cancelled : cancel_fallback;

    DownloadResult dl = transport.fetch(req.url, req.dest, cancelled);
    out.bytes = dl.bytes;
    if (on_progress) on_progress(dl.bytes);

    switch (dl.status) {
        case HttpStatus::ok:
            out.provider.outcome = ProviderOutcome::ok;
            out.provider.display_title = req.display_hint; // validated later via decode
            out.staged_exists = true;
            break;
        case HttpStatus::cancelled:
            out.provider.outcome = ProviderOutcome::cancelled;
            std::filesystem::remove(req.dest); // delete partial
            break;
        case HttpStatus::rate_limited:
            out.provider.outcome = ProviderOutcome::rate_limited;
            out.provider.retry_after_seconds = dl.retry_after_seconds;
            std::filesystem::remove(req.dest);
            break;
        case HttpStatus::denied:
            out.provider.outcome = ProviderOutcome::denied_access;
            std::filesystem::remove(req.dest);
            break;
        case HttpStatus::invalid_url:
            out.provider.outcome = ProviderOutcome::invalid_url;
            std::filesystem::remove(req.dest);
            break;
        case HttpStatus::http_error:
        case HttpStatus::network:
        case HttpStatus::io:
        default:
            out.provider.outcome = ProviderOutcome::network_interruption;
            std::filesystem::remove(req.dest);
            break;
    }
    // Offer local import on any failure (FR-013).
    if (out.provider.outcome != ProviderOutcome::ok) out.provider.offer_local_import = true;
    return out;
}

} // namespace mm