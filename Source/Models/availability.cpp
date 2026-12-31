// availability.cpp - offline availability & explanation (T059).
#include "Models/availability.h"

namespace mm {

AvailabilityView availability_of(const ModelEntry& e, const Installation& inst) {
    AvailabilityView v;
    v.model_id = e.id;
    v.version = e.version;
    v.has_clearance = !e.clearance_record.empty();
    v.install_offered = !e.download_reference.empty();
    v.state = inst.state;
    v.offline_ready = inst.is_active() && inst.error.empty();

    if (v.install_offered)
        v.download_bytes = e.total_bytes;

    if (!v.has_clearance) {
        // A cleared record gates distribution (constitution IV).
        v.explanation = "Distribution permission not yet documented.";
    } else if (!v.install_offered) {
        v.explanation = "No trusted download location for this version.";
    } else if (v.state == InstallState::unavailable) {
        v.explanation = "Installation not cleared for this version.";
    } else if (v.state == InstallState::downloading) {
        v.explanation = "Download in progress.";
    } else if (v.state == InstallState::verifying) {
        v.explanation = "Verifying downloaded files.";
    } else if (!v.offline_ready) {
        // requested/available/installed-but-error: needs a completed verified install.
        v.explanation = "Complete a verified install before offline use.";
    }
    return v;
}

} // namespace mm