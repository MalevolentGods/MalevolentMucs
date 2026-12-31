// youtube_decode.cpp - route retrieved YouTube media through the local decoder.
#include "Import/youtube_decode.h"

#include <filesystem>

namespace mm {

DecodeOutcome decode_youtube_media(const std::filesystem::path& path) {
    DecodeOutcome out;
    out.provider.offer_local_import = true; // always offer local on any failure

    if (!std::filesystem::is_regular_file(path)) {
        out.origin = DecodedOrigin::cannot_open;
        out.provider.outcome = ProviderOutcome::invalid_media;
        out.provider.display_title.clear();
        return out;
    }

    DecodedTrack dt = decode_media(path);
    if (dt.ok) {
        out.origin = DecodedOrigin::ok;
        out.decoded_frames = dt.frames;
        out.sample_rate = dt.rate;
        out.channels = dt.channels;
        // display title/duration hint are filled by the provider from the
        // validated title + authoritative duration.
        out.provider.outcome = ProviderOutcome::ok;
        out.provider.duration_hint_ms =
            dt.rate ? std::optional<std::uint64_t>(
                static_cast<std::uint64_t>(dt.frames) * 1000ULL / static_cast<std::uint64_t>(dt.rate)) : std::nullopt;
        return out;
    }

    // Map decode failure to a safe acquisition category (no raw errors).
    switch (dt.error) {
        case DecodeError::no_audio:
            out.origin = DecodedOrigin::no_audio;
            out.provider.outcome = ProviderOutcome::invalid_media;
            break;
        case DecodeError::too_many_channels:
            out.origin = DecodedOrigin::invalid_media;
            out.provider.outcome = ProviderOutcome::invalid_media;
            break;
        case DecodeError::cannot_open:
            out.origin = DecodedOrigin::cannot_open;
            out.provider.outcome = ProviderOutcome::invalid_media;
            break;
        default: // corrupt / unsupported / io
            out.origin = DecodedOrigin::invalid_media;
            out.provider.outcome = ProviderOutcome::invalid_media;
            break;
    }
    // Failure always offers a local alternative (FR-013).
    out.provider.offer_local_import = true;
    return out;
}

} // namespace mm