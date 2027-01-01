// about_screen.cpp - version, source offer and licences.
#include "App/ui/about_screen.h"

#include <MucsAssets.h>

namespace mm::ui {

AboutScreen::AboutScreen()
    : heading_(display_font(36), col::cream, 1.2f), terms_(body_font(16), col::cream, 1.4f),
      source_(body_font(16), col::cream, 1.4f), downloads_(body_font(16), col::mute, 1.4f),
      pick_label_(body_font(13), col::mute), back_("Back", PillButton::Kind::secondary) {
    heading_.set_text("Malevolent Mucs " MM_VERSION);
    terms_.set_text("Copyright (c) 2026 the Malevolent Mucs authors. This is free software under the GNU Affero General Public License, version 3. You may share and "
                    "change it under those terms. It comes without any warranty.");
    const juce::String url(MM_SOURCE_URL);
    source_.set_text(url.isNotEmpty() ? "The complete source code is at " + url + "."
                                      : juce::String("You have a right to the complete source code of this version. Whoever gave you the app has to provide it."));
    downloads_.set_text("Models, Python, yt-dlp and Deno are not part of the app. When you get one of them, it comes "
                        "from its own publisher, under that publisher's licence.");
    pick_label_.set_text("Licences of everything in the app");

    // Packaging/licences/licences.cmake writes the file: "#### <name>", then the text.
    const auto all = juce::String::fromUTF8(MucsAssets::Licences_txt, MucsAssets::Licences_txtSize);
    for (int at = all.indexOf("#### "); at >= 0;) {
        const int next = all.indexOf(at + 1, "\n#### ");
        const auto part = next < 0 ? all.substring(at) : all.substring(at, next);
        pick_.addItem(part.substring(5).upToFirstOccurrenceOf("\n", false, false), licences_.size() + 1);
        licences_.add(part.fromFirstOccurrenceOf("\n", false, false).trim());
        at = next < 0 ? -1 : next + 1;
    }
    pick_.setTitle("Licence");
    pick_.onChange = [this] {
        text_.setText(licences_[pick_.getSelectedItemIndex()], juce::dontSendNotification);
        text_.setCaretPosition(0);
    };
    text_.setTitle("Licence text");
    text_.setMultiLine(true);
    text_.setReadOnly(true);
    text_.setCaretVisible(false);
    text_.setFont(body_font(14));
    text_.setIndents(16, 12);
    pick_.setSelectedItemIndex(0);

    back_.onClick = [this] { if (on_back) on_back(); };
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &heading_, &back_, &terms_, &source_, &downloads_, &pick_label_, &pick_, &text_})
        addAndMakeVisible(c);
}

void AboutScreen::paint(juce::Graphics& g) { g.fillAll(col::ink); }

void AboutScreen::resized() {
    auto r = getLocalBounds().reduced(32, 24);
    auto top = r.removeFromTop(52);
    back_.setBounds(top.removeFromRight(back_.ideal_width(16)).withSizeKeepingCentre(back_.ideal_width(16), 36));
    heading_.setBounds(top);
    for (auto* t : {&terms_, &source_, &downloads_}) {
        r.removeFromTop(10);
        t->setBounds(r.removeFromTop(t->height_for(r.getWidth())));
    }
    r.removeFromTop(20);
    pick_label_.setBounds(r.removeFromTop(16));
    r.removeFromTop(5);
    pick_.setBounds(r.removeFromTop(36).withWidth(juce::jmin(420, r.getWidth())));
    r.removeFromTop(12);
    text_.setBounds(r);
}

} // namespace mm::ui
