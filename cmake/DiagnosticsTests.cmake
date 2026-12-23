# DIAG: the local log and crash file (docs/DIAGNOSTICS.md) and their tests. Included from the root CMakeLists.txt inside
# the GLANCELOT_BUILD_VIEWER block. A library of its own, so any target can use the log categories. Not linked to
# glancelot_core, which slows down every start of the decoder.
add_library(glancelot_diagnostics STATIC src/app/diagnostics.cpp src/app/diagnostics.hpp)
target_include_directories(glancelot_diagnostics PUBLIC src/app)
target_link_libraries(glancelot_diagnostics PUBLIC Qt6::Core PRIVATE Threads::Threads)
if(MSVC)
  target_compile_options(glancelot_diagnostics PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(glancelot_diagnostics PRIVATE -Wall -Wextra -Wpedantic)
endif()
target_link_libraries(glancelot PRIVATE glancelot_diagnostics)
target_link_libraries(glancelot-decoder PRIVATE glancelot_diagnostics)

if(BUILD_TESTING)
  # Starts itself, the app and the decoder as child processes, and crashes them on purpose.
  qt_add_executable(diagnostics_tests tests/diagnostics_tests.cpp)
  target_link_libraries(diagnostics_tests PRIVATE glancelot_diagnostics glancelot_core Qt6::Core Qt6::Gui Qt6::Quick Qt6::Test Threads::Threads)
  target_compile_definitions(diagnostics_tests PRIVATE GLANCELOT_APP_PATH="$<TARGET_FILE:glancelot>"
    GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>" GLANCELOT_TEST_VERSION="${GLANCELOT_VERSION_FULL}")
  # Stands for an interface file of the program.
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-tests/Built.qml" "import QtQml\nQtObject {}\n")
  qt_add_resources(diagnostics_tests diagnostics_built_in PREFIX /diagnostics BASE "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-tests"
    FILES "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-tests/Built.qml")
  add_dependencies(diagnostics_tests glancelot glancelot-decoder)
  add_test(NAME diagnostics COMMAND diagnostics_tests -o "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-results.txt,txt" -o -,txt)
  set_tests_properties(diagnostics PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(diagnostics LABELS process)
endif()
