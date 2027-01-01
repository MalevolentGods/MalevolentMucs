// models.cpp - non-UI state shown by the desktop screens.
#include "App/models.h"

#include "Protocol/frames.h"

#include <cctype>
#include <cstdio>

namespace mm {

std::string duration_text(std::uint64_t frames, std::uint64_t rate) {
    if (rate == 0 || frames == 0) return "--";
    const unsigned long long t = frames / rate, h = t / 3600, m = (t % 3600) / 60, s = t % 60;
    char buf[48];
    if (h > 0) std::snprintf(buf, sizeof buf, "%llu:%02llu:%02llu", h, m, s);
    else       std::snprintf(buf, sizeof buf, "%llu:%02llu", m, s);
    return buf;
}

std::string rate_text(std::uint64_t rate) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g kHz", static_cast<double>(rate) / 1000.0);
    return buf;
}

std::string size_text(std::uint64_t bytes) {
    char buf[32];
    const double mb = static_cast<double>(bytes) / 1e6;
    if (mb >= 1000.0) std::snprintf(buf, sizeof buf, "%.1f GB", mb / 1000.0);
    else              std::snprintf(buf, sizeof buf, "%.0f MB", mb);
    return buf;
}

std::string version_text(const std::string& model_id, const std::string& version) {
    if (model_id.find("-v1-") != std::string::npos) return "v1"; // `version` is the revision of the weights
    return version.rfind(model_id + "-", 0) == 0 ? version.substr(model_id.size() + 1) : version;
}

std::string part_title(const std::string& label) {
    std::string s = label;
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

bool ReviewModel::over_default_limit() const {
    return sample_rate > 0 && exceeds_default_limit(decoded_frames, sample_rate);
}

SetupModel build_setup_model(const std::vector<SetupModelEntry>& entries) {
    SetupModel m;
    m.models = entries;
    return m;
}

} // namespace mm
