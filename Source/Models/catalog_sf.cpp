// catalog_sf.cpp - Stem Fission catalog entries (T063).
#include "Models/catalog_sf.h"

namespace mm {

namespace {
constexpr std::string_view kSfVersion = "ae009a93"; // weights revision
constexpr const char* kSfWeightsUrl =
    "https://huggingface.co/facebook/stem-fission/resolve/ae009a93ae9a4eeecc05568b55ce9f13056ca335/";

ModelEntry make_small() {
    ModelEntry e;
    e.id = "stem-fission-v1-small";
    e.version = std::string(kSfVersion);
    e.family = EngineFamily::stem_fission_small;
    e.format = "stem-fission-v1-pt"; // as published, read by Worker/stem_fission_worker.py
    // v1-Small = encoder + joint separator (research §6, reference inventory).
    e.files.push_back({"encoder", "stem-fission-v1-Small-encoder-da2aaa09.pt", 1612655987ULL,
                       "da2aaa09c546e89a4cb7329797e0dc8c7430befb42652e62fe184f6b71b3ceee"});
    e.files.push_back({"separator", "stem-fission-v1-Small-separator-967e9642.pt", 161745483ULL,
                       "967e9642af28005e741453542be00846cccb0dbd58bff67c0164514f60ebcef3"});
    e.total_bytes = 1774401470ULL;
    e.rate = 44100;
    e.channels = 2;
    // Small's joint output is in drums,bass,other,vocals order (worker.md).
    e.labels = {"drums", "bass", "other", "vocals"};
    e.modes = {2, 4};
    e.clearance_record = "stem-fission-ref-ae009a93";
    e.permission_note = "Meta MIT + PupuM2D MIT (see contracts/stem-fission.reference.json)";
    e.download_reference = kSfWeightsUrl;
    return e;
}

ModelEntry make_large() {
    ModelEntry e;
    e.id = "stem-fission-v1-large";
    e.version = std::string(kSfVersion);
    e.family = EngineFamily::stem_fission_large;
    e.format = "stem-fission-v1-pt"; // as published, read by Worker/stem_fission_worker.py
    // v1-Large = encoder + three individual separators (research §6).
    e.files.push_back({"encoder", "stem-fission-v1-Large-encoder-8045edcd.pt", 3358700595ULL,
                       "8045edcdb23bb2c459b9a8ffc6d4654a3938d0bc255d7e64f1b551ba56318269"});
    e.files.push_back({"vocals", "stem-fission-v1-Large-vocals-9b7b98a7.pt", 259305076ULL,
                       "9b7b98a72ad7f755ece33f4487fbeaedb1675a5706ea5548097a0d4332ce6331"});
    e.files.push_back({"drums", "stem-fission-v1-Large-drums-d6cba0a7.pt", 259293975ULL,
                       "d6cba0a7d0a549e09a0ade99a0e9678b76b4d3e05b6840b868324fe23a35fac2"});
    e.files.push_back({"bass", "stem-fission-v1-Large-bass-ebeedc44.pt", 259293690ULL,
                       "ebeedc44bbda1b64a4640c20b218326ae4bb34ce2ac99e070b604f1d72b54f5d"});
    e.total_bytes = 4136593336ULL;
    e.rate = 44100;
    e.channels = 2;
    // Large's outputs are vocals/drums/bass + residual "other" (worker.md).
    e.labels = {"vocals", "drums", "bass", "other"};
    e.modes = {2, 4};
    e.clearance_record = "stem-fission-ref-ae009a93";
    e.permission_note = "Meta MIT + PupuM2D MIT (see contracts/stem-fission.reference.json)";
    e.download_reference = kSfWeightsUrl;
    return e;
}
} // namespace

void add_stem_fission_entries(Catalog& c) {
    c.add(make_small());
    c.add(make_large());
}

} // namespace mm