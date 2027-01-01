// models.h - non-UI state shown by the desktop screens (FR-003, FR-005, FR-006).
#ifndef MM_APP_MODELS_H
#define MM_APP_MODELS_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mm {

// "1:30" or "1:00:00"; "--" when the length is unknown.
std::string duration_text(std::uint64_t frames, std::uint64_t rate);
// "48 kHz", "44.1 kHz"
std::string rate_text(std::uint64_t rate);
// "84 MB", "1.8 GB" (decimal units, as Finder shows them)
std::string size_text(std::uint64_t bytes);
// A catalog version as the user sees it: "r1", or "v1" for both Stem Fission models.
std::string version_text(const std::string& model_id, const std::string& version);
// "Vocals" for "vocals"
std::string part_title(const std::string& label);

// What the app shows before separation: source name, decoded duration, limit
// setting, selected model, expected parts and an editable export destination.
struct ReviewModel {
    std::string source_name;
    std::uint64_t decoded_frames = 0;
    std::uint64_t sample_rate = 0;
    int channels = 0;
    bool unlimited = false;            // duration limit setting (default 120 min)
    std::string model_key;             // e.g. "balanced"
    int mode = 4;                      // expected parts mode
    std::vector<std::string> expected_parts; // labels (vocals,drums,bass,other...)
    std::string destination;           // editable export destination parent
    std::string default_destination;   // proposed default

    std::string duration_text() const { return mm::duration_text(decoded_frames, sample_rate); }
    int part_count() const { return static_cast<int>(expected_parts.size()); }
    bool over_default_limit() const;

    bool valid_for_start() const {
        return decoded_frames > 0 && sample_rate > 0 && !model_key.empty()
            && part_count() > 0 && (unlimited || !over_default_limit());
    }
};

enum class SetupDecision { install, later };

// One offered model in the setup list.
struct SetupModelEntry {
    std::string model_id;
    std::string display_name;
    std::string version;
    std::optional<std::uint64_t> download_bytes; // shown if known
    std::vector<int> modes;                      // advertised part counts
    bool install_offered = false;                // can be activated on this Mac
    bool installed = false;                      // active and offline-ready
    bool uses_python = false;                    // Stem Fission
    bool removable = false;                      // the app downloaded it
    bool setting_up = false;
    std::string status;                          // short state for the user
    std::string parts_text;                      // e.g. "2 or 4 parts"
};

struct SetupModel {
    std::vector<SetupModelEntry> models;
    // Whether setup was dismissed (defer); implies zero models downloaded.
    SetupDecision initial_choice = SetupDecision::later;
    bool completed = false;

    std::size_t offered_count() const {
        std::size_t n = 0;
        for (auto& m : models) if (m.install_offered && !m.installed) ++n;
        return n;
    }
    bool defer_transfers_zero() const { return initial_choice == SetupDecision::later; }
};

SetupModel build_setup_model(const std::vector<SetupModelEntry>& entries);

} // namespace mm

#endif // MM_APP_MODELS_H
