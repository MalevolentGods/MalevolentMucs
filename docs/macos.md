# macOS build

The app runs on Apple silicon with macOS 14 or newer. It carries its FFmpeg libraries in
`Contents/Frameworks` and needs nothing from this folder or from Homebrew. The Balanced
model is not part of the app: it offers to download it.

    cmake --preset mac-arm64
    cmake --build --preset mac-arm64 -j 8
    ctest --preset mac-arm64

The last command runs the quick tests. For every test, set `MM_MODEL_ROOT` to the folder with
the Balanced model and run `ctest --test-dir build/mac-arm64`.

The app is `build/mac-arm64/Source/App/mm_app_artefacts/Release/Malevolent Mucs.app`.

## Package

    python3 build_support/release.py v0.1.0

makes `build/releases/MalevolentMucs-v0.1.0-macOS-arm64.dmg`, a disk image with the app and a
link to Applications (docs/releasing.md). By default its signature is ad hoc, so on another Mac the user has to allow
the app in System Settings, Privacy & Security, the first time. With a paid Apple
Developer account, set `MM_SIGN_IDENTITY="Developer ID Application: ..."` in front of that command,
then notarize the disk image with `xcrun notarytool submit --wait` and attach the result
with `xcrun stapler staple`. Nobody has tried that part yet.

`MM_SOURCE_URL` is the address of the source code, and packages link to their own version.
The About screen shows it (JUCE's AGPL asks for the source), so publish the code of any build you give to others. The app is under the AGPL, version 3 (`LICENSE`). `Packaging/licences/licences.cmake` collects the licences for that screen.

## FFmpeg

`cmake/deps/ffmpeg-macos` holds `lib/*.dylib`, `include/` and the licences. It is
FFmpeg 7.1 (tarball and SHA-256 in `cmake/deps/lock.json`), configured with:

    ./configure --prefix="$PWD/out" --install-name-dir=@rpath \
      --disable-gpl --disable-nonfree --enable-shared --disable-static --disable-network \
      --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-postproc \
      --disable-swscale --disable-encoders --disable-muxers --disable-filters --disable-hwaccels \
      --disable-autodetect --enable-zlib --enable-bzlib --disable-debug \
      --extra-cflags=-mmacosx-version-min=14.0 --extra-ldflags=-mmacosx-version-min=14.0
    make -j 8 && make install

Then copy `out/lib`, `out/include` and `COPYING.LGPLv*` there. `--disable-autodetect`
matters: without it FFmpeg links whatever Homebrew has, which other Macs lack.
`cmake/macos/bundle_ffmpeg.cmake` copies the libraries into the app and stops the build
when anything outside the app and macOS is still needed.

`cmake/deps/ffmpeg` is the older build that earlier copies of the app load from there.
