// verify.h - model artifact verification (T013; contracts/acquisition.md).
//
// Verifies per-role length + SHA-256 digest against the catalog record, checks
// format/metadata, and (in the real path) loads the model offline in an isolated
// process before publishing an immutable version directory. This module provides
// the digest helper used by the install flow.
#ifndef MM_MODELS_VERIFY_H
#define MM_MODELS_VERIFY_H

#include "Models/catalog.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace mm {

struct VerifyResult {
    bool ok = false;
    std::string sha256;     // computed hex digest (lowercase)
    std::uint64_t bytes = 0;
    std::string message;    // human reason when !ok
};

// Compute lowercase hex SHA-256 and size of a file. keep_going, if given, is
// polled and may stop it early.
VerifyResult sha256_of_file(const std::filesystem::path& path,
                            const std::function<bool()>& keep_going = {});

// True iff the file matches its catalog record (role bytes + digest), i.e. the
// artifact is whole and authentic per the signed manifest.
bool matches_catalog(const CatalogFile& expected, const std::filesystem::path& actual);

} // namespace mm

#endif // MM_MODELS_VERIFY_H