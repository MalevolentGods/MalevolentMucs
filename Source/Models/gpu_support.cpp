// gpu_support.cpp - see gpu_support.h.
#include "Models/gpu_support.h"

#include "Models/setup_run.h"

#include <algorithm>
#include <cstdlib>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace mm {
namespace fs = std::filesystem;
namespace {

constexpr std::uint64_t kGB = 1000ULL * 1000 * 1000;

// AMD's list for PyTorch 2.9.1 on Windows (ROCm 7.2.1). Other Radeon cards are
// not supported, however similar their names.
constexpr const char* kAmdCards[] = {
    "AMD Radeon RX 9070", "AMD Radeon RX 9070 XT", "AMD Radeon AI PRO R9700", "AMD Radeon RX 9060 XT",
    "AMD Radeon RX 7900 XTX", "AMD Radeon PRO W7900", "AMD Radeon PRO W7900 Dual Slot", "AMD Radeon RX 7700"};

constexpr const char* kNvidiaIndex = "https://download.pytorch.org/whl/cu132";
constexpr const char* kIntelIndex = "https://download.pytorch.org/whl/xpu";

// Compares dotted version numbers.
bool at_least(const std::string& have, std::initializer_list<long> want) {
    const char* p = have.c_str();
    for (long w : want) {
        char* end = nullptr;
        const long v = std::strtol(p, &end, 10);
        if (v != w) return v > w;
        p = *end == '.' ? end + 1 : end;
    }
    return true;
}

GpuChoice judge(const GpuCard& card, const HostSystem& h) {
    GpuChoice c;
    c.vendor = card.vendor;
    c.card = card;
    const auto has = [&](const char* s) { return card.name.find(s) != std::string::npos; };
    const bool eleven = std::atoi(h.os_version.c_str()) >= 11;
    switch (card.vendor) {
        case GpuVendor::nvidia:
            if (!has("RTX") && !has("GTX 16"))
                c.reason = "PyTorch needs an NVIDIA RTX or GTX 16 series card, not the " + card.name + ".";
            else if (!card.driver.empty() && !at_least(card.driver, {580})) {
                c.reason = "Update NVIDIA’s driver to 580 or newer, then open this again. This PC has " + card.driver + ".";
                c.link = "https://www.nvidia.com/drivers";
            }
            break;
        case GpuVendor::amd:
            if (std::none_of(std::begin(kAmdCards), std::end(kAmdCards), [&](const char* n) { return card.name == n; }))
                c.reason = "AMD’s PyTorch for Windows doesn’t support the " + card.name + ".";
            else if (!eleven)
                c.reason = "AMD’s PyTorch needs Windows 11.";
            else if (!card.driver.empty() && !at_least(card.driver, {26, 2, 2})) {
                c.reason = "Update AMD’s driver to 26.2.2 or newer, then open this again. This PC has " + card.driver + ".";
                c.link = "https://www.amd.com/en/support";
            }
            break;
        case GpuVendor::intel:
            if (!has("Arc"))
                c.reason = "PyTorch needs Intel Arc graphics, not the " + card.name + ".";
            else if (!eleven)
                c.reason = "PyTorch for Intel graphics needs Windows 11.";
            break;
        case GpuVendor::other:
            c.reason = "PyTorch has no build for the " + card.name + ".";
            break;
    }
    c.ok = c.reason.empty();
    return c;
}

// AMD's environment also holds Stem Fission's code.
constexpr const char* kStemFissionMarker = "graphics-stem-fission";

std::string runtime_id(GpuVendor v) {
    switch (v) {
        case GpuVendor::nvidia: return "nvidia torch-2.16.0+cu132 demucs-4.1.0";
        case GpuVendor::amd:    return "amd torch-2.9.1+rocm7.2.1 demucs-4.1.0";
        case GpuVendor::intel:  return "intel torch-2.16.0+xpu demucs-4.1.0";
        case GpuVendor::other:  break;
    }
    return "";
}

// AMD's files are listed with their sizes; the others are estimates.
struct Sizes { std::uint64_t download, disk; bool estimate; };
Sizes sizes(GpuVendor v) {
    switch (v) {
        case GpuVendor::amd:    return {23 * kGB / 10, 10 * kGB, false};
        case GpuVendor::nvidia: return {3 * kGB, 10 * kGB, true};
        default:                return {2 * kGB, 8 * kGB, true};
    }
}

} // namespace

GpuChoice choose_gpu(const HostSystem& h) {
    GpuChoice best;
    best.reason = "No graphics card was found.";
    if (h.os != HostOs::windows) { best.reason = "This is only needed on Windows."; return best; }
    bool have = false;
    for (auto vendor : {GpuVendor::nvidia, GpuVendor::amd, GpuVendor::intel, GpuVendor::other})
        for (const auto& card : h.gpus) {
            if (card.vendor != vendor) continue;
            auto c = judge(card, h);
            if (c.ok) return c;
            if (!have) { best = std::move(c); have = true; }
        }
    return best;
}

std::vector<GpuCard> detect_gpus() {
    std::vector<GpuCard> out;
#if defined(_WIN32)
    // The device class of display adapters. Reading it needs no rights.
    const wchar_t* path = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    for (int i = 0; i < 16; ++i) {
        wchar_t key[200];
        std::swprintf(key, 200, L"%ls\\%04d", path, i);
        const auto value = [&](const wchar_t* name) {
            wchar_t buf[256] = {};
            DWORD bytes = sizeof buf - sizeof(wchar_t);
            if (::RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, buf, &bytes) != ERROR_SUCCESS)
                return std::string();
            const int n = ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
            std::string s(n > 0 ? n - 1 : 0, '\0');
            if (n > 1) ::WideCharToMultiByte(CP_UTF8, 0, buf, -1, s.data(), n, nullptr, nullptr);
            return s;
        };
        std::string id = value(L"MatchingDeviceId");
        std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (id.rfind("pci\\", 0) != 0) continue; // virtual screens
        GpuCard card;
        card.name = value(L"DriverDesc");
        card.vendor = id.find("ven_10de") != std::string::npos ? GpuVendor::nvidia
                    : id.find("ven_1002") != std::string::npos ? GpuVendor::amd
                    : id.find("ven_8086") != std::string::npos ? GpuVendor::intel : GpuVendor::other;
        if (card.vendor == GpuVendor::amd) card.driver = value(L"RadeonSoftwareVersion");
        if (card.vendor == GpuVendor::nvidia) {
            // Windows writes 581.42 as 32.0.15.8142.
            std::string digits;
            for (char c : value(L"DriverVersion")) if (c >= '0' && c <= '9') digits += c;
            if (digits.size() >= 5) card.driver = digits.substr(digits.size() - 5, 3) + "." + digits.substr(digits.size() - 2);
        }
        if (!card.name.empty()) out.push_back(std::move(card));
    }
#endif
    return out;
}

GpuSupport::GpuSupport(fs::path stem_fission_root, fs::path worker_dir)
    : base_(std::move(stem_fission_root)), worker_dir_(std::move(worker_dir)),
      sources_(StemFissionSources::for_host(HostOs::windows)) {}

fs::path GpuSupport::root(GpuVendor v) const {
    if (base_.empty()) return {};
    return v == GpuVendor::amd ? base_.parent_path() / "graphics-amd" : base_;
}

fs::path GpuSupport::python(GpuVendor v) const {
    const std::function<void(const SetupProgress&)> quiet;
    const std::function<bool()> never;
    return SetupRun{root(v), sources_, quiet, never}.python();
}

fs::path GpuSupport::worker_script() const { return worker_dir_ / "demucs_gpu_worker.py"; }

bool GpuSupport::installed(const HostSystem& h) const {
    const auto c = choose_gpu(h);
    if (!c.ok || base_.empty()) return false;
    std::error_code ec;
    return fs::exists(python(c.vendor), ec) && read_text(root(c.vendor) / "graphics") == runtime_id(c.vendor);
}

bool GpuSupport::runs_stem_fission(const HostSystem& h) const {
    const auto c = choose_gpu(h);
    std::error_code ec;
    return c.vendor == GpuVendor::amd && installed(h) && fs::exists(root(c.vendor) / kStemFissionMarker, ec)
        && read_text(root(c.vendor) / kStemFissionMarker) == sources_.package_url;
}

SetupPlan GpuSupport::plan(const HostSystem& h) const {
    using State = SetupCheck::State;
    SetupPlan p;
    const auto c = choose_gpu(h);
    auto add = [&](State s, std::string label, std::string text, std::string link = {}) {
        p.checks.push_back({s, std::move(label), std::move(text), std::move(link)});
    };
    p.about = std::string("Splitting with the ") + (c.vendor == GpuVendor::amd ? "Demucs and Stem Fission" : "Demucs")
            + " models can use this PC’s graphics card, which is much faster than the processor. "
              "It needs Python and PyTorch. The app gets everything for you.";
    p.footer = "Everything stays in one folder, and you can remove it again. If the card fails, the processor splits instead.";
    add(c.ok ? State::ok : State::problem, "Graphics",
        c.ok ? c.card.name + (c.card.driver.empty() ? "" : ", driver " + c.card.driver) + "." : c.reason, c.link);
    if (!c.ok) return p;

    if (!h.has_vc_runtime)
        add(State::problem, "Visual C++", "PyTorch needs Microsoft’s free Visual C++ runtime. Install it, then open this again.",
            "https://aka.ms/vs/17/release/vc_redist.x64.exe");

    const auto s = sizes(c.vendor);
    // Set up before Stem Fission could use the card: only its small package is missing.
    const bool top_up = c.vendor == GpuVendor::amd && installed(h);
    p.download_bytes = top_up ? 30 * kGB / 1000 : s.download;
    p.disk_bytes = top_up ? kGB / 2 : s.disk;
    const std::string from = c.vendor == GpuVendor::amd ? " from AMD, GitHub and PyPI." : " from GitHub, PyPI and pytorch.org.";
    add(State::ok, "Download", (s.estimate || top_up ? "About " : "") + size_words(p.download_bytes) + from + " No account needed.");
    add(h.free_disk_bytes >= p.disk_bytes ? State::ok : State::problem, "Disk space",
        size_words(p.disk_bytes) + " free during setup. This PC has " + size_words(h.free_disk_bytes) + ".");
    if (c.vendor == GpuVendor::amd)
        add(State::ok, "Speed", "A 4-minute song took about 10 seconds with Balanced on a Radeon RX 7900 XTX.");
    else
        add(State::warning, "Untested", "This has only been tried with an AMD card. It may not work with yours.");
    p.can_install = std::none_of(p.checks.begin(), p.checks.end(),
                                 [](const SetupCheck& x) { return x.state == State::problem; });
    return p;
}

SetupResult GpuSupport::install(const HostSystem& h, const std::function<void(const SetupProgress&)>& on_progress,
                                const std::function<bool()>& cancelled) const {
    for (auto& c : plan(h).checks)
        if (c.state == SetupCheck::State::problem)
            return {false, false, "This computer can’t use it. " + c.label + ": " + c.text, {}};
    const auto vendor = choose_gpu(h).vendor;
    SetupRun run{root(vendor), sources_, on_progress, cancelled};
    std::error_code ec;
    fs::create_directories(run.root, ec);
    if (ec || base_.empty()) return {false, false, "Could not create " + path_utf8(run.root) + ".", {}};

    const auto marker = run.root / "graphics";
    fs::remove(marker, ec);
    fs::remove(run.root / kStemFissionMarker, ec);
    // Stem Fission's environment is kept and added to.
    const bool have = fs::exists(run.python(), ec);
    const auto packages = [&] {
        run.report(SetupStep::packages, 0, 0);
        const std::string hint = " Check the internet connection and disk space, then try again.";
        if (vendor == GpuVendor::amd) {
            if (!run.pip({"--no-deps", "--require-hashes", "-r", path_utf8(worker_dir_ / "demucs_gpu_amd_requirements.txt")}))
                return run.fail("Could not install AMD’s PyTorch." + hint);
        } else {
            const bool nvidia = vendor == GpuVendor::nvidia;
            if (!run.pip({"--index", nvidia ? kNvidiaIndex : kIntelIndex,
                          nvidia ? "torch==2.16.0+cu132" : "torch==2.16.0+xpu"}))
                return run.fail("Could not install PyTorch." + hint);
        }
        if (!run.pip({"--no-deps", "--require-hashes", "-r", path_utf8(worker_dir_ / "demucs_gpu_requirements.txt")}))
            return run.fail("Could not install Demucs." + hint);
        // Without its requirements: it asks for a newer PyTorch than AMD has, and works with this one.
        if (vendor == GpuVendor::amd && !run.pip({"--no-deps", sources_.package_url}))
            return run.fail("Could not install Stem Fission." + hint);
        return true;
    };
    const auto check = [&] {
        run.report(SetupStep::check, 0, 0);
        const std::vector<std::string> argv{path_utf8(run.python()), "-I", path_utf8(worker_script()), "--self-test"};
        // Tried twice: AMD's library has crashed on some first runs and then worked.
        if (run.run(argv, {}).ok() || (run.keep_going() && run.run(argv, {}).ok())) return true;
        return run.fail("Everything is downloaded, but the graphics card did not work. Splitting stays on the processor.");
    };
    if (run.prepare(!have) && packages() && check()) {
        fs::remove_all(run.root / "cache", ec);
        fs::remove_all(run.root / "tools", ec);
        run.result.ok = (vendor != GpuVendor::amd || write_text(run.root / kStemFissionMarker, sources_.package_url))
                     && write_text(marker, runtime_id(vendor)) || run.fail("Could not finish the setup.", false);
    }
    return run.result;
}

std::string GpuSupport::remove(const HostSystem& h) const {
    const auto vendor = choose_gpu(h).vendor;
    const auto dir = root(vendor);
    if (dir.empty()) return "";
    std::error_code ec, first;
    auto drop = [&](const fs::path& p) { fs::remove_all(p, ec); if (ec && !first) first = ec; };
    drop(dir / "graphics");
    drop(dir / kStemFissionMarker);
    const bool shared_in_use = vendor != GpuVendor::amd
                            && (fs::exists(dir / "env-ready", ec) || fs::exists(dir / "models", ec));
    if (!shared_in_use) {
        for (const char* name : {"env-ready", "env", "python", "cache", "tools", "setup.log"}) drop(dir / name);
        fs::remove(dir, ec);
    }
    return first ? "Some files could not be removed from " + path_utf8(dir) + ": " + first.message() : "";
}

} // namespace mm
