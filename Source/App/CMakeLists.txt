# Source/App/CMakeLists.txt - JUCE desktop application host.
#
# Links the shared core (mm_core) so the GUI can drive decode/separation/export/
# audition. Uses the vendored AGPLv3 JUCE 8 (juce_add_gui_app).
if(NOT TARGET juce_gui_basics)
  message(FATAL_ERROR "JUCE not enabled; MM_ENABLE_GUI requires the vendored JUCE 8 tree")
endif()

juce_add_gui_app(mm_app
    PRODUCT_NAME "Malevolent Mucs"
    VERSION "${PROJECT_VERSION}"
    BUNDLE_ID "org.malevolentmucs.app"
    COPY_PLUGIN_AFTER_BUILD FALSE
    ICON_SIZE 128)

include("${PROJECT_SOURCE_DIR}/Packaging/licences/licences.cmake")
set(MM_LICENCES "${CMAKE_CURRENT_BINARY_DIR}/Licences.txt")
mm_write_licences("${MM_LICENCES}")

# Fonts (SIL OFL 1.1, licences beside them and in Packaging/NOTICES.md). The
# licence texts are embedded with the fonts they cover.
juce_add_binary_data(mm_assets
    HEADER_NAME MucsAssets.h
    NAMESPACE MucsAssets
    SOURCES
        assets/fonts/DelaGothicOne-Regular.ttf
        assets/fonts/DelaGothicOne-OFL.txt
        assets/fonts/FamiljenGrotesk-Regular.ttf
        assets/fonts/FamiljenGrotesk-SemiBold.ttf
        assets/fonts/FamiljenGrotesk-Bold.ttf
        assets/fonts/FamiljenGrotesk-OFL.txt
        "${MM_LICENCES}")

# Everything except main.cpp, shared with the screenshot tool in Tests.
set(MM_APP_UI_SOURCES
    audio_output.cpp
    main_content.cpp
    ui/about_screen.cpp
    ui/look.cpp
    ui/monster.cpp
    ui/panel_screens.cpp
    ui/setup_screen.cpp
    ui/model_dialog.cpp
    ui/stems_screen.cpp
    ui/widgets.cpp)
if(APPLE)
    list(APPEND MM_APP_UI_SOURCES ui/mac_support.mm)
elseif(WIN32)
    list(APPEND MM_APP_UI_SOURCES ui/win_support.cpp)
endif()
list(TRANSFORM MM_APP_UI_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
set(MM_APP_UI_SOURCES "${MM_APP_UI_SOURCES}" PARENT_SCOPE)
set(MM_APP_UI_LIBS
    mm_app_core
    mm_assets
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_gui_basics)
if(APPLE)
    list(APPEND MM_APP_UI_LIBS "-framework AppKit" "-framework Metal")
elseif(WIN32)
    list(APPEND MM_APP_UI_LIBS dwmapi)
endif()
set(MM_APP_UI_LIBS "${MM_APP_UI_LIBS}" PARENT_SCOPE)

target_sources(mm_app PRIVATE main.cpp ${MM_APP_UI_SOURCES})
target_compile_definitions(mm_app PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

# The app launches mm-worker from beside its own executable.
add_dependencies(mm_app mm-worker)
set_property(TARGET mm_app APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:mm-worker>")
add_custom_command(TARGET mm_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:mm-worker>" "$<TARGET_FILE_DIR:mm_app>/$<TARGET_FILE_NAME:mm-worker>"
    VERBATIM)
if(WIN32 AND MM_FFMPEG_ENABLED)
    add_custom_command(TARGET mm_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MM_FFMPEG_DLLS} "$<TARGET_FILE_DIR:mm_app>"
        VERBATIM)
endif()

# On macOS the FFmpeg libraries go inside the app, so that it runs on any Mac.
if(APPLE AND MM_FFMPEG_ENABLED)
    find_program(MM_CODESIGN codesign REQUIRED)
    set_property(TARGET mm_app APPEND PROPERTY LINK_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/macos/bundle_ffmpeg.cmake")
    add_custom_command(TARGET mm_app POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            "-DAPP=$<TARGET_BUNDLE_DIR:mm_app>"
            "-DPROGRAMS=$<TARGET_FILE_NAME:mm_app>|$<TARGET_FILE_NAME:mm-worker>"
            "-DFFMPEG=${MM_FFMPEG_DIR}"
            "-DINSTALL_NAME_TOOL=${CMAKE_INSTALL_NAME_TOOL}"
            "-DCODESIGN=${MM_CODESIGN}"
            "-DIDENTITY=${MM_SIGN_IDENTITY}"
            -P "${PROJECT_SOURCE_DIR}/cmake/macos/bundle_ffmpeg.cmake"
        VERBATIM)
endif()

# The Stem Fission worker runs in the optional Python that the app sets up.
foreach(f stem_fission_worker.py stem_fission_requirements.txt
            demucs_gpu_worker.py demucs_gpu_requirements.txt demucs_gpu_amd_requirements.txt)
  list(APPEND MM_APP_FILES "${PROJECT_SOURCE_DIR}/Worker/${f}")
endforeach()
foreach(f IN LISTS MM_APP_FILES MM_LICENCES)
  target_sources(mm_app PRIVATE "${f}")
  set_source_files_properties("${f}" PROPERTIES
      HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION Resources)
  if(NOT APPLE)
    add_custom_command(TARGET mm_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${f}" "$<TARGET_FILE_DIR:mm_app>"
        VERBATIM)
  endif()
endforeach()

target_link_libraries(mm_app PRIVATE ${MM_APP_UI_LIBS})

# What a package holds: the finished app folder as it is. A normal target install
# would change the programs after they were signed.
if(APPLE)
  install(DIRECTORY "$<TARGET_BUNDLE_DIR:mm_app>" DESTINATION . COMPONENT app USE_SOURCE_PERMISSIONS)
elseif(WIN32)
  install(DIRECTORY "$<TARGET_FILE_DIR:mm_app>/" DESTINATION . COMPONENT app
    PATTERN "*.pdb" EXCLUDE PATTERN "*.ilk" EXCLUDE PATTERN "*.lib" EXCLUDE PATTERN "*.exp" EXCLUDE
    PATTERN "models" EXCLUDE)
endif()
