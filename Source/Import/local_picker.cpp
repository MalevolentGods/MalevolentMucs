// local_picker.cpp - local import intake/validation (T026; FR-002).
#include "Import/local_picker.h"

#include "Audio/decode.h"
#include "Jobs/duration_policy.h"
#include "Jobs/storage_check.h"

#include <filesystem>
#include <fstream>
#include <vector>

namespace mm {
namespace fs = std::filesystem;

DecodedFile::~DecodedFile() {
    std::error_code ec;
    if (!folder.empty()) fs::remove_all(folder, ec);
}

namespace {

// Writes decoded audio as stereo. Leaves some of the disk free for everything else.
class StereoWriter {
public:
    explicit StereoWriter(const fs::path& file) : file_(file), out_(file, std::ios::binary | std::ios::trunc) {}
    bool write(const float* samples, std::size_t frames, int channels) {
        if (channels == 1) {
            stereo_.resize(frames * 2);
            for (std::size_t i = 0; i < frames; ++i) stereo_[2 * i] = stereo_[2 * i + 1] = samples[i];
            samples = stereo_.data();
        }
        const std::uint64_t bytes = frames * 2 * sizeof(float);
        if (unchecked_ += bytes; unchecked_ >= kCheckEvery) {
            unchecked_ = 0;
            if (!storage_recheck_during_write(file_, kKeepFree)) return false;
        }
        out_.write(reinterpret_cast<const char*>(samples), static_cast<std::streamsize>(bytes));
        return out_.good();
    }
    bool finish() { out_.close(); return !out_.fail(); }

private:
    static constexpr std::uint64_t kCheckEvery = 64u << 20, kKeepFree = 200u << 20;
    fs::path file_;
    std::ofstream out_;
    std::vector<float> stereo_;
    std::uint64_t unchecked_ = 0;
};

} // namespace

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
                                    bool allow_unlimited, const std::filesystem::path& folder,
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

    std::shared_ptr<DecodedFile> audio;
    std::optional<StereoWriter> writer;
    if (!folder.empty()) {
        fs::create_directories(folder, ec);
        audio = std::make_shared<DecodedFile>();
        audio->folder = folder;
        writer.emplace(audio->file());
    }
    DecodedTrack dt = decode_media(path, cancel, [&](const float* samples, std::size_t frames, int channels) {
        return !writer || writer->write(samples, frames, channels);
    });
    if (writer && !writer->finish() && dt.ok) {
        dt.ok = false;
        dt.error = DecodeError::not_stored;
    }
    writer.reset(); // closes the file, which Windows wants before it is deleted
    if (dt.error == DecodeError::not_stored) {
        out.state = LocalImportState::no_space;
        out.reason = "The recording could not be stored for splitting. Free some disk space, then try again.";
        return out;
    }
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

    out.audio = std::move(audio);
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