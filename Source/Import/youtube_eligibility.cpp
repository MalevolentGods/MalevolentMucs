// youtube_eligibility.cpp - signed-out eligibility (T044; FR-013).
#include "Import/youtube_eligibility.h"

namespace mm {

Eligibility classify_eligibility(bool accessible_signed_out, bool is_private,
                                 bool is_unlisted, bool requires_signin,
                                 bool is_restricted) {
    // Reject restricted / sign-in-required first (hard no).
    if (requires_signin) return Eligibility::requires_signin;
    if (is_restricted) return Eligibility::restricted;
    if (is_private) return Eligibility::private_video;

    // Eligible only if actually accessible while signed out and it is a
    // public or unlisted video. Unknown accessibility => unknown.
    if (!accessible_signed_out) return Eligibility::requires_signin;
    // unlisted flag only matters when accessibility is confirmed; both public
    // and unlisted that are signed-out accessible are eligible.
    if (!is_private) return Eligibility::eligible; // public or unlisted
    return Eligibility::unknown;
}

bool eligibility_allows_import(Eligibility e) {
    return e == Eligibility::eligible;
}

} // namespace mm