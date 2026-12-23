# D1A: decode tiers (docs/contracts/DECODE-TIER.md). The worker tests start the real glancelot-decoder; the controller
# tests script a worker through fs_watch_decoder_fixture.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(decode_tier_tests tests/decode_tier_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(decode_tier_tests PRIVATE include src/app)
  target_compile_definitions(decode_tier_tests PRIVATE GLANCELOT_FS_WATCH_TESTING
    GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(decode_tier_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(decode_tier_tests glancelot-decoder fs_watch_decoder_fixture)
  add_test(NAME decode_tier COMMAND decode_tier_tests -o "${CMAKE_CURRENT_BINARY_DIR}/decode-tier-results.txt,txt" -o -,txt)
  set_tests_properties(decode_tier PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(decode_tier LABELS process)
endif()
