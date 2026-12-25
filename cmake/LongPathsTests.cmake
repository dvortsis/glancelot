# LONG-PATHS: folders and files whose names end in a dot or a space, and very long paths. Every file is made, and removed
# again, inside a folder of the test's own.
if(BUILD_TESTING)
  qt_add_executable(distinct_names_tests tests/distinct_names_tests.cpp tests/system_path_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp)
  target_include_directories(distinct_names_tests PRIVATE include src/app src/core tests)
  target_compile_definitions(distinct_names_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(distinct_names_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Qml Qt6::Test Qt6::Concurrent)
  add_dependencies(distinct_names_tests glancelot-decoder)
  add_test(NAME distinct_names COMMAND distinct_names_tests -o "${CMAKE_CURRENT_BINARY_DIR}/distinct_names-results.txt,txt" -o -,txt)
  set_tests_properties(distinct_names PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(distinct_names LABELS native process)
  # What the viewer hands to other programs: the clipboard, the file manager and a terminal.
  qt_add_executable(handed_paths_tests tests/handed_paths_tests.cpp tests/system_path_test_support.hpp app/startup_intent.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(handed_paths_tests PRIVATE include src/app tests)
  target_compile_definitions(handed_paths_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(handed_paths_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Test Qt6::Concurrent)
  add_dependencies(handed_paths_tests glancelot-decoder)
  add_test(NAME handed_paths COMMAND handed_paths_tests -o "${CMAKE_CURRENT_BINARY_DIR}/handed-paths-results.txt,txt" -o -,txt)
  set_tests_properties(handed_paths PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(handed_paths LABELS native)
  # Very long paths, and photos in folders whose names end in a dot or a space, through the viewer and its decoder.
  qt_add_executable(long_paths_tests tests/long_paths_tests.cpp tests/system_path_test_support.hpp ${GLANCELOT_VIEWER_SOURCES}
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(long_paths_tests PRIVATE include src/app tests)
  target_compile_definitions(long_paths_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(long_paths_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Test Qt6::Concurrent)
  add_dependencies(long_paths_tests glancelot-decoder)
  add_test(NAME long_paths COMMAND long_paths_tests -o "${CMAKE_CURRENT_BINARY_DIR}/long-paths-results.txt,txt" -o -,txt)
  set_tests_properties(long_paths PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(long_paths LABELS native process)
  # Every place in the sources that writes, renames or removes something asks about the name or has a reason not to.
  qt_add_executable(path_writes_tests tests/path_writes_tests.cpp)
  target_compile_definitions(path_writes_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(path_writes_tests PRIVATE Qt6::Core Qt6::Test)
  add_test(NAME path_writes COMMAND path_writes_tests -o "${CMAKE_CURRENT_BINARY_DIR}/path-writes-results.txt,txt" -o -,txt)
  set_tests_properties(path_writes PROPERTIES TIMEOUT 120)
  glancelot_test_labels(path_writes LABELS native)
endif()
