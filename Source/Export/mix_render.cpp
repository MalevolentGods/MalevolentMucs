// mix_render.cpp - mix render export (T053; FR-011).
#include "Export/mix_render.h"

#include "Export/raw_export.h"

#include <algorithm>

namespace mm {

MixRenderResult render_mix_to_file(const MixRenderRequest& req) {
    MixRenderResult r;
    if (!req.mix || req.source_frames == 0) { r.message = "missing mix/input"; return r; }
    if (!req.settings.valid()) { r.message = "invalid export settings"; return r; }
    if (req.settings.format == ExportFormat::flac) {
        r.message = "FLAC mix export requires FFmpeg (not linked)";
        return r;
    }
    if (req.output.empty()) { r.message = "no output path"; return r; }

    // Render the full-length mix per the mixer (FR-010 semantics). Transport
    // position and loop are ignored; the mix covers the full recording (FR-011).
    std::vector<float> mix = render_mix(*req.mix, req.stems);
    if (mix.empty()) { r.message = "empty mix render"; return r; }

    // Overflow detection (FR-011): report potential clipping; caller may offer
    // float WAV or a lower gain. No silent clipping is applied.
    r.would_clip = mix_would_clip(*req.mix, req.stems);

    ChannelData cd;
    cd.channels = 2;
    cd.samples = std::move(mix);

    std::string err;
    FrameRate out_rate = req.settings.resolved_rate();
    if (!write_one_wav(cd, out_rate, req.settings.depth, req.output, err)) {
        r.message = err;
        return r;
    }
    r.ok = true;
    r.output = req.output;
    return r;
}

} // namespace mm