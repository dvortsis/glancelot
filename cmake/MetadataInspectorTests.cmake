# META-01-FULL: the list of all details in the metadata inspector, and its tests.
include_guard(GLOBAL)
target_sources(glancelot_platform PRIVATE src/app/metadata_inspector_model.cpp src/app/metadata_inspector_model.hpp
  src/app/metadata_tag_names.hpp src/app/metadata_text.hpp src/app/display_text.hpp)
qt_target_qml_sources(glancelot QML_FILES ui/MetadataInspector.qml)

if(BUILD_TESTING)
  # What the parser lists and what the model makes of it. No window.
  qt_add_executable(metadata_inspector_tests tests/metadata_inspector_tests.cpp tests/metadata_inspector_test_support.hpp)
  target_include_directories(metadata_inspector_tests PRIVATE include src/app)
  target_compile_definitions(metadata_inspector_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(metadata_inspector_tests PRIVATE glancelot_platform Qt6::Gui Qt6::Test)
  add_test(NAME metadata_inspector COMMAND metadata_inspector_tests -o "${CMAKE_CURRENT_BINARY_DIR}/metadata_inspector-results.txt,txt" -o -,txt)
  set_tests_properties(metadata_inspector PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
  glancelot_test_labels(metadata_inspector LABELS clipboard)

  # The panel through the shipped Main.qml with the real decoder. GLANCELOT_FS_WATCH_TESTING: a test holds the metadata's own read.
  qt_add_executable(metadata_inspector_ui_tests tests/metadata_inspector_ui_tests.cpp tests/metadata_inspector_test_support.hpp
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
  target_include_directories(metadata_inspector_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(metadata_inspector_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(metadata_inspector_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(metadata_inspector_ui_tests metadata_inspector_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(metadata_inspector_ui_tests metadata_inspector_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(metadata_inspector_ui_tests "metadata_inspector_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(metadata_inspector_ui_tests)
  add_dependencies(metadata_inspector_ui_tests glancelot-decoder)
  add_test(NAME metadata_inspector_ui COMMAND metadata_inspector_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/metadata_inspector_ui-results.txt,txt" -o -,txt)
  set_tests_properties(metadata_inspector_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(metadata_inspector_ui LABELS ui process clipboard)
endif()
