// stem_set.h - Stem set entity (data-model.md: Stem set).
//
// One complete set per successful job: job id, producing model and revision,
// common start, model rate, count, layout, and an ordered label-to-file map.
// Unique labels, identical timeline, finite samples, immutable after validation.
#ifndef MM_JOBS_STEM_SET_H
#define MM_JOBS_STEM_SET_H

#include "Protocol/frames.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mm {

struct StemSet {
    std::string job_id;
    std::string model;       // producing model key
    std::string revision;    // pinned revision
    FrameCount common_start = 0; // same start frame for every stem
    FrameRate model_rate = 0;    // model rate (44100 for current engines)
    int count = 0;               // number of stems
    std::string layout;          // "stereo"
    // ordered label -> private staged file basename
    std::vector<std::pair<std::string, std::string>> label_to_file;

    bool complete() const { return count > 0 && label_to_file.size() == static_cast<std::size_t>(count); }
    bool immutable_after_validation = true; // set true on publish, then frozen
};
} // namespace mm

#endif // MM_JOBS_STEM_SET_H