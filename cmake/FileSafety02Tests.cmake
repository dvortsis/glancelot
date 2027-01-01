# FILE-SAFETY-02: links inside a copied folder, and a source compared at the end of a copy or a move. Runs cmd mklink /J.
qt_add_executable(file_safety_02_tests tests/file_safety_02_tests.cpp tests/copy_safety_test_support.hpp tests/system_path_test_support.hpp)
target_include_directories(file_safety_02_tests PRIVATE include src/app tests)
target_link_libraries(file_safety_02_tests PRIVATE glancelot_core glancelot_platform Qt6::Test)
add_test(NAME file_safety_02 COMMAND file_safety_02_tests -o "${CMAKE_CURRENT_BINARY_DIR}/file_safety_02-results.txt,txt" -o -,txt)
set_tests_properties(file_safety_02 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(file_safety_02 LABELS native process)
# A deletion of very many files planned without a disk, and names that Windows mixes up or keeps for itself.
qt_add_executable(file_safety_02b_tests tests/file_safety_02b_tests.cpp tests/system_path_test_support.hpp
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(file_safety_02b_tests PRIVATE include src/app src/core tests)
target_link_libraries(file_safety_02b_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME file_safety_02b COMMAND file_safety_02b_tests -o "${CMAKE_CURRENT_BINARY_DIR}/file_safety_02b-results.txt,txt" -o -,txt)
set_tests_properties(file_safety_02b PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
glancelot_test_labels(file_safety_02b LABELS native)
