// https.cpp - bounded HTTPS downloads from GitHub, with libcurl or, on Windows,
// WinHTTP. Both check certificates the normal way.
#include "Import/https.h"

#include <fstream>
#include <memory>
#include <utility>

#if defined(MM_HAVE_LIBCURL)
#include <curl/curl.h>
#elif defined(MM_HAVE_WINHTTP)
#include "Platform/win_launch.h"

#include <winhttp.h>

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <vector>
#endif

namespace mm {
#if !defined(MM_HAVE_LIBCURL) && !defined(MM_HAVE_WINHTTP)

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

// Takes the next piece of the body; false stops the transfer.
bool receive(Transfer& t, const char* data, std::size_t n) {
    t.bytes += n;
    if (t.bytes > t.req.max_bytes) { t.too_large = true; return false; }
    if (t.req.file.empty()) { t.body.append(data, n); return true; }
    t.file.write(data, static_cast<std::streamsize>(n));
    if (!t.file) t.disk_error = true;
    return !t.disk_error;
}

// One request without following redirects. Fills t.code, and `next` with the
// target of a redirect. False when it did not finish.
#if defined(MM_HAVE_LIBCURL)

std::size_t on_data(char* data, std::size_t size, std::size_t count, void* user) {
    return receive(*static_cast<Transfer*>(user), data, size * count) ? size * count : 0;
}

int on_transfer(void* user, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) {
    auto& t = *static_cast<Transfer*>(user);
    if (t.req.cancelled && t.req.cancelled()) return 1;
    if (t.req.on_progress && total > 0)
        t.req.on_progress(static_cast<std::uint64_t>(done), static_cast<std::uint64_t>(total));
    return 0;
}

bool perform(const std::string& url, Transfer& t, std::string& next) {
    static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    if (!ready) return false;
    std::unique_ptr<CURL, void (*)(CURL*)> h(curl_easy_init(), [](CURL* c) { curl_easy_cleanup(c); });
    if (!h) return false;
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
    char* target = nullptr;
    curl_easy_getinfo(h.get(), CURLINFO_REDIRECT_URL, &target);
    if (target) next = target;
    return rc == CURLE_OK;
}

#else

// WinHTTP runs asynchronously here, so that a cancel does not wait for a silent
// server. Its threads report to on_status().
struct Async {
    std::mutex m;
    std::condition_variable cv;
    DWORD event = 0, value = 0;
    bool closed = false;
};

void CALLBACK on_status(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD length) {
    auto* a = reinterpret_cast<Async*>(context);
    if (!a) return;
    std::lock_guard l(a->m); // held while notifying: `a` may go away once `closed` is seen
    switch (status) {
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: a->closed = true; break;
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: a->event = status; break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: a->event = status; a->value = length; break;
        default: return;
    }
    a->cv.notify_all();
}

struct Internet {
    HINTERNET h = nullptr;
    ~Internet() { if (h) WinHttpCloseHandle(h); }
};

struct Request {
    Async async;
    HINTERNET h = nullptr;
    bool reports = false;
    ~Request() {
        if (!h) return;
        WinHttpCloseHandle(h);
        std::unique_lock l(async.m);
        if (reports) async.cv.wait(l, [this] { return async.closed; });
    }
    // Waits for `event`; false on an error or a cancel.
    bool wait(DWORD event, const Transfer& t) {
        std::unique_lock l(async.m);
        while (async.event == 0) {
            async.cv.wait_for(l, std::chrono::milliseconds(100));
            l.unlock();
            const bool stop = t.req.cancelled && t.req.cancelled();
            l.lock();
            if (stop) return false;
        }
        return std::exchange(async.event, 0) == event;
    }
    std::wstring header(DWORD which) const {
        DWORD bytes = 0;
        WinHttpQueryHeaders(h, which, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return {};
        std::wstring s(bytes / sizeof(wchar_t), L'\0');
        if (!WinHttpQueryHeaders(h, which, WINHTTP_HEADER_NAME_BY_INDEX, s.data(), &bytes, WINHTTP_NO_HEADER_INDEX)) return {};
        s.resize(bytes / sizeof(wchar_t));
        return s;
    }
};

bool perform(const std::string& url, Transfer& t, std::string& next) {
    const std::string rest = url.substr(8); // after "https://", see host_allowed()
    const auto slash = rest.find('/');
    Internet session, connection;
    Request r;
    session.h = WinHttpOpen(L"MalevolentMucs", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!session.h) return false;
    WinHttpSetTimeouts(session.h, 15000, 15000, 30000, 30000);
    if (WinHttpSetStatusCallback(session.h, on_status, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0)
        == WINHTTP_INVALID_STATUS_CALLBACK) return false;
    connection.h = WinHttpConnect(session.h, win::widen(rest.substr(0, slash)).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection.h) return false;
    r.h = WinHttpOpenRequest(connection.h, L"GET", win::widen(rest.substr(slash)).c_str(), nullptr, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE);
    if (!r.h) return false;
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(&r.async);
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    r.reports = WinHttpSetOption(r.h, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) != 0;
    if (!r.reports || !WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off)) return false;

    if (!WinHttpSendRequest(r.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, context)
        || !r.wait(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, t) || !WinHttpReceiveResponse(r.h, nullptr)
        || !r.wait(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, t))
        return false;
    t.code = std::wcstol(r.header(WINHTTP_QUERY_STATUS_CODE).c_str(), nullptr, 10);
    if (t.code >= 300 && t.code < 400) {
        for (wchar_t c : r.header(WINHTTP_QUERY_LOCATION)) next.push_back(c < 128 ? static_cast<char>(c) : '?');
        if (!next.empty() && next[0] == '/') next = url.substr(0, 8 + slash) + next;
        return true;
    }
    const std::uint64_t total = std::wcstoull(r.header(WINHTTP_QUERY_CONTENT_LENGTH).c_str(), nullptr, 10);
    std::vector<char> buf(65536);
    while (true) {
        if (!WinHttpReadData(r.h, buf.data(), static_cast<DWORD>(buf.size()), nullptr)
            || !r.wait(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, t))
            return false;
        const DWORD n = r.async.value;
        if (n == 0) return total == 0 || t.bytes == total;
        if (!receive(t, buf.data(), n)) return false;
        if (t.req.on_progress && total > 0) t.req.on_progress(t.bytes, total);
    }
}

#endif

} // namespace

HttpResponse https_get(const HttpRequest& req) {
    HttpResponse out;
    std::string url = req.url;
    for (int hop = 0; hop < 6; ++hop) {
        if (!host_allowed(url)) { out.status = HttpStatus::refused; return out; }
        Transfer t{req, {}, {}, 0, false, false, 0};
        if (!req.file.empty()) {
            t.file.open(req.file, std::ios::binary | std::ios::trunc);
            if (!t.file) { out.status = HttpStatus::disk; return out; }
        }
        std::string next;
        const bool finished = perform(url, t, next);
        if (req.cancelled && req.cancelled()) { out.status = HttpStatus::cancelled; return out; }
        if (!req.file.empty()) {
            t.file.close();
            if (!t.file) t.disk_error = true;
        }
        if (t.disk_error) { out.status = HttpStatus::disk; return out; }
        if (t.too_large) { out.status = HttpStatus::refused; return out; }
        if (!finished) return out;

        if (t.code >= 300 && t.code < 400) {
            if (next.empty()) { out.status = HttpStatus::refused; return out; }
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
