// catalog.h - signed model catalog (data-model.md: Model entry).
//
// The signed application catalog defines unique id/version pairs. Each entry
// binds the fields documented in the data model: id+version, engine family,
// format, ordered files with role/digest/bytes, total bytes, rate, channel
// count, ordered source labels, modes, clearance record and download reference.
#ifndef MM_MODELS_CATALOG_H
#define MM_MODELS_CATALOG_H

#include "Protocol/messages.h" // EngineFamily

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mm {

struct CatalogFile {
    std::string role;   // e.g. "encoder", "separator", "vocals", "drums", ...
    std::string name;   // basename as shipped
    std::uint64_t bytes = 0;
    std::string sha256; // hex, lowercase, 64 chars
};

struct ModelEntry {
    std::string id;        // e.g. "balanced", "stem-fission-v1-small"
    std::string version;   // catalog-scoped revision key (release-gated)
    EngineFamily family;
    std::string format;    // engine format, e.g. "htdemucs-f32" / "stem-fission-v1"

    std::vector<CatalogFile> files;   // ordered, each with role/digest/bytes
    std::uint64_t total_bytes = 0;

    std::uint64_t rate = 44100;       // expected worker rate
    int channels = 2;                 // all stems kept stereo

    std::vector<std::string> labels;  // ordered source labels (e.g. vocals,drums,...)
    std::vector<int> modes;           // advertised modes

    // Content-rights / distribution position (constitution IV). A clearance
    // record must be present before the entry may be offered for download.
    std::string clearance_record;   // empty => NOT cleared
    std::string download_reference; // reviewed HTTPS location (may be empty)
    std::string permission_note;    // provenance / license reference
};

// The catalog is immutable once signed. Lookups are by exact id/version.
class Catalog {
public:
    Catalog() = default;

    void add(ModelEntry entry);               // rejects duplicate id+version
    const ModelEntry* find(std::string_view id, std::string_view version) const;
    const ModelEntry* find_id(std::string_view id) const; // latest cleared entry
    std::vector<std::string> ids() const;
    std::size_t size() const { return entries_.size(); }

private:
    std::vector<ModelEntry> entries_;
};

} // namespace mm

#endif // MM_MODELS_CATALOG_H