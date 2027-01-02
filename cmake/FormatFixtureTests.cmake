# FMT-FIXTURES: one generated file for each format and variant in tests/format-fixtures.json, decoded as the app does it.
if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter) # scripts/generate-fixture.py, standard library only
  qt_add_executable(format_fixture_tests tests/format_fixture_tests.cpp)
  target_include_directories(format_fixture_tests PRIVATE include src/app)
  target_compile_definitions(format_fixture_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>"
    GLANCELOT_PYTHON="${Python3_EXECUTABLE}" GLANCELOT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(format_fixture_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(format_fixture_tests glancelot-decoder)
  add_test(NAME format_fixtures COMMAND format_fixture_tests -o "${CMAKE_CURRENT_BINARY_DIR}/format_fixtures-results.txt,txt" -o -,txt)
  set_tests_properties(format_fixtures PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(format_fixtures LABELS process)
endif()
