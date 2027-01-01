# D1A: decode tiers (docs/contracts/DECODE-TIER.md). The worker tests start the real glancelot-decoder; the controller
# tests script a worker through fs_watch_decoder_fixture.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(decode_tier_tests tests/decode_tier_tests.cpp ${GLANCELOT_VIEWER_SOURCES}
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(decode_tier_tests PRIVATE include src/app src/render)
  target_compile_definitions(decode_tier_tests PRIVATE GLANCELOT_FS_WATCH_TESTING
    GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(decode_tier_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test Qt6::Concurrent)
  add_dependencies(decode_tier_tests glancelot-decoder fs_watch_decoder_fixture)
  add_test(NAME decode_tier COMMAND decode_tier_tests -o "${CMAKE_CURRENT_BINARY_DIR}/decode-tier-results.txt,txt" -o -,txt)
  set_tests_properties(decode_tier PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 600)
  glancelot_test_labels(decode_tier LABELS process LOCKS large-photos transfer-sizes)
  # The canvas draws both tiers into a texture that the test reads back. No window is ever shown.
  qt_add_executable(photo_canvas_tests tests/photo_canvas_tests.cpp src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(photo_canvas_tests PRIVATE include src/render)
  target_compile_definitions(photo_canvas_tests PRIVATE GLANCELOT_CANVAS_TESTING) # ImageCanvas::testRefuseTextures
  target_link_libraries(photo_canvas_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test)
  qt_add_shaders(photo_canvas_tests "photo_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  add_test(NAME photo_canvas COMMAND photo_canvas_tests -o "${CMAKE_CURRENT_BINARY_DIR}/photo-canvas-results.txt,txt" -o -,txt)
  set_tests_properties(photo_canvas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()
