// youtube_eligibility.h - signed-out eligibility (T044; spec FR-013).
#ifndef MM_IMPORT_YOUTUBE_ELIGIBILITY_H
#define MM_IMPORT_YOUTUBE_ELIGIBILITY_H

#include <string>

namespace mm {

enum class Eligibility {
    eligible,          // public/unlisted accessible without sign-in
    private_video,     // private
    requires_signin,   // restricted / sign-in required
    restricted,        // age/region restricted
    unknown,           // cannot determine
};

// Decide eligibility from a provider signal. Only public/unlisted accessible
// signed-out are eligible. Private, sign-in-required and restricted media are
// rejected WITHOUT requesting credentials or using a session (FR-013).
Eligibility classify_eligibility(bool accessible_signed_out, bool is_private,
                                 bool is_unlisted, bool requires_signin,
                                 bool is_restricted);

// Whether an eligibility permits importing.
bool eligibility_allows_import(Eligibility e);

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_ELIGIBILITY_H