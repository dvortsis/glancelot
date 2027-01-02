# Batch 27: what the packets of batch 27 do together and with those of batch 26, in one window of the shipped Main.qml.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(batch27_join_tests tests/batch27_join_tests.cpp tests/culling_ui_support.hpp tests/cloud_files_test_support.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    ${GLANCELOT_JOURNAL_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(batch27_join_tests PRIVATE include src/app src/render tests)
  target_compile_definitions(batch27_join_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_CANVAS_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(batch27_join_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(batch27_join_tests batch27_join_theme PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(batch27_join_tests batch27_join_brand PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(batch27_join_tests "batch27_join_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(batch27_join_tests)
  add_dependencies(batch27_join_tests glancelot-decoder)
  add_test(NAME batch27_join COMMAND batch27_join_tests -o "${CMAKE_CURRENT_BINARY_DIR}/batch27_join-results.txt,txt" -o -,txt)
  set_tests_properties(batch27_join PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
  glancelot_test_labels(batch27_join LABELS ui process)
endif()
