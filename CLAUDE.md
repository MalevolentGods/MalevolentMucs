# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Malevolent Mucs is a desktop app (C++20, JUCE 8, CMake) that splits recordings into stems with Demucs or Stem Fission. It targets macOS 14+ on Apple silicon and Windows 11 x64.

## Commands

On macOS (Xcode, CMake 3.27+):

```sh
python3 build_support/release.py test   # fresh clone: fetch the dependencies, configure, build, run the quick tests
cmake --preset mac-arm64
cmake --build --preset mac-arm64 -j 8
ctest --preset mac-arm64                # only tests labelled "offline"
open "build/mac-arm64/Source/App/mm_app_artefacts/Release/Malevolent Mucs.app"
```

On Windows, use an "x64 Native Tools" prompt of Visual Studio 2022 and the `win-x64` preset (`docs/windows.md`).

One test (each test is its own executable, and its target and CTest name are the same):

```sh
cmake --build --preset mac-arm64 --target mm_export
ctest --test-dir build/mac-arm64 -R '^mm_export$' --output-on-failure
```

Use `--test-dir` for anything outside "offline", because the test presets filter by that label. No linter or formatter is configured.

- `cmake/deps/` is gitignored except for `lock.json`, so a clone or a new git worktree has no Eigen, demucs.cpp, JUCE or FFmpeg. `release.py test` fetches them and builds FFmpeg from source. In a worktree, `-DMM_DEPENDS_DIR=<other checkout>/cmake/deps` reuses an existing copy. `release.py` configures with `--fresh`, which resets that preset's CMake cache.
- Without FFmpeg, CMake only warns: decoding is compiled out, and `mm_local_workflow`, `mm_e2e_workflow` and `mm_ui_screens` are not created. Check the configure output before trusting a green run.
- Core logic can be built without any dependency: `cmake -S . -B build/core -DMM_ENABLE_GUI=OFF -DMM_ENABLE_ENGINE=OFF -DMM_ENABLE_FFMPEG=OFF`.

### Tests

- Tests are plain `main()` programs with a local `CHECK` macro. There is no test framework. Register new ones in `Tests/CMakeLists.txt` with `mm_register_test(name label file)`.
- Many tests use fixed folder names in the system's temp folder, so never run two copies of the suite at once, even from different worktrees.
- Labels besides `offline`: `separation`, `roundtrip`, `recovery` and `setup` start the real worker; `gui` (`mm_ui_screens`) drives the real window, saves screenshots and needs a signed-in desktop (JUCE crashes over SSH on Windows); `qualification` needs real models.
- Set `MM_MODEL_ROOT` to a folder with `demucs.ggml` to run the real engine. Several tests pass without it but skip that part. `MM_DEMUCS_MODELS`, a folder with one subfolder per model, makes `mm_local_workflow` run every Demucs model.
- Downloads, workers and YouTube tools are replaced by shell scripts (`Tests/Support/script.h`). On Windows, a target that uses them needs `mm_uses_scripts(target)`.
- The `mm_*_live` programs (`Tools/`) use the real network or graphics card and are run only by hand.
- `Tests/Worker/stem_fission_worker_test.py` is not in CTest. Run it with a Python that has stem-fission.

## Architecture

There are two programs. The app never runs inference itself: for each job it starts a worker process, sends NDJSON over stdin/stdout, and exchanges audio only through files in a private folder.

CMake layers, lowest first:

1. `mm_protocol` (`Source/Protocol`): messages and checked frame arithmetic.
2. `mm_core` (the other `Source/` folders except `App`): decoding, playback, export, models, imports, jobs, platform code.
3. `mm_app_core` (`Source/App/app_controller`, `models`, `app_paths`): the whole workflow with no JUCE, so it can be tested without a UI. `AppController` is the place to start reading.
4. `mm_app` (`Source/App/main_content`, `ui/`): JUCE screens that show the controller's state.

`mm-worker` (`Worker/`) links `mm_core` and, with `MM_ENABLE_ENGINE`, demucs.cpp.

Source files are listed explicitly: in `CMakeLists.txt` for the core, the app core and the worker, and in `Source/App/CMakeLists.txt` for the UI.

### Workers

Three programs speak the protocol in `specs/001-separate-audio-stems/contracts/worker.md`, and `run_separation` (`Source/Jobs/separation.cpp`) starts all of them. A protocol change has to reach all three:

- `mm-worker`: the Demucs models, on the CPU or with Metal (`Worker/demucs_metal.mm`).
- `Worker/stem_fission_worker.py`: Stem Fission, in a private Python that the app downloads.
- `Worker/demucs_gpu_worker.py`: Demucs on Windows graphics cards, in an optional PyTorch (`Source/Models/gpu_support.cpp`).

`mm-worker`'s JSON parser is strict: requests have no spaces between tokens. When a graphics card worker fails or crashes, the controller repeats the job on the CPU.

`Source/Models/demucs_models.cpp` is the single list of Demucs models (files, hashes, order of the parts), read by the catalog, the downloader and the worker.

Files that the Python workers need at run time are listed in both `Source/App/CMakeLists.txt` and the self-test in `Source/App/main.cpp`.

### Threads and results

- Import, separation, export and model setup each run on a background thread. `AppController` callbacks arrive on that thread, and the UI has to move them to JUCE's message thread.
- `StemPlayer::render()` (`Source/Audio/playback`) runs in the audio callback: no locks, allocation or file access.
- A finished `StemResult` is immutable, owns its folder, and is replaced only when a new separation succeeds. Exports are staged, checked by reopening them, then published without replacing existing files.

### Platforms

Most operating system differences are in `Source/Platform`, `Source/Import/process` and `Source/App/ui/{mac_support.mm,win_support.cpp}`. `std::string` paths hold UTF-8 on both systems.

## Project rules

`.specify/memory/constitution.md` takes precedence over plans and code practice. The parts that most often affect a change:

- The app must work offline on the CPU, without Python. Only Stem Fission and Windows GPU support may use Python, each optional and installed after the user agrees.
- All stems share the source's timeline: same start, frame count, rate and channels. Raw stem exports ignore gain, mute and solo.
- Changes to the worker protocol or to audio semantics need regression tests.
- Pin dependencies in `cmake/deps/lock.json`, and record their origin and licence in `Packaging/NOTICES.md`. FFmpeg stays LGPL-only, dynamically linked and without network support.
- Never commit or bundle model weights. The app must show that the Demucs weights' licence is unclear before downloading them.
- YouTube import needs the user's confirmation of rights for each recording. Logs must not contain URLs, credentials or media.

The specification, plan and contracts are in `specs/001-separate-audio-stems/` (spec-kit). Codes such as FR-012, SC-009 or T027 in comments refer to its `spec.md` and `tasks.md`. `tasks.md` and `quickstart.md` don't reliably show what is built, and parts of `docs/architecture.md` are out of date (it still says the Windows app does not build). Check the code.

## Commits and releases

Commits follow Conventional Commits, because Commitizen makes the version and changelog from them. Change the version only with `cz bump`: it must match in `.cz.toml`, `CMakeLists.txt` and the tag. Pushing a `v*` tag publishes a public release (`docs/releasing.md`).
