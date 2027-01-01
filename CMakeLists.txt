cmake_minimum_required(VERSION 3.27)
# The oldest macOS the app supports. Without this, a build runs only on the version
# of macOS it was made on. Has no effect on other systems.
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Oldest supported macOS")
project(malevolent_mucs
  VERSION 0.1.0
  DESCRIPTION "Malevolent Mucs - standalone stem separation"
  LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  # The C++ runtime is linked in, so users need no Visual C++ package.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  # Programs share one folder with the FFmpeg DLLs they load.
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8;/bigobj>" "$<$<COMPILE_LANGUAGE:CXX>:/permissive-;/Zc:__cplusplus;/EHsc>")
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00)
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(MM_ENABLE_GUI "Build the JUCE desktop app (AGPLv3 vendored JUCE 8)" ON)
option(MM_ENABLE_FFMPEG "Build FFmpeg media decode path (network-disabled media lib)" ON)
option(MM_ENABLE_LIBCURL "Build HTTPS downloads of the YouTube tools (libcurl)" ON)
option(MM_ENABLE_ENGINE "Build native inference adapter (Eigen/BLAS; requires vendored demucs_cpp)" OFF)
option(MM_ENABLE_BLAS "Link a BLAS backend for Eigen inference (Accelerate on arm64)" ON)
option(MM_ENABLE_METAL "Build the Apple GPU path of the inference adapter (macOS)" ON)
option(MM_ENABLE_AVX2 "Use AVX2 in the inference adapter (Windows x64)" ON)
option(MM_ENABLE_QUALIFICATION "Build qualification/engine test group (requires model artifacts)" OFF)
option(MM_BUILD_TESTS "Build the test suites" ON)
set(MM_SOURCE_URL "" CACHE STRING "Where users find the source code of this version; shown in About (AGPL)")
set(MM_SIGN_IDENTITY "-" CACHE STRING "macOS signing identity, such as 'Developer ID Application: ...'; - signs ad hoc")

set(MM_DEPENDS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake/deps" CACHE PATH
  "Directory containing vendored external dependencies")

# ---------------------------------------------------------------------------
# Lock manifest: dependency provenance is pinned in cmake/deps/lock.json by
# T003. Nothing is fetched implicitly at configure time except when a dependency
# is both enabled and marked as fetchable in that manifest.
# ---------------------------------------------------------------------------
if(NOT EXISTS "${MM_DEPENDS_DIR}/lock.json")
  message(WARNING "cmake/deps/lock.json not found - dependency lock manifest is a release gate (constitution)")
endif()

# ---------------------------------------------------------------------------
# Shared protocol + core sources (no external deps) always built.
# ---------------------------------------------------------------------------
set(MM_PROTOCOL_SOURCES
  Source/Protocol/frames.cpp
  Source/Protocol/messages.cpp
  Source/Protocol/diagnostics.cpp
)
set(MM_CORE_SOURCES
  Source/Platform/platform.cpp
  Source/Platform/win_launch.cpp
  Source/Jobs/recording.cpp
  Source/Jobs/job.cpp
  Source/Jobs/separation.cpp
  Source/Jobs/duration_policy.cpp
  Source/Jobs/cancel.cpp
  Source/Jobs/recovery.cpp
  Source/Jobs/storage_check.cpp
  Source/Models/catalog.cpp
  Source/Models/catalog_sf.cpp
  Source/Models/demucs_models.cpp
  Source/Models/demucs_setup.cpp
  Source/Models/download.cpp
  Source/Models/installation.cpp
  Source/Models/verify.cpp
  Source/Models/model_select.cpp
  Source/Models/availability.cpp
  Source/Models/installer.cpp
  Source/Models/stem_fission_setup.cpp
  Source/Models/setup_run.cpp
  Source/Models/gpu_support.cpp
  Source/Platform/process.cpp
  Source/Jobs/sf_dispatch.cpp
  Source/Jobs/model_identity.cpp
  Source/Import/https.cpp
  Source/Import/process.cpp
  Source/Import/rights_confirm.cpp
  Source/Import/youtube_provider.cpp
  Source/Import/youtube_tools.cpp
  Source/Import/local_picker.cpp
  Source/Audio/ab_comparison.cpp
  Source/Audio/mix_table.cpp
  Source/Audio/waveforms.cpp
  Source/Audio/peaks.cpp
  Source/Audio/playback.cpp
  Source/Audio/decode.cpp
  Source/Audio/resample.cpp
  Source/Audio/stereo_source.cpp
  Source/Audio/timeline.cpp
  Source/Export/raw_export.cpp
  Source/Export/verify_export.cpp
  Source/Export/length.cpp
  Source/Export/publish.cpp
  Source/Export/mix_render.cpp
  Source/Export/export_retry.cpp
)

add_library(mm_protocol STATIC ${MM_PROTOCOL_SOURCES})
target_include_directories(mm_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_compile_definitions(mm_protocol PRIVATE MM_BUILD)
if(MSVC)
  # Every program here links mm_protocol: UTF-8 as the code page (Platform/platform.h).
  target_sources(mm_protocol INTERFACE "${PROJECT_SOURCE_DIR}/cmake/windows/mucs.manifest")
endif()

# ---------------------------------------------------------------------------
# Eigen3 (vendored, header-only) - provided for engine + future DSP targets.
# ---------------------------------------------------------------------------
add_library(mm_eigen INTERFACE)
target_include_directories(mm_eigen INTERFACE
  "${MM_DEPENDS_DIR}/eigen")

add_library(mm_core STATIC ${MM_CORE_SOURCES})

target_include_directories(mm_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_link_libraries(mm_core PUBLIC mm_protocol)

# Desktop workflow without any UI, shared by the app and its tests. Development
# builds fall back to the model folder in this source tree; the weights are not
# copied into the bundle (Packaging/NOTICES.md).
add_library(mm_app_core STATIC
  Source/App/app_controller.cpp
  Source/App/app_paths.cpp
  Source/App/models.cpp)
target_compile_definitions(mm_app_core PRIVATE
  MM_SOURCE_MODEL_ROOT="${PROJECT_SOURCE_DIR}/models/balanced"
  MM_SOURCE_WORKER_DIR="${PROJECT_SOURCE_DIR}/Worker")
target_compile_definitions(mm_app_core PUBLIC MM_VERSION="${PROJECT_VERSION}" MM_SOURCE_URL="${MM_SOURCE_URL}")
target_link_libraries(mm_app_core PUBLIC mm_core)

# ---------------------------------------------------------------------------
# Headless worker daemon. The engine adapters (demucs / Stem Fission) are only
# compiled when their dependencies are vendored; the protocol/transport shell
# is always built so the NDJSON contract can be exercised headlessly.
# ---------------------------------------------------------------------------
set(MM_WORKER_SOURCES
  Worker/main.cpp
  Worker/transport.cpp
  Worker/adapters.cpp
  Worker/demucs_adapter.cpp
  Worker/streaming.cpp
)
add_executable(mm-worker ${MM_WORKER_SOURCES})
target_include_directories(mm-worker PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/Source"
  "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mm-worker PRIVATE mm_protocol mm_core)

# Optional native inference adapter linkage. demucs.cpp sources are compiled
# under our own target when MM_ENABLE_ENGINE=ON; the host-adjacent engine
# selection stays in the worker (plan.md: link inference only into the worker).
if(MM_ENABLE_ENGINE)
  # Compile the real Balanced adapter against the vendored demucs sources.
  target_compile_definitions(mm-worker PRIVATE MM_HAVE_DEMUCS=1)

  add_library(mm_demucs STATIC
    ${MM_DEPENDS_DIR}/demucs_cpp/src/conv.hpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/dsp.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/layers.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/lstm.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/encdec.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/crosstransformer.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/model_load.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/model_apply.cpp
    ${MM_DEPENDS_DIR}/demucs_cpp/src/model_inference.cpp
  )
  target_include_directories(mm_demucs PUBLIC
    ${MM_DEPENDS_DIR}/demucs_cpp/src
    ${MM_DEPENDS_DIR}/eigen)

  if(MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64" AND MM_ENABLE_AVX2)
    target_compile_options(mm_demucs PUBLIC /arch:AVX2)
  endif()

  # BLAS backend for Eigen dense inference (demucs core is dense matmul).
  # - macOS arm64: Accelerate framework (system-provided, no package).
  # - Windows/other: find BLAS (OpenBLAS baseline per research.md §3).
  set(MM_BLAS_LIBS)
  if(MM_ENABLE_BLAS)
    if(APPLE)
      find_library(ACCELERATE_FRAMEWORK Accelerate)
      if(ACCELERATE_FRAMEWORK)
        list(APPEND MM_BLAS_LIBS "${ACCELERATE_FRAMEWORK}")
        target_compile_definitions(mm_demucs PRIVATE EIGEN_USE_BLAS=1)
        message(STATUS "Engine BLAS: Accelerate (${ACCELERATE_FRAMEWORK})")
      else()
        message(WARNING "Accelerate not found; Eigen inference will be scalar")
      endif()
    else()
      find_package(BLAS)
      if(BLAS_FOUND)
        list(APPEND MM_BLAS_LIBS ${BLAS_LIBRARIES})
        target_compile_definitions(mm_demucs PRIVATE EIGEN_USE_BLAS=1)
      endif()
    endif()
  endif()
  target_link_libraries(mm-worker PRIVATE mm_demucs mm_eigen ${MM_BLAS_LIBS})

  # GPU path: system frameworks only. MPSGraph's Fourier transforms need macOS 14.
  if(APPLE AND MM_ENABLE_METAL)
    if(CMAKE_OSX_DEPLOYMENT_TARGET AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 14.0)
      message(WARNING "Metal separation needs a deployment target of macOS 14 or later; building CPU only")
    else()
      enable_language(OBJCXX)
      target_sources(mm-worker PRIVATE Worker/demucs_metal.mm)
      set_source_files_properties(Worker/demucs_metal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
      target_compile_definitions(mm-worker PRIVATE MM_HAVE_METAL=1)
      target_link_libraries(mm-worker PRIVATE "-framework Foundation" "-framework Metal"
        "-framework MetalPerformanceShaders" "-framework MetalPerformanceShadersGraph")
    endif()
  endif()
endif()

# ---------------------------------------------------------------------------
# FFmpeg media decode path (network-disabled, LGPL-only; vendored build).
# ---------------------------------------------------------------------------
if(MM_ENABLE_FFMPEG AND WIN32)
  set(MM_FFMPEG_DLLS avformat-61 avcodec-61 swresample-5 avutil-59)
  list(TRANSFORM MM_FFMPEG_DLLS REPLACE "(.+)" "${MM_DEPENDS_DIR}/ffmpeg/bin/\\1.dll")
  if(NOT EXISTS "${MM_DEPENDS_DIR}/ffmpeg/lib/avcodec.lib")
    message(WARNING "FFmpeg not found at ${MM_DEPENDS_DIR}/ffmpeg; decode/timeline disabled")
  else()
    foreach(lib avformat avcodec swresample avutil)
      target_link_libraries(mm_core PUBLIC "${MM_DEPENDS_DIR}/ffmpeg/lib/${lib}.lib")
    endforeach()
    target_compile_definitions(mm_core PUBLIC MM_HAVE_FFMPEG=1)
    target_include_directories(mm_core PUBLIC "${MM_DEPENDS_DIR}/ffmpeg/include")
    set(MM_FFMPEG_ENABLED TRUE)
    file(COPY ${MM_FFMPEG_DLLS} DESTINATION "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
  endif()
elseif(MM_ENABLE_FFMPEG)
  # macOS: built for macOS 14 and to be moved into the app (docs/macos.md).
  if(APPLE)
    set(MM_FFMPEG_DIR "${MM_DEPENDS_DIR}/ffmpeg-macos")
    set(MM_FFMPEG_EXT dylib)
  else()
    set(MM_FFMPEG_DIR "${MM_DEPENDS_DIR}/ffmpeg")
    set(MM_FFMPEG_EXT so)
  endif()
  if(NOT EXISTS "${MM_FFMPEG_DIR}/lib/libavcodec.${MM_FFMPEG_EXT}")
    message(WARNING "FFmpeg not found at ${MM_FFMPEG_DIR}; decode/timeline disabled")
  else()
    # Programs in the build folder find the libraries here; the app carries its own.
    list(APPEND CMAKE_BUILD_RPATH "${MM_FFMPEG_DIR}/lib")
    set_property(TARGET mm-worker APPEND PROPERTY BUILD_RPATH "${MM_FFMPEG_DIR}/lib")
    foreach(lib avformat avcodec swresample avutil)
      target_link_libraries(mm_core PUBLIC "${MM_FFMPEG_DIR}/lib/lib${lib}.${MM_FFMPEG_EXT}")
    endforeach()
    target_compile_definitions(mm_core PUBLIC MM_HAVE_FFMPEG=1)
    target_include_directories(mm_core PUBLIC "${MM_FFMPEG_DIR}/include")
    set(MM_FFMPEG_ENABLED TRUE)
  endif()
endif()

if(WIN32)
  target_compile_definitions(mm_core PRIVATE MM_HAVE_WINHTTP=1)
  target_link_libraries(mm_core PUBLIC winhttp)
elseif(MM_ENABLE_LIBCURL)
  find_library(CURL_LIBRARY NAMES curl)
  find_path(CURL_INCLUDE_DIR NAMES curl/curl.h)
  if(CURL_LIBRARY AND CURL_INCLUDE_DIR)
    target_link_libraries(mm_core PUBLIC ${CURL_LIBRARY})
    target_include_directories(mm_core PUBLIC ${CURL_INCLUDE_DIR})
    target_compile_definitions(mm_core PUBLIC MM_HAVE_LIBCURL=1)
    message(STATUS "libcurl: ${CURL_LIBRARY}")
  else()
    message(WARNING "libcurl not found; the YouTube tools cannot be downloaded")
  endif()
endif()

if(MM_ENABLE_GUI)
  # Vendored JUCE (AGPLv3). add_subdirectory provides juce_add_gui_app, etc.
  add_subdirectory(${MM_DEPENDS_DIR}/juce "${CMAKE_CURRENT_BINARY_DIR}/juce")
  # Exports use JUCE's FLAC encoder when GUI is enabled (our FFmpeg build has no
  # encoders). PRIVATE, so users of mm_core do not compile JUCE again.
  target_compile_definitions(mm_core PRIVATE MM_HAVE_JUCE_FLAC=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
  target_link_libraries(mm_core PRIVATE juce::juce_audio_formats)
  add_subdirectory(Source/App)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
enable_testing()
if(MM_BUILD_TESTS)
  add_subdirectory(Tests)
endif()

# ---------------------------------------------------------------------------
# Packaging / install
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS mm-worker RUNTIME DESTINATION bin)
if(WIN32 AND MM_FFMPEG_ENABLED)
  install(FILES ${MM_FFMPEG_DLLS} DESTINATION bin)
endif()

# `cpack` in the build folder makes the package for users: a disk image on macOS
# (docs/macos.md), an installer or else a zip file on Windows (docs/windows.md).
if(MM_ENABLE_GUI)
  set(CPACK_PACKAGE_NAME "Malevolent Mucs")
  set(CPACK_PACKAGE_VENDOR "Malevolent Mucs")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "Malevolent Mucs")
  set(CPACK_VERBATIM_VARIABLES ON)
  set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};app;/")
  if(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_DMG_VOLUME_NAME "Malevolent Mucs")
    set(CPACK_PACKAGE_FILE_NAME "Malevolent-Mucs-${PROJECT_VERSION}-mac-arm64")
  elseif(WIN32)
    find_program(MM_MAKENSIS makensis PATHS "C:/Program Files (x86)/NSIS")
    set(CPACK_GENERATOR ZIP)
    if(MM_MAKENSIS)
      list(APPEND CPACK_GENERATOR NSIS64)
    endif()
    set(CPACK_NSIS_DISPLAY_NAME "Malevolent Mucs")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "Malevolent Mucs.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
    set(CPACK_PACKAGE_EXECUTABLES "Malevolent Mucs" "Malevolent Mucs")
    set(CPACK_PACKAGE_FILE_NAME "Malevolent-Mucs-${PROJECT_VERSION}-win-x64")
  endif()
  include(CPack)
endif()
