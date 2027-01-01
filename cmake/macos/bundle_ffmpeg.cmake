# bundle_ffmpeg.cmake - puts the FFmpeg libraries inside the macOS app.
#
# Copies every FFmpeg library that the programs in the app load to
# Contents/Frameworks, points the programs and the libraries there, checks that
# nothing outside the app and macOS is left, and signs the app again, because changing
# a program breaks its signature.
#
# cmake -DAPP=<x.app> -DPROGRAMS=<a|b> -DFFMPEG=<dir> -DINSTALL_NAME_TOOL=<tool>
#       -DCODESIGN=<tool> -DIDENTITY=<identity, or - for ad hoc> -P bundle_ffmpeg.cmake
cmake_minimum_required(VERSION 3.27)

set(frameworks "${APP}/Contents/Frameworks")
file(REMOVE_RECURSE "${frameworks}")
file(MAKE_DIRECTORY "${frameworks}")
string(REPLACE "|" ";" queue "${PROGRAMS}")
list(TRANSFORM queue PREPEND "${APP}/Contents/MacOS/")
set(programs ${queue})
set(outside)

function(run)
  execute_process(COMMAND ${ARGV} COMMAND_ERROR_IS_FATAL ANY OUTPUT_QUIET ERROR_VARIABLE err)
endfunction()

while(queue)
  list(POP_FRONT queue file)
  execute_process(COMMAND otool -L "${file}" OUTPUT_VARIABLE text COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX MATCHALL "\n\t[^\n]+ \\(compat" lines "${text}")
  set(changes)
  foreach(line IN LISTS lines)
    string(REGEX REPLACE "^\n\t(.+) \\(compat$" "\\1" dep "${line}")
    get_filename_component(name "${dep}" NAME)
    if(dep MATCHES "^(/usr/lib/|/System/)")
      continue()
    elseif(NOT EXISTS "${FFMPEG}/lib/${name}")
      list(APPEND outside "${dep}")
      continue()
    endif()
    if(NOT EXISTS "${frameworks}/${name}")
      file(REAL_PATH "${FFMPEG}/lib/${name}" real)
      configure_file("${real}" "${frameworks}/${name}" COPYONLY)
      list(APPEND queue "${frameworks}/${name}")
    endif()
    if(NOT dep STREQUAL "@rpath/${name}")
      list(APPEND changes -change "${dep}" "@rpath/${name}")
    endif()
  endforeach()
  if(file IN_LIST programs)
    execute_process(COMMAND otool -l "${file}" OUTPUT_VARIABLE load COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX MATCHALL "path [^\n]+ \\(offset" rpaths "${load}")
    foreach(r IN LISTS rpaths) # folders of the computer that built it
      string(REGEX REPLACE "^path (.+) \\(offset$" "\\1" r "${r}")
      list(APPEND changes -delete_rpath "${r}")
    endforeach()
    list(APPEND changes -add_rpath "@executable_path/../Frameworks")
  else()
    get_filename_component(name "${file}" NAME)
    list(APPEND changes -id "@rpath/${name}")
  endif()
  run("${INSTALL_NAME_TOOL}" ${changes} "${file}")
endwhile()

if(outside)
  list(REMOVE_DUPLICATES outside)
  list(JOIN outside "\n  " outside)
  message(FATAL_ERROR "The app would need these files, which other Macs don't have:\n  ${outside}\n"
                      "Rebuild FFmpeg as described in docs/macos.md.")
endif()

set(sign "${CODESIGN}" --force --sign "${IDENTITY}")
if(NOT IDENTITY STREQUAL "-") # what Apple's notarization asks for
  list(APPEND sign --options runtime --timestamp)
endif()
file(GLOB libs "${frameworks}/*.dylib")
foreach(f IN LISTS libs)
  run(${sign} "${f}")
endforeach()
foreach(f IN LISTS programs)
  run(${sign} "${f}")
endforeach()
configure_file("${FFMPEG}/COPYING.LGPLv2.1" "${APP}/Contents/Resources/FFmpeg-LGPL-2.1.txt" COPYONLY)
run(${sign} "${APP}")
