// review_view.h - review screen (T028; spec FR-003, contracts/desktop.md).
//
// Before separation the app MUST display: source name, decoded duration, limit
// setting, selected model, expected parts, and an editable export destination;
// starting requires explicit user action. This header defines a non-UI
// ReviewModel (testable independently) and a JUCE ReviewView component that
// renders it and reports a Start tap.
#ifndef MM_APP_REVIEW_VIEW_H
#define MM_APP_REVIEW_VIEW_H

#include "Protocol/frames.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm {

// Non-UI review model (FR-003). Independent of the widget so it is unit-testable.
struct ReviewModel {
    std::string source_name;
    std::uint64_t decoded_frames = 0;
    std::uint64_t sample_rate = 0;
    bool unlimited = false;            // duration limit setting (default 120 min)
    std::string model_key;             // e.g. "balanced"
    int mode = 4;                      // expected parts mode
    std::vector<std::string> expected_parts; // labels (vocals,drums,bass,other...)
    std::string destination;           // editable export destination parent
    std::string default_destination;   // proposed default

    // Human-friendly duration (mm:ss or h:mm:ss).
    std::string duration_text() const;

    // Part count derived from mode (a display helper; real parts come from the
    // catalog, this is for the review row).
    int part_count() const { return static_cast<int>(expected_parts.size()); }

    bool valid_for_start() const {
        return decoded_frames > 0 && sample_rate > 0 && !model_key.empty()
            && part_count() > 0;
    }
};

// JUCE component rendering a ReviewModel with an editable destination and a
// Start button. on_start is invoked only when the user explicitly triggers it
// AND the model is valid (FR-003 "Starting requires user action").
class ReviewView final : public juce::Component {
public:
    ReviewView();

    void set_model(const ReviewModel& m);

    // Fired on explicit Start. The callback must decide validity; the view
    // itself disables Start when the model cannot start.
    void on_start(std::function<void()> cb) { on_start_ = std::move(cb); }
    std::string destination_text() const; // current (editable) destination

    void resized() override;

private:
    ReviewModel model_;
    std::function<void()> on_start_;

    juce::Label sourceLabel_;
    juce::Label durationLabel_;
    juce::Label limitLabel_;
    juce::Label modelLabel_;
    juce::Label partsLabel_;
    juce::Label destCaption_;
    juce::TextEditor destEditor_;
    juce::TextButton startButton_;

    void refresh(bool validityHint);
};

} // namespace mm

#endif // MM_APP_REVIEW_VIEW_H