// frames.cpp - explicit instantiation anchors / definition for MM_BUILD.
//
// All frame arithmetic is defined inline in frames.h; this unit exists so the
// translation unit compiles under MM_BUILD and to host any future helpers.
#include "Protocol/frames.h"

namespace mm {

// Free function referenced by protocol tests to confirm the header is linked.
FrameCount frames_translation_unit_anchor() {
    // 1 second at 44100 -> 44100 frames (trivially exact).
    return output_length(44100, 44100, 44100);
}

} // namespace mm