// export.h - Export entity (data-model.md: Export).
//
// id, set id, a raw label subset OR a mix snapshot (exactly one output kind),
// destination parent + new folder name, format, resolved rate, depth, frame
// count and state. No partial successes or replacements.
#ifndef MM_EXPORT_EXPORT_H
#define MM_EXPORT_EXPORT_H

#include "Protocol/frames.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mm {

enum class ExportFormat { wav, flac };
enum class ExportDepth  { bit16, bit24, bit32_float };
enum class OutputKind   { raw, mix };
enum class ExportState  { ready, staging, verifying, committing, published };

struct Export {
    std::string id;
    std::string set_id;

    OutputKind kind = OutputKind::raw;
    std::vector<std::string> raw_labels;    // nonempty unique subset for raw
    // mix: entire mixer snapshot (no per-label selection)

    std::string destination_parent;
    std::string new_folder_name;

    ExportFormat format = ExportFormat::wav;
    std::optional<FrameRate> resolved_rate; // Match Source => std::nullopt
    ExportDepth depth = ExportDepth::bit24;
    FrameCount frame_count = 0;
    ExportState state = ExportState::ready;
};
} // namespace mm

#endif // MM_EXPORT_EXPORT_H