// mac_support.h - the few AppKit calls JUCE does not offer.
#ifndef MM_APP_UI_MAC_SUPPORT_H
#define MM_APP_UI_MAC_SUPPORT_H

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm::ui {

// The "Reduce motion" accessibility setting.
bool reduce_motion();
// Whether separation can run on this Mac's GPU (Apple silicon).
bool gpu_supported();
// Paints the native title bar in the app's colours.
void style_title_bar(juce::Component& window);

} // namespace mm::ui

#endif // MM_APP_UI_MAC_SUPPORT_H
