# Notices & Component Rights

Status: **REVIEWED** (2026-12-30) — see `cmake/deps/lock.json` for pinned provenance
and `specs/001-separate-audio-stems/contracts/acquisition.md` for the YouTube tools.

This file is the distribution release gate (constitution IV). Each component and
model records origin, version, permitted use, redistribution terms, and required
notices, and must be verified against the signed catalog before activation
(spec FR-015). Unresolved permission blocks the affected distribution channel.

## Licence of the app

Malevolent Mucs is open source under the **GNU AGPL, version 3** (`LICENSE`, SPDX
`AGPL-3.0-only`). Jaysen left the choice of licence open on 2027-01-01, "MIT or other
license, whichever is appropriate". JUCE's free licence is AGPLv3, so an app that contains
JUCE has to be distributed under it; MIT for the whole app would need a commercial JUCE
licence. The other bundled parts allow this: FFmpeg (LGPL-2.1-or-later, separate library
files), Eigen (MPL-2.0 and BSD), SheenBidi (Apache-2.0), and the MIT, BSD and zlib-style
parts. The fonts keep their own licence, OFL-1.1. Models are not part of the app and keep
their own terms; see below.

## Components

All code components below are vendored/dynamic-linked in the shipped app.

| Component | Version | Origin | License / Terms | Required notice / obligation |
|-----------|---------|--------|-----------------|------------------------------|
| Eigen | dd8c71e62 (pin for demucs.cpp) | gitlab.com/libeigen/eigen | MPL-2.0 (module) / MIT subset (MPL2 + MINPACK/BSD files vendored) | Retain MPL-2.0 header in redistributed files; `COPYING*` kept in `cmake/deps/eigen/`. |
| demucs.cpp | 4edae49 | github.com/sevagh/demucs.cpp | MIT (Code) — copyright (c) 2023 Sevag H | Redistribute the MIT notice text; code-only (weights separate). |
| FFmpeg | 7.1 (built) | ffmpeg.org | **LGPL-2.1-or-later** (our build: GPL/nonfree disabled, network protocols off) — **dynamic-link only, NOT static** | Dynamic-link the libs (done via dylib/so/dll); `COPYING.LGPLv2.1`/`COPYING.LGPLv3` in `cmake/deps/ffmpeg/` and `cmake/deps/ffmpeg-macos/`; the licence is in the About screen and in `Licences.txt` of each package; no GPL components linked. |
| JUCE | 8.0.3 (git tag) | juce-framework/JUCE | **AGPL-3.0** (selected, maintainer-approved 2026-12-30); commercial EULA documented as alternative | Distribute the complete corresponding source to recipients; include the AGPL notice in the app About; not GPL/MIT. |
| Dela Gothic One (font) | google/fonts d50d12f1 | github.com/google/fonts (ofl/delagothicone) | **OFL-1.1**, no Reserved Font Name | Embedded unmodified in the app with its licence, `Source/App/assets/fonts/DelaGothicOne-OFL.txt`. Not to be sold by itself. |
| Familjen Grotesk (font) | google/fonts d50d12f1 | github.com/google/fonts (ofl/familjengrotesk) | **OFL-1.1**, no Reserved Font Name | Embedded with its licence, `Source/App/assets/fonts/FamiljenGrotesk-OFL.txt`. **Modified**: static 400, 600 and 700 weights instanced from the variable font with fontTools 4.60.1. Not to be sold by itself. |
| libcurl (system) | 8.7.1 | Apple SDK (curl) | **curl license** (permissive, MIT-style + special redistribution clause); underlying OpenSSL/other vary by OS | Include the curl COPYING notice if redistributed; used to download the YouTube tools from GitHub. |
| Stem Fission runtime (optional) | uv 0.11.32, CPython 3.12.13, PyTorch 2.16.0, torchaudio 2.11.1, stem-fission 68b464ec | GitHub, PyPI | uv MIT/Apache-2.0, Python PSF, PyTorch BSD-3-Clause, stem-fission MIT | Not bundled. Downloaded by the user's choice; each package keeps its licence in the installed folder. |
| GPU support for Demucs (optional, Windows) | uv and CPython as above; PyTorch 2.16.0 (+cu132 or +xpu) or AMD's 2.9.1+rocm7.2.1; ROCm SDK 7.2.1; demucs 4.1.0 and its helpers; on AMD also torchaudio 2.9.1+rocm7.2.1 and stem-fission | GitHub, PyPI, download.pytorch.org, repo.radeon.com | PyTorch BSD-3-Clause, demucs MIT; NVIDIA, Intel and AMD runtime libraries have their vendors' own terms (review before release) | Not bundled. Downloaded by the user's choice; each package keeps its licence in the installed folder. |
| (BLAS) Accelerate (macOS) | OS-provided | Apple | System framework; no separate bundling | None beyond OS terms. |

Build notes: FFmpeg is built LGPL-only and network-disabled; models and
user media are never bundled. OpenBLAS is used only when `find_package(BLAS)`
resolves on non-macOS targets; a notice for it (BSD-3-Clause) is added if it is
linked in a release.

## Tools downloaded by the user

Not bundled or redistributed: the app downloads them from their publishers after the
user agrees, and runs them as separate programs. Versions follow the latest release.

| Tool | Origin | License / Terms |
|------|--------|-----------------|
| yt-dlp | github.com/yt-dlp/yt-dlp releases | Code: Unlicense. The standalone builds contain components under other licenses, listed in upstream's `THIRD_PARTY_LICENSES.txt`. Review those before ever bundling it. |
| Deno | github.com/denoland/deno releases | MIT |

## Models

Model weights are **downloaded separately and are NOT included in this repo**.
Maintainer decision (2026-12-29): **approved to pursue** distribution of Balanced
(HTDemucs) and Stem Fission v1-Small/Large. An artifact is ACTIVATED only after
its upstream permission and integrity are documented (constitution IV), and only
verified-against-manifest files become active (FR-015).

| Model | Version | Origin | Right status / obligation |
|-------|---------|--------|--------------------------|
| balanced (htdemucs), demucs-fast (hdemucs_mmi), demucs-high-quality (htdemucs_ft) | 8f58ac04 | Meta Demucs (dl.fbaipublicfiles.com) via Retrobear/demucs.cpp ggml | **UNCERTAIN** — MIT code ≠ weight rights (research §2). The maintainer calls the weights' licence unclear, because part of the training music (MusDB) is for research only. Not bundled or hosted by us. The user can download them from Hugging Face in the app after a notice; size and SHA-256 are checked. Jaysen accepted this for a free release on 2027-01-01; see below. |
| demucs-extended (htdemucs_6s) | 8f58ac04 | As above | **UNCERTAIN, probably non-commercial** — trained on Meta's own data; the maintainer expects CC BY-NC. Otherwise as above. |
| stem-fission-v1-small | ae009a93 | Meta stem-fission (MIT) + PupuM2D encoder (MIT) | Not bundled. The user downloads the original files from Hugging Face in the app; size and SHA-256 are checked. |
| stem-fission-v1-large | ae009a93 | Meta stem-fission (MIT) + PupuM2D encoder (MIT) | As above. |

## Integrity verification (before activation)

- [x] Balanced local `.ggml` downloaded + size/SHA-256 checked + `load_demucs_model` loads (533 tensors, 4-source).
- [x] Catalog entries for SF v1-Small/Large carry per-role digests from `stem-fission.reference.json`.
- [x] Stem Fission weights are verified against the catalog when a user sets the model up.
- [x] Every Demucs file is verified against `Source/Models/demucs_models.cpp` when a user downloads it.
- [x] demucs weight rights: still UNCERTAIN, accepted for a free release with conditions (see below).
- [x] Component provenance/licenses recorded above.

## Open distribution gates (do not ship until resolved)

- **JUCE AGPL-3.0**: source-release obligation is accepted for this open-source
  project. The About screen and `Licences.txt` carry the AGPL text and every other
  licence (`Packaging/licences/licences.cmake`). The About screen links to the source
  code, https://github.com/MalevolentGods/MalevolentMucs (`MM_SOURCE_URL`).
- **demucs weight rights**: **settled for a free release** by Jaysen on 2027-01-01. The
  rights stay uncertain (research §2), so this lowers the risk and does not remove it.
  Conditions: the app is free and open source ("I will never charge for this app"); the
  four models stay optional downloads from Hugging Face, outside this repository and the
  packages; the app shows the licence warning before each download. Charging for the app
  would need permission or legal advice first (constitution IV).
- **packaging/signing + win-x64 (Zeus) acceptance**: T068 gate not yet run.
  Version tags make the packages (docs/releasing.md): a disk image with an ad hoc signature
  for macOS, and an unsigned installer and zip for Windows. Signing with a
  Developer ID and notarization need a paid Apple account.
