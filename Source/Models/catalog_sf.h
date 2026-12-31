// catalog_sf.h - Stem Fission catalog entries (T063; research.md §6).
#ifndef MM_MODELS_CATALOG_SF_H
#define MM_MODELS_CATALOG_SF_H

#include "Models/catalog.h"

namespace mm {

// Adds the two converted Stem Fission song-model catalog entries to `c`, with
// per-role digests/bytes, modes 2/4, 44.1 kHz rate, both MIT notices, and a
// clearance/provenance record. Data matches contracts/stem-fission.reference.json;
// these are artifact metadata (not yet downloaded).
//
// Because entry add() keeps unique id+version, this is idempotent only if the
// same id/version is added once; callers pass a fresh Catalog.
void add_stem_fission_entries(Catalog& c);

} // namespace mm

#endif // MM_MODELS_CATALOG_SF_H