// export_test.cpp - export pipeline (T027, T030-T033).
#include "Jobs/duration_policy.h"
#include "Export/export_util.h"
#include "Export/publish.h"
#include "Export/raw_export.h"
#include "Export/verify_export.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

namespace fs = std::filesystem;

static std::vector<float> make_stereo(std::size_t nframes) {
    std::vector<float> s(nframes * 2);
    for (std::size_t i = 0; i < nframes; ++i) {
        s[2 * i] = 0.5f * std::sin(0.001f * static_cast<float>(i));
        s[2 * i + 1] = 0.25f * std::cos(0.002f * static_cast<float>(i));
    }
    return s;
}

int main() {
    // ---- T027 duration policy ----------------------------------------------
    CHECK(evaluate_duration(7200ULL * 48000ULL, 48000ULL) == DurationDecision::ok); // 2:00:00 exact
    CHECK(evaluate_duration(7200ULL * 48000ULL + 1ULL, 48000ULL) == DurationDecision::exceeds_default); // 2:00:01
    CHECK(evaluate_duration(0, 48000) == DurationDecision::invalid);
    CHECK(default_limit_frames(48000) == 7200ULL * 48000ULL);

    // ---- T032 output length / RF64 -----------------------------------------
    // Same rate => identity.
    CHECK(export_length(1000, 48000, 48000) == 1000);
    // 48k -> 96k doubles.
    CHECK(export_length(1000, 48000, 96000) == 2000);
    // 2:00:00 48k -> 96k: 345,600,000 * 2.
    CHECK(export_length(7200ULL * 48000ULL, 48000, 96000) == 2ULL * 7200ULL * 48000ULL);

    // RF64: 2h stereo 96k 32-bit float exceeds 4 GiB.
    // frames = 2*7200*96000 = 1,382,400,000; *8 B/frame = 11,059,200,000 > 4 GiB.
    CHECK(needs_rf64(1ULL * 60 * 60 * 2 * 96000ULL, 96000, 2, ExportDepth::bit32_float));
    // Small file does not.
    CHECK(!needs_rf64(1000, 44100, 2, ExportDepth::bit24));
    CHECK(!needs_rf64(44100, 44100, 2, ExportDepth::bit24));

    // ---- T030 raw WAV export + T031 verification round-trip ----------------
    fs::path wd = fs::temp_directory_path() / "mm_export_test";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd / "src", ec);
    fs::path src = wd / "src" / "vocals.f32";
    auto samples = make_stereo(5000);
    { std::ofstream f(src, std::ios::binary); f.write((const char*)samples.data(), (std::streamsize)(samples.size()*sizeof(float))); }

    ExportSettings st;
    st.format = ExportFormat::wav;
    st.source_rate = 44100;
    st.depth = ExportDepth::bit24; // default

    // Build targets + staging dir.
    fs::path staging = wd / "staging";
    std::vector<RawTarget> targets;
    targets.push_back({"vocals", src, staging / "vocals.wav"});

    ExportResult er;
    bool ok = write_export_files(st, 5000, targets, staging, er);
    CHECK(ok); CHECK(er.ok);

    // Verify: expected rate/frames/channels.
    auto vr = verify_export(targets, 44100, 5000, 2);
    CHECK(vr.ok); CHECK(vr.frames == 5000);

    // ---- T033 publish (atomic no-replace) ----------------------------------
    fs::path dest_parent = wd / "dest";
    fs::create_directories(dest_parent, ec);
    auto pub = publish_folder(staging, dest_parent, "Take");
    CHECK(pub.ok); CHECK(fs::is_regular_file(pub.published / "vocals.wav"));
    CHECK(!fs::exists(staging)); // staging moved

    // No-replace: a second publish to same name must fail and leave intact.
    auto pub2 = publish_folder(pub.published, dest_parent, "Take");
    CHECK(!pub2.ok);
    CHECK(fs::is_regular_file(dest_parent / "Take" / "vocals.wav"));

    // ---- FLAC: written and verified, or an honest error without an encoder --
    ExportSettings st2 = st; st2.format = ExportFormat::flac;
    fs::path staging2 = wd / "staging2";
    std::vector<RawTarget> t2{{"vocals", src, staging2 / "vocals.flac"}};
    ExportResult er2;
    CHECK(write_export_files(st2, 5000, t2, staging2, er2) == flac_export_available());
    if (flac_export_available()) {
        CHECK(verify_export(t2, 44100, 5000, 2).ok);
        CHECK(!verify_export(t2, 48000, 5000, 2).ok);
        CHECK(!verify_export(t2, 44100, 5001, 2).ok);
    } else {
        CHECK(!er2.message.empty());
    }

    // ---- Audio over full scale is refused for integers, kept by float ------
    {
        ChannelData hot; hot.samples = {0.0f, 0.5f, 1.5f, -1.2f};
        ExportSettings h; h.source_rate = 44100;
        std::string e; float over = 0;
        CHECK(!write_audio_file(hot, h, 2, wd / "hot.wav", e, &over));
        CHECK(over > 3.5f && over < 3.7f && e.find("would clip") != std::string::npos);
        h.depth = ExportDepth::bit32_float;
        CHECK(write_audio_file(hot, h, 2, wd / "hot.wav", e, &over));
        std::ifstream in(wd / "hot.wav", std::ios::binary);
        in.seekg(44 + 8);
        float v = 0; in.read(reinterpret_cast<char*>(&v), 4);
        CHECK(v == 1.5f);
    }

    fs::remove_all(wd, ec);
    std::puts("export_test: OK");
    return 0;
}