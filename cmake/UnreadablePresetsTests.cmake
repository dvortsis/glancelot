# PRESETS-UNREADABLE: saved layout presets that can't be read.
if(BUILD_TESTING)
  qt_add_executable(unreadable_presets_tests tests/unreadable_presets_tests.cpp ${GLANCELOT_VIEWER_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp)
  target_include_directories(unreadable_presets_tests PRIVATE include src/app)
  target_link_libraries(unreadable_presets_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(unreadable_presets_tests glancelot-decoder)
  add_test(NAME unreadable_presets COMMAND unreadable_presets_tests -o "${CMAKE_CURRENT_BINARY_DIR}/unreadable_presets-results.txt,txt" -o -,txt)
  set_tests_properties(unreadable_presets PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(unreadable_presets LABELS process)
endif()
