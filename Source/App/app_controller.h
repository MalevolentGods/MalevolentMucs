// app_controller.h - offline-capable desktop workflow controller (US1/US3/US4).
//
// Non-UI, unit-testable orchestration of the standalone offline path:
//   setup (catalog/install) -> import (local file) -> review -> separate
//   (mm-worker child) -> audition -> export (stems/mix).
//
// It never touches JUCE; the screens render its state and forward user actions.
// Import, separation and export each run on a background thread so the UI stays
// responsive (constitution III). Their callbacks arrive on that thread; the host
// bounces them onto the message thread.
//
// A finished separation is an immutable StemResult with its own folder. It is
// replaced only when a new separation succeeds, so a failed or cancelled job
// leaves the previous result playable and exportable (FR-008, FR-017).
#ifndef MM_APP_APP_CONTROLLER_H
#define MM_APP_APP_CONTROLLER_H

#include "App/app_paths.h"
#include "App/models.h"
#include "Audio/audition_mix.h"
#include "Audio/mix_table.h"
#include "Export/export_util.h"
#include "Import/local_picker.h"
#include "Import/rights_confirm.h"
#include "Import/youtube_tools.h"
#include "Jobs/duration_policy.h"
#include "Jobs/separation.h"
#include "Models/availability.h"
#include "Models/catalog.h"
#include "Models/demucs_setup.h"
#include "Models/model_select.h"
#include "Models/stem_fission_setup.h"
#include "Models/gpu_support.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace mm {

// One UI-visible progress sample. Stages in order: "load", "separate", "check".
struct AppProgress {
    std::string stage;
    std::uint64_t done = 0;
    std::uint64_t total = 0;
    int percent() const { return total ? static_cast<int>(100 * done / total) : 0; }
};

// A decoded source recording. Immutable once imported.
struct Recording {
    std::string name;
    FrameCount frames = 0;
    FrameRate rate = 0;
    int channels = 0;
    std::shared_ptr<const DecodedFile> audio;
};

// One complete separation. Owns its private folder.
struct StemResult {
    std::string source_name;
    FrameCount frames = 0;
    FrameRate rate = 0;
    std::string model_name, model_version;
    ComputeDevice requested_device = ComputeDevice::cpu;
    std::optional<ComputeDevice> device;    // used by the engine, if it said so
    StemSet set;                            // ordered label -> file in dir
    std::filesystem::path dir;
    std::shared_ptr<const Recording> recording;
    std::filesystem::path original;         // the recording as stereo f32, which it owns
    std::vector<std::vector<float>> peaks;  // waveform overview, in set order

    std::vector<std::string> labels() const;
    ~StemResult();
};

enum class JobOutcome { none, complete, failed, cancelled };

// Everything one export needs, taken when the user asks for it. Later changes to
// the mixer, settings or result do not affect it.
struct ExportRequest {
    OutputKind kind = OutputKind::raw;
    std::vector<std::string> labels; // raw only: which stems
    ExportSettings settings;
    std::string destination;
    AuditionMix mix{std::vector<std::string>{}};
    std::shared_ptr<const StemResult> result;
};

struct ExportOutcome {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    OutputKind kind = OutputKind::raw;
    std::string folder;                                      // published folder
    std::vector<std::pair<std::string, std::string>> files;  // label, file name
    ExportSettings settings;
};

class AppController {
public:
    ~AppController(); // cancels and joins running jobs

    // ---- setup -------------------------------------------------------------
    // Build the immutable app catalog (Balanced default + Stem Fission on
    // demand) and derive the first-run / Models screen via availability core.
    void setup_catalog();
    SetupModel setup_model() const;
    std::string ensure_balanced_available() const; // "" or what is missing
    // Only the exact file that the app knows counts, wherever it came from (FR-006).
    bool balanced_installed() const;
    void set_balanced_file(std::uint64_t bytes, std::string sha256) { // for tests
        balanced_file_ = {"", "", bytes, std::move(sha256)};
        checked_.clear();
    }
    void defer_setup() { setup_deferred_ = true; }

    // The model that the next separation uses. Only installed models can be chosen.
    std::string selected_model() const { return review_.model_key; }
    bool select_model(const std::string& id);
    bool model_installed(const std::string& id) const;
    // False for a Balanced model that came with the app.
    bool model_removable(const std::string& id) const;
    static std::string model_name(const std::string& id);

    // ---- graphics card splitting on Windows (Models/gpu_support.h) -----------
    // Set up, watched and removed like a model, under this id.
    static constexpr const char* kGpuSupportId = "gpu-support";
    // The chosen model can use a graphics card here once GPU support is set up.
    bool gpu_support_offered() const;
    // Set up, and able to run the chosen model.
    bool gpu_support_installed() const;
    void set_gpu_host(HostSystem h) { gpu_host_ = std::move(h); }         // for tests
    void set_gpu_sources(StemFissionSources s) { gpu_.set_sources(std::move(s)); } // for tests

    // ---- model downloads, and the Python runtime of Stem Fission ------------
    // Nothing is downloaded before start_model_setup, which the host calls only
    // after showing model_plan to the user.
    SetupPlan model_plan(const std::string& id) const;
    void start_model_setup(const std::string& id);
    void cancel_model_setup() { cancel_setup_.store(true); }
    bool setting_up() const { return setting_up_.load(); }
    std::string setup_model_id() const; // running or last setup
    SetupProgress setup_progress() const;
    std::function<void(const SetupProgress&)> on_setup_progress;
    std::function<void(const std::string& id, const SetupResult&)> on_setup_done;
    std::string remove_model(const std::string& id); // "" or an error
    void set_setup_sources(StemFissionSources s) { setup_.set_sources(std::move(s)); } // for tests
    void set_demucs_source(std::string url) { demucs_.set_source(std::move(url)); }    // for tests

    // ---- import / review ----------------------------------------------------
    // Import a local file (enforces default 120-min cap unless unlimited).
    // Returns empty string on success, or a specific, actionable error (FR-002).
    // A failed import keeps the current recording.
    std::string import_local(const std::string& path, bool unlimited);
    // The same in the background. on_imported gets the decoded file; the host
    // then calls accept_import on its own thread.
    void start_import(const std::string& path, bool unlimited);
    void cancel_import() { cancel_import_.store(true); }
    std::function<void(std::shared_ptr<LocalImportResult>)> on_imported;
    std::string accept_import(LocalImportResult&& res, bool unlimited);

    // YouTube (FR-013). The first import downloads yt-dlp and Deno, so ask the
    // user before starting one while youtube_ready() is false. Runs in the
    // background like start_import and ends with on_imported.
    bool youtube_ready() const { return YouTubeTools(paths_.youtube_dir).installed(); }
    void start_youtube_import(const RightsConfirmation& rights, bool unlimited);
    std::function<void(const ImportProgress&)> on_import_progress;
    void set_http(HttpGet get) { http_ = std::move(get); } // for tests

    // Free bytes on the disk of a folder, or nothing when that is unknown.
    using FreeSpace = std::function<std::optional<std::uint64_t>(const std::filesystem::path&)>;
    void set_free_space(FreeSpace f) { free_space_ = std::move(f); } // for tests

    bool has_recording() const { return recording_ != nullptr; }
    void clear_recording();
    const ReviewModel& review() const { return review_; }
    void set_destination(const std::string& d) { review_.destination = d; }
    void set_unlimited(bool u) { review_.unlimited = u; }
    // 2: vocals and everything else combined. Anything else: every part the
    // chosen model makes, which is four, or six with guitar and piano.
    void set_mode(int parts);
    // GPU or CPU for the next separation. The stems match either way.
    void set_device(ComputeDevice d) { device_ = d; }
    ComputeDevice device() const { return device_; }
    // Where the chosen model will run: the CPU too when setup found that this
    // computer's GPU cannot run it.
    ComputeDevice job_device() const;
    // How many windows of a recording a Demucs model splits at the same time on the
    // CPU. 0 for a memory size means that it is unknown.
    static int windows_at_once(std::uint64_t memory_bytes, unsigned cores, std::uint64_t available_bytes = 0);

    // ---- separation ----------------------------------------------------------
    void start_separation();
    void cancel() { cancel_.store(true, std::memory_order_relaxed); }
    bool separating() const { return separating_.load(std::memory_order_relaxed); }
    AppProgress last_progress() const; // of the running or last job
    JobOutcome last_outcome() const { return outcome_.load(); }

    std::function<void(const AppProgress&)> on_progress;
    // `ok` is about this job; a previous result may exist even when it failed.
    std::function<void(bool ok, const std::string& message)> on_terminated;

    // The last completed separation, or null.
    std::shared_ptr<const StemResult> result() const;
    bool has_stems() const { return result() != nullptr; }

    // ---- audition -----------------------------------------------------------
    AuditionMix& audition() { return audition_; }
    // Load the completed stems (and the original timeline) as full-length
    // aligned stereo buffers.
    std::vector<StemBuffer> load_stem_buffers(std::string& err) const;
    std::optional<std::vector<float>> original_timeline(std::string& err) const;

    // ---- export --------------------------------------------------------------
    ExportSettings settings() const { return settings_; }
    void set_settings(ExportSettings s) { settings_ = s; }
    ExportRequest make_export(OutputKind kind, std::vector<std::string> labels,
                              const std::string& destination) const;
    // Runs one export to completion. Existing files are never replaced.
    ExportOutcome run_export(const ExportRequest& req) const;
    // The same in the background, reported through on_exported.
    void start_export(ExportRequest req);
    void cancel_export() { cancel_export_.store(true); }
    bool exporting() const { return exporting_.load(); }
    std::function<void(const ExportOutcome&)> on_exported;

    // Export every stem OR the current mix render. Returns "" on success or an
    // error string.
    std::string export_stems(const std::string& destination);
    std::string export_mix(const std::string& destination);

    // ---- accessors -----------------------------------------------------------
    // Not while a job or a model setup runs.
    void set_paths(const AppPaths& p) {
        paths_ = p;
        setup_ = StemFissionSetup(p.stem_fission_dir, p.worker_dir);
        demucs_ = DemucsSetup(p.models_dir);
        gpu_ = GpuSupport(p.stem_fission_dir, p.worker_dir);
    }
    const AppPaths& paths() const { return paths_; }
    const Catalog& catalog() const { return catalog_; }
    std::string last_error() const;
    std::string last_published() const { return last_published_; }

private:
    struct Job {
        std::shared_ptr<const Recording> recording;
        SeparationRequest request;
        // The built-in engine, for when the graphics card fails.
        std::optional<SeparationRequest> fallback;
        int parts = 4;
    };
    // Convert to the model rate, run the worker, convert the stems back, combine
    // for two parts, and check that every part lines up.
    SeparationResult separate_recording(Job& job, StemResult& out);
    // "" when `bytes` fit on the disk of `folder`, else what to tell the user.
    std::string no_room(const std::filesystem::path& folder, std::uint64_t bytes, const std::string& purpose) const;
    std::filesystem::path next_import_folder();
    void report(const std::string& stage, std::uint64_t done, std::uint64_t total);
    std::string export_now(OutputKind kind, const std::string& destination);
    LocalImportResult import_youtube(const std::string& video_id, bool unlimited, const std::filesystem::path& work,
                                     const std::filesystem::path& folder);
    void run_import(std::function<LocalImportResult()> import);

    AppPaths paths_;
    HttpGet http_ = https_get;
    FreeSpace free_space_;
    Catalog catalog_;
    bool setup_deferred_ = false;

    std::filesystem::path demucs_dir(const std::string& id) const; // holds the weights
    // Whether `file` is the Balanced model. Reads a file again only after it changed.
    bool is_balanced(const std::filesystem::path& file) const;
    std::optional<CatalogFile> balanced_file_; // instead of the catalog's
    struct CheckedFile { std::uint64_t bytes = 0; std::filesystem::file_time_type changed; bool ok = false; };
    mutable std::mutex checked_mutex_;
    mutable std::map<std::filesystem::path, CheckedFile> checked_; // guarded by checked_mutex_
    DemucsSetup demucs_{{}};
    GpuSupport gpu_{{}, {}};
    std::optional<HostSystem> gpu_host_;
    HostSystem gpu_host() const; // this computer, with its graphics cards
    StemFissionSetup setup_{{}, {}};
    std::atomic<bool> setting_up_{false};
    std::atomic<bool> cancel_setup_{false};
    std::thread setup_thread_;
    std::string setup_id_;         // guarded by state_mutex_
    SetupProgress setup_progress_; // guarded by state_mutex_

    ReviewModel review_;
    ComputeDevice device_ = ComputeDevice::cpu;
    std::shared_ptr<const Recording> recording_;
    std::atomic<bool> cancel_import_{false};
    std::thread import_thread_;

    std::atomic<bool> separating_{false};
    std::atomic<bool> cancel_{false};
    std::atomic<JobOutcome> outcome_{JobOutcome::none};
    std::thread separation_thread_;
    std::uint64_t job_seq_ = 0, import_seq_ = 0;

    mutable std::mutex state_mutex_; // result_, progress_, last_error_
    std::shared_ptr<const StemResult> result_;
    AppProgress progress_;
    std::string last_error_;

    AuditionMix audition_{std::vector<std::string>{}};
    ExportSettings settings_;
    std::atomic<bool> exporting_{false};
    std::atomic<bool> cancel_export_{false};
    std::thread export_thread_;
    mutable std::atomic<std::uint64_t> staging_seq_{0};
    std::string last_published_;
};

// Delete job folders left in `scratch` by app processes that no longer run.
void remove_stale_jobs(const std::filesystem::path& scratch);

} // namespace mm

#endif // MM_APP_APP_CONTROLLER_H
