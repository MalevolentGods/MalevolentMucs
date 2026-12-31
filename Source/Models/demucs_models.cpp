// demucs_models.cpp - see demucs_models.h.
#include "Models/demucs_models.h"

namespace mm {

namespace {
constexpr const char* kSource =
    "https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/8f58ac0491bbea657275bcd3e38af1ab3a27bfc9/";
}

const std::vector<DemucsModel>& demucs_models() {
    static const std::vector<DemucsModel> models = {
        {EngineFamily::balanced, "balanced", "Balanced",
         "Good quality for most songs",
         {{"demucs.ggml", "ggml-model-htdemucs-4s-f16.bin", 83994361,
           "72b17c42d308982ddb5069bc3bf48b81a5aac4cb6516e4366c0fa7cef6df0064"}},
         {"drums", "bass", "other", "vocals"}},
        {EngineFamily::demucs_fast, "demucs-fast", "Fast",
         "An older, lighter model",
         {{"demucs.ggml", "ggml-model-hdemucs_mmi-v3-f16.bin", 167294211,
           "f72a3b8ecce3aa50da9e062a91c46367e15b5f5a71d070874217c5e4cb6b35a4"}},
         {"drums", "bass", "other", "vocals"}},
        {EngineFamily::demucs_high_quality, "demucs-high-quality", "High quality",
         "Four specialist models, one for each part",
         {{"drums.ggml", "ggml-model-htdemucs_ft_drums-4s-f16.bin", 83994361,
           "cda268755cc80deb5f4616a99f9d09f26bc5ce3882aa35e0bc504708a12604bb"},
          {"bass.ggml", "ggml-model-htdemucs_ft_bass-4s-f16.bin", 83994361,
           "e6ded215aa15fb4eff7a37f3a51fd596ee17c94ae0ddb7ef3f2f6ecf8b86cdb5"},
          {"other.ggml", "ggml-model-htdemucs_ft_other-4s-f16.bin", 83994361,
           "cbc315571584d512e7853c9d40a499182393a7f4155cb8723a9040a685c2435b"},
          {"vocals.ggml", "ggml-model-htdemucs_ft_vocals-4s-f16.bin", 83994361,
           "19186500a45a551a034d96e9500415ebe73c8bd570bf55337ddc8cc8f53a9120"}},
         {"drums", "bass", "other", "vocals"}},
        {EngineFamily::demucs_extended, "demucs-extended", "Extended",
         "Adds guitar and piano as separate parts",
         {{"demucs.ggml", "ggml-model-htdemucs-6s-f16.bin", 54855129,
           "09704f4ceae204e56e77d5eefd6ac71d7275be81fd507e6913371d59abcee856"}},
         {"drums", "bass", "other", "vocals", "guitar", "piano"}},
    };
    return models;
}

std::uint64_t DemucsModel::bytes() const {
    std::uint64_t n = 0;
    for (const auto& f : files) n += f.bytes;
    return n;
}

const DemucsModel* find_demucs_model(const std::string& key) {
    for (const auto& m : demucs_models()) if (key == m.key) return &m;
    return nullptr;
}

const DemucsModel* find_demucs_model(EngineFamily family) {
    for (const auto& m : demucs_models()) if (family == m.family) return &m;
    return nullptr;
}

std::string demucs_file_url(const DemucsFile& file) { return std::string(kSource) + file.remote; }

} // namespace mm
