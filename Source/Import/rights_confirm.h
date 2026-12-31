// rights_confirm.h - YouTube links and the per-video rights confirmation
// (spec FR-013, contracts/acquisition.md).
#ifndef MM_IMPORT_RIGHTS_CONFIRM_H
#define MM_IMPORT_RIGHTS_CONFIRM_H

#include <string>

namespace mm {

// The 11-character video id in a link to one YouTube video, or "" for anything
// else: other hosts, embedded credentials, channels and playlists. A video link
// copied from a playlist names one video, so it is accepted without its playlist.
std::string youtube_video_id(const std::string& link);

// "I have the rights to this video", bound to the exact link. Only confirm()
// grants it and any edit of the link takes it back.
class RightsConfirmation {
public:
    // False, and nothing confirmed, when `link` is not a YouTube video.
    bool confirm(const std::string& link);
    void on_link_edited() { video_id_.clear(); }
    bool confirmed() const { return !video_id_.empty(); }
    // The confirmed video. The app contacts YouTube with this and nothing else.
    const std::string& video_id() const { return video_id_; }

private:
    std::string video_id_;
};

} // namespace mm

#endif // MM_IMPORT_RIGHTS_CONFIRM_H
