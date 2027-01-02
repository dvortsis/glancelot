# TAB-FILE-NAME: the bars name the open photo with any number of tabs, through the shipped Main.qml and the real decoder.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(tab_file_name_ui_tests tests/tab_file_name_ui_tests.cpp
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
  target_include_directories(tab_file_name_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(tab_file_name_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(tab_file_name_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(tab_file_name_ui_tests tab_file_name_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(tab_file_name_ui_tests tab_file_name_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(tab_file_name_ui_tests "tab_file_name_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(tab_file_name_ui_tests)
  add_dependencies(tab_file_name_ui_tests glancelot-decoder)
  add_test(NAME tab_file_name_ui COMMAND tab_file_name_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/tab_file_name_ui-results.txt,txt" -o -,txt)
  set_tests_properties(tab_file_name_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
  glancelot_test_labels(tab_file_name_ui LABELS ui process)
endif()
