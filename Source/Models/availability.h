// availability.h - offline availability & explanation (T059; spec FR-005).
//
// Shows each model's version, supported parts, size, install status and offline
// readiness, explains unavailable choices, and discloses the download size where
// offered. No transfer happens unless the user explicitly consents.
#ifndef MM_MODELS_AVAILABILITY_H
#define MM_MODELS_AVAILABILITY_H

#include "Models/catalog.h"
#include "Models/installation.h"

#include <cstdint>
#include <string>

namespace mm {

struct AvailabilityView {
    std::string model_id;
    std::string version;
    std::optional<std::uint64_t> download_bytes; // size shown *if offered*
    bool has_clearance;                          // distribution permitted
    bool install_offered;                        // download entry present
    InstallState state;
    bool offline_ready;                          // verified + loadable offline
    std::string explanation;                     // why an action is unavailable
};

AvailabilityView availability_of(const ModelEntry& e, const Installation& inst);

} // namespace mm

#endif // MM_MODELS_AVAILABILITY_H