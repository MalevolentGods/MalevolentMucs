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
    app_paths.cpp
    main_content.cpp
    review_view.cpp
    setup_view.cpp)

# Development builds fall back to the model folder in this source tree. The
# weights are not copied into the bundle (Packaging/NOTICES.md).
target_compile_definitions(mm_app PRIVATE
    MM_SOURCE_MODEL_ROOT="${PROJECT_SOURCE_DIR}/models/balanced")

# The app launches mm-worker from beside its own executable.
add_dependencies(mm_app mm-worker)
set_property(TARGET mm_app APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:mm-worker>")
add_custom_command(TARGET mm_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:mm-worker>" "$<TARGET_FILE_DIR:mm_app>/mm-worker"
    VERBATIM)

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