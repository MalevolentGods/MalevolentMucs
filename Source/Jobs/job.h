// job.h - Job entity (data-model.md: Job).
//
// One active separation. Fields: id, recording id, duration policy, model key
// and revision, quality profile, mode, stage, progress, scratch location, cancel
// flag and a safe failure code. A retry has a fresh id. Prior ready results are
// kept until replacement succeeds.
#ifndef MM_JOBS_JOB_H
#define MM_JOBS_JOB_H

#include "Protocol/frames.h"
#include "Protocol/messages.h" // FailureCode

#include <cstdint>
#include <optional>
#include <string>

namespace mm {

enum class DurationPolicy { default_120, unlimited };

enum class JobStage { review, running, validating, ready, cancelled, failed };

struct Job {
    std::string id;                 // fresh id per start; retries get new ids
    std::string recording_id;       // the recording being separated

    DurationPolicy duration_policy = DurationPolicy::default_120;

    std::string model_key;          // e.g. "balanced"
    std::string model_revision;     // pinned verified version during the job
    std::string quality_profile;    // engine-specific (e.g. "medium"/"highest")
    int mode = 4;                   // must be model-advertised

    JobStage stage = JobStage::review;
    std::string current_stage;      // "load" | "separate" | "finalize"
    FrameCount progress_done = 0;
    FrameCount progress_total = 0;

    std::string scratch_location;   // private working dir

    bool cancel_flag = false;
    std::optional<FailureCode> safe_failure_code;
    std::optional<std::string> failure_message;
};
} // namespace mm

#endif // MM_JOBS_JOB_H