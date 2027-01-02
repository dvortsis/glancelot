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
# What exporting and importing settings carries, and a look through the sources for settings that src/app/settings_keys.hpp doesn't list.
find_package(Python3 REQUIRED COMPONENTS Interpreter) # tests/settings_keys_scan.py, standard library only
qt_add_executable(portable_settings_tests tests/portable_settings_tests.cpp src/app/settings_keys.hpp
  src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
  src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
  src/app/favorites_model.cpp include/glancelot/favorites_model.hpp
  ${GLANCELOT_VIEWER_SOURCES}
  src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
target_include_directories(portable_settings_tests PRIVATE include src/app)
target_compile_definitions(portable_settings_tests PRIVATE GLANCELOT_PYTHON="${Python3_EXECUTABLE}" GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(portable_settings_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
add_dependencies(portable_settings_tests glancelot-decoder)
qt_add_resources(portable_settings_tests portable_settings_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json)
add_test(NAME portable_settings COMMAND portable_settings_tests -o "${CMAKE_CURRENT_BINARY_DIR}/portable_settings-results.txt,txt" -o -,txt)
set_tests_properties(portable_settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
glancelot_test_labels(portable_settings LABELS process)
