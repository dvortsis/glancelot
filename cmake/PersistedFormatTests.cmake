# F6: the settings, window slots, recovery checkpoint and journal that an earlier version wrote (tests/fixtures/persisted).
if(BUILD_TESTING)
  qt_add_executable(persisted_format_tests tests/persisted_format_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_JOURNAL_SOURCES}
    src/app/favorites_model.cpp include/glancelot/favorites_model.hpp
    src/app/file_opening.cpp src/app/file_opening.hpp src/app/map_link.cpp src/app/map_link.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(persisted_format_tests PRIVATE include src/app src/render)
  target_compile_definitions(persisted_format_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(persisted_format_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(persisted_format_tests persisted_format_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json)
  glancelot_attach_monitor_customization(persisted_format_tests)
  add_dependencies(persisted_format_tests glancelot-decoder)
  add_test(NAME persisted_format COMMAND persisted_format_tests -o "${CMAKE_CURRENT_BINARY_DIR}/persisted_format-results.txt,txt" -o -,txt)
  set_tests_properties(persisted_format PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 120)
  glancelot_test_labels(persisted_format LABELS process)
endif()
