// demucs_models.h - the Demucs models the app can download and run.
//
// The single list behind the catalog, the downloader and the worker: which
// files a model needs, where they come from, and which parts the network
// produces, in the order it produces them.
#ifndef MM_MODELS_DEMUCS_MODELS_H
#define MM_MODELS_DEMUCS_MODELS_H

#include "Protocol/messages.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mm {

struct DemucsFile {
    const char* name;      // file name in the model's folder
    const char* remote;    // file name at the source
    std::uint64_t bytes;
    const char* sha256;
};

struct DemucsModel {
    EngineFamily family;
    const char* key;       // catalog and protocol key; also the folder name
    const char* name;      // shown to the user
    const char* summary;   // one line on what it is good for
    std::vector<DemucsFile> files;
    // Network output order. With one file per part, file i is the specialist
    // for part i, and only that part of its output is used.
    std::vector<const char*> parts;

    bool specialists() const { return files.size() > 1; }
    std::uint64_t bytes() const;
};

const std::vector<DemucsModel>& demucs_models();
const DemucsModel* find_demucs_model(const std::string& key);
const DemucsModel* find_demucs_model(EngineFamily family);

// Where the files come from, pinned to one revision. A file's address is this
// followed by its `remote` name.
const char* demucs_source();

} // namespace mm

#endif // MM_MODELS_DEMUCS_MODELS_H
