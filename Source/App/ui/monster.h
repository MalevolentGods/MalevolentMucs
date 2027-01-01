// monster.h - the Muck monster.
#ifndef MM_APP_UI_MONSTER_H
#define MM_APP_UI_MONSTER_H

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm::ui {

enum class Mood { open, chewing, sick, happy };

// Drawn on a 700 x 440 canvas scaled into the component. Chewing moves the jaw
// unless macOS is set to reduce motion.
class Monster final : public juce::Component, private juce::Timer {
public:
    static constexpr float kWidth = 700.0f, kHeight = 440.0f;

    explicit Monster(Mood mood) : mood_(mood) { setInterceptsMouseClicks(false, false); setAccessible(false); }
    void set_hungry(bool h) { if (hungry_ != h) { hungry_ = h; repaint(); } } // a file hovers over it

    void paint(juce::Graphics&) override;
    void visibilityChanged() override { update_timer(); }
    void parentHierarchyChanged() override { update_timer(); }

private:
    void update_timer();
    void timerCallback() override;

    Mood mood_;
    bool hungry_ = false;
    float jaw_ = 0.0f; // extra opening while chewing
    double started_ = 0.0;
};

// The small monster in the stems header, on a 46 x 38 canvas.
void draw_small_monster(juce::Graphics& g, juce::Rectangle<float> area);

} // namespace mm::ui

#endif // MM_APP_UI_MONSTER_H
