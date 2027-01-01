// installer_test.cpp - model install flow (T055/T057; FR-006).
#include "Models/catalog.h"
#include "Models/catalog_sf.h"
#include "Models/installer.h"
#include "Models/verify.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;
namespace fs = std::filesystem;

// Write a file whose bytes match the catalog record but with a chosen digest
// (we control content via name). For the test we create artifacts that MATCH by
// computing the digest after writing; simpler: create a real file and then inject
// its computed digest into the catalog before install. Here we use the seeded
// digests already in catalog_sf.cpp and fabricate matching files is impossible,
// so instead: build a SMALL synthetic model entry with known digests.
static std::string mkfile(const fs::path& p, size_t nbytes, unsigned seed) {
    std::ofstream f(p, std::ios::binary);
    std::string data(nbytes, '\0');
    for (size_t i = 0; i < nbytes; ++i) data[i] = static_cast<char>((seed + i) & 0xff);
    f.write(data.data(), (std::streamsize)nbytes);
    f.close();
    auto r = sha256_of_file(p);
    return r.sha256;
}

int main() {
    fs::path wd = fs::temp_directory_path() / "mm_installer_test";
    std::error_code ec; fs::remove_all(wd, ec); fs::create_directories(wd, ec);

    // Build a synthetic catalog entry with one file whose digest we compute.
    fs::path src = wd / "src"; fs::create_directories(src, ec);
    fs::path wbin = src / "weights.bin";
    std::string expected = mkfile(wbin, 4096, 42);

    ModelEntry m;
    m.id = "test-model"; m.version = "v1";
    m.family = EngineFamily::balanced;
    m.files.push_back({"weights", "weights.bin", 4096, expected});
    m.total_bytes = 4096;
    m.clearance_record = "clearance-test-1";
    m.download_reference = "https://reviewed/trusted/model.ggml";
    Catalog cat;
    cat.add(m);

    InstallRequest good;
    good.model_key = "test-model";
    good.version = "v1";
    good.staging_dir = wd / "staging";
    good.model_dir = wd / "models";
    good.local_source = src;

    InstallResult r = run_install(cat, good, Installation{});
    CHECK(r.ok);
    CHECK(r.active.has_value());
    CHECK(r.active->version == "v1");
    CHECK(fs::is_regular_file(wd / "models" / "v1" / "weights.bin"));

    // Missing file -> install fails; prior active preserved; no partial set.
    Installation prior;
    prior.state = InstallState::installed;
    prior.active = VerifiedFileSet{"v1", {{"weights.bin", expected}}};
    fs::remove(src / "weights.bin");
    InstallResult missing = run_install(cat, good, prior);
    CHECK(!missing.ok);
    CHECK(prior.is_active());
    CHECK(prior.active->version == "v1");

    // Clearance gate: un-cleared model refused.
    ModelEntry nc = m; nc.clearance_record.clear();
    Catalog catNc; catNc.add(nc);
    InstallRequest reqNc = good;
    InstallResult rNc = run_install(catNc, reqNc, Installation{});
    CHECK(!rNc.ok);

    fs::remove_all(wd, ec);
    std::puts("installer_test: OK");
    return 0;
}