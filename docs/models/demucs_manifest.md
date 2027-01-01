# Demucs model manifest

Origin, identity and rights of the four Demucs models (constitution IV). The app reads the
same facts from `Source/Models/demucs_models.cpp`. No weights are in this repository.

## Files

Source: `https://huggingface.co/datasets/Retrobear/demucs.cpp`, revision
`8f58ac0491bbea657275bcd3e38af1ab3a27bfc9`. The files are 16-bit conversions of Meta's
weights by the author of demucs.cpp. Nothing is hosted by this project.

| Model | Source file | Bytes | SHA-256 |
|-------|-------------|------:|---------|
| Balanced | ggml-model-htdemucs-4s-f16.bin | 83,994,361 | `72b17c42d308982ddb5069bc3bf48b81a5aac4cb6516e4366c0fa7cef6df0064` |
| Fast | ggml-model-hdemucs_mmi-v3-f16.bin | 167,294,211 | `f72a3b8ecce3aa50da9e062a91c46367e15b5f5a71d070874217c5e4cb6b35a4` |
| High quality | ggml-model-htdemucs_ft_drums-4s-f16.bin | 83,994,361 | `cda268755cc80deb5f4616a99f9d09f26bc5ce3882aa35e0bc504708a12604bb` |
| High quality | ggml-model-htdemucs_ft_bass-4s-f16.bin | 83,994,361 | `e6ded215aa15fb4eff7a37f3a51fd596ee17c94ae0ddb7ef3f2f6ecf8b86cdb5` |
| High quality | ggml-model-htdemucs_ft_other-4s-f16.bin | 83,994,361 | `cbc315571584d512e7853c9d40a499182393a7f4155cb8723a9040a685c2435b` |
| High quality | ggml-model-htdemucs_ft_vocals-4s-f16.bin | 83,994,361 | `19186500a45a551a034d96e9500415ebe73c8bd570bf55337ddc8cc8f53a9120` |
| Extended | ggml-model-htdemucs-6s-f16.bin | 54,855,129 | `09704f4ceae204e56e77d5eefd6ac71d7275be81fd507e6913371d59abcee856` |

## Rights

- The converter labels the files MIT. The Demucs code is MIT.
- The Demucs maintainer (github.com/adefossez/demucs, License) says that the licence of the
  weights is unclear, because part of the training music (MusDB) is for research only.
- The maintainer says that the six-source model (Extended) was trained on Meta's own data only,
  and is probably CC BY-NC.
- The app shows this before each download. **A public release that offers these downloads
  stays blocked** until permission is documented (`Packaging/NOTICES.md`).
