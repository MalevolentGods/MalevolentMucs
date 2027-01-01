# Balanced (HTDemucs 4-source) model artifact manifest

Origin, identity and integrity record per constitution IV. This file is tracked;
the 81 MiB weights binary under `models/` is git-ignored.

## Artifact

| Field | Value |
|-------|-------|
| Role | Balanced 4-source separator (default first-run model, FR-004) |
| Catalog id | `balanced` |
| File | `models/balanced/demucs.ggml` |
| Byte count | 83,994,361 |
| SHA-256 | `72b17c42d308982ddb5069bc3bf48b81a5aac4cb6516e4366c0fa7cef6df0064` |
| Format | ggml (Demucs 4-source, f16); magic `4cmd`, 533 tensors / 80.08 MB |
| Engine | demucs.cpp inference sources @ `4edae49` (MIT code) |

## Provenance

The `.ggml` file is the pre-converted HTDemucs 4-source weights published by the
demucs.cpp author (Retrobear) at:
`https://huggingface.co/datasets/Retrobear/demucs.cpp/tree/main/ggml-model-htdemucs-4s-f16.bin`
That repository declares the ggml artifact `license: mit` and records the weight
origin as Meta's Demucs `hybrid_transformer` files:
`https://dl.fbaipublicfiles.com/demucs/hybrid_transformer/955717e8-8726e21a.th` (et al.)

## Verification status

- [x] Downloaded (size matches catalog byte count exactly).
- [x] SHA-256 matches the trusted manifest above.
- [x] `load_demucs_model` loads it: 533 tensors, 80.08 MB, `is_4sources=1`.
- [ ] Upstream *weight* redistribution rights for the original Meta `.th` files
      are recorded/documented (see below).

## Distributions rights (constitution IV)

MIT code is distinct from weight rights. The ggml conversion artifact is declared
MIT by its converter, but the underlying Meta Demucs weight rights are not
independently confirmed by us. The app does not bundle or host the weights. It can
download them from the address above after the user has seen that the terms are
unclear. **A public release with that download remains BLOCKED** until the rights are
documented. All four Demucs models and their terms: `demucs_manifest.md`.