// rights_confirm.h - per-video rights confirmation gate (T043; spec FR-013).
#ifndef MM_IMPORT_RIGHTS_CONFIRM_H
#define MM_IMPORT_RIGHTS_CONFIRM_H

#include <string>

namespace mm {

// Tracks per-video content-rights confirmation. Confirmation is bound to the
// EXACT URL; editing the URL clears it (spec FR-013: "Editing the URL MUST clear
// confirmation"). No network contact occurs before confirmation is present.
class RightsConfirmation {
public:
    // Returns true if the current URL is confirmed.
    bool confirmed() const { return confirmed_; }
    const std::string& confirmed_url() const { return confirmed_url_; }

    // User confirms rights for the given URL. Stored only after the URL is set.
    // Returns false if url is empty (nothing to confirm).
    bool confirm(const std::string& url) {
        if (url.empty()) return false;
        confirmed_ = true;
        confirmed_url_ = url;
        return true;
    }

    // Called when the user edits the URL: clearance is invalidated and a new
    // confirmation is required before any transfer (FR-013).
    void on_url_edited(const std::string& new_url);

private:
    bool confirmed_ = false;
    std::string confirmed_url_;
};

// A request may proceed only when: the URL matches the confirmed URL, host is
// allowlisted, and it is a single video URL. Editing (different URL) requires
// reconfirmation.
bool may_contact_provider(const RightsConfirmation& rc, const std::string& url);

} // namespace mm

#endif // MM_IMPORT_RIGHTS_CONFIRM_H