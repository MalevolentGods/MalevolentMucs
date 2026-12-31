// review_view.cpp - review screen (T028; FR-003, desktop.md).
#include "review_view.h"

#include <sstream>

namespace mm {

std::string ReviewModel::duration_text() const {
    if (sample_rate == 0 || decoded_frames == 0) return "--";
    std::uint64_t seconds = decoded_frames / sample_rate;
    std::uint64_t h = seconds / 3600, m = (seconds % 3600) / 60, s = seconds % 60;
    std::ostringstream o;
    if (h > 0) o << h << ":" << (m < 10 ? "0" : "") << m << ":" << (s < 10 ? "0" : "") << s;
    else       o << m << ":" << (s < 10 ? "0" : "") << s;
    return o.str();
}

ReviewView::ReviewView() {
    addAndMakeVisible(sourceLabel_);
    addAndMakeVisible(durationLabel_);
    addAndMakeVisible(limitLabel_);
    addAndMakeVisible(modelLabel_);
    addAndMakeVisible(partsLabel_);
    addAndMakeVisible(destCaption_);
    addAndMakeVisible(destEditor_);
    addAndMakeVisible(startButton_);
    startButton_.setButtonText("Start");
    startButton_.onClick = [this] {
        model_.destination = destination_text();
        if (on_start_ && model_.valid_for_start()) on_start_();
    };
    destEditor_.setTextToShowWhenEmpty("export destination", juce::Colours::grey);
}

void ReviewView::refresh(bool) {
    sourceLabel_.setText("Source: " + model_.source_name, juce::dontSendNotification);
    durationLabel_.setText("Duration: " + model_.duration_text(), juce::dontSendNotification);
    limitLabel_.setText(model_.unlimited ? "Limit: Unlimited" : "Limit: 120 min",
                        juce::dontSendNotification);
    modelLabel_.setText(juce::String("Model: ") + model_.model_key + " (" +
                        juce::String(model_.mode) + " part)", juce::dontSendNotification);
    std::string parts;
    for (auto& p : model_.expected_parts) { if (!parts.empty()) parts += ", "; parts += p; }
    partsLabel_.setText("Parts: " + parts, juce::dontSendNotification);
    destEditor_.setText(model_.destination.empty() ? model_.default_destination
                                                   : model_.destination,
                        juce::dontSendNotification);
    startButton_.setEnabled(model_.valid_for_start());
}

void ReviewView::set_model(const ReviewModel& m) { model_ = m; refresh(true); }

std::string ReviewView::destination_text() const {
    return destEditor_.getText().toStdString();
}

void ReviewView::resized() {
    auto r = getLocalBounds().reduced(12);
    int y = r.getY();
    auto row = [&](int h) { auto rr = juce::Rectangle<int>(r.getX(), y, r.getWidth(), h); y += h + 6; return rr; };
    sourceLabel_.setBounds(row(22));
    durationLabel_.setBounds(row(22));
    limitLabel_.setBounds(row(22));
    modelLabel_.setBounds(row(22));
    partsLabel_.setBounds(row(22));
    destCaption_.setBounds(row(18));
    destEditor_.setBounds(row(24));
    startButton_.setBounds(row(28));
}

} // namespace mm