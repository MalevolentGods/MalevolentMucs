// monster.cpp - the Muck monster. Path data from docs/gui-mockups/.
#include "App/ui/monster.h"

#include "App/ui/look.h"
#include "App/ui/native_support.h"

#include <cmath>

namespace mm::ui {
namespace {

juce::Path svg(const juce::String& d) { return juce::Drawable::parseSVGPath(d); }

const char* const kBody =
    "M20 330C0 190 60 20 200 26c50 2 70 30 150 28S470 14 530 30c120 32 166 180 150 306-4 30-6 74-30 74"
    "s-20-46-44-46-16 62-46 62-22-56-48-56-20 34-46 34-20-32-46-32-18 58-48 58-24-60-48-60-20 38-46 38"
    "-18-40-42-40-20 48-46 48-22-50-46-50-16 36-40 36S24 370 20 330z";
const char* const kEyes =
    "M190 66l108 44a56 46 0 0 1-108-44zM510 66l-108 44a56 46 0 0 0 108-44z";
const char* const kOpenMouth = "M80 184q270 44 540 0q26 150-60 166q-210 26-420 0q-86-16-60-166z";
const char* const kOpenTeeth =
    "M106 187L150 193Q140 212 128 225Q116 212 106 187z M160 194L212 199Q200 225 186 244Q172 225 160 194z "
    "M252 202L288 204Q280 218 270 228Q260 218 252 202z M332 205L368 205Q360 219 350 228Q340 219 332 205z "
    "M412 204L448 202Q440 218 430 228Q420 218 412 204z M488 199L540 194Q528 225 514 244Q500 225 488 199z "
    "M550 193L594 187Q584 212 572 225Q560 212 550 193z";
const char* const kChewUpper =
    "M110 208L170 214Q156 236 140 252Q124 236 110 208z M180 215L240 219Q226 242 210 258Q194 242 180 215z "
    "M250 219L310 222Q296 246 280 262Q264 246 250 219z M320 222L380 222Q366 247 350 263Q334 247 320 222z "
    "M390 222L450 219Q436 246 420 262Q404 246 390 222z M460 219L520 215Q506 242 490 258Q474 242 460 219z "
    "M530 214L590 208Q576 236 560 252Q544 236 530 214z";
const char* const kChewLower =
    "M145 295L205 301Q192 273 175 257Q158 273 145 295z M215 301L275 305Q262 278 245 262Q228 278 215 301z "
    "M285 305L345 306Q332 281 315 265Q298 281 285 305z M355 306L415 305Q402 281 385 265Q368 281 355 306z "
    "M425 305L485 301Q472 278 455 262Q438 278 425 305z M495 301L555 295Q542 273 525 257Q508 273 495 301z";
const char* const kSickEyes = "M206 70l64 56M270 70l-64 56M430 70l64 56M494 70l-64 56";
const char* const kSickMouth = "M150 270q50-46 100 0t100 0t100 0t100 0";
const char* const kHappyEyes = "M190 112q50-62 104 0M406 112q54-62 104 0";
const char* const kHappyMouth = "M110 190q240 70 480 0q-20 130-240 130t-240-130z";
const char* const kHappyTeeth =
    "M148 199L192 209Q182 226 170 239Q158 226 148 199z M210 212L262 219Q250 245 236 263Q222 245 210 212z "
    "M292 222L328 224Q320 238 310 248Q300 238 292 222z M372 224L408 222Q400 238 390 248Q380 238 372 224z "
    "M438 219L490 212Q478 245 464 263Q450 245 438 219z M508 209L552 199Q542 226 530 239Q518 226 508 209z";

void angry_eyes(juce::Graphics& g, float pupil) {
    g.setColour(col::ink);
    g.fillPath(svg(kEyes));
    g.setColour(col::slime);
    for (float x : {238.0f, 462.0f}) g.fillEllipse(juce::Rectangle<float>(2 * pupil, 2 * pupil).withCentre({x, 106.0f}));
}

} // namespace

void Monster::paint(juce::Graphics& g) {
    g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / kWidth,
                                                static_cast<float>(getHeight()) / kHeight));
    const auto line = [&](const char* d, float w) {
        g.setColour(col::ink);
        g.strokePath(svg(d), juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    g.setColour(col::slime);
    g.fillPath(svg(kBody));
    switch (mood_) {
        case Mood::open:
            angry_eyes(g, hungry_ ? 16.0f : 10.0f);
            g.setColour(col::ink);
            g.fillPath(svg(kOpenMouth));
            g.setColour(col::cream);
            g.fillPath(svg(kOpenTeeth));
            break;
        case Mood::chewing: {
            angry_eyes(g, 10.0f);
            g.setColour(col::ink);
            // The mockup's mouth with its lower edge moved down by the jaw.
            g.fillPath(svg("M90 206q260 34 520 0q14 " + juce::String(60.0f + jaw_) + " -20 " + juce::String(84.0f + jaw_)
                           + "q-240 30 -480 0q-34 -24 -20 -" + juce::String(84.0f + jaw_) + "z"));
            g.setColour(col::cream);
            g.fillPath(svg(kChewUpper));
            g.fillPath(svg(kChewLower), juce::AffineTransform::translation(0.0f, jaw_));
            break;
        }
        case Mood::sick:
            line(kSickEyes, 16.0f);
            line(kSickMouth, 18.0f);
            break;
        case Mood::happy:
            line(kHappyEyes, 16.0f);
            g.fillPath(svg(kHappyMouth));
            g.setColour(col::cream);
            g.fillPath(svg(kHappyTeeth));
            break;
    }
}

void Monster::update_timer() {
    const bool run = mood_ == Mood::chewing && isShowing();
    if (run == isTimerRunning()) return;
    jaw_ = 0.0f;
    if (run) {
        started_ = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(30);
    } else {
        stopTimer();
    }
}

void Monster::timerCallback() {
    const double t = (juce::Time::getMillisecondCounterHiRes() - started_) / 1000.0;
    const float jaw = reduce_motion() ? 0.0f : 13.0f * static_cast<float>(1.0 - std::cos(t * 7.0));
    if (jaw != jaw_) { jaw_ = jaw; repaint(); }
}

void draw_small_monster(juce::Graphics& g, juce::Rectangle<float> area) {
    const auto t = juce::AffineTransform::scale(area.getWidth() / 46.0f, area.getHeight() / 38.0f)
                       .translated(area.getX(), area.getY());
    g.setColour(col::slime);
    g.fillPath(svg("M3 34C1 18 8 4 22 4s23 11 21 30c-1 5-6 4-7 0-1-3-5-3-6 0-1 5-8 5-9 0-1-3-5-3-6 0-2 4-11 5-12 0z"), t);
    g.setColour(col::ink);
    g.fillPath(svg("M11 13l9 5a5 5 0 0 1-9-5zM35 13l-9 5a5 5 0 0 0 9-5z"), t);
}

} // namespace mm::ui
