# CLEAN-TEXT: names as they are shown. The header has one QObject for QML, so the platform library carries it, as it does key_input.hpp.
include_guard(GLOBAL)
target_sources(glancelot_platform PRIVATE src/app/display_names.hpp src/app/display_text.hpp)
if(BUILD_TESTING)
  qt_add_executable(display_names_tests tests/display_names_tests.cpp)
  target_include_directories(display_names_tests PRIVATE include src/app)
  target_link_libraries(display_names_tests PRIVATE glancelot_platform Qt6::Test)
  add_test(NAME display_names COMMAND display_names_tests -o "${CMAKE_CURRENT_BINARY_DIR}/display_names-results.txt,txt" -o -,txt)
  set_tests_properties(display_names PROPERTIES TIMEOUT 60)

  qt_add_executable(display_names_ui_tests tests/display_names_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(display_names_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(display_names_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(display_names_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(display_names_ui_tests display_names_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(display_names_ui_tests display_names_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(display_names_ui_tests "display_names_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(display_names_ui_tests)
  add_dependencies(display_names_ui_tests glancelot-decoder)
  add_test(NAME display_names_ui COMMAND display_names_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/display_names_ui-results.txt,txt" -o -,txt)
  set_tests_properties(display_names_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 200)
  glancelot_test_labels(display_names_ui LABELS ui process clipboard)
endif()
