// catalog.cpp - in-memory signed catalog (T011).
#include "Models/catalog.h"

#include <algorithm>
#include <stdexcept>

namespace mm {

void Catalog::add(ModelEntry entry) {
    for (const auto& e : entries_)
        if (e.id == entry.id && e.version == entry.version)
            throw std::invalid_argument("duplicate catalog id/version pair");
    entries_.push_back(std::move(entry));
}

const ModelEntry* Catalog::find(std::string_view id, std::string_view version) const {
    for (const auto& e : entries_)
        if (e.id == id && e.version == version) return &e;
    return nullptr;
}

const ModelEntry* Catalog::find_id(std::string_view id) const {
    // Return the last (highest) cleared version for the id, else nothing.
    const ModelEntry* best = nullptr;
    for (const auto& e : entries_)
        if (e.id == id && !e.clearance_record.empty()) best = &e; // last wins
    return best;
}

std::vector<std::string> Catalog::ids() const {
    std::vector<std::string> out;
    for (const auto& e : entries_) out.push_back(e.id);
    return out;
}

} // namespace mm