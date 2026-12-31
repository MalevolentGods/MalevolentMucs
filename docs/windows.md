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
  the logical cores, one window per 4 GB of memory, at most eight. On a Ryzen 7
  7800X3D that takes 0.63 times the recording's length and 14 GB; one window at a
  time takes 3 times its length and 2.3 GB. The result is the same, bit for bit.
  Fast takes 0.41 times the length, Extended 0.63 and High quality 2.4, each with
  14 to 16 GB at eight windows.
- Stem Fission uses an NVIDIA card when the check during setup finds one that works,
  and the CPU otherwise. The app shows no GPU choice on Windows. The real
  setup took under two minutes. Without an NVIDIA card, Small needed 64 s for a 9 s clip.

## Testing over SSH

An SSH session has no monitor, and JUCE 8.0.3 crashes there when it opens a
window (`VBlankDispatcher::updateDisplay`). Run the app and the `gui` test from a
signed-in desktop. The first `gui` run was made over SSH with a private copy of
JUCE that skips that step.
