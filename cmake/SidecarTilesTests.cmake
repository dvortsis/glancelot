# SIDECARS: the .xmp files in the grid, its counts, its filters and Select all, in the shipped Main.qml.
if(BUILD_TESTING)
  qt_add_executable(sidecar_tiles_ui_tests tests/sidecar_tiles_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(sidecar_tiles_ui_tests PRIVATE include src/app src/core src/render tests)
  target_compile_definitions(sidecar_tiles_ui_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(sidecar_tiles_ui_tests PRIVATE glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(sidecar_tiles_ui_tests sidecar_tiles_ui_theme PREFIX "/" BASE assets
    FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(sidecar_tiles_ui_tests sidecar_tiles_ui_brand PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(sidecar_tiles_ui_tests "sidecar_tiles_ui_shaders" PREFIX "/shaders"
    FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(sidecar_tiles_ui_tests)
  add_dependencies(sidecar_tiles_ui_tests glancelot-decoder)
  add_test(NAME sidecar_tiles_ui COMMAND sidecar_tiles_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/sidecar_tiles_ui-results.txt,txt" -o -,txt)
  set_tests_properties(sidecar_tiles_ui PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(sidecar_tiles_ui LABELS ui process)
endif()
