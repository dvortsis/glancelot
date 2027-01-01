# VIEW-05-07: how a photo looks when the canvas shows it smaller or larger than it is, and the switch for exact pixels.
# view_quality draws on the graphics card and reads the pixels back. On Linux it starts an X server of its own, because Qt's
# offscreen platform has no OpenGL without one. view_quality_ui is the same program with Qt's software renderer: the window only.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(view_quality_tests tests/view_quality_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(view_quality_tests PRIVATE include src/app src/render)
  target_compile_definitions(view_quality_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(view_quality_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(view_quality_tests view_quality_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(view_quality_tests view_quality_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(view_quality_tests "view_quality_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(view_quality_tests)
  add_dependencies(view_quality_tests glancelot-decoder)
  if(UNIX AND NOT APPLE)
    find_program(VIEW_QUALITY_XVFB Xvfb REQUIRED)
    target_compile_definitions(view_quality_tests PRIVATE VIEW_QUALITY_XVFB="${VIEW_QUALITY_XVFB}")
  endif()
  add_test(NAME view_quality COMMAND view_quality_tests -o "${CMAKE_CURRENT_BINARY_DIR}/view-quality-results.txt,txt" -o -,txt)
  set_tests_properties(view_quality PROPERTIES TIMEOUT 200 ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(view_quality LABELS ui native process)
  add_test(NAME view_quality_ui COMMAND view_quality_tests -o "${CMAKE_CURRENT_BINARY_DIR}/view-quality-ui-results.txt,txt" -o -,txt)
  set_tests_properties(view_quality_ui PROPERTIES TIMEOUT 200 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  glancelot_test_labels(view_quality_ui LABELS ui process)
endif()
