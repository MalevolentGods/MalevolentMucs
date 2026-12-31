// rights_confirm.cpp - per-video rights confirmation gate (T043).
#include "Import/rights_confirm.h"
#include "Import/provider.h"

namespace mm {

void RightsConfirmation::on_url_edited(const std::string& new_url) {
    // Editing the URL invalidates the previous confirmation (FR-013).
    confirmed_ = false;
    confirmed_url_ = new_url; // remember the current (unconfirmed) URL
}

bool may_contact_provider(const RightsConfirmation& rc, const std::string& url) {
    // Confirm BEFORE any network access (FR-013): the current URL must match a
    // previously-confirmed URL, be host-allowlisted, and be a single video.
    if (!rc.confirmed()) return false;
    if (rc.confirmed_url() != url) return false; // edited => reconfirm
    if (!url_is_single_video(url)) return false;
    // The URL must reference an allowlisted host (substring-safe for full URLs).
    for (const char* h : {"www.youtube.com", "youtube.com", "m.youtube.com",
                          "youtu.be", "music.youtube.com"})
        if (url.find(h) != std::string::npos) return true;
    return false;
}

} // namespace mm