// stem_fission_test.cpp - Stem Fission catalog/dispatch/identity (T061,T063-T065).
#include "Jobs/model_identity.h"
#include "Jobs/sf_dispatch.h"
#include "Models/catalog.h"
#include "Models/catalog_sf.h"

#include <cstdio>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // ---- T063 catalog entries ----------------------------------------------
    Catalog c;
    add_stem_fission_entries(c);
    CHECK(c.size() == 2);

    const ModelEntry* small = c.find("stem-fission-v1-small", "ae009a93");
    CHECK(small); CHECK(small->rate == 44100); CHECK(small->channels == 2);
    CHECK(small->files.size() == 2);
    CHECK(small->total_bytes == 1774401470ULL);
    CHECK(small->clearance_record == "stem-fission-ref-ae009a93");

    const ModelEntry* large = c.find("stem-fission-v1-large", "ae009a93");
    CHECK(large); CHECK(large->files.size() == 4); // encoder + 3 separators
    CHECK(large->total_bytes == 4136593336ULL);

    // ---- T064 dispatch: mode + shift policy + label mapping -----------------
    auto b_small = bind_stem_fission("stem-fission-v1-small", 4, 0);
    CHECK(b_small.ok); CHECK(b_small.quality_profile == "medium");
    CHECK(b_small.variant == SfBinding::Active::small);

    auto b_large = bind_stem_fission("stem-fission-v1-large", 2, 0);
    CHECK(b_large.ok); CHECK(b_large.quality_profile == "highest");

    // reject nonzero shift and unadvertised mode for Stem Fission
    CHECK(!bind_stem_fission("stem-fission-v1-small", 4, 1).ok);
    CHECK(!bind_stem_fission("stem-fission-v1-small", 6, 0).ok);
    CHECK(!bind_stem_fission("stem-fission-v1-small", 0, 0).ok);
    // unknown variant: no fallback
    CHECK(!bind_stem_fission("evil-model", 2, 0).ok);

    // mode 4 labels: Small joint order (drums,bass,other,vocals), Large aligned
    auto l4s = stem_fission_labels(false, 4);
    CHECK((l4s == std::vector<std::string>{"drums","bass","other","vocals"}));
    auto l4L = stem_fission_labels(true, 4);
    CHECK((l4L == std::vector<std::string>{"vocals","drums","bass","other"}));
    // mode 2: vocals + accompaniment
    auto l2 = stem_fission_labels(false, 2);
    CHECK((l2 == std::vector<std::string>{"vocals","accompaniment"}));
    CHECK(stem_fission_labels(false, 6).empty());

    // residual + accompaniment arithmetic
    CHECK(accompaniment_sample(0.1f, 0.2f, 0.3f) == 0.6f);
    float mix = 1.0f, voc = 0.4f, dr = 0.3f, bass = 0.2f;
    float res = large_residual(mix, voc, dr, bass);
    CHECK(res > 0.099f && res < 0.101f); // 1 - (0.4+0.3+0.2), float tolerance

    // ---- T065 model identity + preserve-on-failure -------------------------
    StemSet s;
    s.job_id = "j1"; s.count = 4; s.model_rate = 44100; s.layout = "stereo";
    s.model = "stem-fission-v1-small"; s.revision = "ae009a93";
    s.label_to_file = {{"drums","d.f32"},{"bass","b.f32"},{"other","o.f32"},{"vocals","v.f32"}};

    auto labelled = label_model_identity(s, "stem-fission-v1-small", "ae009a93");
    CHECK(labelled.model == "stem-fission-v1-small");
    CHECK(labelled.revision == "ae009a93");

    // A failed replacement must NOT clobber the previous valid set (FR-017).
    ModelResultHolder holder;
    CHECK(holder.adopt_or_keep(s));
    StemSet bad = s; bad.count = 4; bad.label_to_file.pop_back(); // 3 files vs count 4 => incomplete
    CHECK(!holder.adopt_or_keep(bad)); // rejected; keeps previous
    CHECK(holder.has_result());
    CHECK(holder.result().count == 4);

    std::puts("stem_fission_test: OK");
    return 0;
}