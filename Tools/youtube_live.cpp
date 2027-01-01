// youtube_live.cpp - import one real YouTube video through AppController, with
// the real GitHub downloads. Only for videos you have the rights to.
//
// Usage: mm_youtube_live TOOLS_DIR WORK_DIR LINK [EXPORT_DIR]
// With EXPORT_DIR it also splits the audio and exports the parts there, using
// the worker in MM_WORKER_PATH and the model in MM_MODEL_ROOT.
#include "App/app_controller.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

int main(int argc, char** argv) {
    if (argc < 4) { std::fputs("usage: mm_youtube_live TOOLS_DIR WORK_DIR LINK [EXPORT_DIR]\n", stderr); return 2; }
    mm::AppController c;
    mm::AppPaths p;
    p.youtube_dir = argv[1];
    p.scratch_dir = argv[2];
    if (argc > 4) {
        const char *worker = std::getenv("MM_WORKER_PATH"), *model = std::getenv("MM_MODEL_ROOT");
        p.worker_path = worker ? worker : "";
        p.model_root = model ? model : "";
        p.export_dir = argv[4];
    }
    c.set_paths(p);
    mm::RightsConfirmation rights;
    if (!rights.confirm(argv[3])) { std::puts("not a link to one YouTube video"); return 1; }

    std::mutex m;
    std::condition_variable cv;
    std::shared_ptr<mm::LocalImportResult> result;
    c.on_import_progress = [](const mm::ImportProgress& i) { std::printf("%s %d%%\n", i.stage.c_str(), i.percent()); };
    c.on_imported = [&](std::shared_ptr<mm::LocalImportResult> r) {
        std::lock_guard l(m);
        result = std::move(r);
        cv.notify_all();
    };
    c.start_youtube_import(rights, false);
    std::unique_lock l(m);
    cv.wait(l, [&] { return result != nullptr; });
    if (!result->ok) { std::printf("failed: %s\n", result->reason.c_str()); return 1; }
    std::printf("ok: \"%s\", %llu frames at %llu Hz, %d channels\n", result->display_name.c_str(),
                static_cast<unsigned long long>(*result->decoded_frames),
                static_cast<unsigned long long>(*result->sample_rate), result->channels);
    if (argc < 5) return 0;

    c.setup_catalog(); // also picks the model
    c.accept_import(std::move(*result), false);
    c.start_separation();
    while (c.separating()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (!c.has_stems()) { std::printf("failed: %s\n", c.last_error().c_str()); return 1; }
    const std::string err = c.export_stems(argv[4]);
    std::printf("%s\n", err.empty() ? c.last_published().c_str() : err.c_str());
    return err.empty() ? 0 : 1;
}
