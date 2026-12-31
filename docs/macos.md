# macOS build

The app runs on Apple silicon with macOS 14 or newer. It carries its FFmpeg libraries in
`Contents/Frameworks` and needs nothing from this folder or from Homebrew. The Balanced
model is not part of the app: it offers to download it.

    cmake -S . -B build/mac -DCMAKE_BUILD_TYPE=Release -DMM_ENABLE_ENGINE=ON -DMM_ENABLE_BLAS=ON
    cmake --build build/mac -j 8

The app is `build/mac/Source/App/mm_app_artefacts/Release/Malevolent Mucs.app`. Its
signature is ad hoc, so on another Mac the user has to allow it in System Settings,
Privacy & Security, the first time.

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
