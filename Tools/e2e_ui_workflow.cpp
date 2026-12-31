// e2e_ui_workflow.cpp - drive AppController through import->separate->export
// with the real worker + model (set MM_MODEL_ROOT + MM_WORKER_PATH). This
// exercises exactly the code path the GUI wires, without a display.
//
// Usage: MM_MODEL_ROOT=... MM_WORKER_PATH=... ./e2e_ui_workflow
#include "App/app_controller.h"

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

int main() {
    const char* model_root = std::getenv("MM_MODEL_ROOT");
    const char* worker = std::getenv("MM_WORKER_PATH");
#ifndef MM_WORKER_PATH
#define MM_WORKER_PATH "mm-worker"
#endif
    if (!worker || !*worker) worker = MM_WORKER_PATH;
    if (!model_root || !*model_root) {
        std::fprintf(stderr, "set MM_MODEL_ROOT and MM_WORKER_PATH\n");
        return 2;
    }
    fs::path tmp = fs::temp_directory_path() / "mm_e2e_workflow";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "work", ec);

    // Build a tiny stereo WAV (0.5 s, 44100 Hz) to import (worker is 44.1k).
    const int rate = 44100, n = rate / 2;
    std::vector<short> pcm(n * 2);
    for (int i = 0; i < n; ++i) {
        short v = (short)(8000 * std::sin(2.0 * 3.14159265 * 220.0 * i / rate));
        pcm[i*2] = pcm[i*2+1] = v;
    }
    fs::path wav = tmp / "in.wav";
    {
        std::ofstream f(wav, std::ios::binary);
        unsigned sz = 36 + (unsigned)(n*2*sizeof(short));
        auto put32 = [&](unsigned x){ f.write((const char*)&x, 4); };
        auto put16 = [&](unsigned short x){ f.write((const char*)&x, 2); };
        f.write("RIFF",4); put32(sz); f.write("WAVE",4);
        f.write("fmt ",4); put32(16);
        put16(1); put16(2); put32(rate); put32(rate*2*2);
        put16(2*2); put16(16);
        f.write("data",4); put32((unsigned)(n*2*sizeof(short)));
        f.write((const char*)pcm.data(), (std::streamsize)(n*2*sizeof(short)));
    }

    AppPaths p;
    p.worker_path = worker;
    p.model_root = model_root;
    p.cache_dir = tmp / "cache";
    p.scratch_dir = tmp / "work";
    fs::create_directories(p.cache_dir, ec);

    AppController c;
    c.setup_catalog();
    c.set_paths(p);
    std::string reason = c.ensure_balanced_available();
    CHECK(reason.empty());
    CHECK(c.balanced_installed());

    // Import
    std::string ie = c.import_local(wav.string(), false);
    CHECK(ie.empty());
    CHECK(c.has_recording());
    CHECK(c.review().decoded_frames > 0);

    // Separate on a thread (as the GUI does), wait for termination.
    c.on_terminated = [](bool ok, const std::string& m) {
        std::fprintf(stderr, "terminated ok=%d msg=%s\n", ok, m.c_str());
        CHECK(ok);
    };
    c.start_separation();
    int guard = 0;
    while (c.separating() && guard++ < 2000) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(!c.separating());
    CHECK(c.has_stems());
    CHECK(c.result()->set.count == 4);

    // Export stems to tmp/exports
    fs::path dest = tmp / "exports";
    fs::create_directories(dest, ec);
    std::string ex = c.export_stems(dest.string());
    if (!ex.empty()) std::fprintf(stderr, "export error: %s\n", ex.c_str());
    CHECK(ex.empty());
    CHECK(!c.last_published().empty());
    int files = 0;
    for (auto& f : fs::directory_iterator(c.last_published(), ec)) { (void)f; ++files; }
    CHECK(files == 4);

    std::fprintf(stderr, "E2E workflow OK: published %d stem files to %s\n",
                 files, c.last_published().c_str());
    fs::remove_all(tmp, ec);
    return 0;
}