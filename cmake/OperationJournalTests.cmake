# B2-SLIM-A: the operation journal engine against generated files and a fake trash. Restarts itself as a child process that is
# killed at a journal step, and runs icacls on Windows.
qt_add_executable(operation_journal_tests tests/operation_journal_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(operation_journal_tests PRIVATE include src/app tests)
target_link_libraries(operation_journal_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME operation_journal COMMAND operation_journal_tests -o "${CMAKE_CURRENT_BINARY_DIR}/operation_journal-results.txt,txt" -o -,txt)
set_tests_properties(operation_journal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(operation_journal LABELS native process LOCKS drive-letters)

# B2-SLIM-B2: the three file services recording into a real journal, with a fake trash. Restarts itself as a child process that is
# killed in the middle of an operation.
qt_add_executable(operation_journal_service_tests tests/operation_journal_service_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(operation_journal_service_tests PRIVATE include src/app tests)
target_link_libraries(operation_journal_service_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME operation_journal_service COMMAND operation_journal_service_tests -o "${CMAKE_CURRENT_BINARY_DIR}/operation_journal_service-results.txt,txt" -o -,txt)
set_tests_properties(operation_journal_service PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(operation_journal_service LABELS native process)
