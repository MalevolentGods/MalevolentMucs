// mix_render.cpp - mix render export (T053; FR-011).
#include "Export/mix_render.h"

#include "Export/raw_export.h"

#include <algorithm>

namespace mm {

MixRenderResult render_mix_to_file(const MixRenderRequest& req) {
    MixRenderResult r;
    if (!req.mix || req.source_frames == 0) { r.message = "missing mix/input"; return r; }
    if (!req.settings.valid()) { r.message = "invalid export settings"; return r; }
    if (req.output.empty()) { r.message = "no output path"; return r; }

    // Render the full-length mix per the mixer (FR-010 semantics). Transport
    // position and loop are ignored; the mix covers the full recording (FR-011).
    std::vector<float> mix = render_mix(*req.mix, req.stems, req.cancel);
    if (mix.empty()) { r.message = "empty mix render"; return r; }

    ChannelData cd;
    cd.channels = 2;
    cd.samples = std::move(mix);

    // Overflow is measured on the rendered audio (FR-011). Integer depths refuse
    // it, so a mix is never clipped silently; float carries it unchanged.
    std::string err;
    float over = 0.0f;
    const FrameCount frames = export_length(req.source_frames, req.settings.source_rate,
                                            req.settings.resolved_rate());
    if (!write_audio_file(cd, req.settings, frames, req.output, err, &over, req.cancel)) {
        r.would_clip = over > 0.0f;
        r.message = r.would_clip
            ? "This mix " + err + " Lower the levels, or choose WAV at 32-bit float."
            : err;
        return r;
    }
    r.ok = true;
    r.output = req.output;
    return r;
}

} // namespace mm