# C3: photos side by side (docs/contracts/COMPARE-PANES.md). One test starts the real glancelot-decoder; the others script a
# worker through fs_watch_decoder_fixture. Textures are drawn without a graphics card (Qt's "null" device).
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(compare_panes_tests tests/compare_panes_tests.cpp ${GLANCELOT_VIEWER_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(compare_panes_tests PRIVATE include src/app src/render)
  target_compile_definitions(compare_panes_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(compare_panes_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test Qt6::Concurrent)
  qt_add_shaders(compare_panes_tests "compare_panes_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  add_dependencies(compare_panes_tests glancelot-decoder fs_watch_decoder_fixture)
  add_test(NAME compare_panes COMMAND compare_panes_tests -o "${CMAKE_CURRENT_BINARY_DIR}/compare_panes-results.txt,txt" -o -,txt)
  set_tests_properties(compare_panes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(compare_panes LABELS process)
  # The rules for a folder that changed, with made-up listings: no window, no worker and no file.
  qt_add_executable(compare_follow_tests tests/compare_follow_tests.cpp src/app/compare_follow.cpp src/app/compare_follow.hpp)
  target_include_directories(compare_follow_tests PRIVATE include src/app)
  target_link_libraries(compare_follow_tests PRIVATE glancelot_core Qt6::Core Qt6::Test)
  add_test(NAME compare_follow COMMAND compare_follow_tests -o "${CMAKE_CURRENT_BINARY_DIR}/compare_follow-results.txt,txt" -o -,txt)
  set_tests_properties(compare_follow PROPERTIES TIMEOUT 60)
  # pane_layout.cpp asks compare_panes.hpp which modes are a comparison, and that header has images in it.
  target_link_libraries(pane_layout_tests PRIVATE Qt6::Gui)
endif()
