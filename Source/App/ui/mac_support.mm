// mac_support.mm - the few AppKit calls JUCE does not offer.
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>

#include "App/ui/native_support.h"

namespace mm::ui {

static NSWindow* native_window(juce::Component& c) {
    auto* peer = c.getPeer();
    return peer ? [(__bridge NSView*) peer->getNativeHandle() window] : nil;
}

bool reduce_motion() {
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}

bool gpu_supported() {
    static const bool ok = [] {
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        const bool yes = d != nil && [d supportsFamily:MTLGPUFamilyApple7];
#if ! __has_feature(objc_arc)
        [d release];
#endif
        return yes;
    }();
    return ok;
}

void style_title_bar(juce::Component& window) {
    NSWindow* w = native_window(window);
    w.titlebarAppearsTransparent = YES;
    w.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    w.backgroundColor = [NSColor colorWithSRGBRed:0x14 / 255.0 green:0x0a / 255.0 blue:0x18 / 255.0 alpha:1.0];
}

} // namespace mm::ui
