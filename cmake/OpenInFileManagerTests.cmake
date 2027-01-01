# OPEN-IN-FILE-MANAGER: the worker behind "Reveal in File Manager" and what the viewer says about it. The system is a stand-in,
# so no file manager opens.
if(BUILD_TESTING)
  qt_add_executable(open_in_file_manager_ui_tests tests/open_in_file_manager_ui_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(open_in_file_manager_ui_tests PRIVATE include src/app)
  target_compile_definitions(open_in_file_manager_ui_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(open_in_file_manager_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Test Qt6::Concurrent)
  add_dependencies(open_in_file_manager_ui_tests glancelot-decoder)
  add_test(NAME open_in_file_manager_ui COMMAND open_in_file_manager_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/open_in_file_manager_ui-results.txt,txt" -o -,txt)
  set_tests_properties(open_in_file_manager_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(open_in_file_manager_ui LABELS process)
endif()
