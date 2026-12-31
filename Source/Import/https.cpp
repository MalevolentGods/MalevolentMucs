// https.cpp - bounded HTTPS downloads from GitHub (libcurl).
#include "Import/https.h"

#include <fstream>
#include <memory>

#if defined(MM_HAVE_LIBCURL)
#include <curl/curl.h>
#endif

namespace mm {
#if !defined(MM_HAVE_LIBCURL)

HttpResponse https_get(const HttpRequest&) { return {}; }

#else
namespace {

bool host_allowed(const std::string& url) {
    for (const char* prefix : {"https://github.com/", "https://release-assets.githubusercontent.com/",
                               "https://objects.githubusercontent.com/"})
        if (url.rfind(prefix, 0) == 0) return true;
    return false;
}

struct Transfer {
    const HttpRequest& req;
    std::ofstream file;
    std::string body;
    std::uint64_t bytes = 0;
    bool too_large = false, disk_error = false;
    long code = 0;
};

std::size_t on_data(char* data, std::size_t size, std::size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    const std::size_t n = size * count;
    t.bytes += n;
    if (t.bytes > t.req.max_bytes) { t.too_large = true; return 0; }
    if (t.req.file.empty()) { t.body.append(data, n); return n; }
    t.file.write(data, static_cast<std::streamsize>(n));
    if (!t.file) { t.disk_error = true; return 0; }
    return n;
}

int on_transfer(void* user, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) {
    auto& t = *static_cast<Transfer*>(user);
    if (t.req.cancelled && t.req.cancelled()) return 1;
    if (t.req.on_progress && total > 0)
        t.req.on_progress(static_cast<std::uint64_t>(done), static_cast<std::uint64_t>(total));
    return 0;
}

} // namespace

HttpResponse https_get(const HttpRequest& req) {
    static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    HttpResponse out;
    std::string url = req.url;
    for (int hop = 0; ready && hop < 6; ++hop) {
        if (!host_allowed(url)) { out.status = HttpStatus::refused; return out; }
        std::unique_ptr<CURL, void (*)(CURL*)> h(curl_easy_init(), [](CURL* c) { curl_easy_cleanup(c); });
        if (!h) return out;
        Transfer t{req, {}, {}, 0, false, false, 0};
        if (!req.file.empty()) {
            t.file.open(req.file, std::ios::binary | std::ios::trunc);
            if (!t.file) { out.status = HttpStatus::disk; return out; }
        }
        curl_easy_setopt(h.get(), CURLOPT_URL, url.c_str());
        curl_easy_setopt(h.get(), CURLOPT_USERAGENT, "MalevolentMucs");
        curl_easy_setopt(h.get(), CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(h.get(), CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(h.get(), CURLOPT_LOW_SPEED_LIMIT, 1L); // give up after 30 silent seconds
        curl_easy_setopt(h.get(), CURLOPT_LOW_SPEED_TIME, 30L);
        curl_easy_setopt(h.get(), CURLOPT_WRITEFUNCTION, on_data);
        curl_easy_setopt(h.get(), CURLOPT_WRITEDATA, &t);
        curl_easy_setopt(h.get(), CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h.get(), CURLOPT_XFERINFOFUNCTION, on_transfer);
        curl_easy_setopt(h.get(), CURLOPT_XFERINFODATA, &t);

        const CURLcode rc = curl_easy_perform(h.get());
        curl_easy_getinfo(h.get(), CURLINFO_RESPONSE_CODE, &t.code);
        if (req.cancelled && req.cancelled()) { out.status = HttpStatus::cancelled; return out; }
        if (!req.file.empty()) {
            t.file.close();
            if (!t.file) t.disk_error = true;
        }
        if (t.disk_error) { out.status = HttpStatus::disk; return out; }
        if (t.too_large) { out.status = HttpStatus::refused; return out; }
        if (rc != CURLE_OK) return out;

        if (t.code >= 300 && t.code < 400) {
            char* next = nullptr;
            curl_easy_getinfo(h.get(), CURLINFO_REDIRECT_URL, &next);
            if (!next) { out.status = HttpStatus::refused; return out; }
            url = next;
            if (!req.follow_redirects) {
                out.status = HttpStatus::ok;
                out.redirect = url;
                return out;
            }
            continue;
        }
        out.status = t.code == 200 ? HttpStatus::ok : HttpStatus::refused;
        out.body = std::move(t.body);
        return out;
    }
    return out;
}

#endif
} // namespace mm
