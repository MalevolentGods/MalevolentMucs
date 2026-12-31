// win_support.cpp - the few Windows calls JUCE does not offer.
#include "App/ui/native_support.h"

#include <windows.h>
#include <dwmapi.h>

namespace mm::ui {

bool reduce_motion() {
    BOOL animate = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate;
}

bool gpu_supported() { return false; } // separation has a GPU path for Apple silicon only

void style_title_bar(juce::Component& window) {
    auto* peer = window.getPeer();
    if (!peer) return;
    const auto w = static_cast<HWND>(peer->getNativeHandle());
    // Windows 10 knows only the dark title bar; the colours need Windows 11.
    const BOOL dark = TRUE;
    const COLORREF ink = RGB(0x14, 0x0a, 0x18);
    DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    DwmSetWindowAttribute(w, 35 /* DWMWA_CAPTION_COLOR */, &ink, sizeof ink);
}

} // namespace mm::ui
