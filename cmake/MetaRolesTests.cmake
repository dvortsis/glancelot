# A2 META-ROLES. The reader is part of the app too, so it is added outside BUILD_TESTING.
target_sources(glancelot_platform PRIVATE src/app/metadata_keys.cpp src/app/metadata_keys.hpp)
if(BUILD_TESTING)
  # The grid's model reads sort keys through glancelot_platform.
  foreach(target directory_model_tests grid_search_tests grid_density_tests perf_enum_tests)
    target_link_libraries(${target} PRIVATE glancelot_platform)
  endforeach()
  # GLANCELOT_PERF_ENUM_TESTING: the listing's tuning, so that a test decides when rows may show.
  qt_add_executable(meta_roles_tests tests/meta_roles_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
  target_include_directories(meta_roles_tests PRIVATE include src/app tests)
  target_compile_definitions(meta_roles_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING)
  target_link_libraries(meta_roles_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  qt_add_resources(meta_roles_tests meta_roles_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json) # settings_policy needs it
  add_dependencies(meta_roles_tests glancelot-decoder)
  add_test(NAME meta_roles COMMAND meta_roles_tests -o "${CMAKE_CURRENT_BINARY_DIR}/meta_roles-results.txt,txt" -o -,txt)
  set_tests_properties(meta_roles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(meta_roles LABELS budget process)
  # The shipped Main.qml.
  qt_add_executable(meta_roles_ui_tests tests/meta_roles_ui_tests.cpp tests/meta_roles_test_support.hpp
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
  target_include_directories(meta_roles_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(meta_roles_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(meta_roles_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(meta_roles_ui_tests meta_roles_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(meta_roles_ui_tests meta_roles_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(meta_roles_ui_tests "meta_roles_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(meta_roles_ui_tests)
  add_dependencies(meta_roles_ui_tests glancelot-decoder)
  add_test(NAME meta_roles_ui COMMAND meta_roles_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/meta_roles_ui-results.txt,txt" -o -,txt)
  set_tests_properties(meta_roles_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
  glancelot_test_labels(meta_roles_ui LABELS ui process)
endif()
