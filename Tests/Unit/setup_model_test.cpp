// setup_model_test.cpp - first-run setup model (T056; FR-006). GUI build only.
#include "App/models.h"

#include <cstdio>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // ---- deferral transfers zero models (FR-006) ---------------------------
    {
        SetupModel m;
        SetupModelEntry b;
        b.model_id = "balanced"; b.version = "r1"; b.modes = {2,4};
        b.install_offered = true; b.installed = false;
        SetupModelEntry sf;
        sf.model_id = "stem-fission-v1-small"; sf.version = "ae009a93"; sf.modes = {2,4};
        sf.install_offered = true; sf.installed = false;
        m.models = {b, sf};
        m.initial_choice = SetupDecision::later;
        CHECK(m.offered_count() == 2);
        CHECK(m.defer_transfers_zero()); // later => nothing downloaded
    }

    // ---- build_setup_model preserves entries -------------------------------
    {
        SetupModelEntry e;
        e.model_id = "balanced"; e.version = "r1"; e.modes = {2,4};
        e.download_bytes = 83994361ULL;
        e.parts_text = "2, 4";
        e.status = "available";
        auto m = build_setup_model({e});
        CHECK(m.models.size() == 1);
        CHECK(m.models[0].download_bytes.has_value());
        CHECK(*m.models[0].download_bytes == 83994361ULL);
        CHECK(m.models[0].parts_text == "2, 4");
    }

    // ---- installed model is not "offered" (no re-download) -----------------
    {
        SetupModel m;
        SetupModelEntry installed;
        installed.model_id = "balanced"; installed.install_offered = true; installed.installed = true;
        m.models = {installed};
        CHECK(m.offered_count() == 0); // nothing to offer
    }

    std::puts("setup_model_test: OK");
    return 0;
}