// review_model_test.cpp - review model (T028; FR-003). GUI build only.
#include "review_view.h"

#include <cstdio>
#include <string>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // ---- duration_text ------------------------------------------------------
    {
        ReviewModel m;
        m.sample_rate = 44100;
        m.decoded_frames = 0;
        CHECK(m.duration_text() == "--");

        m.decoded_frames = 90 * 44100;   // 90 s
        CHECK(m.duration_text() == "1:30");

        m.decoded_frames = 3600 * 44100; // 1 h
        CHECK(m.duration_text() == "1:00:00");

        m.decoded_frames = 7050 * 44100; // 1h57m30s
        CHECK(m.duration_text() == "1:57:30");
    }

    // ---- valid_for_start (FR-003: needs name/duration/model/parts) ---------
    {
        ReviewModel empty;
        CHECK(!empty.valid_for_start());

        ReviewModel m;
        m.decoded_frames = 1000; m.sample_rate = 44100;
        m.model_key = "balanced";
        m.expected_parts = {"vocals","drums","bass","other"};
        CHECK(m.part_count() == 4);
        CHECK(m.valid_for_start());
    }

    std::puts("review_model_test: OK");
    return 0;
}