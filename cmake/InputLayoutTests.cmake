# E5-REQ (IN-01, IN-06). The shortcut rule is part of the app, so it is added outside BUILD_TESTING.
include_guard(GLOBAL)
target_sources(glancelot_platform PRIVATE src/app/key_input.cpp src/app/key_input.hpp src/app/key_rules.hpp)
target_link_libraries(glancelot_platform PRIVATE Qt6::GuiPrivate) # QKeyMapper::possibleKeys()
if(BUILD_TESTING)
  qt_add_executable(input_layout_ui_tests tests/input_layout_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(input_layout_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(input_layout_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(input_layout_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(input_layout_ui_tests input_layout_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(input_layout_ui_tests input_layout_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(input_layout_ui_tests "input_layout_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(input_layout_ui_tests)
  add_dependencies(input_layout_ui_tests glancelot-decoder)
  add_test(NAME input_layout_ui COMMAND input_layout_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/input_layout_ui-results.txt,txt" -o -,txt)
  set_tests_properties(input_layout_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 200)
  glancelot_test_labels(input_layout_ui LABELS ui process)
endif()
