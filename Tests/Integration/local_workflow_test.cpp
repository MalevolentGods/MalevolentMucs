// local_workflow_test.cpp - AppController against scripted workers: launch
// failure, worker crash, cancel, 48 kHz round trip and default-setting exports.
// With MM_MODEL_ROOT set, also cancels the real engine mid-inference.
#include "App/app_controller.h"
#include "Audio/decode.h"
#include "Audio/resample.h"
#include "Export/raw_export.h"
#include "Platform/platform.h"
#include "Tests/Support/env.h"
#include "Tests/Support/script.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

namespace {

double seconds_since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

using test::worker_script;

// 16-bit stereo WAV: a 440 Hz tone with silence before and a click at `click`.
void write_wav(const fs::path& p, unsigned rate, unsigned frames, unsigned click) {
    std::vector<short> pcm(frames * 2u);
    for (unsigned i = 0; i < frames; ++i) {
        double v = i > rate / 2 ? 0.1 * std::sin(2 * 3.14159265 * 440.0 * i / rate) : 0.0;
        if (i == click) v = 0.9;
        pcm[2 * i] = pcm[2 * i + 1] = static_cast<short>(v * 32767);
    }
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](std::uint32_t v) { f.write(reinterpret_cast<char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { f.write(reinterpret_cast<char*>(&v), 2); };
    const std::uint32_t bytes = frames * 4;
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16);
    u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    f.write("data", 4); u32(bytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), bytes);
}

struct Wav { std::uint32_t rate = 0; std::uint16_t bits = 0; std::uint64_t frames = 0; };
Wav read_wav(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    char h[44] = {};
    f.read(h, sizeof h);
    Wav w; std::uint32_t data = 0;
    std::memcpy(&w.rate, h + 24, 4);
    std::memcpy(&w.bits, h + 34, 2);
    std::memcpy(&data, h + 40, 4);
    if (w.bits) w.frames = data / (2u * w.bits / 8u);
    return w;
}

std::size_t peak_frame(const std::vector<float>& s) {
    std::size_t best = 0;
    for (std::size_t i = 0; i < s.size() / 2; ++i)
        if (std::fabs(s[2 * i]) > std::fabs(s[2 * best])) best = i;
    return best;
}

// Runs one separation; optionally cancels after `cancel_after` seconds.
// Returns the terminal message and the seconds from cancel (or start) to it.
struct Outcome { bool ok = false; std::string message; double seconds = 0; };
Outcome separate(AppController& c, double cancel_after = -1) {
    std::mutex m; Outcome out; bool done = false;
    c.on_terminated = [&](bool ok, const std::string& msg) {
        std::lock_guard<std::mutex> l(m); out.ok = ok; out.message = msg; done = true;
    };
    auto t0 = std::chrono::steady_clock::now();
    c.start_separation();
    if (cancel_after >= 0) {
        std::this_thread::sleep_for(std::chrono::duration<double>(cancel_after));
        t0 = std::chrono::steady_clock::now();
        c.cancel();
    }
    while (seconds_since(t0) < 600) { // High quality runs four networks
        { std::lock_guard<std::mutex> l(m); if (done) break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    out.seconds = seconds_since(t0);
    c.on_terminated = nullptr;
    return out;
}

} // namespace

int main() {
    const fs::path tmp = fs::temp_directory_path() / ("mm_local_workflow_" + std::to_string(process_id()));
    fs::create_directories(tmp / "scratch");
    const char* model_env = std::getenv("MM_MODEL_ROOT");
    const std::string real_model = model_env ? model_env : "";

    // ---- Paths do not depend on the working directory -----------------------
    test::set_env("MM_WORKER_PATH", nullptr);
    test::set_env("MM_MODEL_ROOT", nullptr);
    {
#if defined(_WIN32)
        const fs::path bin = tmp / "X", models = bin / "models/balanced";
        const char* worker = "mm-worker.exe";
#else
        const fs::path bin = tmp / "X.app/Contents/MacOS", models = tmp / "X.app/Contents/Resources/models/balanced";
        const char* worker = "mm-worker";
#endif
        auto p = resolve_app_paths(bin / "X", tmp / "home");
        CHECK(p.worker_path == (bin / worker).string());
        fs::create_directories(models);
        std::ofstream(models / "demucs.ggml") << "x";
        p = resolve_app_paths(bin / "X", tmp / "home");
        CHECK(fs::path(p.model_root) == models);
        CHECK(fs::path(p.export_dir).is_absolute());
    }

    const unsigned rate = 48000, frames = 96001, click = 60000;
    write_wav(tmp / "My Song.wav", rate, frames, click);

    AppController c;
    c.setup_catalog();
    AppPaths p;
    p.scratch_dir = tmp / "scratch";
    p.cache_dir = tmp / "cache";
    p.export_dir = tmp / "Music" / "Malevolent Mucs"; // does not exist yet
    p.model_root = "/nonexistent";
    auto use = [&](const std::string& worker) { p.worker_path = worker; c.set_paths(p); };

    use("mm-worker-that-does-not-exist");
    CHECK(c.import_local((tmp / "My Song.wav").string(), false).empty());
    CHECK(c.review().sample_rate == rate && c.review().decoded_frames == frames);

    // ---- A worker that cannot start, or dies, is a reported failure ----------
    auto r = separate(c);
    CHECK(!r.ok && r.message.find("could not be started") != std::string::npos);

    use(worker_script(tmp / "crash.sh", "echo '{\"v\":1,\"type\":\"accepted\",\"job\":\"app-1\"}'\nkill -SEGV $$\n"));
    r = separate(c);
    CHECK(!r.ok && r.message.find("stopped unexpectedly") != std::string::npos);
    const auto folders = [&] { return std::distance(fs::directory_iterator(p.scratch_dir), fs::directory_iterator()); };
    CHECK(folders() == 1); // the recording; what the job staged is removed

    // ---- A full disk is noticed before the engine starts ----------------------
    c.set_free_space([](const fs::path&) { return std::optional<std::uint64_t>(1000000); });
    r = separate(c);
    CHECK(!r.ok && r.message.find("Splitting this recording needs about 54 MB of free disk space, and only 1 MB is free") == 0);
    CHECK(folders() == 1);
    c.set_free_space({});
    CHECK(c.last_outcome() == JobOutcome::failed && !c.has_stems());

    // ---- Cancel reaches a silent worker, and a stuck one is terminated -------
    use(worker_script(tmp / "polite.sh", "read cancel\necho '{\"v\":1,\"type\":\"cancelled\",\"job\":\"app-1\"}'\n"));
    r = separate(c, 0.3);
    CHECK(!r.ok && r.message == "Separation cancelled." && r.seconds < 1.0);

    use(worker_script(tmp / "stuck.sh", "exec sleep 30\n"));
    r = separate(c, 0.3);
    CHECK(!r.ok && r.message == "Separation cancelled." && r.seconds < 6.5);

    // ---- 48 kHz: worker sees 44.1 kHz, stems return on the source timeline ---
    use(worker_script(tmp / "copy.sh",
        "printf '%s' \"$start\" > \"$work/start.json\"\n"
        "cp \"$work/input.f32\" \"$work/seen.f32\"\n"
        "for s in vocals drums bass other; do cp \"$work/input.f32\" \"$work/$s.f32\"; done\n"
        "n=$(printf '%s' \"$start\" | sed 's/.*\"frames\":\"\\([0-9]*\\)\".*/\\1/')\n"
        "echo '{\"v\":1,\"type\":\"complete\",\"job\":\"app-1\",\"frames\":'$n',\"rate\":44100,\"channels\":2,"
        "\"stems\":{\"vocals\":\"vocals.f32\",\"drums\":\"drums.f32\",\"bass\":\"bass.f32\",\"other\":\"other.f32\"}}'\n"));
    r = separate(c);
    if (!r.ok) std::fprintf(stderr, "message: %s\n", r.message.c_str());
    CHECK(r.ok);
    {
        std::ifstream f(c.result()->dir / "start.json");
        std::string start((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        CHECK(start.find("\"rate\":\"44100\"") != std::string::npos);
        const auto expect = output_length(frames, rate, 44100);
        CHECK(fs::file_size(c.result()->dir / "seen.f32") == expect * 8);
        std::string err;
        auto stems = c.load_stem_buffers(err);
        CHECK(stems.size() == 4);
        for (auto& s : stems) {
            CHECK(s.frames == frames);
            CHECK(peak_frame(s.samples) == click); // no drift from either conversion
        }
        // The round trip keeps the tone's level and phase.
        auto orig = c.original_timeline(err);
        CHECK(orig.has_value());
        double e = 0, n = 0;
        for (std::size_t i = 70000; i < 95000; ++i) {
            double d = stems[0].samples[2 * i] - (*orig)[2 * i];
            e += d * d; n += (*orig)[2 * i] * (*orig)[2 * i];
        }
        CHECK(e / n < 1e-4); // better than 40 dB

        auto res = c.result();
        CHECK(res->labels() == (std::vector<std::string>{"vocals", "drums", "bass", "other"}));
        CHECK(res->source_name == "My Song.wav" && res->rate == rate && res->frames == frames);
        CHECK(res->peaks.size() == 4 && res->peaks[0].front() == 0.0f);
        CHECK(fs::file_size(res->original) == frames * 8u);
    }

    // ---- Exports with untouched settings, into the proposed folder -----------
    const std::string dest = c.review().destination;
    CHECK(dest == p.export_dir.string());
    std::string err = c.export_stems(dest);
    if (!err.empty()) std::fprintf(stderr, "export: %s\n", err.c_str());
    CHECK(err.empty());
    CHECK(fs::path(c.last_published()).filename() == "My-Song-stems");
    for (const char* s : {"vocals", "drums", "bass", "other"}) {
        auto w = read_wav(fs::path(c.last_published()) / ("My-Song-" + std::string(s) + ".wav"));
        CHECK(w.rate == rate && w.bits == 24 && w.frames == frames);
    }
    // The scripted stems are four copies of the source: bring the sum to unity.
    for (auto& l : c.result()->labels()) c.audition().set_gain(l, 0.25f);
    CHECK(c.export_mix(dest).empty());
    c.audition() = AuditionMix(c.result()->labels());
    {
        auto w = read_wav(fs::path(c.last_published()) / "My-Song-mix.wav");
        CHECK(w.rate == rate && w.bits == 24 && w.frames == frames);
    }
    // A repeat keeps the first export and picks a new name.
    CHECK(c.export_stems(dest).empty());
    CHECK(fs::path(c.last_published()).filename() == "My-Song-stems 2");
    CHECK(!c.export_stems((tmp / "missing").string()).empty());
    // A failed export leaves nothing behind.
    c.set_settings([] { ExportSettings x; x.format = ExportFormat::flac; x.depth = ExportDepth::bit32_float; return x; }());
    CHECK(!c.export_stems(dest).empty());
    c.set_settings({});
    int entries = 0;
    for (auto& e : fs::directory_iterator(dest)) { (void)e; ++entries; }
    CHECK(entries == 3);

    // ---- Selected stems, FLAC, another rate; the mixer never touches them ----
    {
        ExportSettings x; x.target_rate = 96000;
        if (flac_export_available()) x.format = ExportFormat::flac;
        c.set_settings(x);
        c.audition().set_mute("vocals", true);
        c.audition().set_gain("drums", 0.25f);
        auto req = c.make_export(OutputKind::raw, {"vocals", "bass"}, dest);
        auto out = c.run_export(req);
        if (!out.ok) std::fprintf(stderr, "export: %s\n", out.error.c_str());
        CHECK(out.ok && out.files.size() == 2 && out.files[0].first == "vocals");
        auto a = decode_media(fs::path(out.folder) / out.files[0].second);
        auto b = decode_media(fs::path(out.folder) / out.files[1].second);
        CHECK(a.ok && a.rate == 96000 && a.frames == output_length(frames, rate, 96000));
        CHECK(a.samples == b.samples); // vocals is muted in the mixer only
        CHECK(!c.run_export(c.make_export(OutputKind::raw, {}, dest)).ok);

        // The mix does follow the mixer: 0.25 + 0.5 of the same signal.
        c.set_settings({});
        c.audition().set_gain("bass", 0.5f);
        c.audition().set_mute("other", true);
        out = c.run_export(c.make_export(OutputKind::mix, {}, dest));
        CHECK(out.ok);
        auto m = decode_media(fs::path(out.folder) / out.files[0].second);
        std::string e2;
        auto stems = c.load_stem_buffers(e2);
        CHECK(m.ok && std::fabs(m.samples[2 * 80001] - 0.75f * stems[0].samples[2 * 80001]) < 1e-5);

        // Without mutes the click sums to 3.6: refused, not clipped.
        c.audition() = AuditionMix(c.result()->labels());
        out = c.run_export(c.make_export(OutputKind::mix, {}, dest));
        CHECK(!out.ok && out.error.find("would clip") != std::string::npos);
    }

    // ---- A failed or cancelled job keeps the previous result (FR-008) --------
    {
        auto before = c.result();
        const std::string copy = p.worker_path;
        write_wav(tmp / "Second.wav", 44100, 50000, 30000);
        CHECK(c.import_local((tmp / "Second.wav").string(), false).empty());
        use((tmp / "crash.sh").string());
        r = separate(c);
        CHECK(!r.ok && c.result() == before && c.last_outcome() == JobOutcome::failed);
        use((tmp / "polite.sh").string());
        r = separate(c, 0.3);
        CHECK(!r.ok && c.result() == before && c.last_outcome() == JobOutcome::cancelled);
        auto out = c.run_export(c.make_export(OutputKind::raw, {"drums"}, dest));
        CHECK(out.ok && out.files[0].second == "My-Song-drums.wav");

        // ---- Two parts: vocals and the sum of the rest -----------------------
        c.set_mode(2);
        CHECK(c.review().expected_parts.size() == 2);
        use(copy);
        r = separate(c);
        CHECK(r.ok);
        CHECK(c.result()->labels() == (std::vector<std::string>{"vocals", "accompaniment"}));
        std::string e2;
        auto stems = c.load_stem_buffers(e2);
        CHECK(stems.size() == 2 && stems[1].frames == 50000);
        CHECK(std::fabs(stems[1].samples[2 * 40000] - 3 * stems[0].samples[2 * 40000]) < 1e-5);
        CHECK(fs::exists(before->dir)); // still held here
        const fs::path old = before->dir;
        before.reset();
        CHECK(!fs::exists(old));        // replaced results are cleaned up
        c.set_mode(4);
    }

    // ---- Folders of dead processes are removed, live ones stay ---------------
    fs::create_directories(p.scratch_dir / "job-99999999-1");
    remove_stale_jobs(p.scratch_dir);
    CHECK(!fs::exists(p.scratch_dir / "job-99999999-1") && fs::exists(c.result()->dir));

    // ---- An export leaves no note; a crashed one is cleaned up at the next start ----
    {
        const auto notes = [&] {
            int n = 0;
            for (auto& e : fs::directory_iterator(p.scratch_dir)) n += e.path().filename().string().rfind("export-", 0) == 0;
            return n;
        };
        CHECK(c.run_export(c.make_export(OutputKind::raw, {"vocals"}, dest)).ok && notes() == 0);
        c.set_free_space([](const fs::path&) { return std::optional<std::uint64_t>(1000000); });
        const auto full = c.run_export(c.make_export(OutputKind::raw, {"vocals"}, dest));
        CHECK(!full.ok && full.error.find("This export needs about") == 0 && full.error.find("choose another folder") != std::string::npos);
        c.set_free_space({});
        const fs::path out = tmp / "Exports of a crash";
        const auto note = [&](const std::string& id, const fs::path& dir) {
            std::ofstream(p.scratch_dir / ("export-" + id + ".txt"), std::ios::binary) << dir.string();
        };
        fs::create_directories(out / ".mm-export-99999999-1");
        std::ofstream(out / ".mm-export-99999999-1" / "half.wav") << "x";
        fs::create_directories(out / "My album");
        const std::string live = std::to_string(process_id()) + "-77";
        fs::create_directories(out / (".mm-export-" + live));
        note("99999999-1", out / ".mm-export-99999999-1"); // left by a crash
        note("99999999-2", out / "My album");              // not a staging folder: never deleted
        note("99999999-3", tmp / "unplugged" / ".mm-export-99999999-3");
        note(live, out / (".mm-export-" + live));          // still running
        remove_stale_jobs(p.scratch_dir);
        CHECK(!fs::exists(out / ".mm-export-99999999-1") && fs::exists(out / "My album"));
        CHECK(fs::exists(out / (".mm-export-" + live)));
        CHECK(fs::exists(p.scratch_dir / "export-99999999-3.txt") && notes() == 2); // tried again next time
        fs::remove(p.scratch_dir / ("export-" + live + ".txt"));
        fs::remove(p.scratch_dir / "export-99999999-3.txt");
    }

    // ---- Six parts: its own model folder, order, names and two-part sum ------
    {
        const DemucsModel& six = *find_demucs_model(EngineFamily::demucs_extended);
        p.models_dir = tmp / "models";
        fs::create_directories(p.models_dir / six.key);
        std::ofstream(p.models_dir / six.key / six.files[0].name) << "x";
        fs::resize_file(p.models_dir / six.key / six.files[0].name, six.files[0].bytes);
        use(worker_script(tmp / "six.sh",
            "printf '%s %s' \"$start\" \"$*\" > \"$work/start.json\"\n"
            "for s in drums bass other vocals guitar piano; do cp \"$work/input.f32\" \"$work/$s.f32\"; done\n"
            "n=$(printf '%s' \"$start\" | sed 's/.*\"frames\":\"\\([0-9]*\\)\".*/\\1/')\n"
            "echo '{\"v\":1,\"type\":\"complete\",\"job\":\"app-1\",\"frames\":'$n',\"rate\":44100,\"channels\":2,"
            "\"stems\":{\"drums\":\"drums.f32\",\"bass\":\"bass.f32\",\"other\":\"other.f32\",\"vocals\":\"vocals.f32\","
            "\"guitar\":\"guitar.f32\",\"piano\":\"piano.f32\"}}'\n"));
        CHECK(c.select_model(six.key));
        r = separate(c);
        if (!r.ok) std::fprintf(stderr, "message: %s\n", r.message.c_str());
        CHECK(r.ok && c.result()->model_name == "Extended");
        const std::vector<std::string> order{"vocals", "drums", "bass", "guitar", "piano", "other"};
        CHECK(c.result()->labels() == order && c.result()->peaks.size() == 6);
        std::ifstream f(c.result()->dir / "start.json");
        const std::string start((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        CHECK(start.find("\"model\":\"demucs-extended\"") != std::string::npos && start.find("\"mode\":6") != std::string::npos);
        CHECK(start.find((p.models_dir / six.key).string()) != std::string::npos);
        auto out = c.run_export(c.make_export(OutputKind::raw, order, dest));
        CHECK(out.ok && out.files.size() == 6 && out.files[3].second == "Second-guitar.wav");
        c.set_mode(2);
        r = separate(c);
        CHECK(r.ok && c.result()->labels().size() == 2);
        std::string e2;
        auto stems = c.load_stem_buffers(e2);
        CHECK(std::fabs(stems[1].samples[2 * 40000] - 5 * stems[0].samples[2 * 40000]) < 1e-5);
        CHECK(c.select_model(six.key));
        c.set_mode(6);
        CHECK(c.remove_model(six.key).empty());
    }

    // ---- Every downloaded Demucs model through the real engine ---------------
    if (const char* models = std::getenv("MM_DEMUCS_MODELS"); models && *models) {
        p.models_dir = models;
        use(MM_WORKER_PATH);
        for (auto device : {ComputeDevice::gpu, ComputeDevice::cpu})
            for (auto& m : demucs_models()) {
#if !defined(__APPLE__)
                if (device == ComputeDevice::gpu) continue; // Demucs has no GPU path there
#endif
                if (!c.select_model(m.key)) continue;
                c.set_mode(static_cast<int>(m.parts.size()));
                c.set_device(device);
                r = separate(c);
                std::fprintf(stderr, "%s on %s: %.2f s %s\n", m.key, device == ComputeDevice::gpu ? "gpu" : "cpu", r.seconds, r.message.c_str());
                CHECK(r.ok && c.result()->labels().size() == m.parts.size() && c.result()->device == device);
                if (device != ComputeDevice::cpu) continue;
                r = separate(c, 1.5);
                std::fprintf(stderr, "  cancelled in %.2f s\n", r.seconds);
                CHECK(!r.ok && r.message == "Separation cancelled." && r.seconds < 3.0);
            }
    }

    // ---- The real engine stops mid-window when cancelled ---------------------
    if (!real_model.empty()) {
        p.model_root = real_model;
        use(MM_WORKER_PATH);
        r = separate(c, 2.0);
        std::fprintf(stderr, "real engine: cancelled in %.2f s\n", r.seconds);
        CHECK(!r.ok && r.message == "Separation cancelled." && r.seconds < 3.0);
    }

    fs::remove_all(tmp);
    std::puts("local_workflow_test: OK");
    return 0;
}
