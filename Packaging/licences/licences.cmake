# licences.cmake - gathers the licence of everything in the app into one text file.
#
# The About screen shows it, and each package carries it (spec FR-015). A section
# starts with a line "#### <name>". A missing licence stops the configuration.
# Keep this in step with Packaging/NOTICES.md.
function(mm_write_licences out)
  set(deps "${MM_DEPENDS_DIR}")
  set(juce "${deps}/juce/modules")
  set(text "")

  # section(<name> <introduction> <file>...)
  macro(section name intro)
    string(APPEND text "#### ${name}\n${intro}\n")
    foreach(f ${ARGN})
      file(READ "${f}" body)
      string(REPLACE "\r\n" "\n" body "${body}")
      string(APPEND text "\n${body}\n")
    endforeach()
  endmacro()

  section("Malevolent Mucs and JUCE: AGPL 3.0"
    "Malevolent Mucs, copyright (c) 2026 the Malevolent Mucs authors, is free software under the GNU Affero General Public License, version 3. It uses JUCE 8.0.3, copyright (c) Raw Material Software Limited, under the same licence."
    "${PROJECT_SOURCE_DIR}/LICENSE")
  if(MM_FFMPEG_ENABLED)
    file(GLOB lgpl "${deps}/ffmpeg-macos/COPYING.LGPLv2.1" "${deps}/ffmpeg/COPYING.LGPLv2.1")
    list(GET lgpl 0 lgpl)
    section("FFmpeg: LGPL 2.1"
      "This software uses libraries from the FFmpeg project under the LGPLv2.1. They are FFmpeg 7.1, unchanged, as separate library files that you can replace. Source: https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz"
      "${lgpl}")
  endif()
  section("demucs.cpp: MIT" "https://github.com/sevagh/demucs.cpp" "${deps}/demucs_cpp/LICENSE")
  section("Eigen: MPL 2.0 and BSD"
    "Eigen, unchanged. Source: https://gitlab.com/libeigen/eigen at revision dd8c71e62852b2fe429edb6682ac91fd1c578a26"
    "${deps}/eigen/COPYING.MPL2" "${deps}/eigen/COPYING.BSD" "${deps}/eigen/COPYING.MINPACK")
  section("Fonts: SIL Open Font License 1.1"
    "Dela Gothic One, and Familjen Grotesk as three fixed weights made from the variable font."
    "${PROJECT_SOURCE_DIR}/Source/App/assets/fonts/DelaGothicOne-OFL.txt"
    "${PROJECT_SOURCE_DIR}/Source/App/assets/fonts/FamiljenGrotesk-OFL.txt")
  section("FLAC, Ogg and Vorbis: BSD" "Part of JUCE."
    "${juce}/juce_audio_formats/codecs/flac/Flac Licence.txt"
    "${juce}/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt")
  section("HarfBuzz: Old MIT" "Part of JUCE." "${juce}/juce_graphics/fonts/harfbuzz/COPYING")
  section("SheenBidi: Apache 2.0" "Part of JUCE." "${juce}/juce_graphics/unicode/sheenbidi/LICENSE")
  section("Image and zip libraries" "Part of JUCE: libpng, the Independent JPEG Group's library and zlib. This software is based in part on the work of the Independent JPEG Group."
    "${juce}/juce_graphics/image_formats/pnglib/LICENSE"
    "${juce}/juce_graphics/image_formats/jpglib/README"
    "${juce}/juce_core/zip/zlib/README")

  # QuickJS has its licence only inside the source.
  file(READ "${juce}/juce_core/javascript/choc/javascript/choc_javascript_QuickJS.h" body LIMIT 16000)
  string(FIND "${body}" "Copyright (c) 2017-2021 Fabrice Bellard" from)
  string(FIND "${body}" "THE SOFTWARE.\n" to REVERSE)
  if(from LESS 0 OR to LESS from)
    message(FATAL_ERROR "The licence of QuickJS was not found")
  endif()
  math(EXPR length "${to} - ${from} + 14")
  string(SUBSTRING "${body}" ${from} ${length} quickjs)
  section("CHOC and QuickJS: ISC and MIT" "Part of JUCE." "${juce}/juce_core/javascript/choc/LICENSE.md")
  string(APPEND text "\nQuickJS\n\n${quickjs}")
  file(CONFIGURE OUTPUT "${out}" CONTENT "@text@" @ONLY NEWLINE_STYLE LF)
endfunction()
