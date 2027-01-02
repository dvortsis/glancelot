# EN-12: focused tests for the shared decoder worker session (src/app/decode_client.*).
# The test executable is also its own fake worker (--fake-worker <scenario> <file>), so every
# protocol fault is scripted without media IO and on every platform.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(decode_client_tests tests/decode_client_tests.cpp
    src/app/decode_client.cpp src/app/decode_client.hpp)
  target_include_directories(decode_client_tests PRIVATE include src/app)
  target_compile_definitions(decode_client_tests PRIVATE GLANCELOT_FS_WATCH_TESTING) # DecodeClient::testMemory
  target_link_libraries(decode_client_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test)
  add_test(NAME decode_client COMMAND decode_client_tests -o "${CMAKE_CURRENT_BINARY_DIR}/decode-client-results.txt,txt" -o -,txt)
  set_tests_properties(decode_client PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(decode_client LABELS process)
endif()
