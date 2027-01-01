// model_select_test.cpp - model-driven part counts (T058, spec FR-004/FR-005).
#include "Models/catalog.h"
#include "Models/model_select.h"
#include "Models/availability.h"

#include <cstdio>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    ModelEntry balanced;
    balanced.id = "balanced"; balanced.version = "r1"; balanced.family = EngineFamily::balanced;
    balanced.rate = 44100; balanced.channels = 2;
    balanced.labels = {"vocals","drums","bass","other"};
    balanced.modes = {2,4};

    // Four-part mode yields the canonical labels.
    auto parts4 = parts_for_mode(balanced, 4);
    CHECK(parts4.size() == 4 && parts4[0] == "vocals");

    // Two-part mode yields vocals + accompaniment (FR-004).
    auto parts2 = parts_for_mode(balanced, 2);
    CHECK(parts2.size() == 2 && parts2[0] == "vocals" && parts2[1] == "accompaniment");

    // Six-part is NOT advertised by this model -> rejected (model-driven).
    CHECK(!mode_is_advertised(balanced, 6));

    // advertised_choices reflects only the catalog's modes.
    auto choices = advertised_choices(balanced);
    CHECK(choices.size() == 2); // 2 and 4 only

    // Availability: cleared + installed -> offline ready; uncleared -> not offered.
    Installation inst;
    inst.state = InstallState::installed;
    inst.active = VerifiedFileSet{"r1", {{"w","d"}}};
    balanced.clearance_record = "cr-ok";
    balanced.download_reference = "https://trusted/models/balanced.pt"; // reviewed location
    auto av = availability_of(balanced, inst);
    CHECK(av.offline_ready);
    CHECK(av.has_clearance);

    ModelEntry no_clear;
    no_clear.id = "sf"; no_clear.version = "r1"; no_clear.family = EngineFamily::stem_fission_small;
    no_clear.modes = {2,4}; // no clearance, no download reference
    auto av2 = availability_of(no_clear, Installation{});
    CHECK(!av2.install_offered);

    std::puts("model_select_test: OK");
    return 0;
}