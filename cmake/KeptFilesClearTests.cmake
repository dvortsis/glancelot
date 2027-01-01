# KEPT-FILES-CLEAR: many earlier versions of sidecars go to the trash together. The service on a real journal with a fake trash, which starts
# itself as a child that ends in the middle; and the window for kept files in the shipped Main.qml.
if(BUILD_TESTING)
  qt_add_executable(kept_files_clear_tests tests/kept_files_clear_tests.cpp ${GLANCELOT_JOURNAL_SOURCES} src/app/restart_report.cpp src/app/restart_report.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(kept_files_clear_tests PRIVATE include src/app tests)
  target_link_libraries(kept_files_clear_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_test(NAME kept_files_clear COMMAND kept_files_clear_tests -o "${CMAKE_CURRENT_BINARY_DIR}/kept_files_clear-results.txt,txt" -o -,txt)
  set_tests_properties(kept_files_clear PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 600)
  glancelot_test_labels(kept_files_clear LABELS native process)
  glancelot_journal_ui_test(kept_files_clear_ui ${GLANCELOT_JOURNAL_SOURCES} src/app/restart_report.cpp src/app/restart_report.hpp)
endif()
