# EN-03: CTest labels and resource locks. The root CMakeLists.txt includes this file before
# any test is registered and calls glancelot_finalize_test_labels() at its very end.
#
# Labels (definitions in docs/TESTING.md):
#   ui         loads the shipped QML (ui/Main.qml) in a QQuickWindow
#   budget     asserts wall-clock budgets; can flake under load (runs alone, after all other tests)
#   native     touches the real OS: desktop shell integration, trash, subst, cmd mklink, or a
#              window on the real platform plugin (not forced offscreen)
#   process    starts any child process, directly or through product code: glancelot-decoder
#              (ViewerController::open, ThumbnailService), a test helper, the app, Python, cmd,
#              subst. Does not remove a test from fast
#   clipboard  reaches the system clipboard, directly or through product code
#              (adds RESOURCE_LOCK clipboard)
#   fast       computed, never declared: every registered test without ui, budget or native.
#              An undeclared test is therefore fast.
#
# A feature cmake file labels its own tests next to add_test:
#   glancelot_test_labels(<test> [LABELS ui budget native process clipboard] [LOCKS <name>...] [ALONE])
#
# Several tests at a time (scripts/ci/ctest_report.py run --jobs). Two tests with the same lock never run together:
#   drive-letters   maps a free drive letter (subst), or needs one that stays free. All take the first free one from Z:
#   desktop         a window on the real desktop, or an X server of its own
#   large-photos    holds photos of 48 to 67 megapixels several times over, so more than 1 GB
#   transfer-sizes  counts the machine's shared memory segments of certain sizes, or makes one of such a size (Linux)
# ALONE: a limit of a few seconds on a child process or a wait, in a short test that isn't a budget test.
# Tests with ALONE or the label budget get RUN_SERIAL and the lowest COST: ctest starts them one by one after all others.
# GLANCELOT_TEST_COSTS below lets the long tests start first.
# Configure fails only when a declaration names a test that is not registered, or uses an
# unknown label or lock.
#
# GATE-HERMETIC: finalize also gives every test its own settings and cache folders, <build>/test-home/<test>, so a test
# neither reads what an earlier run left behind nor writes to the account's folders. Configure empties them, and
# scripts/ci/ctest_report.py run empties them again before each run. A test that names one of these variables itself
# keeps its own value.
include_guard(GLOBAL)

set(GLANCELOT_TEST_LABEL_NAMES ui budget native process clipboard)
set(GLANCELOT_TEST_LOCK_NAMES budget clipboard drive-letters desktop large-photos transfer-sizes)

# Seconds that the tests of 20 s or more take on the slower gate machine (docs/verification/INTEGRATE-17). Only the order
# counts. A new long test names its own next to add_test: set_tests_properties(<test> PROPERTIES COST <seconds>).
set(GLANCELOT_TEST_COSTS
  failed_open_ui=221 stack_confirm_ui=204 decode_tier=190 perf_enum_ui=177 b1_followup_opened_ui=133
  asset_group_ui=124 tabs_recovery=79 b1_followup_targets_ui=78 step_without_listing=71 tab_file_name_ui=66
  b1_followup_opened_grid_1_ui=64 b1_followup_opened_grid_2_ui=64 b1_followup_opened_preview_1_ui=64
  b1_followup_opened_preview_2_ui=64 command_handlers_ui=63 command_list_ui=58 xmp_engine=51 b1_followup_ui=50
  operation_journal=50 own_plugins=48 export_ui=46 layout_presets_ui=44 operation_journal_service=44
  reference_pin_native=44 reference_pin=42 dialog_frame_ui=40 diagnostics=37 monitor_customization_ui=36
  long_paths=35 recovery_process=35 about_page_ui=32 directory_model=32 translation_coverage_ui=30
  diagnostics_folder_ui=26 rating_badge_ui=26 info_pane_ui=24 asset_group=22)

function(glancelot_test_labels test_name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "ALONE" "" "LABELS;LOCKS")
  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "glancelot_test_labels(${test_name}): unexpected arguments '${arg_UNPARSED_ARGUMENTS}'. Use LABELS, LOCKS and ALONE.")
  endif()
  set(locks ${arg_LOCKS})
  foreach(label IN LISTS arg_LABELS)
    if(NOT label IN_LIST GLANCELOT_TEST_LABEL_NAMES)
      message(FATAL_ERROR "glancelot_test_labels(${test_name}): unknown label '${label}'. Allowed: ${GLANCELOT_TEST_LABEL_NAMES} (fast is computed).")
    endif()
    if(label IN_LIST GLANCELOT_TEST_LOCK_NAMES)
      list(APPEND locks ${label})
    endif()
  endforeach()
  foreach(lock IN LISTS arg_LOCKS)
    if(NOT lock IN_LIST GLANCELOT_TEST_LOCK_NAMES)
      message(FATAL_ERROR "glancelot_test_labels(${test_name}): unknown lock '${lock}'. Allowed: ${GLANCELOT_TEST_LOCK_NAMES}.")
    endif()
  endforeach()
  if(arg_ALONE OR "budget" IN_LIST arg_LABELS)
    set_property(GLOBAL APPEND PROPERTY GLANCELOT_TESTS_ALONE ${test_name})
  endif()
  set_property(GLOBAL APPEND PROPERTY GLANCELOT_LABELLED_TESTS ${test_name})
  set_property(GLOBAL APPEND PROPERTY GLANCELOT_TEST_LABELS_${test_name} ${arg_LABELS})
  set_property(GLOBAL APPEND PROPERTY GLANCELOT_TEST_LOCKS_${test_name} ${locks})
endfunction()

function(glancelot_finalize_test_labels)
  # Collect tests from the root directory and, recursively, every subdirectory. Each test is
  # addressed by its directory, so the same name in two directories is labelled in both.
  set(registered)
  set(test_dirs)
  set(pending "${CMAKE_SOURCE_DIR}")
  while(pending)
    list(POP_FRONT pending dir)
    get_property(dir_tests DIRECTORY "${dir}" PROPERTY TESTS)
    if(dir_tests)
      if(NOT dir STREQUAL CMAKE_SOURCE_DIR AND CMAKE_VERSION VERSION_LESS 3.28)
        message(FATAL_ERROR "cmake/TestLabels.cmake: labelling tests in subdirectory ${dir} needs CMake 3.28 or newer (set_property(TEST ... DIRECTORY)).")
      endif()
      list(APPEND test_dirs "${dir}")
      list(APPEND registered ${dir_tests})
    endif()
    get_property(children DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    list(APPEND pending ${children})
  endwhile()

  get_property(declared GLOBAL PROPERTY GLANCELOT_LABELLED_TESTS)
  list(REMOVE_DUPLICATES declared)
  get_property(alone GLOBAL PROPERTY GLANCELOT_TESTS_ALONE)
  foreach(test_name IN LISTS declared)
    if(NOT test_name IN_LIST registered)
      message(FATAL_ERROR "glancelot_test_labels(${test_name} ...): '${test_name}' is not a registered test. Fix the name or remove the declaration.")
    endif()
  endforeach()

  # A fixed name directly under this build directory, so nothing else can be removed.
  set(test_home "${CMAKE_BINARY_DIR}/test-home")
  file(REMOVE_RECURSE "${test_home}")

  foreach(dir IN LISTS test_dirs)
    if(dir STREQUAL CMAKE_SOURCE_DIR)
      set(in_dir)
    else()
      set(in_dir DIRECTORY "${dir}")
    endif()
    get_property(dir_tests DIRECTORY "${dir}" PROPERTY TESTS)
    foreach(test_name IN LISTS dir_tests)
      if(test_name IN_LIST declared)
        get_property(labels GLOBAL PROPERTY GLANCELOT_TEST_LABELS_${test_name})
        get_property(locks GLOBAL PROPERTY GLANCELOT_TEST_LOCKS_${test_name})
        list(REMOVE_DUPLICATES labels)
        list(REMOVE_DUPLICATES locks)
        if(labels)
          set_property(TEST ${test_name} ${in_dir} APPEND PROPERTY LABELS ${labels})
        endif()
        if(locks)
          set_property(TEST ${test_name} ${in_dir} APPEND PROPERTY RESOURCE_LOCK ${locks})
        endif()
      endif()
      get_property(labels TEST ${test_name} ${in_dir} PROPERTY LABELS)
      set(is_fast TRUE)
      foreach(excluded IN ITEMS ui budget native)
        if(excluded IN_LIST labels)
          set(is_fast FALSE)
        endif()
      endforeach()
      if(is_fast)
        set_property(TEST ${test_name} ${in_dir} APPEND PROPERTY LABELS fast)
      endif()

      # The order, when several run at a time.
      get_property(cost TEST ${test_name} ${in_dir} PROPERTY COST)
      if(test_name IN_LIST alone)
        set_tests_properties(${test_name} ${in_dir} PROPERTIES RUN_SERIAL TRUE COST -1)
      elseif(NOT cost AND ";${GLANCELOT_TEST_COSTS};" MATCHES ";${test_name}=([0-9]+);")
        set_tests_properties(${test_name} ${in_dir} PROPERTIES COST ${CMAKE_MATCH_1})
      endif()

      # Settings, Qt's cache of compiled QML, and Qt Quick's pipeline cache (which has no path variable, so it is off).
      # Without these, Qt puts them in the account's local application data, under the test program's name.
      file(MAKE_DIRECTORY "${test_home}/${test_name}/config")
      # scripts/ci/ctest_report.py empties only folders with this marker (MARKER there).
      file(WRITE "${test_home}/${test_name}/.glancelot-test-run" "Made for a test run. The next run deletes this folder.\n")
      get_property(environment TEST ${test_name} ${in_dir} PROPERTY ENVIRONMENT)
      foreach(entry IN ITEMS "GLANCELOT_CONFIG_DIR=${test_home}/${test_name}/config"
          "QML_DISK_CACHE_PATH=${test_home}/${test_name}/qmlcache" "QSG_RHI_DISABLE_DISK_CACHE=1")
        string(REGEX REPLACE "=.*" "" variable "${entry}")
        if(NOT ";${environment}" MATCHES ";${variable}=")
          set_property(TEST ${test_name} ${in_dir} APPEND PROPERTY ENVIRONMENT "${entry}")
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()

# Existing tests, declared centrally (EN-03). New packets call glancelot_test_labels in their
# own cmake file instead of editing this block. Tests with no line here are fast.
# Core tests (registered with or without the viewer):
glancelot_test_labels(selection_export LABELS native process ALONE)   # cmd mklink /J fallback; 5 s for one export
glancelot_test_labels(directory_listing LABELS native process)  # cmd mklink /J
glancelot_test_labels(file_operations LABELS native process)    # std::system mklink /J
if(GLANCELOT_BUILD_VIEWER)
  # Real-QML tests (ui) that also open images (decoder) or run cmd mklink.
  glancelot_test_labels(folder_grid LABELS ui budget native process clipboard)
  glancelot_test_labels(input_ui LABELS ui budget process clipboard)
  glancelot_test_labels(pathbar_ui LABELS ui process)  # openFolder -> viewer.open (decoder)
  glancelot_test_labels(fs_watch_ui LABELS ui)
  glancelot_test_labels(monitor_customization_ui LABELS ui process)
  # Timing budgets.
  glancelot_test_labels(fs_watch_budget LABELS budget process)
  glancelot_test_labels(fs_watch LABELS budget native process)
  glancelot_test_labels(cache LABELS budget process)
  glancelot_test_labels(window_slots LABELS budget native process)
  glancelot_test_labels(recovery_controller LABELS budget process)
  # Real OS shell, trash, subst or a native app window.
  glancelot_test_labels(platform_integration LABELS native process ALONE) # 2 to 3 s for a helper program
  glancelot_test_labels(file_operation_service LABELS native process LOCKS drive-letters)
  glancelot_test_labels(recovery_process LABELS native process LOCKS desktop)
  # Child processes only (still fast).
  glancelot_test_labels(viewer_acceptance LABELS process)
  glancelot_test_labels(thumbnails LABELS process)
  glancelot_test_labels(folder_tree LABELS process)
  glancelot_test_labels(filter LABELS process)
  glancelot_test_labels(io_scheduler LABELS process)
  glancelot_test_labels(copy_move LABELS process)
  glancelot_test_labels(recovery LABELS process)
  glancelot_test_labels(recovery_startup LABELS process ALONE) # 3 to 5 s for a helper program
  # Clipboard through MetadataModel::copySummary/copyGps/copyTag.
  glancelot_test_labels(metadata LABELS clipboard)
endif()
