// app_controller.h - offline-capable desktop workflow controller (US1/US3/US4).
//
// Non-UI, unit-testable orchestration of the standalone offline path:
//   setup (catalog/install) -> import (local file) -> review -> separate
//   (mm-worker child) -> audition (mixer/playback) -> export (stems/mix).
//
// It never touches JUCE; the JUCE layer (MainContent + views) renders a
// snapshot of this controller's state and forwards user actions back to it.
// Separation runs on a background thread so the UI stays responsive
// (constitution III); progress and terminal results are delivered via
// std::function callbacks the host can bounce onto the message thread.
#ifndef MM_APP_APP_CONTROLLER_H
#define MM_APP_APP_CONTROLLER_H

#include "App/app_paths.h"
#include "Audio/audition_mix.h"
#include "Audio/mix_table.h"
#include "Export/export_util.h"
#include "Import/local_picker.h"
#include "Jobs/duration_policy.h"
#include "Jobs/separation.h"
#include "Models/availability.h"
#include "Models/catalog.h"
#include "Models/installation.h"
#include "Models/model_select.h"

// ReviewModel + SetupModel are defined with (and co-located in) the JUCE
// view headers; they are themselves non-UI data structs (FR-003/FR-006).
#include "App/review_view.h"
#include "App/setup_view.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace mm {

// One UI-visible progress sample.
struct AppProgress {
    std::string stage;
    std::uint64_t done = 0;
    std::uint64_t total = 0;
};

class AppController {
public:
    ~AppController(); // cancels and joins a running separation

    // ---- setup -------------------------------------------------------------
    // Build the immutable app catalog (Balanced default + Stem Fission on
    // demand) and derive the first-run / Models screen via availability core.
    void setup_catalog();
    SetupModel setup_model() const;
    // Import an installed catalog model's AvailabilityView for the Models screen.
    std::string ensure_balanced_available(); // returns "" on success or reason
    bool balanced_installed() const;         // a verified active version exists
    std::string install_balanced();          // offline from a local source dir
    void defer_setup() { setup_deferred_ = true; }

    // ---- import / review ----------------------------------------------------
    // Import a local file (enforces default 120-min cap unless unlimited).
    // Returns empty string on success, or a specific, actionable error (FR-002).
    std::string import_local(const std::string& path, bool unlimited);
    bool has_recording() const { return review_.decoded_frames > 0; }
    const ReviewModel& review() const { return review_; }
    void set_destination(const std::string& d) { review_.destination = d; }

    // ---- separation ----------------------------------------------------------
    void start_separation();
    void cancel() { cancel_.store(true, std::memory_order_relaxed); }
    bool separating() const { return separating_.load(std::memory_order_relaxed); }

    // Async progress + terminal-result callbacks (host bounces to message thread).
    std::function<void(const AppProgress&)> on_progress;
    std::function<void(bool ok, const std::string& message)> on_terminated;

    // Result after a successful separation.
    bool has_stems() const { return stems_.has_value(); }
    const StemSet& stems() const { return *stems_; }

    // ---- audition -----------------------------------------------------------
    AuditionMix& audition() { return audition_; }
    // Load the completed stems (and the original timeline) as full-length
    // aligned buffers for the mixer/waveforms.
    std::vector<StemBuffer> load_stem_buffers(std::string& err) const;
    std::optional<std::vector<float>> original_timeline(std::string& err) const;

    // ---- export --------------------------------------------------------------
    ExportSettings settings() const { return settings_; }
    void set_settings(ExportSettings s) { settings_ = s; }
    // Export the selected stems OR the current mix render. Returns "" on
    // success (publishing into destination_parent/<name>) or an error string.
    std::string export_stems(const std::string& destination);
    std::string export_mix(const std::string& destination);

    // ---- accessors -----------------------------------------------------------
    void set_paths(const AppPaths& p) { paths_ = p; }
    const AppPaths& paths() const { return paths_; }
    const Catalog& catalog() const { return catalog_; }
    std::string last_error() const { return last_error_; }
    std::string last_published() const { return last_published_; }

private:
    // Convert to the model rate, run the worker, convert the stems back.
    SeparationResult separate_recording(SeparationRequest req);
    // Settings with the source rate of the current recording.
    ExportSettings export_settings() const;

    // Resolve the Balanced "Ready"/"Install" row from catalog + installation.
    AvailabilityView balanced_availability() const;

    AppPaths paths_;
    Catalog catalog_;
    Installation balanced_install_;
    bool setup_deferred_ = false;

    // staged decoded source (authoritative timeline, frame count/rate/channels)
    std::string source_name_;
    ReviewModel review_;
    LocalImportResult imported_;

    std::atomic<bool> separating_{false};
    std::atomic<bool> cancel_{false};
    std::thread separation_thread_;
    std::optional<StemSet> stems_;
    std::vector<std::string> stem_labels_;

    AuditionMix audition_{std::vector<std::string>{}};
    ExportSettings settings_;

    std::string last_error_;
    std::string last_published_;
    std::uint64_t staging_seq_ = 0;
};

} // namespace mm

#endif // MM_APP_APP_CONTROLLER_H