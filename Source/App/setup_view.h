// setup_view.h - first-run setup view (T056; spec FR-006, contracts/desktop.md
// Setup and import).
//
// Non-UI SRP: a SetupModel that lists offered models with name, version,
// download size, available parts, installation state and an Install-or-Later
// decision — mirroring the catalog / availability core. It never performs a
// network transfer; downloads start only on explicit user request, and deferral
// transfers zero models (FR-006). The JUCE SetupView renders it.
#ifndef MM_APP_SETUP_VIEW_H
#define MM_APP_SETUP_VIEW_H

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace mm {

enum class SetupDecision { install, later };

// One offered model in the setup list (from an AvailabilityView).
struct SetupModelEntry {
    std::string model_id;
    std::string version;
    std::optional<std::uint64_t> download_bytes; // shown *if offered*
    std::vector<int> modes;                      // advertised part counts
    bool install_offered = false;                // has a trusted, offered download
    bool installed = false;                      // active & offline-ready
    std::string status;                          // "installed"/"available"/"unavailable"+reason
    std::string parts_text;                      // human summary, e.g. "2, 4"
};

// The setup screen's model. Build it from catalog availability data.
struct SetupModel {
    std::vector<SetupModelEntry> models;
    // Whether setup was dismissed (defer) — implies zero models downloaded.
    SetupDecision initial_choice = SetupDecision::later;
    bool completed = false;

    std::size_t offered_count() const {
        std::size_t n = 0;
        for (auto& m : models) if (m.install_offered && !m.installed) ++n;
        return n;
    }
    // Deferral transfers zero models: nothing launched, nothing downloaded.
    bool defer_transfers_zero() const { return initial_choice == SetupDecision::later; }
};

// Build the setup list from an app-supplied per-model callback.
// The caller provides catalog availability; this helper stays network-free.
SetupModel build_setup_model(const std::vector<SetupModelEntry>& entries);

// JUCE component rendering the setup view with Install / Later. Reports the
// chosen model via on_install and the deferral via on_later.
class SetupView final : public juce::Component {
public:
    SetupView();

    void set_model(const SetupModel& m);
    void on_install(std::function<void(const std::string& model_id)> cb) { on_install_ = std::move(cb); }
    void on_later(std::function<void()> cb) { on_later_ = std::move(cb); }

    void resized() override;

private:
    SetupModel model_;
    std::function<void(const std::string&)> on_install_;
    std::function<void()> on_later_;

    juce::Label title_;
    juce::Label modelCaption_;
    juce::Label modelList_;
    juce::TextButton installButton_;
    juce::TextButton laterButton_;

    void refresh();
};

} // namespace mm

#endif // MM_APP_SETUP_VIEW_H