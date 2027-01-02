# FOLDER-PANEL-OVERLAY: where the folder panel has its own space, in the shipped Main.qml.
if(BUILD_TESTING)
  qt_add_executable(folder_panel_ui_tests tests/folder_panel_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(folder_panel_ui_tests PRIVATE include src/app src/core src/render tests)
  target_compile_definitions(folder_panel_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(folder_panel_ui_tests PRIVATE glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(folder_panel_ui_tests folder_panel_ui_theme PREFIX "/" BASE assets
    FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(folder_panel_ui_tests folder_panel_ui_brand PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(folder_panel_ui_tests "folder_panel_ui_shaders" PREFIX "/shaders"
    FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(folder_panel_ui_tests)
  add_dependencies(folder_panel_ui_tests glancelot-decoder)
  add_test(NAME folder_panel_ui COMMAND folder_panel_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/folder_panel_ui-results.txt,txt" -o -,txt)
  set_tests_properties(folder_panel_ui PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(folder_panel_ui LABELS ui process)
endif()
