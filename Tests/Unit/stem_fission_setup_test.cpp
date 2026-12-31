// stem_fission_setup_test.cpp - guided Stem Fission setup, with local files in
// place of every download and a scripted uv. No network.
#include "Models/catalog_sf.h"
#include "Models/stem_fission_setup.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Platform/process.h"
#include "Tests/Support/env.h"
#include "Tests/Support/script.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
HostSystem mac(std::uint64_t memory_gib = 64) { return {HostOs::macos, "15.2", true, memory_gib << 30, 500000000000ULL, true}; }
// curl does not accept spaces in a URL.
std::string url_of(const fs::path& p) {
    std::string out = "file://", path = path_utf8(p);
    if (path[0] != '/') out += '/';
    std::replace(path.begin(), path.end(), '\\', '/');
    for (char c : path) c == ' ' ? out += "%20" : out += c;
    return out;
}
const SetupCheck* row(const SetupPlan& p, const std::string& label) {
    for (auto& c : p.checks) if (c.label == label) return &c;
    return nullptr;
}
} // namespace

int main() {
    using State = SetupCheck::State;
    const fs::path tmp = fs::temp_directory_path() / ("mm sf setup " + std::to_string(process_id()));
    fs::create_directories(tmp / "server");
    fs::create_directories(tmp / "uv-dist");
    fs::create_directories(tmp / "worker");

    // ---- streaming SHA-256: known answers around the block size --------------
    put(tmp / "abc", "abc");
    CHECK(sha256_of_file(tmp / "abc").sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    put(tmp / "a", std::string(1000000, 'a'));
    CHECK(sha256_of_file(tmp / "a").sha256 == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    put(tmp / "56", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
    CHECK(sha256_of_file(tmp / "56").sha256 == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(!sha256_of_file(tmp / "a", [] { return false; }).ok);

    // ---- run_process ----------------------------------------------------------
    test::set_env("PYTHONPATH", "/leak");
    ProcessSpec sh;
    sh.argv = {test::write_script(tmp / "print.exe", "echo \"$1|$PYTHONPATH|$ADDED\"; exit 3\n"), "a \"b\" c"};
    sh.env = {{"ADDED", "yes"}};
    sh.drop_env = {"PYTHON"};
    sh.log = tmp / "log";
    auto r = run_process(sh, {});
    CHECK(r.started && r.exit_code == 3 && get(sh.log) == "a \"b\" c||yes\n");
    sh.argv = {"/missing/program"};
    CHECK(!run_process(sh, {}).started);
    // Stopping also ends what the program started.
    sh.argv = {test::write_script(tmp / "late.exe", "(sleep 2; echo late > \"$1\") & wait\n"), (tmp / "late").string()};
    int polls = 0;
    CHECK(run_process(sh, [&] { return ++polls < 2; }).stopped);
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    CHECK(!fs::exists(tmp / "late"));

    // ---- requirements ---------------------------------------------------------
    Catalog c;
    add_stem_fission_entries(c);
    ModelEntry small = *c.find_id("stem-fission-v1-small"), large = *c.find_id("stem-fission-v1-large");
    const fs::path root = tmp / "root dir";
    StemFissionSetup setup(root, tmp / "worker");

    auto p = setup.plan(small, mac());
    CHECK(p.can_install);
    CHECK(p.download_bytes > small.total_bytes && p.disk_bytes > p.download_bytes);
    for (auto& check : p.checks) CHECK(check.state == State::ok);
    CHECK(row(p, "System")->text.find("macOS 14") != std::string::npos);

    auto host = mac();
    host.os_version = "13.7";
    p = setup.plan(small, host);
    CHECK(!p.can_install && row(p, "System")->state == State::problem);
    host = mac();
    host.supported_cpu = false;
    CHECK(!setup.plan(small, host).can_install);
    host = mac();
    host.free_disk_bytes = 1000000000;
    p = setup.plan(small, host);
    CHECK(!p.can_install && row(p, "Disk space")->state == State::problem);
    p = setup.plan(large, mac(8)); // little memory is a warning, not a refusal
    CHECK(p.can_install && row(p, "Memory")->state == State::warning);
    CHECK(row(setup.plan(small, mac(8)), "Memory")->state == State::warning);
    CHECK(row(setup.plan(small, mac(16)), "Memory")->state == State::ok);
    CHECK(row(setup.plan(large, mac(16)), "Memory")->state == State::warning);
    CHECK(row(setup.plan(large, mac(24)), "Memory")->state == State::ok);
    CHECK(row(setup.plan(small, mac()), "Speed")->text != row(setup.plan(large, mac()), "Speed")->text);

    p = setup.plan(small, {HostOs::windows, "11", true, 32ULL << 30, 500000000000ULL, true});
    CHECK(p.can_install && row(p, "System")->text.find("Windows") != std::string::npos);
    CHECK(row(p, "System")->text.find("Mac") == std::string::npos);
    p = setup.plan(small, {HostOs::windows, "11", true, 32ULL << 30, 500000000000ULL, false});
    CHECK(!p.can_install && row(p, "Visual C++")->link.rfind("https://aka.ms/", 0) == 0);
    CHECK(row(setup.plan(small, mac()), "Visual C++") == nullptr);
    CHECK(!setup.plan(small, {HostOs::other, "", true, 0, 500000000000ULL, true}).can_install);
    for (HostOs os : {HostOs::macos, HostOs::windows}) {
        const auto s = StemFissionSources::for_host(os);
        CHECK(s.uv_url.rfind("https://", 0) == 0 && s.uv_sha256.size() == 64 && s.uv_bytes > 0);
    }

    // ---- a small stand-in for the model, the installer and the worker ----------
    auto shrink = [&](ModelEntry& m) {
        m.total_bytes = 0;
        for (auto& f : m.files) {
            put(tmp / "server" / f.name, std::string(300000, 'w') + f.name);
            f.sha256 = sha256_of_file(tmp / "server" / f.name).sha256;
            f.bytes = fs::file_size(tmp / "server" / f.name);
            m.total_bytes += f.bytes;
        }
        m.download_reference = url_of(tmp / "server") + "/";
    };
    shrink(small);
    shrink(large);

    // Records how it was called. `venv` creates a python that accepts the check.
#if defined(_WIN32)
    const std::string uv = "uv.exe", python = "Scripts/python.exe", archive = "uv.zip";
    const std::vector<std::string> pack{"C:/Windows/System32/tar.exe", "-a", "-cf", path_utf8(tmp / "server" / archive),
                                        "-C", path_utf8(tmp / "uv-dist"), uv};
#else
    const std::string uv = "uv", python = "bin/python", archive = "uv.tar.gz";
    const std::vector<std::string> pack{"/usr/bin/tar", "-czf", path_utf8(tmp / "server" / archive),
                                        "-C", path_utf8(tmp), "uv-dist"};
#endif
    test::write_script(tmp / "python-stand-in", "[ -f \"$4/broken\" ] && { echo no gpu; exit 1; }\nexit 0\n");
    test::write_script(tmp / "uv-dist" / uv,
        "root=${UV_CACHE_DIR%cache}; echo \"$@\" >> \"${root}calls\"\n"
        "if [ \"$1\" = venv ]; then for e in \"$@\"; do :; done; mkdir -p \"$(dirname \"$e/" + python + "\")\"\n"
        "cp \"${root}../python-stand-in\" \"$e/" + python + "\"; fi\n"
        "[ -f \"${root}../no-pypi\" ] && [ \"$1\" = pip ] && { echo 'no route to pypi'; exit 2; }\n"
        "exit 0\n");
    ProcessSpec tar;
    tar.argv = pack;
    tar.log = tmp / "log";
    CHECK(run_process(tar, {}).ok());
    StemFissionSources s;
    s.uv_url = url_of(tmp / "server" / archive);
    s.uv_sha256 = sha256_of_file(tmp / "server" / archive).sha256;
    s.uv_bytes = fs::file_size(tmp / "server" / archive);
    s.python_version = "3.12";
    s.package_url = "stem-fission.zip";
    s.runtime_id = "test-1";
    setup.set_sources(s);

    std::vector<SetupStep> steps;
    std::uint64_t last_total = 0;
    auto progress = [&](const SetupProgress& x) {
        if (steps.empty() || steps.back() != x.step) steps.push_back(x.step);
        if (x.total) last_total = x.total;
    };

    // ---- PyPI cannot be reached: the reason and the log are reported -----------
    put(tmp / "no-pypi", "");
    auto res = setup.install(small, mac(), progress, {});
    CHECK(!res.ok && !res.cancelled && res.message.find("PyTorch") != std::string::npos);
    CHECK(res.details.find("no route to pypi") != std::string::npos);
    CHECK(!setup.runtime_installed() && !setup.installed(small));
    fs::remove(tmp / "no-pypi");

    // ---- cancelled --------------------------------------------------------------
    res = setup.install(small, mac(), progress, [] { return true; });
    CHECK(!res.ok && res.cancelled && !setup.installed(small));

    // ---- the whole setup --------------------------------------------------------
    steps.clear();
    res = setup.install(small, mac(), progress, {});
    if (!res.ok) std::fprintf(stderr, "%s\n%s\n", res.message.c_str(), res.details.c_str());
    CHECK(res.ok && setup.runtime_installed() && setup.installed(small) && !setup.installed(large));
    CHECK((steps == std::vector<SetupStep>{SetupStep::python, SetupStep::packages, SetupStep::model, SetupStep::check}));
    CHECK(last_total == small.total_bytes);
    put(setup.model_dir(small) / "device.txt", "mps");
    CHECK(setup.gpu_works(small));
    put(setup.model_dir(small) / "device.txt", "cpu");
    CHECK(!setup.gpu_works(small));
    CHECK(!fs::exists(root / "cache") && !fs::exists(root / "tools"));

    // ---- the second model reuses the runtime ------------------------------------
    fs::remove(root / "calls");
    CHECK(setup.plan(large, mac()).download_bytes == large.total_bytes);
    CHECK(row(setup.plan(large, mac()), "Download")->text.find("PyPI") == std::string::npos);
    // A partial download is continued, a damaged one is refused and then repaired.
    const auto dir = setup.model_dir(large);
    fs::create_directories(dir);
    put(dir / (large.files[0].name + ".part"), get(tmp / "server" / large.files[0].name).substr(0, 1000));
    put(dir / (large.files[1].name + ".part"), std::string(1000, 'x'));
    res = setup.install(large, mac(), progress, {});
    CHECK(!res.ok && res.message.find("damaged") != std::string::npos);
    CHECK(fs::exists(dir / large.files[0].name) && !fs::exists(dir / large.files[1].name));
    res = setup.install(large, mac(), progress, {});
    CHECK(res.ok && setup.installed(large) && !fs::exists(root / "calls"));

    // ---- a model that does not run is not offered ---------------------------------
    put(dir / "broken", "");
    res = setup.install(large, mac(), progress, {});
    CHECK(!res.ok && res.details.find("no gpu") != std::string::npos && !setup.installed(large));

    // ---- a server without the file --------------------------------------------------
    auto missing = large;
    missing.id = "other";
    missing.files[0].name = "missing.pt";
    CHECK(!setup.install(missing, mac(), progress, {}).ok);

    // ---- remove: the runtime goes with the last model ---------------------------------
    put(root / "mine.txt", "a file the app did not make");
    CHECK(setup.remove(missing).empty() && setup.remove(large).empty());
    CHECK(setup.installed(small));
    CHECK(setup.remove(small).empty());
    CHECK(!setup.runtime_installed() && !fs::exists(root / "env") && fs::exists(root / "mine.txt"));

    fs::remove_all(tmp);
    std::puts("stem_fission_setup_test: OK");
    return 0;
}
