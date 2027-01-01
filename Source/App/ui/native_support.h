// native_support.h - the few system calls JUCE does not offer, implemented in
// mac_support.mm and win_support.cpp.
#ifndef MM_APP_UI_NATIVE_SUPPORT_H
#define MM_APP_UI_NATIVE_SUPPORT_H

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm::ui {

// The "Reduce motion" accessibility setting.
bool reduce_motion();
// Whether separation can run on this computer's GPU (Apple silicon only so far).
bool gpu_supported();
// Paints the native title bar in the app's colours.
void style_title_bar(juce::Component& window);

} // namespace mm::ui

#endif // MM_APP_UI_NATIVE_SUPPORT_H
