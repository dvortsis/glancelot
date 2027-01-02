# MARKS-AT-FORCED-EXIT: marks that wait longer than a moment are written down. Included after cmake/KeptMarksTests.cmake.
include_guard(GLOBAL)
if(BUILD_TESTING)
  # The controller with the real service, journal and decoder. The program also starts itself as a second copy of the app, which ends at a
  # chosen moment.
  qt_add_executable(marks_waiting_tests tests/marks_waiting_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(marks_waiting_tests PRIVATE include src/app tests)
  target_compile_definitions(marks_waiting_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(marks_waiting_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_dependencies(marks_waiting_tests glancelot-decoder)
  add_test(NAME marks_waiting COMMAND marks_waiting_tests -o "${CMAKE_CURRENT_BINARY_DIR}/marks_waiting-results.txt,txt" -o -,txt)
  set_tests_properties(marks_waiting PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(marks_waiting LABELS native process)
endif()
