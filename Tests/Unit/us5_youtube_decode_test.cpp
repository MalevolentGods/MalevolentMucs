// us5_youtube_decode_test.cpp - YouTube decode routing (T046; FR-013).
#include "Import/youtube_decode.h"
#include "Export/raw_export.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_youtube_decode";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // ---- Healthy media -> authoritative duration + rate ---------------------
    {
        const std::uint64_t N = 4410;
        std::vector<float> mono(N);
        for (std::uint64_t i = 0; i < N; ++i) mono[i] = 0.5f * std::sin(2*3.14159f*440*i/44100);
        ChannelData cd; cd.channels = 1; cd.samples = mono;
        fs::path wav = wd / "video-audio.wav";
        std::string e;
        if (!write_one_wav(cd, 44100, ExportDepth::bit24, wav, e)) {
            std::puts("us5_youtube_decode_test: SKIPPED (export writer unavailable)");
            return 0;
        }
        auto o = decode_youtube_media(wav);
        if (o.decoded_frames.has_value()) {
            CHECK(o.origin == DecodedOrigin::ok);
            CHECK(o.sample_rate.has_value() && *o.sample_rate == 44100);
            CHECK(o.decoded_frames.has_value() && *o.decoded_frames == N);
            CHECK(o.channels == 1);
            CHECK(o.provider.outcome == ProviderOutcome::ok);
            // duration hint == N/rate seconds in ms
            CHECK(o.provider.duration_hint_ms.has_value());
            CHECK(*o.provider.duration_hint_ms == 100);
        } else {
            // FFmpeg not linked on this build -> safe failure, still offers local.
            CHECK(o.provider.offer_local_import);
        }
    }

    // ---- Missing file -> safe failure, offers local import ------------------
    {
        auto o = decode_youtube_media(wd / "no-such-file.mp4");
        CHECK(o.origin == DecodedOrigin::cannot_open);
        CHECK(o.provider.outcome == ProviderOutcome::invalid_media);
        CHECK(o.provider.offer_local_import); // always offer local (FR-013)
    }

    // ---- Empty/corrupt file -> invalid_media + local import offer -----------
    {
        fs::path bad = wd / "bad.mp4";
        { std::ofstream f(bad, std::ios::binary); } // empty
        auto o = decode_youtube_media(bad);
        CHECK(!o.decoded_frames.has_value());
        CHECK(o.provider.outcome == ProviderOutcome::invalid_media);
        CHECK(o.provider.offer_local_import);
    }

    fs::remove_all(wd, ec);
    std::puts("us5_youtube_decode_test: OK");
    return 0;
}