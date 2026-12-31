// youtube_decode.h - route retrieved YouTube media through the local decoder
// (T046; contracts/acquisition.md Success, spec FR-013).
//
// After a signed-out retrieval produces a private, closed media file, this
// module decodes it LOCALLY with the FFmpeg (network-disabled) decoder to obtain
// the authoritative duration and sample rate before review. It maps decode
// failures to the safe acquisition outcome categories, and always offers local
// import on failure. No network is ever contacted here.
#ifndef MM_IMPORT_YOUTUBE_DECODE_H
#define MM_IMPORT_YOUTUBE_DECODE_H

#include "Audio/decode.h"
#include "Import/provider.h"

#include <filesystem>
#include <optional>
#include <string>

namespace mm {

enum class DecodedOrigin {
    ok,
    no_audio,       // retrieved file has no decodable audio
    invalid_media,  // corrupt / unsupported media
    insufficient_space, // decoding could not complete (proxy; real check is storage)
    cannot_open,
};

struct DecodeOutcome {
    DecodedOrigin origin = DecodedOrigin::invalid_media;
    // Authoritative values from the local decode (data-model Recording):
    std::optional<std::uint64_t> decoded_frames;
    std::optional<std::uint64_t> sample_rate;
    int channels = 0;
    // Safe provider category for a failure (never raw errors / URLs / media).
    ProviderResult provider;
};

// Decode the retrieved private media file into authoritative duration/rate.
// On success returns origin==ok with frames/rate/channels; on failure returns a
// safe Failure category + offer_local_import=true. `path` is a private closed
// file already staged by the provider (never a URL).
DecodeOutcome decode_youtube_media(const std::filesystem::path& path);

} // namespace mm

#endif // MM_IMPORT_YOUTUBE_DECODE_H