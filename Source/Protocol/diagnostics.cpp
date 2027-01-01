// diagnostics.cpp - implementation of sanitized, bounded logging.
#include "Protocol/diagnostics.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace mm {
namespace {

// Opaque-ish segments we refuse to echo even in "safe" form. Any token that
// contains these strong indicators is replaced with a fixed placeholder.
const std::unordered_set<std::string> kStrongIndicators = {
    "://",      // URLs / signed links
    "key=",     // candidate credentials / query secrets
    "token=",
    "password=",
    "secret=",
    "sig=",
    "signature=",
};

std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

} // namespace

std::string bounded_line(std::string_view raw, std::size_t max_len) {
    if (raw.size() <= max_len) return std::string(raw);
    return std::string(raw.substr(0, max_len)) + "...";
}

std::string redact(std::string_view raw) {
    // Placeholder for any segment we will not reproduce.
    constexpr std::string_view kPlaceholder = "<redacted>";

    // First pass: blank out any word that contains a strong indicator.
    std::string out;
    out.reserve(raw.size());
    std::size_t i = 0;
    while (i < raw.size()) {
        // Consume one whitespace-delimited token.
        std::size_t start = i;
        while (i < raw.size() && !std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
        std::string_view tok = raw.substr(start, i - start);
        std::string low = to_lower(tok);
        bool sensitive = false;
        for (const auto& ind : kStrongIndicators)
            if (low.find(ind) != std::string::npos) { sensitive = true; break; }
        if (sensitive) {
            out.append(kPlaceholder);
        } else {
            out.append(tok);
        }
        // Preserve the single whitespace separator.
        if (i < raw.size()) { out.push_back(raw[i]); ++i; }
    }

    // Second pass: hard redaction of common credential spellings regardless of
    // surrounding tokens (defense in depth), and truncation.
    std::string lowered = to_lower(out);
    for (std::string_view needle : {"authorization:", " x-amz-signature:"}) {
        std::size_t pos;
        while ((pos = lowered.find(needle)) != std::string::npos) {
            // Redact to end of line/next space.
            std::size_t end = out.find(' ', pos);
            if (end == std::string::npos) end = out.size();
            out.replace(pos, end - pos, kPlaceholder);
            lowered = to_lower(out);
        }
    }
    return bounded_line(out);
}

} // namespace mm