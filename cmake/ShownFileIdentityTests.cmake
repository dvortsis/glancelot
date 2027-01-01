# SHOWN-FILE-IDENTITY: the file that was shown, from the listing and the decoder to the services, and through the shipped Main.qml.
if(BUILD_TESTING)
  # FS-WATCH-01's hooks of the viewer, and the listing's (GLANCELOT_PERF_ENUM_TESTING).
  qt_add_executable(shown_file_identity_tests tests/shown_file_identity_tests.cpp tests/copy_safety_test_support.hpp
    ${GLANCELOT_VIEWER_SOURCES} ${GLANCELOT_JOURNAL_SOURCES}
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp
    src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp)
  target_include_directories(shown_file_identity_tests PRIVATE include src/app tests)
  target_compile_definitions(shown_file_identity_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_PERF_ENUM_TESTING)
  target_link_libraries(shown_file_identity_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Qml Qt6::Test Qt6::Concurrent)
  add_dependencies(shown_file_identity_tests glancelot-decoder)
  add_test(NAME shown_file_identity COMMAND shown_file_identity_tests -o "${CMAKE_CURRENT_BINARY_DIR}/shown_file_identity-results.txt,txt" -o -,txt)
  set_tests_properties(shown_file_identity PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(shown_file_identity LABELS native process)

  qt_add_executable(shown_file_identity_ui_tests tests/shown_file_identity_ui_tests.cpp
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
  target_include_directories(shown_file_identity_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(shown_file_identity_ui_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(shown_file_identity_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(shown_file_identity_ui_tests shown_file_identity_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(shown_file_identity_ui_tests shown_file_identity_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(shown_file_identity_ui_tests "shown_file_identity_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(shown_file_identity_ui_tests)
  add_dependencies(shown_file_identity_ui_tests glancelot-decoder)
  add_test(NAME shown_file_identity_ui COMMAND shown_file_identity_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/shown_file_identity_ui-results.txt,txt" -o -,txt)
  set_tests_properties(shown_file_identity_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 400)
  glancelot_test_labels(shown_file_identity_ui LABELS ui process)
endif()
