// youtube_test.cpp - US5 provider/confirmation/eligibility logic (T042-T044).
// No network access here: tests the pure host-side boundaries and gates that
// must hold regardless of the (currently not-linked) HTTPS transport.
#include "Import/provider.h"
#include "Import/rights_confirm.h"
#include "Import/youtube_eligibility.h"

#include <cstdio>
#include <string>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

int main() {
    // ---- T042 provider boundary: allowlist + single-video URL ---------------
    CHECK(host_is_allowlisted("www.youtube.com"));
    CHECK(host_is_allowlisted("youtu.be"));
    CHECK(!host_is_allowlisted("evil.example.com"));

    CHECK(url_is_single_video("https://www.youtube.com/watch?v=dQw4w9WgXcQ"));
    CHECK(url_is_single_video("https://youtu.be/dQw4w9WgXcQ"));
    CHECK(url_is_single_video("https://www.youtube.com/shorts/abc123"));
    // playlists rejected
    CHECK(!url_is_single_video("https://www.youtube.com/playlist?list=PLabc"));
    CHECK(!url_is_single_video("https://www.youtube.com/watch?v=x&list=PLabc"));
    // bare channel / not a video
    CHECK(!url_is_single_video("https://www.youtube.com/"));
    CHECK(!url_is_single_video("https://example.com/notyoutube"));

    // opaque request ids are unique and bounded
    auto r1 = RequestId::generate();
    auto r2 = RequestId::generate();
    CHECK(r1.str() != r2.str());
    CHECK(r1.str().size() <= 24);

    // ---- T043 rights confirmation gate (FR-013) -----------------------------
    RightsConfirmation rc;
    const std::string url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
    CHECK(!rc.confirmed());                       // nothing confirmed yet
    CHECK(!may_contact_provider(rc, url));        // must confirm first (no network before)
    CHECK(rc.confirm(url));                        // user confirms rights
    CHECK(rc.confirmed());
    CHECK(may_contact_provider(rc, url));          // now allowed

    // Editing the URL clears confirmation (FR-013).
    const std::string url2 = "https://www.youtube.com/watch?v=abc123";
    rc.on_url_edited(url2);
    CHECK(!rc.confirmed());                        // cleared
    CHECK(!may_contact_provider(rc, url));          // old url no longer matches
    CHECK(!may_contact_provider(rc, url2));         // new url unconfirmed

    // Confirm a playlist/non-allowlisted URL => still blocked locally.
    RightsConfirmation rc2;
    rc2.confirm("https://www.youtube.com/playlist?list=PLx");
    CHECK(!may_contact_provider(rc2, "https://www.youtube.com/playlist?list=PLx"));

    // ---- T044 eligibility (signed-out only; no credentials fallback) --------
    CHECK(eligibility_allows_import(classify_eligibility(/*signedout*/true,
        /*private*/false, /*unlisted*/true, /*signin*/false, /*restricted*/false))); // unlisted ok
    CHECK(eligibility_allows_import(classify_eligibility(true, false, false, false, false))); // public ok
    CHECK(!eligibility_allows_import(classify_eligibility(true, true, false, false, false))); // private no
    CHECK(!eligibility_allows_import(classify_eligibility(false, false, false, true, false))); // signin no
    CHECK(!eligibility_allows_import(classify_eligibility(true, false, false, false, true)));  // restricted no
    // requires sign-in => never prompt for credentials or use a session
    auto e = classify_eligibility(false, false, false, true, false);
    CHECK(e == Eligibility::requires_signin);
    CHECK(!eligibility_allows_import(e));

    std::puts("youtube_test: OK");
    return 0;
}