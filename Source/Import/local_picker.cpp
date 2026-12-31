// local_picker.cpp - local import intake/validation (T026; FR-002).
#include "Import/local_picker.h"

#include "Audio/decode.h"
#include "Jobs/duration_policy.h"

#include <filesystem>

namespace mm {
namespace fs = std::filesystem;

bool can_choose_another(LocalImportState s) {
    // Every unusable-input state lets the user pick a different file (FR-002).
    (void)s;
    return true;
}

void accept_damaged(LocalImportResult& r) {
    if (r.state != LocalImportState::damaged) return;
    r.ok = true;
    r.state = LocalImportState::ok;
    r.reason.clear();
}

LocalImportResult import_local_file(const std::filesystem::path& path,
                                    bool allow_unlimited, bool store,
                                    const std::atomic<bool>* cancel) {
    LocalImportResult out;
    std::error_code ec;

    if (path.empty() || !fs::exists(path, ec) || !fs::is_regular_file(path, ec)) {
        out.ok = false;
        out.state = LocalImportState::inaccessible;
        out.reason = "The file could not be opened. Choose another file.";
        return out;
    }
    if (fs::file_size(path, ec) == 0) {
        out.ok = false;
        out.state = LocalImportState::empty;
        out.reason = "The file is empty. Choose a different file.";
        return out;
    }

    out.display_name = path.filename().string();

    DecodedTrack dt = decode_media(path, cancel);
    if (dt.error == DecodeError::cancelled) {
        out.state = LocalImportState::cancelled;
        out.reason = "Import cancelled.";
        return out;
    }
    if (!dt.ok) {
        switch (dt.error) {
            case DecodeError::no_audio:
                out.state = LocalImportState::no_audio;
                out.reason = "This file has no audio track. Choose a file with audio.";
                break;
            case DecodeError::too_many_channels:
                out.state = LocalImportState::too_many_channels;
                out.reason = "Only mono or stereo audio is supported. Choose another file.";
                break;
            case DecodeError::cannot_open:
            case DecodeError::io:
                out.state = LocalImportState::inaccessible;
                out.reason = "The file could not be read. Choose another file.";
                break;
            case DecodeError::unsupported:
                out.state = LocalImportState::unsupported;
                out.reason = "This file type is not supported. Use WAV, FLAC, MP3, or MP4/AAC.";
                break;
            default: // corrupt
                out.state = LocalImportState::corrupt;
                out.reason = "This media file appears corrupt. Choose another file.";
                break;
        }
        out.ok = false;
        if (!dt.message.empty()) out.reason += " (" + dt.message + ")";
        return out;
    }

    out.decoded_frames = dt.frames;
    out.sample_rate = dt.rate;
    out.channels = dt.channels;

    // Duration cap: equality accepted; over 120 min blocked unless Unlimited.
    auto policy = evaluate_duration(dt.frames, dt.rate);
    if (policy == DurationDecision::exceeds_default) {
        out.over_default_limit = true;
        if (!allow_unlimited) {
            out.ok = false;
            out.state = LocalImportState::over_default_limit;
            out.reason = "This recording is longer than 120 minutes. Enable Unlimited or choose a shorter file.";
            return out;
        }
        // Unlimited: proceed, retaining resource checks (handled downstream).
    }

    if (store) out.samples = std::move(dt.samples);
    if (dt.damaged) {
        if (dt.expected_frames > dt.frames) out.expected_frames = dt.expected_frames;
        out.state = LocalImportState::damaged;
        out.reason = "This recording is damaged or cut off, so parts of it are missing. Choose another copy.";
        return out;
    }
    out.ok = true;
    out.state = LocalImportState::ok;
    out.reason.clear();
    return out;
}

} // namespace mm