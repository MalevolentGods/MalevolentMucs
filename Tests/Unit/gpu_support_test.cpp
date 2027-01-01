// gpu_support_test.cpp - card detection rules, the GPU support install with a
// scripted uv and local files, and the fallback to the built-in engine when the
// card's worker crashes. No network and no graphics card.
#include "App/app_controller.h"
#include "Audio/stereo_source.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Platform/process.h"
#include "Tests/Support/file_url.h"
#include "Tests/Support/script.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

namespace {
void put(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }
std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
HostSystem pc(std::vector<GpuCard> gpus, const char* windows = "11") {
    return {HostOs::windows, windows, true, 64ULL << 30, 500000000000ULL, true, std::move(gpus)};
}
const GpuCard kXtx{"AMD Radeon RX 7900 XTX", GpuVendor::amd, "26.8.1"};
const GpuCard kIntegrated{"AMD Radeon(TM) Graphics", GpuVendor::amd, "26.8.1"};
const GpuCard kRtx{"NVIDIA GeForce RTX 4070", GpuVendor::nvidia, "581.42"};
const GpuCard kArc{"Intel(R) Arc(TM) A770 Graphics", GpuVendor::intel, ""};
const SetupCheck* row(const SetupPlan& p, const std::string& label) {
    for (auto& c : p.checks) if (c.label == label) return &c;
    return nullptr;
}
} // namespace

int main() {
    using State = SetupCheck::State;
    // ---- which card, and why not ----------------------------------------------
    CHECK(choose_gpu(pc({kXtx})).ok);
    CHECK(choose_gpu(pc({kIntegrated, kXtx})).card.name == kXtx.name);
    CHECK(choose_gpu(pc({kXtx, kRtx})).vendor == GpuVendor::nvidia);
    CHECK(choose_gpu(pc({kArc})).ok);
    auto c = choose_gpu(pc({kIntegrated}));
    CHECK(!c.ok && c.reason.find("doesn’t support") != std::string::npos);
    CHECK(!choose_gpu(pc({{"AMD Radeon RX 7900 XT", GpuVendor::amd, "26.8.1"}})).ok);
    CHECK(!choose_gpu(pc({kXtx}, "10")).ok);
    c = choose_gpu(pc({{kXtx.name, GpuVendor::amd, "25.12.1"}}));
    CHECK(!c.ok && !c.link.empty());
    CHECK(choose_gpu(pc({{kXtx.name, GpuVendor::amd, "26.2.2"}})).ok);
    CHECK(!choose_gpu(pc({{kRtx.name, GpuVendor::nvidia, "572.16"}})).ok);
    CHECK(!choose_gpu(pc({{"NVIDIA GeForce GTX 1080", GpuVendor::nvidia, "581.42"}})).ok);
    CHECK(!choose_gpu(pc({{"Intel(R) UHD Graphics 770", GpuVendor::intel, ""}})).ok);
    CHECK(!choose_gpu(pc({})).ok);
    CHECK(!choose_gpu({HostOs::macos, "15.2", true, 0, 0, true, {kRtx}}).ok);

    const fs::path tmp = fs::temp_directory_path() / ("mm gpu " + std::to_string(process_id()));
    fs::remove_all(tmp);
    fs::create_directories(tmp / "server");
    fs::create_directories(tmp / "uv-dist");
    fs::create_directories(tmp / "worker");
    const fs::path sf = tmp / "data" / "stem-fission";
    GpuSupport gpu(sf, tmp / "worker");

    // ---- what the popup says ----------------------------------------------------
    auto p = gpu.plan(pc({kXtx}));
    CHECK(p.can_install && p.download_bytes > 2000000000ULL && !row(p, "Untested"));
    CHECK(row(p, "Graphics")->text.find("7900 XTX") != std::string::npos);
    p = gpu.plan(pc({kRtx}));
    CHECK(p.can_install && row(p, "Untested")->state == State::warning);
    p = gpu.plan(pc({kIntegrated}));
    CHECK(!p.can_install && p.download_bytes == 0 && row(p, "Graphics")->state == State::problem);
    auto host = pc({kXtx});
    host.free_disk_bytes = 1000000000;
    CHECK(!gpu.plan(host).can_install);
    host = pc({kXtx});
    host.has_vc_runtime = false;
    CHECK(!gpu.plan(host).can_install);

    // ---- install, with stand-ins --------------------------------------------------
#if defined(_WIN32)
    const std::string uv = "uv.exe", python = "Scripts/python.exe", archive = "uv.zip";
    const std::vector<std::string> pack{"C:/Windows/System32/tar.exe", "-a", "-cf", path_utf8(tmp / "server" / archive),
                                        "-C", path_utf8(tmp / "uv-dist"), uv};
#else
    const std::string uv = "uv", python = "bin/python", archive = "uv.tar.gz";
    const std::vector<std::string> pack{"/usr/bin/tar", "-czf", path_utf8(tmp / "server" / archive),
                                        "-C", path_utf8(tmp), "uv-dist"};
#endif
    // The stand-in Python: the self-test passes unless `no-card` is there, and
    // as a worker it dies, as AMD's library has.
    test::write_script(tmp / "python-stand-in",
        "if [ \"$3\" = --self-test ]; then [ -f \"" + (tmp / "no-card").generic_string() + "\" ] && exit 1; exit 0; fi\n"
        "read start; echo started > \"" + (tmp / "card-ran").generic_string() + "\"; exit 139\n");
    test::write_script(tmp / "uv-dist" / uv,
        "root=${UV_CACHE_DIR%cache}; echo \"$@\" >> \"" + (tmp / "calls").generic_string() + "\"\n"
        "if [ \"$1\" = venv ]; then for e in \"$@\"; do :; done; mkdir -p \"$(dirname \"$e/" + python + "\")\"\n"
        "cp \"" + (tmp / "python-stand-in").generic_string() + "\" \"$e/" + python + "\"; fi\nexit 0\n");
    ProcessSpec tar;
    tar.argv = pack;
    tar.log = tmp / "log";
    CHECK(run_process(tar, {}).ok());
    StemFissionSources s;
    s.uv_url = test::file_url(tmp / "server" / archive);
    s.uv_sha256 = sha256_of_file(tmp / "server" / archive).sha256;
    s.uv_bytes = fs::file_size(tmp / "server" / archive);
    s.python_version = "3.12";
    s.package_url = "https://example.invalid/stem-fission.zip";
    gpu.set_sources(s);

    put(tmp / "no-card", "");
    auto res = gpu.install(pc({kXtx}), {}, {});
    CHECK(!res.ok && res.message.find("did not work") != std::string::npos && !gpu.installed(pc({kXtx})));
    fs::remove(tmp / "no-card");

    res = gpu.install(pc({kXtx}), {}, {});
    if (!res.ok) std::fprintf(stderr, "%s\n%s\n", res.message.c_str(), res.details.c_str());
    CHECK(res.ok && gpu.installed(pc({kXtx})) && gpu.runs_stem_fission(pc({kXtx})));
    // Set up before Stem Fission could use the card: only its package is missing.
    fs::remove(gpu.root(GpuVendor::amd) / "graphics-stem-fission");
    CHECK(gpu.installed(pc({kXtx})) && !gpu.runs_stem_fission(pc({kXtx})));
    CHECK(gpu.plan(pc({kXtx})).download_bytes < 100000000ULL);
    CHECK(gpu.install(pc({kXtx}), {}, {}).ok && gpu.runs_stem_fission(pc({kXtx})));
    // AMD has its own folder; another card would not use it.
    CHECK(gpu.root(GpuVendor::amd) != sf && !gpu.installed(pc({kRtx})));
    CHECK(get(tmp / "calls").find("demucs_gpu_amd_requirements.txt") != std::string::npos);
    CHECK(gpu.remove(pc({kXtx})).empty() && !fs::exists(gpu.root(GpuVendor::amd)));

    // NVIDIA shares Stem Fission's folder, and neither removes what the other needs.
    fs::remove(tmp / "calls");
    CHECK(gpu.install(pc({kRtx}), {}, {}).ok && gpu.installed(pc({kRtx})) && gpu.root(GpuVendor::nvidia) == sf);
    CHECK(get(tmp / "calls").find("--index https://download.pytorch.org/whl/cu132 torch==2.16.0+cu132") != std::string::npos);
    put(sf / "env-ready", "stem fission's");
    CHECK(gpu.remove(pc({kRtx})).empty() && !gpu.installed(pc({kRtx})) && fs::exists(sf / "env" / python));
    fs::remove(sf / "env-ready");
    CHECK(gpu.install(pc({kRtx}), {}, {}).ok && gpu.remove(pc({kRtx})).empty() && !fs::exists(sf / "env"));

    // ---- the controller: offer, choose, and fall back ---------------------------
    AppPaths paths;
    paths.stem_fission_dir = sf;
    paths.worker_dir = tmp / "worker";
    paths.model_root = (tmp / "model").string();
    paths.scratch_dir = tmp / "scratch";
    fs::create_directories(tmp / "model");
    put(tmp / "model" / "demucs.ggml", "weights");
    // The built-in engine: four stems as large as the input.
    paths.worker_path = test::worker_script(tmp / "mm-worker.exe",
        "for p in drums bass other vocals; do cp \"$work/input.f32\" \"$work/$p.f32\"; done\n"
        "j=${start#*\\\"job\\\":\\\"}; j=${j%%\\\"*}\n"
        "echo \"{\\\"v\\\":1,\\\"type\\\":\\\"complete\\\",\\\"job\\\":\\\"$j\\\",\\\"frames\\\":44100,\\\"rate\\\":44100,"
        "\\\"channels\\\":2,\\\"stems\\\":{\\\"drums\\\":\\\"drums.f32\\\",\\\"bass\\\":\\\"bass.f32\\\",\\\"other\\\":\\\"other.f32\\\","
        "\\\"vocals\\\":\\\"vocals.f32\\\"},\\\"device\\\":\\\"cpu\\\"}\"\n");
    AppController app;
    app.set_paths(paths);
    app.setup_catalog();
    app.set_gpu_sources(s);
    app.set_gpu_host(pc({kXtx}));
    CHECK(app.gpu_support_offered() && !app.gpu_support_installed());
    app.set_device(ComputeDevice::gpu);
    CHECK(app.job_device() == ComputeDevice::cpu); // nothing to run it with yet
    CHECK(app.model_plan(AppController::kGpuSupportId).can_install);
    app.start_model_setup(AppController::kGpuSupportId);
    for (int i = 0; i < 600 && app.setting_up(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!app.setting_up() && app.gpu_support_installed() && app.job_device() == ComputeDevice::gpu);

    LocalImportResult in;
    in.ok = true;
    in.display_name = "tone";
    in.sample_rate = 44100;
    in.decoded_frames = 44100;
    in.channels = 2;
    auto audio = std::make_shared<DecodedFile>();
    audio->folder = tmp / "recording";
    fs::create_directories(audio->folder);
    std::string problem;
    CHECK(write_f32(*from_memory(std::vector<float>(88200, 0.25f)), audio->file(), problem));
    in.audio = audio;
    app.accept_import(std::move(in), false);
    CHECK(app.has_recording());
    app.start_separation();
    for (int i = 0; i < 600 && app.separating(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (app.last_outcome() != JobOutcome::complete) std::fprintf(stderr, "%s\n", app.last_error().c_str());
    CHECK(app.last_outcome() == JobOutcome::complete && fs::exists(tmp / "card-ran"));
    // The screen says "on the CPU, because the GPU failed" from these two.
    CHECK(app.result()->requested_device == ComputeDevice::gpu);
    CHECK(app.result()->device == ComputeDevice::cpu);

    CHECK(app.remove_model(AppController::kGpuSupportId).empty() && !app.gpu_support_installed());
    CHECK(app.job_device() == ComputeDevice::cpu);

    fs::remove_all(tmp);
    std::puts("gpu_support_test: OK");
    return 0;
}
