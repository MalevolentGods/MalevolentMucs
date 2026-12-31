// demucs_setup_test.cpp - Demucs downloads and removal, with local files in
// place of the server. No network.
#include "Models/demucs_setup.h"
#include "Models/verify.h"
#include "Platform/platform.h"
#include "Tests/Support/file_url.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

namespace {
void put(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }
std::string get(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
const SetupCheck* row(const SetupPlan& p, const std::string& label) {
    for (auto& c : p.checks) if (c.label == label) return &c;
    return nullptr;
}
} // namespace

int main() {
    using State = SetupCheck::State;

    // ---- the list itself ------------------------------------------------------
    CHECK(demucs_models().size() == 4);
    std::set<std::string> keys, digests;
    for (auto& m : demucs_models()) {
        keys.insert(m.key);
        CHECK(find_demucs_model(m.key) == &m && find_demucs_model(m.family) == &m);
        CHECK(m.files.size() == 1 || m.files.size() == m.parts.size());
        for (auto& f : m.files) {
            CHECK(std::string(f.sha256).size() == 64 && f.bytes > 0);
            digests.insert(f.sha256);
        }
    }
    CHECK(keys.size() == 4 && digests.size() == 7);
    CHECK(find_demucs_model(std::string("stem-fission-v1-small")) == nullptr);
    CHECK(std::string(demucs_source()).rfind("https://", 0) == 0);

    const fs::path tmp = fs::temp_directory_path() / ("mm_demucs_setup_" + std::to_string(process_id()));
    fs::create_directories(tmp / "server");
    const HostSystem mac{HostOs::macos, "15.2", true, 64ULL << 30, 500000000000ULL, true};
    DemucsSetup setup(tmp / "models");

    // ---- what the user is told --------------------------------------------------
    for (auto& m : demucs_models()) {
        const auto p = setup.plan(m, mac);
        CHECK(p.can_install && p.weights_only && p.download_bytes == m.bytes());
        CHECK(row(p, "Licence")->state == State::warning); // nobody has cleared the weights
        CHECK((row(p, "Quality") != nullptr) == (m.family == EngineFamily::demucs_extended));
        CHECK(row(p, "Python") == nullptr && !p.about.empty() && !p.footer.empty());
        auto pc = mac;
        pc.os = HostOs::windows;
        for (auto& c : setup.plan(m, pc).checks) CHECK(c.text.find("Mac") == std::string::npos && c.text.find("GPU") == std::string::npos);
    }
    const DemucsModel& balanced = *find_demucs_model(EngineFamily::balanced);
    auto small = mac;
    small.memory_bytes = 4ULL << 30;
    CHECK(setup.plan(balanced, small).can_install && row(setup.plan(balanced, small), "Memory")->state == State::warning);
    small.free_disk_bytes = 1000;
    CHECK(!setup.plan(balanced, small).can_install);
    CHECK(!setup.install(balanced, small, {}, {}).ok && !fs::exists(tmp / "models"));
    CHECK(!DemucsSetup({}).installed(balanced) && !DemucsSetup({}).install(balanced, mac, {}, {}).ok);

    // ---- a small stand-in with four files -----------------------------------------
    DemucsModel four = *find_demucs_model(EngineFamily::demucs_high_quality);
    std::vector<std::string> digest(four.files.size());
    for (std::size_t i = 0; i < four.files.size(); ++i) {
        auto& f = four.files[i];
        put(tmp / "server" / f.remote, std::string(200000 + i, 'w') + f.name);
        digest[i] = sha256_of_file(tmp / "server" / f.remote).sha256;
        f.sha256 = digest[i].c_str();
        f.bytes = fs::file_size(tmp / "server" / f.remote);
    }
    setup.set_source(test::file_url(tmp / "server") + "/");
    const auto dir = setup.model_dir(four);
    CHECK(dir == tmp / "models" / "demucs-high-quality");

    CHECK(setup.install(four, mac, {}, [] { return true; }).cancelled && !setup.installed(four));

    // One file is missing on the server: the reason and curl's words are kept.
    fs::rename(tmp / "server" / four.files[2].remote, tmp / "server" / "away");
    auto r = setup.install(four, mac, {}, {});
    CHECK(!r.ok && !r.cancelled && !r.message.empty() && r.details.find("curl") != std::string::npos);
    CHECK(!setup.installed(four) && fs::exists(dir / four.files[1].name));
    fs::rename(tmp / "server" / "away", tmp / "server" / four.files[2].remote);
    CHECK(setup.plan(four, mac).download_bytes == four.files[2].bytes + four.files[3].bytes);

    // A damaged part is refused, an honest one is continued.
    put(dir / (std::string(four.files[2].name) + ".part"), std::string(1000, 'x'));
    r = setup.install(four, mac, {}, {});
    CHECK(!r.ok && r.message.find("damaged") != std::string::npos && !fs::exists(dir / four.files[2].name));
    put(dir / (std::string(four.files[2].name) + ".part"), get(tmp / "server" / four.files[2].remote).substr(0, 1000));
    std::uint64_t last = 0;
    bool forward = true;
    r = setup.install(four, mac, [&](const SetupProgress& p) {
        forward = forward && p.weights_only && p.step == SetupStep::model && p.total == four.bytes() && p.done >= last;
        last = p.done;
    }, {});
    CHECK(r.ok && setup.installed(four) && forward && last > 0);
    for (auto& f : four.files) CHECK(get(dir / f.name) == get(tmp / "server" / f.remote));
    CHECK(!fs::exists(dir / "download.log") && setup.plan(four, mac).download_bytes == 0);

    // A file that shrank is not offered as installed, and is repaired.
    put(dir / four.files[0].name, "short");
    CHECK(!setup.installed(four) && setup.install(four, mac, {}, {}).ok && setup.installed(four));

    // ---- remove: only the app's own files --------------------------------------------
    put(dir / "mine.txt", "a file the app did not make");
    CHECK(setup.remove(four).empty() && !setup.installed(four) && fs::exists(dir / "mine.txt"));
    fs::remove(dir / "mine.txt");
    CHECK(setup.remove(four).empty() && !fs::exists(dir));

    fs::remove_all(tmp);
    std::puts("demucs_setup_test: OK");
    return 0;
}
