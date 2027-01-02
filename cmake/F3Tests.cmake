# F3 (F072): a photo's position on a map, in the default browser, and its test. The test never opens a browser.
include_guard(GLOBAL)
target_sources(glancelot PRIVATE src/app/map_link.cpp src/app/map_link.hpp src/app/open_address.hpp)
qt_target_qml_sources(glancelot QML_FILES ui/MapFlow.qml)

if(BUILD_TESTING)
  # GLANCELOT_FS_WATCH_TESTING: a test holds the read of a photo's details.
  qt_add_executable(map_link_ui_tests tests/map_link_ui_tests.cpp tests/metadata_inspector_test_support.hpp
    src/app/map_link.cpp src/app/map_link.hpp
    src/app/about_links.cpp src/app/about_links.hpp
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
  target_include_directories(map_link_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(map_link_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(map_link_ui_tests PRIVATE glancelot_build_info glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(map_link_ui_tests map_link_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(map_link_ui_tests map_link_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/icons/app/dark/glancelot-128.png assets/brand/icons/app/light/glancelot-128.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(map_link_ui_tests "map_link_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(map_link_ui_tests)
  add_dependencies(map_link_ui_tests glancelot-decoder)
  add_test(NAME map_link_ui COMMAND map_link_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/map_link_ui-results.txt,txt" -o -,txt)
  set_tests_properties(map_link_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(map_link_ui LABELS ui process clipboard)
  # So that the switch in the settings and the question are among the texts that are looked at.
  if(TARGET translation_coverage_ui_tests)
    target_sources(translation_coverage_ui_tests PRIVATE src/app/map_link.cpp src/app/map_link.hpp)
  endif()
endif()
