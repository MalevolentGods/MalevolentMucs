// app_controller.cpp - offline-capable desktop workflow controller.
#include "App/app_controller.h"

#include "Audio/resample.h"
#include "Audio/timeline.h"
#include "Export/mix_render.h"
#include "Export/publish.h"
#include "Export/raw_export.h"
#include "Export/verify_export.h"
#include "Jobs/storage_check.h"
#include "Models/catalog_sf.h"

#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

#include <unistd.h>

namespace mm {
namespace {

// The Balanced default model catalog id / entry basename (worker/demucs_adapter
// reads model_root/demucs.ggml).
constexpr const char* kBalancedKey = "balanced";
constexpr const char* kBalancedFile = "demucs.ggml";
constexpr FrameRate kModelRate = 44100; // HTDemucs input and output rate

bool has_file(const std::filesystem::path& p, bool is_dir = false) {
    std::error_code ec;
    if (is_dir) return std::filesystem::is_directory(p, ec);
    return std::filesystem::is_regular_file(p, ec);
}

std::vector<float> read_f32(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(f),
                                  std::istreambuf_iterator<char>()};
    std::vector<float> out(raw.size() / sizeof(float));
    if (!out.empty() && !raw.empty())
        std::memcpy(out.data(), raw.data(), raw.size());
    return out;
}

bool write_f32(const std::filesystem::path& p, const std::vector<float>& samples) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(samples.data()),
            static_cast<std::streamsize>(samples.size() * sizeof(float)));
    return f.good();
}

// Removes the staging folder unless the export was published.
struct StagedExport {
    std::filesystem::path dir;
    ~StagedExport() {
        std::error_code ec;
        if (!dir.empty()) std::filesystem::remove_all(dir, ec);
    }
};

// Create a private staging folder inside the destination, so that publishing is
// a rename on one volume. Returns "" or an error.
std::string open_staging(const std::filesystem::path& destination,
                         const std::filesystem::path& default_destination,
                         std::uint64_t seq, StagedExport& staging) {
    if (destination.empty()) return "Pick an export destination folder first.";
    std::error_code ec;
    // Only the app's own proposed folder is created on demand.
    if (destination == default_destination) std::filesystem::create_directories(destination, ec);
    if (!std::filesystem::is_directory(destination, ec))
        return "The export destination does not exist: " + destination.string();
    if (!destination_safe(destination)) return "That destination cannot receive the export.";

    auto dir = destination / (".mm-export-" + std::to_string(::getpid()) + "-" + std::to_string(seq));
    if (!std::filesystem::create_directory(dir, ec))
        return "Could not write to the export destination: " + destination.string();
    staging.dir = dir;
    return "";
}

// Publish under `name`, or "name 2", "name 3"... when that is taken. Existing
// folders are never replaced.
std::string publish_unique(StagedExport& staging, const std::filesystem::path& destination,
                           const std::string& name, std::string& out_path) {
    std::error_code ec;
    std::string candidate = name;
    for (int n = 2; std::filesystem::exists(destination / candidate, ec) && n < 1000; ++n)
        candidate = name + " " + std::to_string(n);
    auto res = publish_folder(staging.dir, destination, candidate);
    if (!res.ok) return res.message.empty() ? "Could not publish the export." : res.message;
    staging.dir.clear();
    out_path = res.published.string();
    return "";
}

std::string export_base_name(const std::string& source_name) {
    return sanitize_base_name(std::filesystem::path(source_name).stem().string());
}

} // namespace

void AppController::setup_catalog() {
    // The signed catalog is immutable-ish here: Balanced is the default; Stem
    // Fission variants remain on-demand. (Catalog entry id/version uniqueness is
    // enforced by Catalog::add; build fresh so it is idempotent.)
    Catalog c;
    ModelEntry balanced;
    balanced.id = kBalancedKey;
    balanced.version = "balanced-r1";
    balanced.family = EngineFamily::balanced;
    balanced.format = "htdemucs-f32";
    balanced.files.push_back({ "separator", kBalancedFile, 0 /*bytes resolved at install*/, "offline" });
    balanced.total_bytes = 0;
    balanced.rate = 44100;
    balanced.channels = 2;
    balanced.labels = { "vocals", "drums", "bass", "other" };
    balanced.modes = { 2, 4 };
    // Permitted distribution position: Balanced/HTDemucs code is MIT; weight
    // redistribution remains under review (research.md §2), recorded in NOTICES.
    balanced.clearance_record = "balanced-notices";
    balanced.download_reference = "local"; // offline source (no network fetch)
    balanced.permission_note = "see Packaging/NOTICES.md (demucs weight rights)";
    c.add(balanced);
    add_stem_fission_entries(c);
    catalog_ = c;
}

AvailabilityView AppController::balanced_availability() const {
    const ModelEntry* e = catalog_.find_id(kBalancedKey);
    AvailabilityView v;
    if (!e) { v.explanation = "Balanced model not present in the catalog."; return v; }
    v.model_id = e->id;
    v.version = e->version;
    v.download_bytes = std::nullopt; // offline; no advertised HTTP size
    v.has_clearance = !e->clearance_record.empty();
    v.install_offered = true;
    v.state = balanced_install_.state;
    // Offline readiness is derived from the verified model root being present.
    v.offline_ready = balanced_install_.is_active();
    v.explanation = v.offline_ready ? "ready offline" : "requires install";
    return v;
}

std::string AppController::ensure_balanced_available() {
    std::error_code ec;
    // The model_root is the verified, read-only root containing demucs.ggml.
    std::filesystem::path root(paths_.model_root);
    if (root.empty() || !has_file(root / kBalancedFile)) {
        return "The Balanced model was not found. Set MM_MODEL_ROOT to the "
               "verified model directory (containing " + std::string(kBalancedFile) + ").";
    }
    if (!balanced_install_.is_active()) {
        // Full offline state chain (constitution IV / FR-006): deferral transfers
        // zero models; here we activate the already-verified local artifact.
        balanced_install_ = install::verify_ok(
            install::begin_verify(install::begin_download(
                install::request(install::mark_available(Installation{}, "balanced-notices")),
                std::string(paths_.scratch_dir / "balanced_staging"))),
            VerifiedFileSet{ "balanced-r1", { {kBalancedFile, "offline"} } });
    }
    return "";
}

bool AppController::balanced_installed() const {
    return balanced_install_.is_active();
}

std::string AppController::install_balanced() {
    // Offline setup: activates the already-verified local artifact. The full
    // state chain runs in ensure_balanced_available (idempotent); no download.
    return ensure_balanced_available();
}

SetupModel AppController::setup_model() const {
    SetupModel m;
    {
        SetupModelEntry e;
        e.model_id = "balanced";
        e.version = "r1";
        e.download_bytes = std::nullopt;
        e.modes = { 2, 4 };
        e.install_offered = true;
        e.installed = balanced_install_.is_active();
        e.status = e.installed ? "installed" : "offline source available";
        e.parts_text = "2, 4";
        m.models.push_back(std::move(e));
    }
    // On-demand Stem Fission variants (show; installation is a later operation).
    for (const std::string& id : { "stem-fission-v1-small", "stem-fission-v1-large" }) {
        const ModelEntry* e = catalog_.find_id(id);
        if (!e) continue;
        SetupModelEntry se;
        se.model_id = e->id;
        se.version = e->version;
        if (e->total_bytes)
            se.download_bytes = e->total_bytes;
        se.modes = e->modes;
        se.install_offered = false; // not wired for offline install in this UI
        se.installed = false;
        se.status = "on-demand (requires distribution clearance review)";
        se.parts_text = "2, 4";
        m.models.push_back(std::move(se));
    }
    m.initial_choice = setup_deferred_ ? SetupDecision::later : SetupDecision::install;
    m.completed = setup_deferred_ || balanced_installed();
    return m;
}

std::string AppController::import_local(const std::string& path, bool unlimited) {
    if (separating_.load()) return "A separation is running. Cancel it before importing another file.";
    bool store = true;
    auto res = mm::import_local_file(path, unlimited, store);
    if (!res.ok) return res.reason;
    imported_ = res;
    source_name_ = res.display_name;
    review_.source_name = res.display_name;
    review_.decoded_frames = res.decoded_frames.value_or(0);
    review_.sample_rate = res.sample_rate.value_or(0);
    review_.unlimited = unlimited;
    review_.model_key = kBalancedKey;
    review_.mode = 4;
    review_.expected_parts = { "vocals", "drums", "bass", "other" };
    review_.default_destination = paths_.export_dir.string();
    review_.destination = review_.default_destination;
    return "";
}

AppController::~AppController() {
    cancel();
    if (separation_thread_.joinable()) separation_thread_.join();
}

void AppController::start_separation() {
    if (separating_.load() || !has_recording()) return;
    if (separation_thread_.joinable()) separation_thread_.join(); // previous, finished job
    if (stems_) stems_.reset();
    std::error_code ec;
    std::filesystem::create_directories(paths_.scratch_dir, ec);

    if (imported_.samples.empty() || review_.sample_rate == 0) {
        last_error_ = "No decodable audio to separate.";
        if (on_terminated) on_terminated(false, last_error_);
        return;
    }

    cancel_.store(false);
    separating_.store(true);

    SeparationRequest req;
    req.worker_path = paths_.worker_path;
    req.work_dir = paths_.scratch_dir.string();
    req.model_root = paths_.model_root;
    req.job_id = "app-1";
    req.input = "input.f32";
    req.model_key = kBalancedKey;
    req.revision = "balanced-r1";
    req.mode = review_.mode > 0 ? review_.mode : 4;
    req.threads = 1;
    req.shift_frames = 0;

    separation_thread_ = std::thread([this, req]() {
        SeparationResult res;
        try {
            res = separate_recording(req);
        } catch (const std::exception&) {
            res.status = SeparationStatus::failed;
            res.message = "Separation failed: not enough memory or disk space.";
        }
        std::error_code rm;
        std::filesystem::remove(paths_.scratch_dir / req.input, rm);

        std::string msg;
        if (res.status == SeparationStatus::complete && res.stems) {
            // Store the validated immutable set. Audition/export read from the
            // scratch dir via load_stem_buffers().
            stems_ = std::move(*res.stems);
            // Rebuild audition channels for the fresh set's labels.
            stem_labels_.clear();
            for (auto& lb : stems_->label_to_file) stem_labels_.push_back(lb.first);
            audition_ = AuditionMix(stem_labels_);
            msg = "Separation complete (" + std::to_string(stems_->count) + " parts).";
        } else {
            msg = res.message.empty() ? "Separation failed." : res.message;
            last_error_ = msg;
        }
        separating_.store(false);
        if (on_terminated) on_terminated(stems_.has_value(), msg);
    });
}

SeparationResult AppController::separate_recording(SeparationRequest req) {
    SeparationResult fail;
    fail.status = SeparationStatus::failed;
    const std::filesystem::path work(paths_.scratch_dir);
    const FrameRate src_rate = review_.sample_rate;
    const FrameCount src_frames = review_.decoded_frames;

    // Authoritative timeline -> headerless interleaved stereo f32 at the model
    // rate (contracts/worker.md: audio only by file, HTDemucs at 44.1 kHz).
    std::vector<float> audio;
    if (imported_.channels == 2) {
        audio = imported_.samples;
    } else {
        audio.reserve(imported_.samples.size() * 2);
        for (float s : imported_.samples) { audio.push_back(s); audio.push_back(s); }
    }
    req.rate = kModelRate;
    req.frames = output_length(src_frames, src_rate, kModelRate);
    if (src_rate != kModelRate) {
        std::vector<float> converted;
        if (!resample_stereo(audio, src_rate, kModelRate, req.frames, converted, fail.message))
            return fail;
        audio = std::move(converted);
    }
    if (!write_f32(work / req.input, audio)) {
        fail.message = "Could not stage the audio for separation.";
        return fail;
    }
    std::vector<float>().swap(audio);

    auto res = run_separation(req,
        [&](const std::string& stage, std::uint64_t done, std::uint64_t total) {
            if (on_progress) on_progress(AppProgress{ stage, done, total });
        },
        [&]() { return cancel_.load(std::memory_order_relaxed); });
    if (res.status != SeparationStatus::complete || !res.stems || src_rate == kModelRate)
        return res;

    // Put the stems back on the recording's own timeline, so that audition and
    // export share the original rate and exact frame count.
    for (auto& lb : res.stems->label_to_file) {
        if (cancel_.load()) {
            fail.status = SeparationStatus::cancelled;
            fail.message = "Separation cancelled.";
            return fail;
        }
        std::vector<float> stem;
        if (!resample_stereo(read_f32(work / lb.second), kModelRate, src_rate, src_frames,
                             stem, fail.message))
            return fail;
        if (!write_f32(work / lb.second, stem)) {
            fail.message = "Could not store the separated stems.";
            return fail;
        }
    }
    return res;
}

std::vector<StemBuffer> AppController::load_stem_buffers(std::string& err) const {
    std::vector<StemBuffer> out;
    if (!stems_) { err = "No completed stems to audition."; return out; }
    std::filesystem::path root(paths_.scratch_dir);
    for (auto& lb : stems_->label_to_file) {
        auto data = read_f32(root / lb.second);
        StemBuffer sb;
        sb.label = lb.first;
        sb.samples = std::move(data);
        sb.frames = sb.samples.size() / 2; // stereo interleaved
        out.push_back(std::move(sb));
    }
    err.clear();
    return out;
}

std::optional<std::vector<float>> AppController::original_timeline(std::string& err) const {
    if (!has_recording()) { err = "No source timeline loaded."; return std::nullopt; }
    err.clear();
    auto v = imported_.samples;
    if (imported_.channels == 1) {
        std::vector<float> s; s.reserve(v.size() * 2);
        for (float x : v) { s.push_back(x); s.push_back(x); }
        return s;
    }
    return v;
}

ExportSettings AppController::export_settings() const {
    ExportSettings s = settings_;
    s.source_rate = review_.sample_rate;
    return s;
}

std::string AppController::export_stems(const std::string& destination) {
    if (!stems_) return "Nothing to export: separate a recording first.";
    const ExportSettings settings = export_settings();
    if (!settings.valid())
        return "These export settings are not supported (FLAC cannot carry 32-bit float).";

    const FrameRate out_rate = settings.resolved_rate();
    const FrameCount frames = export_length(review_.decoded_frames, settings.source_rate, out_rate);

    StagedExport staging;
    std::string err = open_staging(destination, paths_.export_dir, ++staging_seq_, staging);
    if (!err.empty()) return err;

    const std::string base = export_base_name(source_name_);
    const std::string ext = settings.format == ExportFormat::flac ? "flac" : "wav";
    std::vector<RawTarget> targets;
    for (auto& lb : stems_->label_to_file) {
        RawTarget t;
        t.label = lb.first;
        t.input = paths_.scratch_dir / lb.second;
        t.output = staging.dir / (base + "-" + lb.first + "." + ext);
        targets.push_back(std::move(t));
    }

    ExportResult er;
    if (!write_export_files(settings, frames, targets, staging.dir, er))
        return er.message.empty() ? "Stem export failed while writing files." : er.message;

    // Pre-publication verification (FR-012): every file present/finite/right
    // rate/frames/layout before an atomic commit.
    auto vr = verify_export(targets, out_rate, frames, 2);
    if (!vr.ok) return vr.message.empty() ? "Export failed verification." : vr.message;

    return publish_unique(staging, destination, base + "-stems", last_published_);
}

std::string AppController::export_mix(const std::string& destination) {
    if (!stems_) return "Nothing to export: separate a recording first.";
    const ExportSettings settings = export_settings();
    if (!settings.valid())
        return "These export settings are not supported (FLAC cannot carry 32-bit float).";
    std::string err;
    auto stem_bufs = load_stem_buffers(err);
    if (stem_bufs.empty()) return err.empty() ? "No stems available for a mix." : err;

    StagedExport staging;
    err = open_staging(destination, paths_.export_dir, ++staging_seq_, staging);
    if (!err.empty()) return err;

    // Render from a snapshot of the current audition state.
    AuditionMix mix = audition_;
    const std::string base = export_base_name(source_name_);
    MixRenderRequest req;
    req.mix = &mix;
    req.stems = std::move(stem_bufs);
    req.settings = settings;
    req.source_frames = review_.decoded_frames;
    req.output = staging.dir / (base + "-mix.wav");
    auto rr = render_mix_to_file(req);
    if (!rr.ok) return rr.message.empty() ? "Mix render failed." : rr.message;

    auto vr = verify_export({ RawTarget{ "mix", {}, req.output } }, settings.resolved_rate(),
                            review_.decoded_frames, 2);
    if (!vr.ok) return vr.message.empty() ? "Export failed verification." : vr.message;

    return publish_unique(staging, destination, base + "-mix", last_published_);
}

} // namespace mm
