// model_select.cpp - selection & mode compatibility (T058).
#include "Models/model_select.h"

#include <algorithm>

namespace mm {

std::vector<ModeChoice> advertised_choices(const ModelEntry& e) {
    std::vector<ModeChoice> out;
    for (int m : e.modes) {
        ModeChoice c;
        c.mode = m;
        c.parts = parts_for_mode(e, m);
        c.supported = m == 2 || m == e.labels.size(); // two-part or full set
        c.reason = c.supported ? "" : "unadvertised part count";
        out.push_back(std::move(c));
    }
    return out;
}

bool mode_is_advertised(const ModelEntry& e, int mode) {
    return std::find(e.modes.begin(), e.modes.end(), mode) != e.modes.end();
}

std::vector<std::string> parts_for_mode(const ModelEntry& e, int mode) {
    // Canonical label order from the catalog record.
    if (mode == static_cast<int>(e.labels.size()))
        return e.labels;

    // Two-part mode: vocals + accompaniment.
    if (mode == 2) {
        std::vector<std::string> out;
        // If the model lists vocals anywhere, put vocals first, else source order.
        auto v = std::find(e.labels.begin(), e.labels.end(), "vocals");
        if (v != e.labels.end()) out.push_back("vocals");
        out.push_back("accompaniment");
        return out;
    }
    return {}; // unsupported
}

} // namespace mm