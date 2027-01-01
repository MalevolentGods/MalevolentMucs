// installation.cpp - Installation state machine (T012).
#include "Models/installation.h"

#include <stdexcept>
#include <utility>

namespace mm {
namespace install {

Installation mark_available(const Installation& cur, std::string clearance) {
    if (cur.state != InstallState::unavailable) return cur;
    if (clearance.empty()) return cur; // no documented clearance -> stays unavailable
    Installation n = cur;
    n.state = InstallState::available;
    return n;
}

Installation request(const Installation& cur) {
    if (cur.state != InstallState::available) {
        Installation n = cur;
        n.error = "install requires a cleared, available model";
        return n;
    }
    Installation n = cur;
    n.state = InstallState::requested;
    return n;
}

Installation begin_download(const Installation& cur, std::string staging_handle) {
    if (cur.state != InstallState::requested) return cur;
    Installation n = cur;
    n.state = InstallState::downloading;
    n.private_staging_handle = std::move(staging_handle);
    return n;
}

Installation begin_verify(const Installation& cur) {
    if (cur.state != InstallState::downloading) return cur;
    Installation n = cur;
    n.state = InstallState::verifying;
    return n;
}

Installation verify_ok(const Installation& cur, VerifiedFileSet verified) {
    if (cur.state != InstallState::verifying) return cur;
    Installation n = cur;
    n.active = std::move(verified);   // replace pointer only after success
    n.private_staging_handle.clear();
    n.error.clear();
    n.state = InstallState::installed;
    return n;
}

Installation verify_fail(const Installation& cur, std::string reason) {
    Installation n = cur;
    // Discard staging; prior valid version (if any) is untouched.
    n.private_staging_handle.clear();
    n.error = std::move(reason);
    n.state = n.active.has_value() ? InstallState::installed : InstallState::available;
    return n;
}

Installation cancelled(const Installation& cur) {
    Installation n = cur;
    n.private_staging_handle.clear();
    n.error = "install cancelled";
    n.state = n.active.has_value() ? InstallState::installed : InstallState::available;
    return n;
}

} // namespace install
} // namespace mm