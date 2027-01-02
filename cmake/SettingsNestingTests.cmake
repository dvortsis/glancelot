# SETTINGS-LIMIT: how deep the contents of a settings file may be nested.
if(BUILD_TESTING)
  qt_add_executable(settings_nesting_tests tests/settings_nesting_tests.cpp src/app/settings_nesting.hpp
    ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(settings_nesting_tests PRIVATE include src/app src/render)
  target_link_libraries(settings_nesting_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(settings_nesting_tests settings_nesting_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json)
  glancelot_attach_monitor_customization(settings_nesting_tests)
  add_dependencies(settings_nesting_tests glancelot-decoder)
  add_test(NAME settings_nesting COMMAND settings_nesting_tests -o "${CMAKE_CURRENT_BINARY_DIR}/settings_nesting-results.txt,txt" -o -,txt)
  set_tests_properties(settings_nesting PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 120)
  glancelot_test_labels(settings_nesting LABELS process)
endif()
