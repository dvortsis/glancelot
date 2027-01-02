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

  # The view, through the shipped Main.qml.
  qt_add_executable(compare_panes_ui_tests tests/compare_panes_ui_tests.cpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(compare_panes_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(compare_panes_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(compare_panes_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(compare_panes_ui_tests compare_panes_ui_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(compare_panes_ui_tests compare_panes_ui_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(compare_panes_ui_tests "compare_panes_ui_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(compare_panes_ui_tests)
  add_dependencies(compare_panes_ui_tests glancelot-decoder)
  add_test(NAME compare_panes_ui COMMAND compare_panes_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/compare_panes_ui-results.txt,txt" -o -,txt)
  set_tests_properties(compare_panes_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(compare_panes_ui LABELS ui process)
endif()
