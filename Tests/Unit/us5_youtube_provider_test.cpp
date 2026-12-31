// us5_youtube_provider_test.cpp - YouTube retrieval orchestrator (T045;
// contracts/acquisition.md). Development test-double only (quickstart allows a
// test double for development; it does NOT produce release evidence).
#include "Import/youtube_provider.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

// A deterministic Transporter fake: serves bytes, or fails in a requested way.
class StubTransporter final : public Transporter {
public:
    HttpStatus mode = HttpStatus::ok;
    std::uint64_t bytes = 0;
    bool honour_cancel = false;
    const char* name() const override { return "stub"; }
    DownloadResult fetch(const std::string&, const fs::path& dest,
                         const std::atomic<bool>& cancelled) override {
        if (honour_cancel && cancelled.load(std::memory_order_relaxed))
            return {HttpStatus::cancelled, 0, std::nullopt, "cancelled"};
        if (mode != HttpStatus::ok) {
            DownloadResult r; r.status = mode;
            if (mode == HttpStatus::rate_limited) r.retry_after_seconds = 30;
            r.safe_error = "stub failure"; return r;
        }
        std::ofstream f(dest, std::ios::binary);
        std::string data(bytes, 'x');
        f.write(data.data(), (std::streamsize)data.size());
        DownloadResult r; r.status = HttpStatus::ok; r.bytes = bytes; return r;
    }
};

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_youtube_provider";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // ---- OK: private closed staging file with bytes ------------------------
    {
        StubTransporter tr; tr.bytes = 4096;
        YouTubeRetrievalRequest req;
        req.url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
        req.request_id = "rq-1";
        req.dest = wd / "video.mp4";
        std::uint64_t reported = 0;
        auto out = retrieve_youtube_media(req, [&](std::uint64_t b){ reported = b; }, tr);
        CHECK(out.provider.outcome == ProviderOutcome::ok);
        CHECK(out.staged_exists);
        CHECK(fs::is_regular_file(req.dest));
        CHECK(fs::file_size(req.dest) == 4096);
        CHECK(out.bytes == 4096);
        CHECK(reported == 4096);
    }

    // ---- Cancellation: partial file deleted --------------------------------
    {
        StubTransporter tr; tr.bytes = 0; tr.honour_cancel = true;
        std::atomic<bool> cancel{true};
        YouTubeRetrievalRequest req;
        req.url = "https://www.youtube.com/watch?v=abc";
        req.dest = wd / "cancel.mp4";
        req.cancelled = &cancel;
        auto out = retrieve_youtube_media(req, nullptr, tr);
        CHECK(out.provider.outcome == ProviderOutcome::cancelled);
        CHECK(!fs::exists(req.dest));           // partial removed
        CHECK(out.provider.offer_local_import); // offer a local alternative
    }

    // ---- Rate-limited: safe category + retry-after + local import ----------
    {
        StubTransporter tr; tr.mode = HttpStatus::rate_limited; tr.bytes = 0;
        YouTubeRetrievalRequest req;
        req.url = "https://youtu.be/xyz"; req.dest = wd / "rl.mp4";
        std::ofstream(wd / "rl.mp4", std::ios::binary) << "partial";
        auto out = retrieve_youtube_media(req, nullptr, tr);
        CHECK(out.provider.outcome == ProviderOutcome::rate_limited);
        CHECK(out.provider.retry_after_seconds.has_value() && *out.provider.retry_after_seconds == 30);
        CHECK(!fs::exists(req.dest));           // partial deleted
        CHECK(out.provider.offer_local_import);
    }

    // ---- Network failure: safe category, partial removed -------------------
    {
        StubTransporter tr; tr.mode = HttpStatus::network;
        YouTubeRetrievalRequest req;
        req.url = "https://www.youtube.com/watch?v=net"; req.dest = wd / "net.mp4";
        auto out = retrieve_youtube_media(req, nullptr, tr);
        CHECK(out.provider.outcome == ProviderOutcome::network_interruption);
        CHECK(!fs::exists(req.dest));
        CHECK(out.provider.offer_local_import);
    }

    // ---- Empty URL rejected before transport -------------------------------
    {
        StubTransporter tr;
        YouTubeRetrievalRequest req; req.url = ""; req.dest = wd / "e.mp4";
        auto out = retrieve_youtube_media(req, nullptr, tr);
        CHECK(out.provider.outcome == ProviderOutcome::invalid_url);
    }

    fs::remove_all(wd, ec);
    std::puts("us5_youtube_provider_test: OK");
    return 0;
}