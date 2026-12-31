// setup_view.cpp - first-run setup view (T056; FR-006).
#include "setup_view.h"

#include <sstream>

namespace mm {

SetupModel build_setup_model(const std::vector<SetupModelEntry>& entries) {
    SetupModel m;
    m.models = entries;
    return m;
}

SetupView::SetupView() {
    addAndMakeVisible(title_);
    addAndMakeVisible(modelCaption_);
    addAndMakeVisible(modelList_);
    addAndMakeVisible(installButton_);
    addAndMakeVisible(laterButton_);

    title_.setText("First-run setup", juce::dontSendNotification);
    modelCaption_.setText("Choose a model to install (never starts automatically):",
                          juce::dontSendNotification);
    installButton_.setButtonText("Install");
    laterButton_.setButtonText("Later");
    installButton_.onClick = [this] {
        if (on_install_ && !model_.models.empty())
            on_install_(model_.models.front().model_id);
    };
    laterButton_.onClick = [this] { if (on_later_) on_later_(); };
}

void SetupView::set_model(const SetupModel& m) { model_ = m; refresh(); }

void SetupView::refresh() {
    std::ostringstream o;
    for (auto& m : model_.models) {
        if (!o.str().empty()) o << "\n";
        o << "- " << m.model_id << " (v" << m.version << ")";
        if (m.download_bytes.has_value()) {
            std::uint64_t mb = m.download_bytes.value() / (1024ULL * 1024ULL);
            o << " [" << mb << " MB]";
        }
        if (!m.parts_text.empty()) o << " parts: " << m.parts_text;
        o << " \u2014 " << m.status;
    }
    modelList_.setText(juce::String(o.str()), juce::dontSendNotification);
    modelList_.setJustificationType(juce::Justification::topLeft);
    // Install only when there is an offered, not-yet-installed model.
    bool can_install = model_.offered_count() > 0;
    installButton_.setEnabled(can_install);
    laterButton_.setEnabled(true);
}

void SetupView::resized() {
    auto r = getLocalBounds().reduced(12);
    int y = r.getY();
    auto row = [&](int h) { auto rr = juce::Rectangle<int>(r.getX(), y, r.getWidth(), h); y += h + 6; return rr; };
    title_.setBounds(row(24));
    modelCaption_.setBounds(row(22));
    modelList_.setBounds(row(model_.models.empty() ? 40 : static_cast<int>(model_.models.size()) * 40));
    installButton_.setBounds(row(26));
    laterButton_.setBounds(row(26));
}

} // namespace mm