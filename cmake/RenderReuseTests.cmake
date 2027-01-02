# D3: what the canvas makes on the graphics card, when it draws, and what happens after the card was lost. Like view_quality it draws
# with the graphics card and, on Linux, starts an X server of its own. render_reuse_app is the same program with the app's own windows.
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/LeftOutPhoto.qml ui/UnseenClosing.qml ui/SpinnerMotion.qml)
if(BUILD_TESTING)
  qt_add_executable(render_reuse_tests tests/render_reuse_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(render_reuse_tests PRIVATE include src/app src/render)
  target_compile_definitions(render_reuse_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_CANVAS_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(render_reuse_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(render_reuse_tests render_reuse_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(render_reuse_tests render_reuse_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(render_reuse_tests "render_reuse_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(render_reuse_tests)
  add_dependencies(render_reuse_tests glancelot-decoder)
  if(UNIX AND NOT APPLE)
    find_program(RENDER_REUSE_XVFB Xvfb REQUIRED)
    target_compile_definitions(render_reuse_tests PRIVATE RENDER_REUSE_XVFB="${RENDER_REUSE_XVFB}")
  endif()
  add_test(NAME render_reuse COMMAND render_reuse_tests -o "${CMAKE_CURRENT_BINARY_DIR}/render-reuse-results.txt,txt" -o -,txt)
  set_tests_properties(render_reuse PROPERTIES TIMEOUT 200 ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(render_reuse LABELS ui native process)
  add_test(NAME render_reuse_app COMMAND render_reuse_tests -o "${CMAKE_CURRENT_BINARY_DIR}/render-reuse-app-results.txt,txt" -o -,txt)
  set_tests_properties(render_reuse_app PROPERTIES TIMEOUT 200 ENVIRONMENT "RENDER_REUSE_PART=app" ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(render_reuse_app LABELS ui native process)
endif()
