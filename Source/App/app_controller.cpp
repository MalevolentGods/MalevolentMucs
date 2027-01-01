// app_controller.cpp - offline-capable desktop workflow controller.
#include "App/app_controller.h"

#include "Audio/peaks.h"
#include "Audio/resample.h"
#include "Export/mix_render.h"
#include "Export/publish.h"
#include "Export/raw_export.h"
#include "Export/verify_export.h"
#include "Import/youtube_provider.h"
#include "Jobs/storage_check.h"
#include "Models/catalog_sf.h"
#include "Models/demucs_models.h"
#include "Models/download.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Platform/process.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>

namespace mm {
namespace {

// The default model, and its file (the worker reads model_root/demucs.ggml).
constexpr const char* kBalancedKey = "balanced";
constexpr const char* kSmallKey = "stem-fission-v1-small";
constexpr const char* kLargeKey = "stem-fission-v1-large";
constexpr const char* kBalancedFile = "demucs.ggml";
constexpr FrameRate kModelRate = 44100; // input and output rate of every model
constexpr std::size_t kPeakBins = 4096;
// Shown and exported in this order. Four parts leave out guitar and piano.
const char* const kPartOrder[] = {"vocals", "drums", "bass", "guitar", "piano", "other"};

bool has_file(const std::filesystem::path& p, bool is_dir = false) {
    std::error_code ec;
    if (is_dir) return std::filesystem::is_directory(p, ec);
    return std::filesystem::is_regular_file(p, ec);
}

// Empty when the file can't be read.
std::vector<float> read_f32(const std::filesystem::path& p) {
    std::error_code ec;
    const std::uint64_t bytes = std::filesystem::file_size(p, ec);
    std::ifstream f(p, std::ios::binary);
    if (ec || !f) return {};
    std::vector<float> out(static_cast<std::size_t>(bytes / sizeof(float)));
    if (!f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size() * sizeof(float)))) return {};
    return out;
}

// Removes the staging folder unless the export was published, and then the note
// that lets remove_stale_jobs() find the folder after a crash.
struct StagedExport {
    std::filesystem::path dir, note;
    ~StagedExport() {
        std::error_code ec;
        if (!dir.empty()) std::filesystem::remove_all(dir, ec);
        if (!note.empty() && (dir.empty() || !std::filesystem::exists(dir, ec))) std::filesystem::remove(note, ec);
    }
};

// The staging folder is in the destination, which can be anywhere, so its path is
// noted in the app's own scratch folder: export-<pid>-<n>.txt for .mm-export-<pid>-<n>.
constexpr const char* kNotePrefix = "export-";
constexpr const char* kStagingPrefix = ".mm-export-";

// Removes what a dead process left of one export. The note stays while the
// destination is away, such as on a drive that is not connected.
void remove_stale_export(const std::filesystem::path& note) {
    std::ifstream f(note, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    f.close();
    const std::filesystem::path dir(text);
    std::error_code ec;
    // Only the folder that this very note can stand for is ever deleted.
    if (dir.is_absolute() && dir.filename() == ".mm-" + note.stem().string()) {
        if (!std::filesystem::is_directory(dir.parent_path(), ec)) return;
        const auto st = std::filesystem::symlink_status(dir, ec);
        if (std::filesystem::is_directory(st)) {
            std::filesystem::remove_all(dir, ec);
            if (ec) return;
        }
    }
    std::filesystem::remove(note, ec);
}

// Create a private staging folder inside the destination, so that publishing is
// a rename on one volume. Returns "" or an error.
std::string open_staging(const std::filesystem::path& destination,
                         const std::filesystem::path& default_destination,
                         const std::filesystem::path& scratch, std::uint64_t seq, StagedExport& staging) {
    if (destination.empty()) return "Pick an export destination folder first.";
    std::error_code ec;
    // Only the app's own proposed folder is created on demand.
    if (destination == default_destination) std::filesystem::create_directories(destination, ec);
    if (!std::filesystem::is_directory(destination, ec))
        return "The export destination does not exist: " + destination.string();
    if (!destination_safe(destination)) return "That destination cannot receive the export.";

    const std::string id = std::to_string(process_id()) + "-" + std::to_string(seq);
    const auto dir = std::filesystem::absolute(destination, ec) / (kStagingPrefix + id);
    // Without the note the export still works; only a crash would leave the folder.
    if (!scratch.empty()) {
        const auto note = scratch / (kNotePrefix + id + ".txt");
        std::ofstream f(note, std::ios::binary | std::ios::trunc);
        if (f << dir.string() << std::flush) staging.note = note;
    }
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

// File names lose their extension. A YouTube title such as "Mr. Blue" has none.
std::string export_base_name(const std::string& source_name) {
    const std::filesystem::path p(source_name);
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* known : {".wav", ".flac", ".mp3", ".mp4", ".m4a", ".mov", ".aac", ".mkv", ".webm"})
        if (ext == known) return sanitize_base_name(source_name.substr(0, source_name.size() - ext.size()));
    return sanitize_base_name(source_name);
}

} // namespace

StemResult::~StemResult() {
    std::error_code ec;
    if (!dir.empty()) std::filesystem::remove_all(dir, ec);
}

std::vector<std::string> StemResult::labels() const {
    std::vector<std::string> out;
    for (auto& lf : set.label_to_file) out.push_back(lf.first);
    return out;
}

void remove_stale_jobs(const std::filesystem::path& scratch) {
    // Folder names are job-<pid>-<n>, see start_separation(). Notes of exports are
    // export-<pid>-<n>.txt, see open_staging().
    std::error_code ec;
    std::vector<std::filesystem::path> stale, notes;
    for (auto& e : std::filesystem::directory_iterator(scratch, ec)) {
        const std::string name = e.path().filename().string();
        if (name.rfind(kNotePrefix, 0) == 0 && e.is_regular_file(ec) && !e.is_symlink(ec)) {
            const long pid = std::strtol(name.c_str() + std::strlen(kNotePrefix), nullptr, 10);
            if (pid > 0 && !process_alive(pid)) notes.push_back(e.path());
            continue;
        }
        if (name.rfind("job-", 0) != 0 || !e.is_directory(ec) || e.is_symlink(ec)) continue;
        const long pid = std::strtol(name.c_str() + 4, nullptr, 10);
        if (pid > 0 && !process_alive(pid)) stale.push_back(e.path());
    }
    for (auto& p : stale) std::filesystem::remove_all(p, ec);
    for (auto& p : notes) remove_stale_export(p);
}

void AppController::setup_catalog() {
    // Balanced is the default; the others are there on demand. (Catalog entry
    // id/version uniqueness is enforced by Catalog::add; build fresh so it is
    // idempotent.)
    Catalog c;
    for (auto& m : demucs_models()) {
        ModelEntry e;
        e.id = m.key;
        e.version = std::string(m.key) + "-r1";
        e.family = m.family;
        e.format = "demucs-ggml-f16";
        for (std::size_t i = 0; i < m.files.size(); ++i)
            e.files.push_back({m.specialists() ? m.parts[i] : "separator", m.files[i].name, m.files[i].bytes, m.files[i].sha256});
        e.total_bytes = m.bytes();
        e.rate = kModelRate;
        e.channels = 2;
        e.labels.assign(m.parts.begin(), m.parts.end());
        e.modes = {2, static_cast<int>(m.parts.size())};
        // Fetched from the public source only when the user asks. The rights to
        // the weights are unclear, and the app says so first (Packaging/NOTICES.md).
        e.clearance_record = "demucs-notices";
        e.download_reference = demucs_source();
        e.permission_note = "see Packaging/NOTICES.md (demucs weight rights)";
        c.add(std::move(e));
    }
    add_stem_fission_entries(c);
    catalog_ = c;
    if (review_.model_key.empty()) review_.model_key = kBalancedKey;
    set_mode(4);
}

std::string AppController::ensure_balanced_available() const {
    if (balanced_installed()) return "";
    for (const auto& dir : {demucs_.root() / kBalancedKey, std::filesystem::path(paths_.model_root)})
        if (!dir.empty() && has_file(dir / kBalancedFile))
            return std::string("This ") + kBalancedFile + " isn’t the Balanced model that the app knows, or it is damaged. Download Balanced to replace it.";
    return std::string("The Balanced model (") + kBalancedFile + ") was not found.";
}

bool AppController::balanced_installed() const { return is_balanced(demucs_dir(kBalancedKey) / kBalancedFile); }

bool AppController::is_balanced(const std::filesystem::path& file) const {
    std::error_code ec;
    if (!has_file(file)) return false;
    CatalogFile known;
    if (balanced_file_) known = *balanced_file_;
    else {
        const auto& f = find_demucs_model(kBalancedKey)->files[0];
        known = {"separator", f.name, f.bytes, f.sha256};
    }
    CheckedFile now{size_of(file), std::filesystem::last_write_time(file, ec), false};
    if (ec || now.bytes != known.bytes) return false;
    std::lock_guard<std::mutex> lock(checked_mutex_);
    const auto it = checked_.find(file);
    if (it != checked_.end() && it->second.bytes == now.bytes && it->second.changed == now.changed) return it->second.ok;
    now.ok = matches_catalog(known, file);
    checked_[file] = now;
    return now.ok;
}

std::filesystem::path AppController::demucs_dir(const std::string& id) const {
    const auto own = demucs_.root() / id;
    // Balanced may also come with the app, or sit in the source tree.
    if (id != kBalancedKey) return own;
    const std::filesystem::path shipped(paths_.model_root);
    const bool downloaded = !demucs_.root().empty() && is_balanced(own / kBalancedFile);
    return downloaded && !is_balanced(shipped / kBalancedFile) ? own : shipped;
}

SetupModel AppController::setup_model() const {
    SetupModel m;
    auto add = [&](const char* id, const char* name) -> SetupModelEntry* {
        const ModelEntry* e = catalog_.find_id(id);
        if (!e) return nullptr;
        SetupModelEntry s;
        s.model_id = e->id;
        s.display_name = name;
        s.version = version_text(e->id, e->version);
        if (e->total_bytes) s.download_bytes = e->total_bytes;
        s.modes = e->modes;
        s.parts_text = "2 or " + std::to_string(e->modes.back()) + " parts";
        m.models.push_back(std::move(s));
        return &m.models.back();
    };
    for (auto& id : catalog_.ids())
        if (auto* e = add(id.c_str(), model_name(id).c_str())) {
            e->uses_python = !find_demucs_model(id);
            e->install_offered = !e->uses_python; // needs nothing but the file
            e->installed = model_installed(id);
            e->removable = model_removable(id);
            e->setting_up = setting_up() && setup_model_id() == id;
            e->status = e->installed ? "Installed" : e->setting_up ? (e->uses_python ? "Setting up" : "Downloading")
                      : e->uses_python ? "Not set up" : "Not installed";
        }
    m.initial_choice = setup_deferred_ ? SetupDecision::later : SetupDecision::install;
    m.completed = setup_deferred_ || balanced_installed();
    return m;
}

// ---- model setup -------------------------------------------------------------

HostSystem AppController::gpu_host() const {
    return gpu_host_ ? *gpu_host_ : detect_host(paths_.stem_fission_dir);
}

bool AppController::gpu_support_offered() const {
    const auto h = gpu_host();
    // Stem Fission needs it on AMD only, and finds other cards by itself.
    if (!find_demucs_model(review_.model_key)) return h.os == HostOs::windows && choose_gpu(h).ok
                                                   && choose_gpu(h).vendor == GpuVendor::amd;
    return h.os == HostOs::windows
        && std::any_of(h.gpus.begin(), h.gpus.end(), [](const GpuCard& c) { return c.vendor != GpuVendor::other; });
}

bool AppController::gpu_support_installed() const {
    const auto h = gpu_host();
    return find_demucs_model(review_.model_key) ? gpu_.installed(h) : gpu_.runs_stem_fission(h);
}

std::string AppController::model_name(const std::string& id) {
    if (id == kGpuSupportId) return "GPU support";
    if (const auto* m = find_demucs_model(id)) return m->name;
    if (id == kSmallKey) return "Stem Fission Small";
    if (id == kLargeKey) return "Stem Fission Large";
    return id;
}

bool AppController::model_installed(const std::string& id) const {
    if (id == kBalancedKey) return balanced_installed();
    if (const auto* m = find_demucs_model(id)) return demucs_.installed(*m);
    const ModelEntry* e = catalog_.find_id(id);
    return e && !paths_.stem_fission_dir.empty() && setup_.installed(*e);
}

bool AppController::model_removable(const std::string& id) const {
    if (!model_installed(id)) return false;
    return !find_demucs_model(id) || demucs_dir(id) == demucs_.root() / id;
}

bool AppController::select_model(const std::string& id) {
    if (!model_installed(id)) return false;
    review_.model_key = id;
    set_mode(review_.mode); // four parts become six, or back
    return true;
}

SetupPlan AppController::model_plan(const std::string& id) const {
    if (id == kGpuSupportId) return gpu_.plan(gpu_host());
    if (const auto* m = find_demucs_model(id)) return demucs_.plan(*m, detect_host(demucs_.root()));
    const ModelEntry* e = catalog_.find_id(id);
    return e ? setup_.plan(*e, detect_host(setup_.root())) : SetupPlan{};
}

std::string AppController::setup_model_id() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return setup_id_;
}

SetupProgress AppController::setup_progress() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return setup_progress_;
}

void AppController::start_model_setup(const std::string& id) {
    const ModelEntry* e = catalog_.find_id(id);
    const DemucsModel* demucs = find_demucs_model(id);
    const bool gpu = id == kGpuSupportId;
    if ((!e && !gpu) || setting_up()) return;
    if (setup_thread_.joinable()) setup_thread_.join();
    cancel_setup_.store(false);
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        setup_id_ = id;
        setup_progress_ = {};
        if (demucs) setup_progress_ = {SetupStep::model, 0, demucs->bytes(), true};
    }
    setting_up_.store(true);
    setup_thread_ = std::thread([this, id, entry = e ? *e : ModelEntry{}, demucs, gpu] {
        SetupResult r;
        try {
            const auto progress = [this](const SetupProgress& p) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    setup_progress_ = p;
                }
                if (on_setup_progress) on_setup_progress(p);
            };
            const auto stop = [this] { return cancel_setup_.load(); };
            r = gpu      ? gpu_.install(gpu_host(), progress, stop)
              : demucs   ? demucs_.install(*demucs, detect_host(demucs_.root()), progress, stop)
                         : setup_.install(entry, detect_host(setup_.root()), progress, stop);
        } catch (const std::exception&) {
            r = {};
            r.message = "Setup failed: not enough memory or disk space.";
        }
        setting_up_.store(false);
        if (on_setup_done) on_setup_done(id, r);
    });
}

std::string AppController::remove_model(const std::string& id) {
    if (id == kGpuSupportId) {
        if (setting_up()) return "Wait for the running setup to finish first.";
        if (separating()) return "Wait for the running separation to finish first.";
        return gpu_.remove(gpu_host());
    }
    const ModelEntry* e = catalog_.find_id(id);
    if (!e || !model_removable(id)) return "This model cannot be removed here.";
    if (setting_up()) return "Wait for the running setup to finish first.";
    if (separating()) return "Wait for the running separation to finish first.";
    const auto* demucs = find_demucs_model(id);
    const auto err = demucs ? demucs_.remove(*demucs) : setup_.remove(*e);
    if (review_.model_key == id && !model_installed(id)) {
        review_.model_key = kBalancedKey; // shown as missing if it is
        const auto ids = catalog_.ids();
        const auto other = std::find_if(ids.begin(), ids.end(), [this](auto& i) { return model_installed(i); });
        if (other != ids.end()) review_.model_key = *other;
        set_mode(review_.mode);
    }
    return err;
}

// ---- import ------------------------------------------------------------------

std::string AppController::import_local(const std::string& path, bool unlimited) {
    if (separating()) return "A separation is running. Cancel it before importing another file.";
    return accept_import(mm::import_local_file(path, unlimited, next_import_folder()), unlimited);
}

void AppController::start_import(const std::string& path, bool unlimited) {
    run_import([this, path, unlimited, folder = next_import_folder()] {
        return mm::import_local_file(path, unlimited, folder, &cancel_import_);
    });
}

// Named like a job folder, so that remove_stale_jobs() finds it after a crash.
std::filesystem::path AppController::next_import_folder() {
    return paths_.scratch_dir / ("job-" + std::to_string(process_id()) + "-import-" + std::to_string(++import_seq_));
}

void AppController::run_import(std::function<LocalImportResult()> import) {
    cancel_import_.store(true);
    if (import_thread_.joinable()) import_thread_.join();
    cancel_import_.store(false);
    import_thread_ = std::thread([this, import = std::move(import)] {
        auto res = std::make_shared<LocalImportResult>();
        try {
            *res = import();
        } catch (const std::exception&) {
            res->ok = false;
            res->reason = "There is not enough memory to open this file.";
        }
        if (on_imported) on_imported(res);
    });
}

void AppController::start_youtube_import(const RightsConfirmation& rights, bool unlimited) {
    if (!rights.confirmed()) return; // nothing contacts YouTube without it
    const auto work = next_import_folder(), folder = next_import_folder();
    run_import([this, id = rights.video_id(), unlimited, work, folder] {
        struct Cleanup {
            const std::filesystem::path& dir;
            ~Cleanup() { std::error_code ec; std::filesystem::remove_all(dir, ec); }
        } cleanup{work};
        return import_youtube(id, unlimited, work, folder);
    });
}

LocalImportResult AppController::import_youtube(const std::string& video_id, bool unlimited,
                                                const std::filesystem::path& work,
                                                const std::filesystem::path& folder) {
    LocalImportResult out;
    const auto stop = [&](LocalImportState state, const std::string& reason) {
        out.state = state;
        out.reason = reason;
        return out;
    };
    ImportHooks hooks;
    hooks.cancelled = [this] { return cancel_import_.load(); };
    hooks.on_progress = [this, last = std::string()](const ImportProgress& p) mutable {
        const std::string now = p.stage + std::to_string(p.percent()); // downloads report far more often
        if (now != last && on_import_progress) on_import_progress(p);
        last = now;
    };

    YouTubeTools tools(paths_.youtube_dir, http_);
    const auto ready = tools.prepare(hooks);
    if (ready.cancelled) return stop(LocalImportState::cancelled, "Import cancelled.");
    if (!ready.error.empty()) return stop(LocalImportState::inaccessible, ready.error);

    YouTubeRequest req;
    req.video_id = video_id;
    req.yt_dlp = tools.yt_dlp();
    req.deno = tools.deno();
    req.work_dir = work;
    req.unlimited = unlimited;
    const auto audio = fetch_youtube_audio(req, hooks);
    out.display_name = audio.title;
    switch (audio.outcome) {
        case YouTubeOutcome::ok: break;
        case YouTubeOutcome::cancelled: return stop(LocalImportState::cancelled, "Import cancelled.");
        case YouTubeOutcome::over_default_limit:
            out.over_default_limit = true;
            out.decoded_frames = audio.seconds;
            out.sample_rate = 1;
            return stop(LocalImportState::over_default_limit, audio.message);
        case YouTubeOutcome::changed:
            tools.check_next_time();
            return stop(LocalImportState::inaccessible, ready.newest
                ? "YouTube didn’t hand over this video, even with the newest yt-dlp. Try again in a day or two, or open a copy from your computer."
                : audio.message);
        default: return stop(LocalImportState::inaccessible, audio.message);
    }

    hooks.on_progress({"read", 0, 0});
    out = mm::import_local_file(audio.file, unlimited, folder, &cancel_import_);
    out.display_name = audio.title;
    return out;
}

std::string AppController::accept_import(LocalImportResult&& res, bool unlimited) {
    if (!res.ok) return res.reason;
    auto rec = std::make_shared<Recording>();
    rec->name = res.display_name;
    rec->frames = res.decoded_frames.value_or(0);
    rec->rate = res.sample_rate.value_or(0);
    rec->channels = res.channels;
    rec->audio = std::move(res.audio);

    review_.source_name = rec->name;
    review_.decoded_frames = rec->frames;
    review_.sample_rate = rec->rate;
    review_.channels = rec->channels;
    review_.unlimited = unlimited;
    set_mode(review_.mode);
    review_.default_destination = paths_.export_dir.string();
    if (review_.destination.empty()) review_.destination = review_.default_destination;
    recording_ = std::move(rec);
    return "";
}

void AppController::clear_recording() {
    recording_.reset();
    review_.source_name.clear();
    review_.decoded_frames = review_.sample_rate = 0;
    review_.channels = 0;
}

void AppController::set_mode(int parts) {
    const ModelEntry* e = catalog_.find_id(review_.model_key);
    review_.mode = parts == 2 ? 2 : e ? e->modes.back() : 4;
    if (parts == 2) { review_.expected_parts = {"vocals", "accompaniment"}; return; }
    review_.expected_parts.clear();
    for (const char* part : kPartOrder)
        if (e && std::find(e->labels.begin(), e->labels.end(), part) != e->labels.end()) review_.expected_parts.push_back(part);
}

// ---- separation --------------------------------------------------------------

AppController::~AppController() {
    cancel();
    cancel_import();
    cancel_export();
    cancel_model_setup();
    for (auto* t : {&separation_thread_, &import_thread_, &export_thread_, &setup_thread_})
        if (t->joinable()) t->join();
}

std::string AppController::no_room(const std::filesystem::path& folder, std::uint64_t bytes, const std::string& purpose) const {
    std::optional<std::uint64_t> free;
    if (free_space_) free = free_space_(folder);
    else {
        bool known = false;
        std::uint64_t n = 0;
        storage_preflight(folder, 0, known, n);
        if (known) free = n;
    }
    constexpr std::uint64_t kSpare = 50'000'000; // for everything small
    if (!free || *free >= bytes + kSpare) return "";
    return purpose + " needs about " + size_words(bytes + kSpare) + " of free disk space, and only " + size_words(*free)
         + " is free. Free some space" + (purpose == "This export" ? " or choose another folder" : "") + ", then try again.";
}

void AppController::report(const std::string& stage, std::uint64_t done, std::uint64_t total) {
    AppProgress p{stage, done, total};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        progress_ = p;
    }
    if (on_progress) on_progress(p);
}

AppProgress AppController::last_progress() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return progress_;
}

std::string AppController::last_error() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return last_error_;
}

std::shared_ptr<const StemResult> AppController::result() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return result_;
}

int AppController::windows_at_once(std::uint64_t memory_bytes, unsigned cores, std::uint64_t available_bytes) {
    // Each window takes about 2 GB on the processor. The first 8 GB of a computer
    // are left to everything else, and one window comes with each 4 GB above
    // them: 2 windows with 16 GB, 6 with 32 GB. Beyond half of the logical cores,
    // or eight, it gets no faster.
    constexpr std::uint64_t kGiB = 1ull << 30;
    // A computer reports a little less than it has, so round.
    const auto total = static_cast<int>((memory_bytes + kGiB / 2) / kGiB);
    int windows = std::min((total - 8) / 4, static_cast<int>(cores / 2));
    // Nor more than fit in what is free now, so that the computer does not swap.
    if (available_bytes) {
        const std::uint64_t spare = available_bytes > 2 * kGiB ? available_bytes - 2 * kGiB : 0;
        windows = std::min<int>(windows, static_cast<int>(std::min<std::uint64_t>(spare / (kGiB * 21 / 10), 8)));
    }
    return std::clamp(windows, 1, 8);
}

ComputeDevice AppController::job_device() const {
    if (!find_demucs_model(review_.model_key) && gpu_support_offered())
        return device_ == ComputeDevice::gpu && gpu_support_installed() ? ComputeDevice::gpu : ComputeDevice::cpu;
    // On Windows the built-in engine has no GPU path: that takes GPU support.
    if (find_demucs_model(review_.model_key) && gpu_host().os == HostOs::windows)
        return device_ == ComputeDevice::gpu && gpu_support_installed() ? ComputeDevice::gpu : ComputeDevice::cpu;
    const ModelEntry* e = find_demucs_model(review_.model_key) ? nullptr : catalog_.find_id(review_.model_key);
    if (!e) return device_;
    if (!setup_.gpu_works(*e)) return ComputeDevice::cpu;
#if defined(__APPLE__)
    return device_;
#else
    return ComputeDevice::gpu; // the choice is only shown where Balanced has a GPU path too
#endif
}

void AppController::start_separation() {
    if (separating() || !recording_) return;
    if (separation_thread_.joinable()) separation_thread_.join(); // previous, finished job

    cancel_.store(false);
    outcome_.store(JobOutcome::none);
    separating_.store(true);

    // Each job works in its own folder, so the previous result stays intact.
    auto out = std::make_shared<StemResult>();
    out->dir = paths_.scratch_dir / ("job-" + std::to_string(process_id()) + "-" + std::to_string(++job_seq_));

    Job job;
    job.recording = recording_;
    job.parts = review_.mode;
    SeparationRequest& req = job.request;
    req.worker_path = paths_.worker_path;
    req.work_dir = out->dir.string();
    req.job_id = "app-" + std::to_string(job_seq_);
    req.input = "input.f32";
    req.model_key = review_.model_key;
    const ModelEntry* e = catalog_.find_id(req.model_key);
    req.revision = e ? e->version : "";
    req.mode = e ? e->modes.back() : 4; // the engine always makes every part; two parts are combined here
    const auto computer = detect_host(paths_.scratch_dir);
    req.threads = windows_at_once(computer.memory_bytes, std::thread::hardware_concurrency(), computer.available_memory_bytes);
    req.shift_frames = 0;
    req.device = job_device();
    if (find_demucs_model(req.model_key)) {
        req.model_root = path_utf8(demucs_dir(req.model_key));
        const auto host = gpu_host();
        if (host.os == HostOs::windows && req.device == ComputeDevice::gpu) {
            job.fallback = req;
            job.fallback->device = ComputeDevice::cpu;
            req.worker_path = path_utf8(gpu_.python(choose_gpu(host).vendor));
            req.worker_args = {"-I", path_utf8(gpu_.worker_script())};
        }
    } else {
        // PyTorch uses these only when it runs on the processor.
        req.threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
        if (e) {
            req.worker_path = path_utf8(setup_.python());
            req.worker_args = {"-I", path_utf8(setup_.worker_script())};
            req.model_root = path_utf8(setup_.model_dir(*e));
            if (req.device == ComputeDevice::gpu && gpu_support_offered()) { // an AMD card
                job.fallback = req;
                job.fallback->device = ComputeDevice::cpu;
                req.worker_path = path_utf8(gpu_.python(GpuVendor::amd));
                req.worker_args.insert(req.worker_args.end(), {"--device", "cuda"});
            }
        }
    }

    separation_thread_ = std::thread([this, job, out]() mutable {
        SeparationResult res;
        try {
            res = separate_recording(job, *out);
        } catch (const std::exception&) {
            res = {};
            res.message = "Separation failed: not enough memory or disk space.";
        }
        if (res.status == SeparationStatus::complete && cancel_.load()) {
            res.status = SeparationStatus::cancelled;
            res.message = "Separation cancelled.";
        }

        const bool ok = res.status == SeparationStatus::complete;
        const std::string msg = ok ? "Separation complete (" + std::to_string(out->set.count) + " parts)."
                              : res.message.empty() ? "Separation failed." : res.message;
        if (ok) {
            audition_ = AuditionMix(out->labels());
            audition_.set_total_frames(out->frames);
        }
        std::shared_ptr<const StemResult> finished = std::move(out);
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (ok) result_.swap(finished);
            else last_error_ = msg;
        }
        finished.reset(); // deletes the partial or replaced folder
        outcome_.store(ok ? JobOutcome::complete
                          : res.status == SeparationStatus::cancelled ? JobOutcome::cancelled
                                                                      : JobOutcome::failed);
        separating_.store(false);
        if (on_terminated) on_terminated(ok, msg);
    });
}

SeparationResult AppController::separate_recording(Job& job, StemResult& out) {
    SeparationResult fail;
    fail.status = SeparationStatus::failed;
    const Recording& rec = *job.recording;
    SeparationRequest& req = job.request;
    const std::filesystem::path work = out.dir;

    report("load", 0, 1);
    std::error_code ec;
    std::filesystem::create_directories(work, ec);
    if (ec) { fail.message = "Could not create a working folder for the separation."; return fail; }

    out.source_name = rec.name;
    out.frames = rec.frames;
    out.rate = rec.rate;
    out.model_name = model_name(req.model_key);
    out.requested_device = req.device;
    const ModelEntry* entry = catalog_.find_id(req.model_key);
    if (entry) out.model_version = version_text(entry->id, entry->version);
    out.recording = job.recording;
    out.original = rec.audio->file();

    // Authoritative timeline -> headerless interleaved stereo f32 at the model
    // rate (contracts/worker.md: audio only by file, HTDemucs at 44.1 kHz).
    req.rate = kModelRate;
    req.frames = output_length(rec.frames, rec.rate, kModelRate);

    // The engine writes every part, and converting one needs room for a second copy.
    const std::uint64_t part_bytes = std::max<std::uint64_t>(rec.frames, req.frames) * 2 * sizeof(float);
    fail.message = no_room(work, (static_cast<std::uint64_t>(req.mode) + 1) * part_bytes, "Splitting this recording");
    if (!fail.message.empty()) return fail;

    const auto write = [&](std::unique_ptr<StereoSource> in, const std::filesystem::path& file) {
        if (write_f32(*in, file, fail.message, &cancel_)) return true;
        if (cancel_.load()) {
            fail.status = SeparationStatus::cancelled;
            fail.message = "Separation cancelled.";
        }
        return false;
    };
    // At the model's own rate the engine can read the recording itself.
    std::filesystem::create_hard_link(out.original, work / req.input, ec);
    if (rec.rate != kModelRate || ec) {
        std::filesystem::remove(work / req.input, ec);
        if (!write(resampled(open_f32(out.original), rec.rate, kModelRate, req.frames), work / req.input)) return fail;
    }

    const auto split = [&](const SeparationRequest& with) {
        return run_separation(with,
            [&](const std::string& stage, std::uint64_t done, std::uint64_t total) { report(stage, done, total); },
            [&]() { return cancel_.load(std::memory_order_relaxed); });
    };
    auto res = split(req);
    // Anything that stops the graphics card, a crash of its library included,
    // leaves the job to the built-in engine. The result says which one ran.
    if (job.fallback && !cancel_.load()
        && (res.status == SeparationStatus::failed || res.status == SeparationStatus::launch_failed)) {
        job.fallback->rate = req.rate;
        job.fallback->frames = req.frames;
        report("load", 0, 1);
        res = split(*job.fallback);
    }
    std::filesystem::remove(work / req.input, ec);
    if (res.status == SeparationStatus::failed) {
        if (res.code == FailureCode::resource_limit)
            res.message = "This computer ran out of memory. Close other apps, or choose a smaller model.";
        else if (res.code == FailureCode::model_invalid && model_removable(req.model_key))
            res.message = "Part of " + out.model_name + " is missing or damaged. Remove it in the model list, then get it again.";
    }
    if (res.status != SeparationStatus::complete || !res.stems) return res;
    out.device = res.device;

    auto& files = res.stems->label_to_file;
    std::uint64_t step = 0;
    const std::uint64_t steps = files.size() + static_cast<std::uint64_t>(job.parts);
    report("check", step, steps);

    auto order = [](const std::string& label) {
        return std::find(std::begin(kPartOrder), std::end(kPartOrder), label) - std::begin(kPartOrder);
    };
    std::stable_sort(files.begin(), files.end(),
                     [&](auto& a, auto& b) { return order(a.first) < order(b.first); });

    // Put the stems back on the recording's own timeline, so that audition and
    // export share the original rate and exact frame count.
    auto cancelled = [&] {
        if (!cancel_.load()) return false;
        fail.status = SeparationStatus::cancelled;
        fail.message = "Separation cancelled.";
        return true;
    };
    for (auto& lf : files) {
        if (cancelled()) return fail;
        if (rec.rate != kModelRate) {
            const auto converted = work / "converted.f32";
            if (!write(resampled(open_f32(work / lf.second), kModelRate, rec.rate, rec.frames), converted)) return fail;
            std::filesystem::rename(converted, work / lf.second, ec);
            if (ec) { fail.message = "Could not store the separated parts."; return fail; }
        }
        report("check", ++step, steps);
    }

    // Two parts: vocals, and the sum of everything else (FR-004).
    if (job.parts == 2) {
        std::vector<std::pair<std::filesystem::path, float>> rest;
        std::pair<std::string, std::string> vocals;
        for (auto& lf : files) {
            if (lf.first == "vocals") vocals = lf;
            else rest.emplace_back(work / lf.second, 1.0f);
        }
        if (vocals.first.empty() || rest.empty()) { fail.message = "Could not combine the accompaniment."; return fail; }
        if (!write(sum_of(rest, rec.frames), work / "accompaniment.f32")) return fail;
        for (auto& p : rest) std::filesystem::remove(p.first, ec);
        files = {vocals, {"accompaniment", "accompaniment.f32"}};
        res.stems->count = 2;
    }

    // Every part must cover the whole recording with valid audio.
    for (auto& lf : files) {
        if (cancelled()) return fail;
        std::vector<float> peaks;
        if (!compute_peaks(work / lf.second, rec.frames, kPeakBins, peaks, fail.message)) return fail;
        out.peaks.push_back(std::move(peaks));
        report("check", ++step, steps);
    }
    out.set = *res.stems;
    return res;
}

// ---- audition ----------------------------------------------------------------

std::vector<StemBuffer> AppController::load_stem_buffers(std::string& err) const {
    auto r = result();
    if (!r) { err = "No completed stems to audition."; return {}; }
    err.clear();
    std::vector<StemBuffer> out;
    for (auto& lf : r->set.label_to_file) {
        StemBuffer sb;
        sb.label = lf.first;
        sb.samples = read_f32(r->dir / lf.second);
        sb.frames = sb.samples.size() / 2; // stereo interleaved
        out.push_back(std::move(sb));
    }
    return out;
}

std::optional<std::vector<float>> AppController::original_timeline(std::string& err) const {
    if (!recording_) { err = "No source timeline loaded."; return std::nullopt; }
    err.clear();
    return read_f32(recording_->audio->file());
}

// ---- export ------------------------------------------------------------------

ExportRequest AppController::make_export(OutputKind kind, std::vector<std::string> labels,
                                         const std::string& destination) const {
    ExportRequest r;
    r.kind = kind;
    r.labels = std::move(labels);
    r.settings = settings_;
    r.destination = destination;
    r.mix = audition_;
    r.result = result();
    if (r.result) r.settings.source_rate = r.result->rate;
    return r;
}

ExportOutcome AppController::run_export(const ExportRequest& req) const {
    ExportOutcome out;
    out.kind = req.kind;
    out.settings = req.settings;
    auto fail = [&](std::string why) { out.error = std::move(why); return out; };
    auto stop = [&] {
        out.cancelled = cancel_export_.load();
        if (out.cancelled) out.error = "Export cancelled. Nothing was saved.";
        return out.cancelled;
    };

    if (!req.result) return fail("Nothing to export: separate a recording first.");
    const StemResult& stems = *req.result;
    if (!req.settings.valid())
        return fail("These export settings are not supported (FLAC cannot carry 32-bit float).");

    const FrameRate rate = req.settings.resolved_rate();
    const FrameCount frames = export_length(stems.frames, stems.rate, rate);
    const std::string base = export_base_name(stems.source_name);
    const std::string ext = req.settings.format == ExportFormat::flac ? ".flac" : ".wav";

    const std::uint64_t files = req.kind == OutputKind::mix ? 1 : req.labels.size();
    const std::uint64_t sample_bytes = req.settings.depth == ExportDepth::bit16 ? 2 : req.settings.depth == ExportDepth::bit24 ? 3 : 4;
    // FLAC never gets noticeably larger than the same audio as WAV.
    std::string err = no_room(req.destination, files * frames * 2 * sample_bytes, "This export");
    if (!err.empty()) return fail(err);

    StagedExport staging;
    err = open_staging(req.destination, paths_.export_dir, paths_.scratch_dir, ++staging_seq_, staging);
    if (!err.empty()) return fail(err);

    std::vector<RawTarget> targets;
    if (req.kind == OutputKind::raw) {
        for (auto& lf : stems.set.label_to_file) {
            if (std::find(req.labels.begin(), req.labels.end(), lf.first) == req.labels.end()) continue;
            targets.push_back({lf.first, stems.dir / lf.second, staging.dir / (base + "-" + lf.first + ext)});
        }
        if (targets.empty()) return fail("Choose at least one stem to export.");
        for (auto& t : targets) {
            if (stop()) return out;
            ExportResult er;
            if (!write_export_files(req.settings, frames, {t}, staging.dir, er, &cancel_export_))
                return stop() ? out : fail(er.message.empty() ? "Stem export failed while writing files." : er.message);
        }
    } else {
        MixRenderRequest mr;
        mr.mix = &req.mix;
        for (auto& lf : stems.set.label_to_file) mr.stems.emplace_back(lf.first, stems.dir / lf.second);
        mr.cancel = &cancel_export_;
        mr.settings = req.settings;
        mr.source_frames = stems.frames;
        mr.output = staging.dir / (base + "-mix" + ext);
        auto rr = render_mix_to_file(mr);
        if (!rr.ok) return stop() ? out : fail(rr.message.empty() ? "Mix render failed." : rr.message);
        targets.push_back({"mix", {}, mr.output});
    }

    // Pre-publication verification (FR-012), then one no-replace rename.
    if (stop()) return out;
    auto vr = verify_export(targets, rate, frames, 2, &cancel_export_);
    if (!vr.ok) return stop() ? out : fail(vr.message.empty() ? "Export failed verification." : vr.message);
    if (stop()) return out;
    err = publish_unique(staging, req.destination,
                         base + (req.kind == OutputKind::raw ? "-stems" : "-mix"), out.folder);
    if (!err.empty()) return fail(err);
    for (auto& t : targets) out.files.emplace_back(t.label, t.output.filename().string());
    out.ok = true;
    return out;
}

void AppController::start_export(ExportRequest req) {
    if (exporting()) return;
    if (export_thread_.joinable()) export_thread_.join();
    cancel_export_.store(false);
    exporting_.store(true);
    export_thread_ = std::thread([this, req = std::move(req)]() mutable {
        ExportOutcome out;
        try {
            out = run_export(req);
        } catch (const std::exception&) {
            out.kind = req.kind;
            out.error = "Export failed: not enough memory or disk space.";
        }
        req.result.reset();
        exporting_.store(false);
        if (on_exported) on_exported(out);
    });
}

std::string AppController::export_now(OutputKind kind, const std::string& destination) {
    auto r = result();
    auto out = run_export(make_export(kind, r ? r->labels() : std::vector<std::string>{}, destination));
    if (out.ok) last_published_ = out.folder;
    return out.error;
}

std::string AppController::export_stems(const std::string& destination) {
    return export_now(OutputKind::raw, destination);
}

std::string AppController::export_mix(const std::string& destination) {
    return export_now(OutputKind::mix, destination);
}

} // namespace mm
