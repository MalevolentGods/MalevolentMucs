// demucs_setup.cpp - downloads and removes the Demucs weights.
#include "Models/demucs_setup.h"

#include "Models/download.h"
#include "Platform/process.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace mm {
namespace fs = std::filesystem;
namespace {

constexpr std::uint64_t kSpare = 100 * 1000 * 1000; // left free next to the download

// For a 4-minute song, measured in the app on an M5 Ultra with 36 CPU cores and 256 GB
// (docs/architecture.md). With less memory the CPU splits fewer windows at once.
const char* mac_speed(EngineFamily f) {
    switch (f) {
        case EngineFamily::demucs_fast:         return "About 3 seconds for a 4-minute song on the GPU of an M5 Ultra, and 35 seconds on its CPU. Longer on smaller chips. The quickest model on a CPU.";
        case EngineFamily::demucs_high_quality: return "About 7 seconds for a 4-minute song on the GPU of an M5 Ultra, and 3 minutes on its CPU. Longer on smaller chips.";
        default:                                return "About 3 seconds for a 4-minute song on the GPU of an M5 Ultra, and 1 minute on its CPU. Longer on smaller chips.";
    }
}

// For a 4-minute song, measured on a Ryzen 7 7800X3D with eight windows at once (docs/windows.md).
const char* pc_speed(EngineFamily f) {
    switch (f) {
        case EngineFamily::demucs_fast:         return "About 2 minutes for a 4-minute song on a recent 8-core processor, and longer on smaller ones or with less memory. The quickest Demucs model on a PC.";
        case EngineFamily::demucs_high_quality: return "About 10 minutes for a 4-minute song on a recent 8-core processor, and longer on smaller ones or with less memory.";
        default:                                return "About 3 minutes for a 4-minute song on a recent 8-core processor, and longer on smaller ones or with less memory.";
    }
}

} // namespace

bool DemucsSetup::installed(const DemucsModel& m) const {
    return !root_.empty() && std::all_of(m.files.begin(), m.files.end(), [&](const DemucsFile& f) {
        return size_of(model_dir(m) / f.name) == f.bytes;
    });
}

SetupPlan DemucsSetup::plan(const DemucsModel& m, const HostSystem& h) const {
    using State = SetupCheck::State;
    SetupPlan p;
    p.weights_only = true;
    const bool extended = m.family == EngineFamily::demucs_extended;
    const std::string computer = h.os == HostOs::windows ? "PC" : "Mac";
    for (auto& f : m.files) p.download_bytes += bytes_missing(model_dir(m) / f.name, f.bytes);
    p.disk_bytes = p.download_bytes + kSpare;
    const auto add = [&](State s, std::string label, std::string text) {
        p.checks.push_back({s, std::move(label), std::move(text), {}});
    };

    if (extended)
        add(State::info, "Quality", "The piano part is weak: it misses notes and picks up other instruments. Guitar works better, "
                                    "but not for every sound.");
    add(State::ok, "Download", size_words(p.download_bytes) + " from Hugging Face. No account needed.");
    const bool room = h.free_disk_bytes >= p.disk_bytes;
    add(room ? State::ok : State::problem, "Disk space",
        size_words(p.disk_bytes) + " free. This " + computer + " has " + size_words(h.free_disk_bytes) + ".");
    const auto memory = h.memory_bytes >> 30;
    const bool enough = h.memory_bytes == 0 || memory >= 8;
    add(enough ? State::ok : State::warning, "Memory",
        "8 GB or more." + (h.memory_bytes ? " This " + computer + " has " + std::to_string(memory) + " GB." : std::string())
            + (enough ? "" : " Splitting may be very slow or fail."));
    add(State::ok, "Speed", h.os == HostOs::windows ? pc_speed(m.family) : mac_speed(m.family));
    // Packaging/NOTICES.md: nobody has stated clear terms for the weights.
    add(State::warning, "Licence",
        extended ? "The Demucs code is free (MIT). Its author says these weights are probably for non-commercial use only."
                 : "The Demucs code is free (MIT), but its author says the terms for the weights are unclear. "
                   "Check them before any commercial use.");

    p.about = std::string(m.summary) + ". By Meta, converted for this app’s engine by the demucs.cpp project.";
    p.footer = "After the download it works without internet. You can remove it from the model list.";
    p.can_install = room;
    return p;
}

SetupResult DemucsSetup::install(const DemucsModel& m, const HostSystem& host,
                                 const std::function<void(const SetupProgress&)>& on_progress,
                                 const std::function<bool()>& cancelled) const {
    SetupResult result;
    const auto fail = [&](std::string message) { result.message = std::move(message); return result; };
    for (auto& c : plan(m, host).checks)
        if (c.state == SetupCheck::State::problem) return fail("There isn’t enough disk space. " + c.text);
    if (root_.empty()) return fail("There is no folder for the models.");
    const auto dir = model_dir(m);
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return fail("Could not create " + path_utf8(dir) + ".");

    const fs::path log = dir / "download.log";
    std::uint64_t before = 0;
    for (auto& f : m.files) {
        const auto report = [&](std::uint64_t n) {
            if (on_progress) on_progress({SetupStep::model, before + n, m.bytes(), true});
        };
        report(0);
        const auto r = download_file({source_ + f.remote, dir / f.name, f.bytes, f.sha256, "the model"}, log, report,
                                     [&] { return !cancelled || !cancelled(); });
        if (!r.ok) {
            if (cancelled && cancelled()) { result.cancelled = true; return fail("Download stopped."); }
            if (r.from_curl) {
                std::ifstream in(log, std::ios::binary);
                result.details.assign(std::istreambuf_iterator<char>(in), {});
                if (result.details.size() > 1500) result.details.erase(0, result.details.size() - 1500);
            }
            return fail(r.message);
        }
        before += f.bytes;
    }
    fs::remove(log, ec);
    result.ok = true;
    return result;
}

std::string DemucsSetup::remove(const DemucsModel& m) const {
    const auto dir = model_dir(m);
    std::error_code ec, first;
    const auto drop = [&](const fs::path& p) { fs::remove(p, ec); if (ec && !first) first = ec; };
    for (auto& f : m.files) {
        drop(dir / f.name);
        drop(dir / (std::string(f.name) + ".part"));
    }
    drop(dir / "download.log");
    fs::remove(dir, ec); // only when empty
    return first ? "Some files could not be removed from " + path_utf8(dir) + ": " + first.message() : "";
}

} // namespace mm
