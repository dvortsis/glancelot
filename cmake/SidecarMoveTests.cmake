# SIDECARS: which .xmp files a move and a rename take along, with a real journal. Needs the source list and the helper of OperationJournalTests.cmake.
if(BUILD_TESTING)
  qt_add_executable(sidecar_move_tests tests/sidecar_move_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(sidecar_move_tests PRIVATE include src/app tests)
  target_link_libraries(sidecar_move_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_test(NAME sidecar_move COMMAND sidecar_move_tests -o "${CMAKE_CURRENT_BINARY_DIR}/sidecar_move-results.txt,txt" -o -,txt)
  set_tests_properties(sidecar_move PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(sidecar_move LABELS native)
endif()
