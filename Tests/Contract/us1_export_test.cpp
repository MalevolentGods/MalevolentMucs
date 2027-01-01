// us1_export_test.cpp - US1 export settings contract (T021; spec US1 AS4,
// FR-011/FR-012, desktop.md Export settings).
//
// Offline contract test for the export settings matrix:
//   - Defaults are Match Source + 24-bit (FR-011).
//   - Rates offered: Match Source, 44.1, 48, 88.2, 96 kHz.
//   - WAV depth: 16-bit int, 24-bit int, 32-bit float (float WAV offered).
//   - FLAC depth: 16-bit, 24-bit only (32-bit float FLAC is invalid and thus
//     not offered); builds without the FLAC encoder return an error
//     error (research §4) rather than a bogus file.
//   - All files in one export share the same settings.
//   - Export length derives from the decoded timeline, and RF64 is selected when
//     a WAV would exceed the classic RIFF 4 GiB limit.
#include "Audio/mix_table.h"
#include "Audio/resample.h"
#include "Export/export_util.h"
#include "Export/raw_export.h"
#include "Export/verify_export.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

static std::vector<float> signal(std::size_t n) {
    std::vector<float> s(n * 2);
    for (std::size_t i = 0; i < n; ++i) { s[2*i]=0.5f*std::sin(0.01f*(float)i); s[2*i+1]=0.25f*std::cos(0.02f*(float)i); }
    return s;
}

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_us1_export";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    const std::uint64_t N = 1000;
    auto samples = signal(N);
    fs::path src = wd / "src"; fs::create_directories(src, ec);
    fs::path stem_in = src / "vocals.f32";
    { std::ofstream f(stem_in, std::ios::binary); f.write((const char*)samples.data(), (std::streamsize)(samples.size()*sizeof(float))); }

    // ---- Defaults: Match Source + 24-bit (FR-011) --------------------------
    ExportSettings def;
    CHECK(def.format == ExportFormat::wav);
    CHECK(!def.target_rate.has_value());       // Match Source
    CHECK(def.depth == ExportDepth::bit24);
    CHECK(def.resolved_rate() == 44100);        // source rate when no target

    // ---- Rates offered: Match Source + 44.1/48/88.2/96 ---------------------
    // A settings object with a target must resolve to that rate.
    {
        ExportSettings s; s.source_rate = 48000;
        s.target_rate = 96000; CHECK(s.resolved_rate() == 96000);
        s.target_rate = 44100; CHECK(s.resolved_rate() == 44100);
        s.target_rate = 88200; CHECK(s.resolved_rate() == 88200);
        s.target_rate = 48000; CHECK(s.resolved_rate() == 48000);
        s.target_rate = std::nullopt; CHECK(s.resolved_rate() == 48000); // Match Source
    }

    // ---- WAV depth matrix: 16/24 int + 32-bit float, Match Source ----------
    {
        const ExportDepth depths[] = {ExportDepth::bit16, ExportDepth::bit24, ExportDepth::bit32_float};
        for (ExportDepth depth : depths) {
            fs::path stg = wd / ("d" + std::to_string((int)depth));
            fs::create_directories(stg, ec);
            ExportSettings s; s.source_rate = 44100; s.depth = depth;
            s.target_rate = std::nullopt; // Match Source
            std::vector<RawTarget> t;
            fs::path out = stg / "vocals.wav";
            t.push_back({"vocals", stem_in, out});
            ExportResult r;
            CHECK(write_export_files(s, N, t, stg, r));
            CHECK(r.ok);
            auto vr = verify_export(t, 44100, N, 2);
            CHECK(vr.ok);
            CHECK(vr.frames == N);
        }
    }

    // ---- Every rate, format and depth gives the exact length (SC-011) --------
    for (FrameRate rate : {44100, 48000, 88200, 96000})
        for (ExportFormat format : {ExportFormat::wav, ExportFormat::flac})
            for (ExportDepth depth : {ExportDepth::bit16, ExportDepth::bit24, ExportDepth::bit32_float}) {
                ExportSettings s; s.source_rate = 44100; s.target_rate = rate; s.format = format; s.depth = depth;
                const bool flac = format == ExportFormat::flac;
                const bool possible = s.valid() && (!flac || flac_export_available())
                                      && (rate == 44100 || rate_conversion_available());
                fs::path stg = wd / "matrix"; fs::remove_all(stg, ec); fs::create_directories(stg, ec);
                std::vector<RawTarget> t = {{"vocals", stem_in, stg / (flac ? "vocals.flac" : "vocals.wav")}};
                const FrameCount out_frames = export_length(N, 44100, rate);
                ExportResult r;
                CHECK(write_export_files(s, out_frames, t, stg, r) == possible);
                if (possible) CHECK(verify_export(t, rate, out_frames, 2).ok);
                else CHECK(!r.message.empty()); // honest: no silent misalignment
            }

    // ---- FLAC: 32-bit float invalid; only 16/24 offered; honest error -------
    {
        ExportSettings s24; s24.format = ExportFormat::flac; s24.depth = ExportDepth::bit24;
        CHECK(s24.valid());
        ExportSettings s16; s16.format = ExportFormat::flac; s16.depth = ExportDepth::bit16;
        CHECK(s16.valid());
        ExportSettings sf;  sf.format = ExportFormat::flac; sf.depth = ExportDepth::bit32_float;
        CHECK(!sf.valid()); // FLAC never offers 32-bit float
    }

    // ---- Same settings shared across a set (FR-011) -------------------------
    {
        // Multiple targets all get identical settings (they share the one
        // `settings` object passed to write_export_files).
        fs::path stg = wd / "set"; fs::create_directories(stg, ec);
        ExportSettings s; s.source_rate = 44100; s.depth = ExportDepth::bit16; s.target_rate = std::nullopt;
        std::vector<std::string> labels = {"vocals","drums"};
        std::vector<RawTarget> t;
        for (auto& lbl : labels) t.push_back({lbl, stem_in, stg / (lbl + ".wav")});
        ExportResult r;
        CHECK(write_export_files(s, N, t, stg, r));
        CHECK(r.ok);
        for (auto& x : t) { auto vr = verify_export({x}, 44100, N, 2); CHECK(vr.ok); }
    }

    // ---- Every stage stops when it is cancelled -------------------------------
    {
        const std::atomic<bool> yes{true};
        ChannelData cd;
        cd.samples = signal(1000);
        ExportSettings s; // 44.1 kHz, 24-bit WAV
        std::string e;
        std::vector<float> r;
        CHECK(write_audio_file(cd, s, 1000, wd / "stop.wav", e));
        CHECK(!verify_export({{"stop", {}, wd / "stop.wav"}}, 44100, 1000, 2, &yes).ok);
        CHECK(!write_audio_file(cd, s, 1000, wd / "stop.wav", e, nullptr, &yes));
        CHECK(!write_one_wav(cd, 44100, ExportDepth::bit32_float, wd / "stop.wav", e, false, &yes));
        CHECK(!resample_stereo(cd.samples, 44100, 48000, 1088, r, e, &yes));
        StemBuffer b{"vocals", cd.samples, 1000};
        CHECK(!render_mix(AuditionMix({"vocals"}), {b}).empty() && render_mix(AuditionMix({"vocals"}), {b}, &yes).empty());
    }

    // ---- RF64 selected when WAV would exceed 4 GiB --------------------------
    {
        // 2 h stereo 96k 32-bit float => 11 GB sample data => RF64 needed.
        FrameCount frames = 2ULL * 3600ULL * 96000ULL;
        CHECK(needs_rf64(frames, 96000, 2, ExportDepth::bit32_float));
        // small file does not.
        CHECK(!needs_rf64(N, 44100, 2, ExportDepth::bit24));

        // The large-file header, on a small file: 36 bytes of ds64, then 32-bit
        // size fields that point to it (EBU Tech 3306).
        ChannelData cd;
        cd.samples = signal(1000);
        const fs::path p = wd / "large.wav";
        std::string err;
        CHECK(write_one_wav(cd, 96000, ExportDepth::bit24, p, err, /*force_rf64*/true));
        std::ifstream in(p, std::ios::binary);
        const std::string b{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        const auto u = [&](std::size_t at, int n) {
            std::uint64_t v = 0;
            for (int i = 0; i < n; ++i) v |= std::uint64_t{static_cast<unsigned char>(b[at + (std::size_t)i])} << (8 * i);
            return v;
        };
        CHECK(b.size() == 80 + 6000);
        CHECK(b.substr(0, 4) == "RF64" && u(4, 4) == 0xFFFFFFFF && b.substr(8, 8) == "WAVEds64" && u(16, 4) == 28);
        CHECK(u(20, 8) == b.size() - 8 && u(28, 8) == 6000 && u(36, 8) == 1000 && u(44, 4) == 0);
        CHECK(b.substr(48, 4) == "fmt " && b.substr(72, 4) == "data" && u(76, 4) == 0xFFFFFFFF);
        const RawTarget t{"large", {}, p};
        CHECK(verify_export({t}, 96000, 1000, 2).ok);
        CHECK(!verify_export({t}, 96000, 1001, 2).ok);
        fs::resize_file(p, b.size() - 6);
        CHECK(!verify_export({t}, 96000, 1000, 2).ok);
    }

    fs::remove_all(wd, ec);
    std::puts("us1_export_test: OK");
    return 0;
}