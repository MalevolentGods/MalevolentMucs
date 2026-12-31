// audio_decode_test.cpp - FFmpeg decode + timeline storage (T014, T015).
#include "Audio/decode.h"
#include "Audio/timeline.h"
#include "Export/raw_export.h"
#include "Tests/Support/env.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_audio_decode";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // ---- Generate a mono 16-bit WAV with a known tone ----------------------
    const std::uint64_t N = 4410;
    std::vector<float> mono(N);
    for (std::uint64_t i = 0; i < N; ++i) mono[i] = 0.5f * std::sin(2*3.14159f*440*i/44100);

    // Cast to a stereo ChannelData (decoder is mono/stereo aware; write one).
    ChannelData cd; cd.channels = 1; cd.samples = mono;
    fs::path wav = wd / "tone.wav";
    std::string err;
    CHECK(write_one_wav(cd, 44100, ExportDepth::bit24, wav, err));

    // ---- T014: decode the WAV back -----------------------------------------
    DecodedTrack dt = decode_media(wav);
    if (!dt.ok) {
        // This host builds without FFmpeg in the non-engine config; skip.
        if (dt.error == DecodeError::unsupported) {
            std::puts("audio_decode_test: SKIPPED (FFmpeg not linked)");
            return 0;
        }
        std::fprintf(stderr, "decode failed: %s\n", dt.message.c_str());
        return 1;
    }
    CHECK(dt.ok);
    CHECK(dt.rate == 44100);
    CHECK(dt.channels == 1);          // mono preserved
    CHECK(dt.frames == N);            // exact decoded frame count (post priming)
    CHECK(dt.samples.size() == N * 1);
    // finite + roughly the tone (first nonzero sample magnitude > 0)
    bool finite = true; float peak = 0.0f;
    for (auto s : dt.samples) { if (std::isnan(s)||std::isinf(s)){finite=false;break;} if (std::fabs(s)>peak) peak=std::fabs(s); }
    CHECK(finite);
    CHECK(peak > 0.05f);              // not silence

    // ---- Empty/corrupt/no-audio rejected with a reason ---------------------
    {
        fs::path empty = wd / "empty.wav"; { std::ofstream f(empty, std::ios::binary); }
        DecodedTrack de = decode_media(empty);
        CHECK(!de.ok);
        CHECK(!de.message.empty());
    }

    // ---- T015: timeline store/load/discard ---------------------------------
    TimelineHandle h;
    h.recording_id = "rec-test-1";
    h.frames = dt.frames;
    h.rate = dt.rate;
    h.channels = dt.channels;
    std::string terr;
    // honor a dedicated cache dir for the test.
    test::set_env("MM_CACHE_DIR", (wd / "cache").string().c_str());
    CHECK(timeline_store(h, dt.samples, terr));

    std::vector<float> loaded;
    CHECK(timeline_load(h, loaded, terr));
    CHECK(loaded.size() == dt.samples.size());
    bool same = loaded.size() == dt.samples.size();
    for (std::size_t i = 0; same && i < loaded.size(); ++i)
        if (std::fabs(loaded[i] - dt.samples[i]) > 1e-12f) same = false;
    CHECK(same);

    CHECK(timeline_discard(h, terr));

    fs::remove_all(wd, ec);
    std::puts("audio_decode_test: OK");
    return 0;
}