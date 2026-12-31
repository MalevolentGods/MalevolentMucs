# Source/App/CMakeLists.txt - JUCE desktop application host.
#
# Links the shared core (mm_core) so the GUI can drive decode/separation/export/
# audition. Uses the vendored AGPLv3 JUCE 8 (juce_add_gui_app).
if(NOT TARGET juce_gui_basics)
  message(FATAL_ERROR "JUCE not enabled; MM_ENABLE_GUI requires the vendored JUCE 8 tree")
endif()

juce_add_gui_app(mm_app
    PRODUCT_NAME "Malevolent Mucs"
    BUNDLE_ID "org.malevolentmucs.app"
    COPY_PLUGIN_AFTER_BUILD FALSE
    ICON_SIZE 128)

# Modal file dialogs (desktop.md: accept one file by picker) need this defined.
target_compile_definitions(mm_app PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)

target_sources(mm_app PRIVATE
    main.cpp
    app_controller.cpp
    main_content.cpp
    review_view.cpp
    setup_view.cpp)

target_include_directories(mm_app PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(mm_app PRIVATE
    mm_core
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics)