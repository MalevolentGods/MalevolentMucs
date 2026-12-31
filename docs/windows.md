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
- Separation runs on the CPU. On a Ryzen 7 7800X3D one 7.8 s window takes about
  17 s, so a recording takes about three times its length.

- Stem Fission uses an NVIDIA card when the check during setup finds one that works,
  and the CPU otherwise. The app shows no GPU choice on Windows. Its setup is tested
  there with stand-ins only; the real downloads and a real split are still to be tried.

## Testing over SSH

An SSH session has no monitor, and JUCE 8.0.3 crashes there when it opens a
window (`VBlankDispatcher::updateDisplay`). Run the app and the `gui` test from a
signed-in desktop. The first `gui` run was made over SSH with a private copy of
JUCE that skips that step.
