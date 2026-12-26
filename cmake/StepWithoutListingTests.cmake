# STEP-WITHOUT-LISTING: next and previous go through the order that is known.
if(BUILD_TESTING)
  qt_add_executable(step_without_listing_tests tests/step_without_listing_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp)
  target_include_directories(step_without_listing_tests PRIVATE include src/app tests)
  # The hooks of the folder watcher.
  target_compile_definitions(step_without_listing_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(step_without_listing_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(step_without_listing_tests glancelot-decoder)
  add_test(NAME step_without_listing COMMAND step_without_listing_tests -o "${CMAKE_CURRENT_BINARY_DIR}/step_without_listing-results.txt,txt" -o -,txt)
  set_tests_properties(step_without_listing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(step_without_listing LABELS native process)
endif()
