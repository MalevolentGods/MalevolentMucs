// local_picker.h - local audio/video import intake (T026; spec FR-002,
// contracts/desktop.md Setup and import).
//
// Validates one chosen/dropped local file BEFORE separation: decodes it via the
// local FFmpeg decoder to get authoritative duration/rate, identifies unusable
// inputs (empty, corrupt, inaccessible, unsupported, no-audio) with a specific
// reason and a "how to choose another" prompt, and applies the 120-minute
// default duration cap (equality accepted; blocked unless Unlimited). This is
// the non-UI core that a JUCE file picker and a drag-drop handler share.
#ifndef MM_IMPORT_LOCAL_PICKER_H
#define MM_IMPORT_LOCAL_PICKER_H

#include "Protocol/frames.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace mm {

enum class LocalImportState {
    ok,               // usable for review
    empty,            // empty file
    corrupt,          // corrupt media
    inaccessible,     // can't open / unreadable
    unsupported,      // unsupported container/codec
    no_audio,         // no decodable audio track
    too_many_channels,// not mono/stereo
    over_default_limit, // longer than 120 min (offer Unlimited/new source)
    no_space,         // the decoded audio did not fit on the disk
    damaged,          // only part of it could be read; usable if the user agrees
    cancelled,        // the user stopped the import
    invalid,          // other invalid input
};

// The decoded audio of one recording, in a private folder that goes away with the
// last user of the recording.
struct DecodedFile {
    std::filesystem::path folder;
    std::filesystem::path file() const { return folder / "original.f32"; } // stereo f32, source rate
    ~DecodedFile();
};

struct LocalImportResult {
    bool ok = false;
    LocalImportState state = LocalImportState::invalid;
    std::string reason;             // specific, actionable reason
    // Review data (FR-003) when ok:
    std::string display_name;       // sanitized base name
    std::optional<std::uint64_t> decoded_frames; // N
    std::optional<std::uint64_t> sample_rate;    // R
    int channels = 0;
    bool over_default_limit = false; // for the Unlimited prompt
    // Length the file states, when `state` is damaged and the file states one. The
    // readable part is in `audio`; accept_damaged() turns it into a usable import.
    std::optional<std::uint64_t> expected_frames;
    std::shared_ptr<const DecodedFile> audio; // null when nothing was stored
};

// Validate and stage a local audio/video file. `allow_unlimited` reflects the
// user's duration policy (false => default 120-min cap enforced). The decoded
// audio goes to a file in `folder`, which is created for it, and nowhere when that
// is empty. It never sits in memory as a whole.
LocalImportResult import_local_file(const std::filesystem::path& path,
                                    bool allow_unlimited = false,
                                    const std::filesystem::path& folder = {},
                                    const std::atomic<bool>* cancel = nullptr);

// The user chose to use the readable part of a damaged recording.
void accept_damaged(LocalImportResult& r);

// Convenience: is this state recoverable by choosing a different file (vs a
// hard failure)? Always true per FR-002 "how to choose another."
bool can_choose_another(LocalImportState s);

} // namespace mm

#endif // MM_IMPORT_LOCAL_PICKER_H