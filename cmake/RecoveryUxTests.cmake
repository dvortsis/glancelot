# E4 (F061): the buttons of a failed open, and its tests.
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/RecoveryState.qml)

if(BUILD_TESTING)
  # Photos, folders and drives that can't be opened, through the shipped Main.qml with the real decoder. drive_look.hpp and the seams of
  # FS-WATCH-01 hold the answer of a drive back, or make up that it is away.
  qt_add_executable(recovery_ux_ui_tests tests/recovery_ux_ui_tests.cpp
    ${GLANCELOT_CAPABILITY_SOURCES}
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(recovery_ux_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(recovery_ux_ui_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(recovery_ux_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(recovery_ux_ui_tests recovery_ux_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(recovery_ux_ui_tests recovery_ux_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(recovery_ux_ui_tests "recovery_ux_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(recovery_ux_ui_tests)
  add_dependencies(recovery_ux_ui_tests glancelot-decoder)
  add_test(NAME recovery_ux COMMAND recovery_ux_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/recovery_ux-results.txt,txt" -o -,txt)
  set_tests_properties(recovery_ux PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 400)
  glancelot_test_labels(recovery_ux LABELS ui process)
  # Every kind of move while another one waits, about 200 cases in one window.
  add_test(NAME recovery_moves COMMAND recovery_ux_ui_tests everyMoveAfterEveryOther -o "${CMAKE_CURRENT_BINARY_DIR}/recovery_moves-results.txt,txt" -o -,txt)
  set_tests_properties(recovery_moves PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 400)
  glancelot_test_labels(recovery_moves LABELS ui process)
endif()
