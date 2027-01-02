# CLOSE-CLEAN-SLOW: closing a window while its last save meets a slow, a busy, a failing or a hanging disk.
# Like tabs_recovery_tests it compiles its own recovery engine with the private fault hooks, so it is marked as attached.
qt_add_executable(close_clean_slow_tests tests/close_clean_slow_tests.cpp
  ${GLANCELOT_VIEWER_SOURCES}
  src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
  ${glancelot_recovery_provider_sources} ${glancelot_recovery_implementation_sources})
target_compile_definitions(close_clean_slow_tests PRIVATE GLANCELOT_RECOVERY_TESTING)
target_include_directories(close_clean_slow_tests PRIVATE include src/app)
target_link_libraries(close_clean_slow_tests PRIVATE glancelot_core glancelot_platform
  Qt6::Gui Qt6::Test Qt6::Concurrent Threads::Threads)
set_property(TARGET close_clean_slow_tests PROPERTY GLANCELOT_RECOVERY_ATTACHED TRUE)
qt_add_resources(close_clean_slow_tests close_clean_slow_catalog PREFIX "/"
  BASE assets FILES assets/themes/catalog.json)
add_test(NAME close_clean_slow COMMAND close_clean_slow_tests
  -o "${CMAKE_CURRENT_BINARY_DIR}/close_clean_slow-results.txt,txt" -o -,txt)
set_tests_properties(close_clean_slow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
glancelot_test_labels(close_clean_slow)
