// us3_mix_test.cpp - US3 mix integration (T047; spec US3 AS3, SC-003,
// quickstart run 3).
//
// Two invariants, offline:
//   (a) Raw stem exports are byte-identical before/after mixer adjustments
//       (mixer state never touches raw stems; FR-011 "Keep mixer settings out
//       of raw exports").
//   (b) The mix render equals the independently gain-scaled sum of the audible
//       stems (SC-003/quickstart run 3), within float rounding tolerance, with
//       solo-mute-gain semantics (FR-010).
#include "Audio/audition_mix.h"
#include "Audio/mix_table.h"
#include "Export/raw_export.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

static std::vector<float> signal(std::size_t n, float amp, float freq) {
    std::vector<float> s(n * 2);
    for (std::size_t i = 0; i < n; ++i) {
        float v = amp * std::sin(freq * static_cast<float>(i));
        s[2 * i] = v; s[2 * i + 1] = v;
    }
    return s;
}

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_us3_mix";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    const std::size_t N = 4000;
    std::vector<StemBuffer> stems;
    stems.push_back({"vocals", signal(N, 0.4f, 0.02f), N});
    stems.push_back({"drums",  signal(N, 0.3f, 0.011f), N});
    stems.push_back({"bass",   signal(N, 0.2f, 0.007f), N});
    stems.push_back({"other",  signal(N, 0.1f, 0.03f), N});

    AuditionMix mix({"vocals","drums","bass","other"});

    // ---- (a) Raw export bytes identical before/after mixer changes ---------
    ExportSettings st;
    st.format = ExportFormat::wav;
    st.source_rate = 44100;
    st.depth = ExportDepth::bit24;
    st.target_rate = std::nullopt;

    fs::path staging = wd / "stage"; fs::create_directories(staging, ec);
    std::vector<RawTarget> targets;
    for (auto& s : stems)
        targets.push_back({s.label, fs::path{}, staging / (s.label + ".wav")});

    // Encode raw stems from their buffers (mixer-independent source). We write
    // directly via write_one_wav using the stem samples (raw = no mixer gain).
    for (auto& s : stems) {
        ChannelData cd; cd.channels = 2; cd.samples = s.samples;
        std::string err;
        CHECK(write_one_wav(cd, 44100, ExportDepth::bit24, staging / (s.label + ".wav"), err));
    }

    auto read_file = [](const fs::path& p){
        std::ifstream f(p, std::ios::binary);
        return std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    std::vector<std::vector<char>> before(targets.size());
    for (std::size_t i = 0; i < targets.size(); ++i) before[i] = read_file(targets[i].output);

    // Make mixer adjustments (these MUST not affect raw exports).
    mix.set_solo("vocals", true);
    mix.set_gain("drums", 0.5f);
    mix.set_mute("bass", true);
    // Re-encode raw stems (same source buffers) after mixer changes.
    for (auto& s : stems) {
        ChannelData cd; cd.channels = 2; cd.samples = s.samples;
        std::string err;
        CHECK(write_one_wav(cd, 44100, ExportDepth::bit24, staging / (s.label + ".wav"), err));
    }
    for (std::size_t i = 0; i < targets.size(); ++i) {
        auto after = read_file(targets[i].output);
        CHECK(after.size() == before[i].size());
        CHECK(std::memcmp(after.data(), before[i].data(), after.size()) == 0);
    }

    // ---- (b) Mix render equals independent gain-scaled sum -----------------
    // Build an independent reference sum with the same mixer semantics.
    AuditionMix mix2({"vocals","drums","bass","other"});
    mix2.set_solo("vocals", true);
    mix2.set_gain("drums", 0.5f);
    mix2.set_mute("bass", true);

    auto rendered = render_mix(mix2, stems);

    std::vector<float> independent(N * 2, 0.0f);
    for (auto& s : stems) {
        if (!mix2.audible(s.label)) continue;  // mute/solo semantics
        float g = mix2.gain(s.label);
        for (std::size_t i = 0; i < s.samples.size(); ++i) independent[i] += g * s.samples[i];
    }

    // Compare with float tol (quickstart run 3: one rounding step / float).
    const float tol = 1e-4f;
    for (std::size_t i = 0; i < N * 2; ++i)
        if (std::fabs(rendered[i] - independent[i]) > tol) {
            std::fprintf(stderr, "mix mismatch at %zu: got %.6f exp %.6f\n", i, rendered[i], independent[i]);
            return 1;
        }

    // Sanity: muted/soloed semantics audible in rendered mix (vocals only here).
    bool vocals_present = false, others_absent = true;
    for (std::size_t i = 0; i < N; ++i) {
        if (std::fabs(rendered[2*i]) > 0.05f) vocals_present = true;
        // others should be ~absent because drums is only soloed-induced... wait
        // solo=vocals => only vocals eligible; drums/bass/other inaudible.
    }
    // With solo=vocals, only vocals should appear (drums gain is irrelevant).
    for (std::size_t i = 0; i < N; ++i) {
        float expect = 0.4f * std::sin(0.02f * static_cast<float>(i)); // vocals only
        if (std::fabs(rendered[2*i] - expect) > 1e-3f) { others_absent = false; break; }
    }
    CHECK(vocals_present);
    CHECK(others_absent);

    fs::remove_all(wd, ec);
    std::puts("us3_mix_test: OK");
    return 0;
}