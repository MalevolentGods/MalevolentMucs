# Tests/CMakeLists.txt - test suites.
#
# Two CTest groups per quickstart.md: "offline" (contract/unit/arithmetic/
# synthetic) and "qualification" (authorized media + models). Qualification is
# only enabled when model artifacts + fixtures are present (MM_ENABLE_QUALIFICATION).

find_package(Threads REQUIRED)

function(mm_register_test name label)
    set(tname "mm_${name}")
    add_executable(${tname} ${ARGN})
    target_include_directories(${tname} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
    target_link_libraries(${tname} PRIVATE mm_core mm_protocol Threads::Threads)
    add_test(NAME ${tname} COMMAND ${tname})
    set_tests_properties(${tname} PROPERTIES LABELS "${label}")
endfunction()

# --- Unit: frames arithmetic (offline) -------------------------------------
mm_register_test(frames offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/frames_test.cpp)

# --- Unit: protocol message serialization (offline) -------------------------
mm_register_test(messages offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/messages_test.cpp)

# --- Unit: diagnostics redaction (offline) ----------------------------------
mm_register_test(diagnostics offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/diagnostics_test.cpp)

# --- Unit: model catalog + install state machine (offline) ------------------
mm_register_test(catalog offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/catalog_test.cpp)

# --- Unit: model select / availability (offline) ----------------------------
mm_register_test(select offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/model_select_test.cpp)

# --- Unit: bounded two-pass streaming overlap-add (offline) ----------------
# Links the worker streaming core; validates bounded memory vs whole-buffer ref.
add_executable(mm_streaming
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/streaming_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Worker/streaming.cpp)
target_include_directories(mm_streaming PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../Source")
target_link_libraries(mm_streaming PRIVATE mm_core mm_protocol Threads::Threads)
add_test(NAME mm_streaming COMMAND mm_streaming)
set_tests_properties(mm_streaming PROPERTIES LABELS "offline")

# --- Unit: export pipeline (T027, T030-T033) --------------------------------
mm_register_test(export offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/export_test.cpp)

# --- Unit: audition/mix (US3, T049-T053) -----------------------------------
mm_register_test(audition offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/audition_test.cpp)

# --- Unit: recovery/cancellation/storage (US2, T036-T039) ------------------
mm_register_test(recovery offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/recovery_test.cpp)

# --- Unit: Stem Fission catalog/dispatch/identity (US6, T061,T063-T065) ----
mm_register_test(stem_fission offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/stem_fission_test.cpp)

# --- Unit: guided Stem Fission setup, offline with stand-ins ---------------
if(NOT WIN32)
  mm_register_test(stem_fission_setup offline
      ${CMAKE_CURRENT_SOURCE_DIR}/Unit/stem_fission_setup_test.cpp)
endif()

# --- Unit: model installer (US4, T055/T057) ---------------------------------
mm_register_test(installer offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/installer_test.cpp)

# --- Unit: YouTube provider/confirmation/eligibility (US5, T042-T044) -------
mm_register_test(youtube offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/youtube_test.cpp)

# --- Unit: YouTube decode routing (US5, T046) -----------------------------------
mm_register_test(youtube_decode offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/us5_youtube_decode_test.cpp)

# --- Unit: YouTube retrieval orchestrator (US5, T045) — dev test double -------
mm_register_test(youtube_provider offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/us5_youtube_provider_test.cpp)

# --- Unit: YouTube player-response parse/select (T040/T041 groundwork) ---------
mm_register_test(youtube_resolve offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/us5_youtube_resolve_test.cpp)

# --- Unit: local import intake (US1, T026) -------------------------------------
mm_register_test(local_picker offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/local_picker_test.cpp)

# --- Unit: synchronized stem playback (T017) ------------------------------------
mm_register_test(playback offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/playback_test.cpp)

# --- Unit: review and setup models (US1/US4, T028/T056) -------------------------
mm_register_test(review_model offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/review_model_test.cpp)
target_link_libraries(mm_review_model PRIVATE mm_app_core)
mm_register_test(setup_model offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/setup_model_test.cpp)
target_link_libraries(mm_setup_model PRIVATE mm_app_core)

# --- Unit: desktop AppController (US1/US3/US4 wiring) ---------------------------
mm_register_test(app_controller offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/app_controller_test.cpp)
target_link_libraries(mm_app_controller PRIVATE mm_app_core)

# --- Integration: local workflow against scripted workers (needs FFmpeg) --------
if(MM_FFMPEG_ENABLED)
  mm_register_test(local_workflow offline
      ${CMAKE_CURRENT_SOURCE_DIR}/Integration/local_workflow_test.cpp)
  target_link_libraries(mm_local_workflow PRIVATE mm_app_core)
  target_compile_definitions(mm_local_workflow PRIVATE
      MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
  add_dependencies(mm_local_workflow mm-worker)

  # End-to-end import->separate->export with the real worker + model. Requires
  # MM_MODEL_ROOT, so it runs under the qualification label, not offline.
  mm_register_test(e2e_workflow qualification
      ${PROJECT_SOURCE_DIR}/Tools/e2e_ui_workflow.cpp)
  target_link_libraries(mm_e2e_workflow PRIVATE mm_app_core)
  target_compile_definitions(mm_e2e_workflow PRIVATE
      MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
  add_dependencies(mm_e2e_workflow mm-worker)
endif()

# --- UI: drives the real window through every screen, checks the layout at the
# default and the smallest size, and saves screenshots (macOS). Needs a login
# session, so it has its own label.
if(MM_ENABLE_GUI AND APPLE AND MM_FFMPEG_ENABLED)
  juce_add_gui_app(mm_ui_screens PRODUCT_NAME "mm_ui_screens" BUNDLE_ID "org.malevolentmucs.uitest"
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/></dict></plist>")
  target_sources(mm_ui_screens PRIVATE UI/ui_screens_test.mm ${MM_APP_UI_SOURCES})
  target_compile_definitions(mm_ui_screens PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(mm_ui_screens PRIVATE ${MM_APP_UI_LIBS})
  add_test(NAME mm_ui_screens COMMAND mm_ui_screens "${CMAKE_CURRENT_BINARY_DIR}/ui_screens")
  set_tests_properties(mm_ui_screens PROPERTIES LABELS "gui" TIMEOUT 120)
endif()

# --- Integration: host separation orchestration (T029) ---------------------
# Spawns the real mm-worker. The worker binary must be built; the test reads
# MM_MODEL_ROOT env to switch between why-engine (complete) and safe-fail.
add_executable(mm_separation
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/separation_test.cpp)
target_include_directories(mm_separation PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/..")
# Point MM_WORKER_PATH at the built worker in the same build tree.
target_compile_definitions(mm_separation PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_separation PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_separation mm-worker)
# Separate label so it can be gated; runs within "offline" when no model needed.
add_test(NAME mm_separation COMMAND mm_separation)
set_tests_properties(mm_separation PROPERTIES LABELS "separation")

# --- Integration: US1 4-part WAV round trip (T020) --------------------------
# True end-to-end with MM_MODEL_ROOT; without it, exercises export/verify/reimport
# alignment using synthetic stems. Needs the real worker for the model path.
add_executable(mm_us1_roundtrip
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/us1_roundtrip_test.cpp)
target_include_directories(mm_us1_roundtrip PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_definitions(mm_us1_roundtrip PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_us1_roundtrip PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_us1_roundtrip mm-worker)
add_test(NAME mm_us1_roundtrip COMMAND mm_us1_roundtrip)
set_tests_properties(mm_us1_roundtrip PROPERTIES LABELS "roundtrip")

# --- Integration: US2 recovery (T034) — needs the real worker ----------------
add_executable(mm_us2_recovery
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/us2_recovery_test.cpp)
target_include_directories(mm_us2_recovery PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_definitions(mm_us2_recovery PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_us2_recovery PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_us2_recovery mm-worker)
add_test(NAME mm_us2_recovery COMMAND mm_us2_recovery)
set_tests_properties(mm_us2_recovery PROPERTIES LABELS "recovery")

# --- Integration: US4 fresh install (T054) — needs the real worker ------------
add_executable(mm_us4_setup
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/us4_setup_test.cpp)
target_include_directories(mm_us4_setup PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_definitions(mm_us4_setup PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_us4_setup PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_us4_setup mm-worker)
add_test(NAME mm_us4_setup COMMAND mm_us4_setup)
set_tests_properties(mm_us4_setup PROPERTIES LABELS "setup")

# --- Qualification: Balanced performance gate (T019) --------------------------
# Gated: needs MM_MODEL_ROOT + MM_4MIN_INPUT + MM_RUN_PERF_GATE=1. Not in offline.
add_executable(mm_us_balanced_gate
    ${CMAKE_CURRENT_SOURCE_DIR}/Qualification/us_balanced_gate_test.cpp)
target_include_directories(mm_us_balanced_gate PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_definitions(mm_us_balanced_gate PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_us_balanced_gate PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_us_balanced_gate mm-worker)
add_test(NAME mm_us_balanced_gate COMMAND mm_us_balanced_gate)
set_tests_properties(mm_us_balanced_gate PROPERTIES LABELS "qualification")

# --- Integration: US3 mix render = independent sum (T047) --------------------
mm_register_test(us3_mix offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/us3_mix_test.cpp)

# --- Contract: US3 audition A/B + loop persistence (T048) -------------------
mm_register_test(us3_audition offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Contract/us3_audition_test.cpp)

# --- Contract: US1 export settings matrix (T021) ---------------------------
mm_register_test(us1_export offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Contract/us1_export_test.cpp)

# --- Unit: US2 cancellation ack + no partial publish (T035) ------------------
add_executable(mm_us2_cancel
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/us2_cancel_test.cpp)
target_include_directories(mm_us2_cancel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_definitions(mm_us2_cancel PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
target_link_libraries(mm_us2_cancel PRIVATE mm_core mm_protocol Threads::Threads)
add_dependencies(mm_us2_cancel mm-worker)
add_test(NAME mm_us2_cancel COMMAND mm_us2_cancel)
set_tests_properties(mm_us2_cancel PROPERTIES LABELS "offline")

# --- Unit: edge cases (T072) ---------------------------------------------------
mm_register_test(edge offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/edge_test.cpp)

# --- Unit: audio decode + timeline (T014, T015) -------------------------------
mm_register_test(audio_decode offline
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/audio_decode_test.cpp)
