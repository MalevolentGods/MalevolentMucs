# Windows build

Windows 11 x64 with Visual Studio 2022 Build Tools (C++ workload; its own CMake
and Ninja are enough) and Git for Windows. Git's `sh.exe` runs the shell scripts
that the tests use as stand-ins; the app does not need it.

In an "x64 Native Tools" prompt at the repository root:

    cmake --preset win-x64
    cmake --build build/win-x64
    ctest --test-dir build/win-x64 -LE gui

The app is in `build/win-x64/Source/App/mm_app_artefacts/Release`, with
`mm-worker.exe` and the FFmpeg DLLs beside it. That folder can be copied to
another PC; it needs no Visual C++ package. The app looks for the Balanced model
in `models/balanced` beside the program, then in
`%LOCALAPPDATA%/Malevolent Mucs/models/balanced`. Set `MM_MODEL_ROOT` to run the
tests that split audio with the real model.

`cpack` in `build/win-x64` makes the package: a zip file of that folder, and an installer
too when NSIS is installed. The package is not signed, so Windows warns before it starts.
Set `MM_SOURCE_URL` as `docs/macos.md` describes before giving it to others.

## Dependencies

`cmake/deps` holds the same Eigen, demucs.cpp and JUCE sources as on the Mac.
FFmpeg goes to `cmake/deps/ffmpeg` with `bin/*.dll`, `lib/*.lib` and `include/`.
It is FFmpeg 7.1, configured in Git Bash with Visual Studio's tools on the path:

    ./configure --toolchain=msvc --arch=x86_64 --target-os=win64 \
      --disable-gpl --disable-nonfree --enable-shared --disable-static --disable-network \
      --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-postproc \
      --disable-swscale --disable-encoders --disable-muxers --disable-filters --disable-hwaccels \
      --disable-decoder=vvc --disable-x86asm --disable-autodetect --disable-debug

The VVC decoder does not link in 7.1 without an assembler. Git for Windows has no
`make`: either use one from MSYS2, or print the commands with `make -n V=1` on
another system and run them on Windows, as was done for the first build.

## What differs from macOS

- `Source/Platform/` holds the process, home folder and rename code.
- Programs carry `cmake/windows/mucs.manifest`, which makes UTF-8 their code page.
  `std::string` paths therefore hold UTF-8, as on macOS.
- The YouTube tools are downloaded with WinHTTP instead of libcurl.
- Balanced runs on the CPU, several windows of the recording at the same time: half
  the logical cores, one window for each 4 GB of memory above the first 8 GB, no more
  than fit in the memory that is free, at most eight and at least one. So 8 or 12 GB
  of memory gives one window, 16 GB two, 32 GB six. A window takes about 2 GB. On a
  Ryzen 7 7800X3D eight windows take 0.63 times the recording's length and 15 GB,
  four 1.2 times and 8 GB, two 1.7 times and 4 GB, one 3 times and 2 GB. The result is the same, bit for bit.
  Fast takes 0.41 times the length, Extended 0.63 and High quality 2.4, each with
  14 to 16 GB at eight windows.
- Stem Fission uses an NVIDIA card when the check during setup finds one that works,
  and the CPU otherwise. The real
  setup took under two minutes. Without an NVIDIA card, Small needed 64 s for a 9 s clip.

## GPU support

The built-in engine has no GPU path on Windows. Choosing GPU under "Run on" offers to
get a private PyTorch, and nothing is installed before the user agrees
(`Source/Models/gpu_support.cpp`, `Worker/demucs_gpu_worker.py`). For Demucs it reads the same
`.ggml` weights as the engine, so there is nothing to convert or download twice.

| Card | PyTorch | Where | Needs |
|------|---------|-------|-------|
| AMD, the cards on AMD's list | 2.9.1 + ROCm 7.2.1, from repo.radeon.com | `graphics-amd` | Windows 11, driver 26.2.2 |
| NVIDIA RTX or GTX 16 | 2.16.0 + CUDA 13.2 | shared with Stem Fission | driver 580 |
| Intel Arc | 2.16.0 + XPU | shared with Stem Fission | Windows 11 |

AMD has its own folder, because Stem Fission pins PyTorch 2.16. NVIDIA and Intel are
**untested**: there was no such card. torch-directml is not used.

**Stem Fission.** NVIDIA needs nothing here: Stem Fission finds the card itself. On AMD,
GPU support also installs Stem Fission's code (without its requirement of PyTorch 2.11,
which AMD does not have yet) and AMD's torchaudio, and the worker runs with
`--device cuda` in 16-bit precision. bfloat16 was less accurate (largest difference
0.027 from the CPU, against 0.003). A setup made before this is topped up by choosing
GPU with a Stem Fission model. On the RX 7900 XTX, Small split 4 minutes in 22 to 25 s;
10 s of audio took 8 s on the card and 71 s on the CPU, and 30 s of stems matched the
CPU's to 64 dB or better. Large has not been tried.

If the card worker fails or crashes, the app splits on the CPU and the result says
the GPU failed. A worker that hangs is not detected: Cancel stops it.

On 2026-12-31, on a Radeon RX 7900 XTX with driver 26.8.1, Balanced split 4 minutes in
6.6 s (160 s on the CPU). PyTorch's own memory peaked under 1 GB. On the first use of
a model AMD's library compiles for it: Fast took 35 s the first time and 8 s after.

**Crashes.** Three of the first runs after installing by hand died with an access
violation inside AMD's `amdhip64_7.dll` (all at offset 0x477a50, reading address
0x390, while the model was moved to the card). Some 26 later runs did not. The cause
is inside AMD's library and is not known. The setup check tries twice for this reason.

`mm_gpu_live` (see `Tools/gpu_live.cpp`) splits with every Demucs model through the
app's code.

## Testing over SSH

An SSH session has no monitor, and JUCE 8.0.3 crashes there when it opens a
window (`VBlankDispatcher::updateDisplay`). Run the app and the `gui` test from a
signed-in desktop. The first `gui` run was made over SSH with a private copy of
JUCE that skips that step.
