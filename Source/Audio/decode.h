// decode.h - audio/video decoding to a raw timeline (T014; spec FR-002,
// data-model.md Recording & Import state).
//
// Uses the vendored network-disabled FFmpeg (LGPL-only) to decode one local
// audio/video container into a single finite nonempty mono/stereo track:
//   - decodes WAV/FLAC/MP3/MP4-AAC (and other FFmpeg-supported audio)
//   - counts decoded frames AFTER codec priming and padding (authoritative),
//   - preserves the original sample rate,
//   - rejects empty / corrupt / no-audio / unreadable input with a reason,
//   - keeps going past damaged parts and reports that something is missing,
//   - keeps the source read-only (never writes to it, never follows links).
#ifndef MM_AUDIO_DECODE_H
#define MM_AUDIO_DECODE_H

#include "Protocol/frames.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace mm {

enum class DecodeError {
    none,
    cannot_open,       // unreadable / missing
    no_audio,          // no audio stream
    unsupported,       // unsupported container/codec
    corrupt,           // malformed media
    too_many_channels, // not mono/stereo
    io,                // read failure
    cancelled,         // the caller asked to stop
    not_stored,        // the sink could not take the audio
};

struct DecodedTrack {
    bool ok = false;
    DecodeError error = DecodeError::none;
    std::string message;               // specific reason (FR-002 "explain how to choose another")
    FrameCount frames = 0;             // decoded frame count N (post priming/padding)
    FrameRate rate = 0;                // source sample rate R (preserved)
    int channels = 0;                  // 1 or 2
    // Parts could not be decoded, or the file ends before the length it states.
    // `samples` or the sink then got only what could be read (FR-002: never truncate silently).
    bool damaged = false;
    FrameCount expected_frames = 0;    // length the file states, 0 when it states none
    std::vector<float> samples;        // interleaved [L][R] float, source rate
    // The decoded audio is a copy; the original file is untouched/read-only.
};

// Decode `path` into raw interleaved float samples. The return `.ok` is true
// for a valid finite nonempty mono/stereo track. Source file is opened read-only.
// Decoding stops soon after `cancel` becomes true.
// With a sink, the audio goes there in pieces and `samples` stays empty, so that
// memory does not grow with the length. The sink returns false to stop.
using DecodeSink = std::function<bool(const float* samples, std::size_t frames, int channels)>;
DecodedTrack decode_media(const std::filesystem::path& path,
                          const std::atomic<bool>* cancel = nullptr, const DecodeSink& sink = {});

} // namespace mm

#endif // MM_AUDIO_DECODE_H