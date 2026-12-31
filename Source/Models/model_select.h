// model_select.h - selection & mode compatibility (T058; spec FR-004/FR-005).
//
// Available part counts come from the selected model's catalog record, not a
// fixed list. Balanced defaults to four-part; two-part yields vocals + the
// combined accompaniment. Any part count the model does not advertise is
// disabled with an explanation.
#ifndef MM_MODELS_MODEL_SELECT_H
#define MM_MODELS_MODEL_SELECT_H

#include "Models/catalog.h"

#include <optional>
#include <string>
#include <vector>

namespace mm {

struct ModeChoice {
    int mode = 4;
    std::vector<std::string> parts; // ordered outputs for this mode
    bool supported = true;
    std::string reason;             // explanation when !supported
};

// Derived from a model entry's advertised modes and labels.
std::vector<ModeChoice> advertised_choices(const ModelEntry& e);

// Validate a requested mode against the model's advertised set. A mode the
// model does not advertise is rejected even if it is globally plausible.
bool mode_is_advertised(const ModelEntry& e, int mode);

// The actual output parts for a chosen mode, including two-part folding:
//   vocals + accompaniment where accompaniment = drums+bass+other
std::vector<std::string> parts_for_mode(const ModelEntry& e, int mode);

} // namespace mm

#endif // MM_MODELS_MODEL_SELECT_H