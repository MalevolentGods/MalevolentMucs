// catalog_test.cpp - catalog integrity + install state machine.
#include "Models/catalog.h"
#include "Models/installation.h"

#include <cstdio>
#include <stdexcept>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // Catalog: reject duplicate id+version.
    Catalog c;
    ModelEntry balanced;
    balanced.id = "balanced";
    balanced.version = "r1";
    balanced.family = EngineFamily::balanced;
    balanced.format = "htdemucs-f32";
    balanced.files.push_back({"weights", "balanced.pt", 1000, std::string(64,'0')});
    balanced.total_bytes = 1000;
    balanced.rate = 44100;
    balanced.channels = 2;
    balanced.labels = {"vocals","drums","bass","other"};
    balanced.modes = {2,4};
    // Clearance gives permission to distribute (constitution IV).
    balanced.clearance_record = "license-record-1";
    c.add(balanced);

    bool dup = false;
    try { c.add(balanced); } catch (const std::invalid_argument&) { dup = true; }
    CHECK(dup);

    const ModelEntry* found = c.find("balanced", "r1");
    CHECK(found != nullptr);
    CHECK(found->modes.size() == 2);
    // No clearance => not offered.
    ModelEntry un;
    un.id = "uncleared"; un.version = "r1"; un.family = EngineFamily::stem_fission_small;
    un.modes = {2,4}; // no clearance_record
    c.add(un);
    CHECK(c.find_id("uncleared") == nullptr);
    CHECK(c.find_id("balanced") != nullptr);

    // Install state machine (T012).
    Installation inst;                     // unavailable (no clearance surfaced)
    inst = install::mark_available(inst, "license-record-1"); // available
    CHECK(inst.state == InstallState::available);
    inst = install::request(inst);
    CHECK(inst.state == InstallState::requested);
    inst = install::begin_download(inst, "staging-abc");
    CHECK(inst.state == InstallState::downloading);
    inst.state = InstallState::verifying;  // verification phase reached by flow
    inst = install::verify_ok(inst, VerifiedFileSet{"r1", {{"balanced.pt","abc"}}});
    CHECK(inst.is_active());
    CHECK(inst.active->version == "r1");

    // A failed re-install must restore the prior active version (T013 semantics).
    Installation inst2 = inst;
    inst2.state = InstallState::verifying;
    inst2 = install::verify_fail(inst2, "digest mismatch");
    CHECK(inst2.is_active());              // prior active preserved
    CHECK(inst2.active->version == "r1");
    CHECK(inst2.private_staging_handle.empty()); // staging discarded

    std::puts("catalog_test: OK");
    return 0;
}