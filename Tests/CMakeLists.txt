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

# --- Unit: playback ring/generation (T017) — non-JUCE core ----------------------
# Compiles playback.cpp WITHOUT MM_HAVE_JUCE_DEVICE to test the ring only.
add_executable(mm_playback_ring
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/playback_ring_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/Audio/playback.cpp)
target_include_directories(mm_playback_ring PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source)
target_link_libraries(mm_playback_ring PRIVATE mm_protocol Threads::Threads)
add_test(NAME mm_playback_ring COMMAND mm_playback_ring)
set_tests_properties(mm_playback_ring PROPERTIES LABELS "offline")

# --- Unit: review model (US1, T028) — GUI build only ----------------------------
if(MM_ENABLE_GUI)
  add_executable(mm_review_model
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/review_model_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/review_view.cpp)
  target_include_directories(mm_review_model PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App)
  target_include_directories(mm_review_model SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/cmake/deps/juce)
  target_link_libraries(mm_review_model PRIVATE
    mm_core juce::juce_gui_basics juce::juce_core juce::juce_graphics
    juce::juce_events juce::juce_data_structures)
  add_test(NAME mm_review_model COMMAND mm_review_model)
  set_tests_properties(mm_review_model PROPERTIES LABELS "gui")

  add_executable(mm_setup_model
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/setup_model_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/setup_view.cpp)
  target_include_directories(mm_setup_model PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App)
  target_include_directories(mm_setup_model SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/cmake/deps/juce)
  target_link_libraries(mm_setup_model PRIVATE
    mm_core juce::juce_gui_basics juce::juce_core juce::juce_graphics
    juce::juce_events juce::juce_data_structures)
  add_test(NAME mm_setup_model COMMAND mm_setup_model)
  set_tests_properties(mm_setup_model PROPERTIES LABELS "gui")

  # --- Unit: desktop AppController (US1/US3/US4 wiring) — GUI build only ---------
  # app_controller.h pulls ReviewModel/SetupModel from the JUCE view headers.
  add_executable(mm_app_controller
    ${CMAKE_CURRENT_SOURCE_DIR}/Unit/app_controller_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/app_controller.cpp)
  target_include_directories(mm_app_controller PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App)
  target_include_directories(mm_app_controller SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/cmake/deps/juce)
  target_link_libraries(mm_app_controller PRIVATE
    mm_core mm_protocol Threads::Threads
    juce::juce_gui_basics juce::juce_core juce::juce_graphics
    juce::juce_events juce::juce_data_structures)
  add_test(NAME mm_app_controller COMMAND mm_app_controller)
  set_tests_properties(mm_app_controller PROPERTIES LABELS "gui")

  # --- Integration: local workflow against scripted workers ---------------------
  add_executable(mm_local_workflow
    ${CMAKE_CURRENT_SOURCE_DIR}/Integration/local_workflow_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/app_controller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/app_paths.cpp)
  target_include_directories(mm_local_workflow PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source)
  target_include_directories(mm_local_workflow SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/cmake/deps/juce)
  target_compile_definitions(mm_local_workflow PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
  target_link_libraries(mm_local_workflow PRIVATE
    mm_core mm_protocol Threads::Threads
    juce::juce_gui_basics juce::juce_core juce::juce_graphics
    juce::juce_events juce::juce_data_structures)
  add_dependencies(mm_local_workflow mm-worker)
  add_test(NAME mm_local_workflow COMMAND mm_local_workflow)
  set_tests_properties(mm_local_workflow PROPERTIES LABELS "gui")

  # --- Integration: end-to-end UI workflow (import->separate->export) ---------
  # Exercises the exact AppController path the GUI wires. Gated: requires the
  # real worker + model (MM_MODEL_ROOT / MM_WORKER_PATH). Runs under the
  # qualification label, not offline.
  add_executable(mm_e2e_workflow
    ${PROJECT_SOURCE_DIR}/Tools/e2e_ui_workflow.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App/app_controller.cpp)
  target_include_directories(mm_e2e_workflow PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source
    ${CMAKE_CURRENT_SOURCE_DIR}/../Source/App)
  target_include_directories(mm_e2e_workflow SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/cmake/deps/juce)
  target_compile_definitions(mm_e2e_workflow PRIVATE
    MM_WORKER_PATH="${CMAKE_BINARY_DIR}/mm-worker")
  target_link_libraries(mm_e2e_workflow PRIVATE
    mm_core mm_protocol Threads::Threads
    juce::juce_gui_basics juce::juce_core juce::juce_graphics
    juce::juce_events juce::juce_data_structures)
  add_dependencies(mm_e2e_workflow mm-worker)
  add_test(NAME mm_e2e_workflow COMMAND mm_e2e_workflow)
  set_tests_properties(mm_e2e_workflow PROPERTIES LABELS "qualification")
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
