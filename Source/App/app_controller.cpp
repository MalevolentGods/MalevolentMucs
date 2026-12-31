// app_controller.cpp - offline-capable desktop workflow controller.
#include "App/app_controller.h"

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

namespace mm {
namespace {

// The Balanced default model catalog id / entry basename (worker/demucs_adapter
// reads model_root/demucs.ggml).
constexpr const char* kBalancedKey = "balanced";
constexpr const char* kBalancedFile = "demucs.ggml";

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

// Publish a staged folder atomically into destination/<name>. Returns "" or an
// error string ending with a period.
std::string do_publish(const std::filesystem::path& staging,
                       const std::filesystem::path& destination, std::string& out_path) {
    if (destination.empty())
        return "Pick an export destination folder first.";
    std::error_code ec;
    if (!std::filesystem::is_directory(destination, ec))
        return "The export destination does not exist: " + destination.string();
    if (!destination_safe(destination))
        return "That destination cannot receive the export.";

    auto base = sanitize_base_name(staging.filename().string());
    if (base.empty()) base = "stems";
    auto res = publish_folder(staging, destination, base);
    if (!res.ok) return res.message.empty() ? "Could not publish the export." : res.message;
    out_path = res.published.string();
    return "";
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
    review_.default_destination = (paths_.scratch_dir / "exports").string();
    review_.destination = review_.default_destination;
    return "";
}

void AppController::start_separation() {
    if (separating_.load() || !has_recording()) return;
    if (stems_) stems_.reset();
    std::error_code ec;
    std::filesystem::create_directories(paths_.scratch_dir, ec);

    // Authoritative timeline -> single headerless interleaved stereo f32 for the
    // worker (data-model.md Recording; contracts/worker.md: audio only by file).
    std::vector<float> mono = imported_.samples;
    int ch = imported_.channels >= 1 ? imported_.channels : 1;
    std::vector<float> stereo;
    if (ch == 2) {
        stereo = std::move(mono);
    } else {
        // Mono -> duplicate to stereo (worker contract requires stereo).
        stereo.reserve(mono.size() * 2);
        for (float s : mono) { stereo.push_back(s); stereo.push_back(s); }
    }
    if (stereo.empty() || review_.decoded_frames == 0) {
        last_error_ = "No decodable audio to separate.";
        if (on_terminated) on_terminated(false, last_error_);
        return;
    }
    std::filesystem::path input = paths_.scratch_dir / "input.f32";
    if (!write_f32(input, stereo)) {
        last_error_ = "Could not stage the audio for separation.";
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
    req.frames = review_.decoded_frames;
    req.rate = review_.sample_rate;
    req.model_key = kBalancedKey;
    req.revision = "balanced-r1";
    req.mode = review_.mode > 0 ? review_.mode : 4;
    req.threads = 1;
    req.shift_frames = 0;

    std::thread([this, req]() {
        auto res = run_separation(req,
            [&](const std::string& stage, std::uint64_t done, std::uint64_t total) {
                if (on_progress) on_progress(AppProgress{ stage, done, total });
            },
            [&]() { return cancel_.load(std::memory_order_relaxed); });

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
            if (res.status == SeparationStatus::cancelled) msg = "Separation cancelled.";
            else if (!res.message.empty()) msg = res.message;
            else msg = "Separation failed.";
            last_error_ = msg;
        }
        separating_.store(false);
        if (on_terminated) on_terminated(stems_.has_value(), msg);
    }).detach();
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

std::string AppController::export_stems(const std::string& destination) {
    if (!stems_) return "Nothing to export: separate a recording first.";
    if (!settings_.valid())
        return "These export settings are not supported (FLAC cannot carry 32-bit float).";
    std::error_code ec;

    FrameRate src_rate = review_.sample_rate;
    FrameRate out_rate = settings_.resolved_rate();
    FrameCount frames = export_length(review_.decoded_frames, src_rate, out_rate);

    std::filesystem::path staging = paths_.scratch_dir / ("export_staging_" + std::to_string(++staging_seq_));
    std::filesystem::create_directories(staging, ec);

    std::vector<RawTarget> targets;
    std::filesystem::path src_root(paths_.scratch_dir);
    for (auto& lb : stems_->label_to_file) {
        RawTarget t;
        t.label = lb.first;
        t.input = src_root / lb.second;
        std::string ext = settings_.format == ExportFormat::flac ? "flac" : (settings_.depth == ExportDepth::bit32_float ? "wav" : "wav");
        t.output = staging / (sanitize_base_name(source_name_) + "-" + lb.first + "." + ext);
        targets.push_back(std::move(t));
    }

    ExportResult er;
    if (!write_export_files(settings_, frames, targets, staging, er))
        return er.message.empty() ? "Stem export failed while writing files." : er.message;

    // Pre-publication verification (FR-012): every file present/finite/right
    // rate/frames/layout before an atomic commit.
    auto vr = verify_export(targets, out_rate, frames, 2);
    if (!vr.ok) return vr.message.empty() ? "Export failed verification." : vr.message;

    std::string published;
    std::string err = do_publish(staging, destination, published);
    if (!err.empty()) return err;
    last_published_ = published;
    return "";
}

std::string AppController::export_mix(const std::string& destination) {
    if (!stems_) return "Nothing to export: separate a recording first.";
    if (!settings_.valid())
        return "These export settings are not supported (FLAC cannot carry 32-bit float).";
    std::string err;
    auto stem_bufs = load_stem_buffers(err);
    if (stem_bufs.empty()) return err.empty() ? "No stems available for a mix." : err;

    // Rebuild the mix from the current audition state.
    AuditionMix mix = audition_;
    FrameCount source_frames = review_.decoded_frames;
    std::filesystem::path staging = paths_.scratch_dir / ("mix_staging_" + std::to_string(++staging_seq_));
    std::error_code ec;
    std::filesystem::create_directories(staging, ec);

    std::filesystem::path out = staging / (sanitize_base_name(source_name_) + "-mix.wav");
    MixRenderRequest req;
    req.mix = &mix;
    req.stems = std::move(stem_bufs);
    req.settings = settings_;
    req.source_frames = source_frames;
    req.output = out;
    auto rr = render_mix_to_file(req);
    if (!rr.ok) return rr.message.empty() ? "Mix render failed." : rr.message;

    std::string published;
    std::string perr = do_publish(staging, destination, published);
    if (!perr.empty()) return perr;
    last_published_ = published;
    return "";
}

} // namespace mm