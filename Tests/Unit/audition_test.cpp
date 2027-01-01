// audition_test.cpp - US3 audition/mixing (T049-T053; FR-009/010/011).
#include "Audio/ab_comparison.h"
#include "Audio/audition_mix.h"
#include "Audio/mix_table.h"
#include "Audio/stereo_source.h"
#include "Audio/waveforms.h"
#include "Export/mix_render.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

static std::vector<float> sine(std::size_t nframes, float amp) {
    std::vector<float> s(nframes * 2);
    for (std::size_t i = 0; i < nframes; ++i) { s[2*i]=amp*std::sin(0.001f*float(i)); s[2*i+1]=amp*std::sin(0.001f*float(i)); }
    return s;
}

int main() {
    // ---- T049 AuditionMix: unity at start, FR-010 audibility ---------------
    AuditionMix mix({"vocals","drums","bass","other"});
    CHECK(mix.gain("vocals") == 1.0f);
    CHECK(mix.audible("vocals")); // all switches off => all audible
    CHECK(mix.audible("drums"));

    mix.set_solo("vocals", true);
    CHECK(mix.audible("vocals"));
    CHECK(!mix.audible("drums")); // solo excludes others

    mix.set_mute("vocals", true);
    CHECK(!mix.audible("vocals")); // muted solo still silent
    mix.set_solo("vocals", false);
    mix.set_mute("vocals", false);

    // ---- T051 render_mix: gain/mute/solo -----------------------------------
    std::size_t N = 1000;
    std::vector<StemBuffer> stems;
    stems.push_back({"vocals", sine(N, 0.5f), N});
    stems.push_back({"drums",  sine(N, 0.4f), N});
    stems.push_back({"bass",   sine(N, 0.3f), N});

    AuditionMix m2({"vocals","drums","bass"});
    auto full = render_mix(m2, stems);
    CHECK(full.size() == N * 2);
    // All audible at unity: out = sum => at frame 0, all sins ~0, so check a mid-frame magnitude ~ (0.5+0.4+0.3)*sin
    float mid = full[N]; // frame index N? actually frame 500*2+? use frame 0 is ~0; use nonzero frame
    (void)mid;
    // At unity sum gains = 0.5+0.4+0.3 = 1.2 => could clip
    CHECK(mix_would_clip(m2, stems));

    // Mute drums => drums excluded.
    m2.set_mute("drums", true);
    CHECK(!m2.audible("drums"));
    auto mix_muted = render_mix(m2, stems);
    // equals vocals+bass only
    for (std::size_t i = 0; i < N; ++i) {
        float expect = 0.5f*std::sin(0.001f*float(i)) + 0.3f*std::sin(0.001f*float(i));
        float got = mix_muted[2*i];
        if (std::fabs(got - expect) > 1e-4f) { std::fprintf(stderr,"volume mismatch at %zu got=%f exp=%f\n",i,got,expect); return 1; }
    }
    // Solo defines eligibility; mute precedence.
    m2.set_mute("drums", false);
    m2.set_solo("vocals", true);
    auto solo = render_mix(m2, stems);
    for (std::size_t i = 0; i < N; ++i) {
        float expect = 0.5f*std::sin(0.001f*float(i));
        if (std::fabs(solo[2*i] - expect) > 1e-4f) return 1;
    }

    // ---- T050 A/B switching preserves position/loop ------------------------
    AbComparison ab;
    ab.set_position(1234); ab.set_loop(100, 5000, true);
    ab.set_comparing(true); // switch to original
    CHECK(ab.position() == 1234);
    CHECK(ab.loop() && ab.loop_begin() == 100 && ab.loop_end() == 5000);
    // switching back preserves everything
    ab.set_comparing(false);
    CHECK(ab.position() == 1234 && ab.loop() && ab.loop_begin() == 100);

    // ---- T052 waveform playhead: single playhead, loop wrap, generation ----
    WaveformPlayhead ph(10000);
    ph.set_position(50);
    std::uint64_t g0 = ph.generation();
    ph.set_position(60);
    CHECK(ph.generation() > g0); // seek invalidates generation
    // loop wrap
    ph.set_loop(1000, 2000);
    ph.set_loop_enabled(true);
    ph.set_position(1995);
    CHECK(ph.advance(10) == 10);
    CHECK(ph.position() >= 1000 && ph.position() < 2000); // wrapped into loop
    // non-loop reaches end without overflow
    WaveformPlayhead ph2(100);
    ph2.set_position(95);
    CHECK(ph2.advance(20) == 5); // only 5 available

    // ---- T053 mix render to file -------------------------------------------
    fs::path wd = fs::temp_directory_path() / "mm_audition_test";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    AuditionMix m3({"vocals","drums"});
    m3.set_gain("vocals", 0.4f);
    m3.set_gain("drums", 0.3f);
    std::vector<std::pair<std::string, fs::path>> s3;
    for (auto [label, level] : {std::pair{"vocals", 0.4f}, std::pair{"drums", 0.3f}}) {
        const auto samples = sine(500, level);
        std::string err;
        s3.emplace_back(label, wd / (std::string(label) + ".f32"));
        CHECK(write_f32(*from_memory(samples), s3.back().second, err));
    }

    MixRenderRequest req;
    req.mix = &m3;
    req.stems = s3;
    req.settings.format = ExportFormat::wav;
    req.settings.source_rate = 44100;
    req.settings.depth = ExportDepth::bit24;
    req.settings.target_rate = std::nullopt;
    req.source_frames = 500;
    req.output = wd / "mix.wav";

    auto mr = render_mix_to_file(req);
    CHECK(mr.ok);
    CHECK(fs::is_regular_file(req.output));
    CHECK(!mr.would_clip); // 0.4+0.3 = 0.7 <= 1

    fs::remove_all(wd, ec);
    std::puts("audition_test: OK");
    return 0;
}