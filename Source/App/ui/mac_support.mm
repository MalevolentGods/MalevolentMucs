// mac_support.mm - the few AppKit calls JUCE does not offer.
#import <AppKit/AppKit.h>

#include "App/ui/mac_support.h"

namespace mm::ui {

static NSWindow* native_window(juce::Component& c) {
    auto* peer = c.getPeer();
    return peer ? [(__bridge NSView*) peer->getNativeHandle() window] : nil;
}

bool reduce_motion() {
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}

void style_title_bar(juce::Component& window) {
    NSWindow* w = native_window(window);
    w.titlebarAppearsTransparent = YES;
    w.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    w.backgroundColor = [NSColor colorWithSRGBRed:0x14 / 255.0 green:0x0a / 255.0 blue:0x18 / 255.0 alpha:1.0];
}

} // namespace mm::ui
