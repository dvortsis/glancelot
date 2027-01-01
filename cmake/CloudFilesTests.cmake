# CLOUD-FILES: files that a sync program manages, with a worker that plays its part, and on Windows with a sync root of the test's own.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(cloud_files_tests tests/cloud_files_tests.cpp tests/cloud_files_test_support.hpp tests/cloud_files_shell_delete.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp)
  target_include_directories(cloud_files_tests PRIVATE include src/app tests)
  # The hooks of the folder watcher and of the viewer's workers.
  target_compile_definitions(cloud_files_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(cloud_files_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(cloud_files_tests glancelot-decoder)
  if(WIN32)
    add_executable(cloud_files_provider tests/cloud_files_provider.cpp)
    target_link_libraries(cloud_files_provider PRIVATE cldapi)
    set_target_properties(cloud_files_provider PROPERTIES AUTOMOC OFF WIN32_EXECUTABLE OFF)
    if(MSVC)
      target_compile_options(cloud_files_provider PRIVATE /EHsc /utf-8)
    endif()
    add_dependencies(cloud_files_tests cloud_files_provider)
  endif()
  add_test(NAME cloud_files COMMAND cloud_files_tests -o "${CMAKE_CURRENT_BINARY_DIR}/cloud_files-results.txt,txt" -o -,txt)
  set_tests_properties(cloud_files PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(cloud_files LABELS native process)
  # The shipped Main.qml.
  qt_add_executable(cloud_files_ui_tests tests/cloud_files_ui_tests.cpp tests/cloud_files_test_support.hpp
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
  target_include_directories(cloud_files_ui_tests PRIVATE include src/app src/render tests)
  target_compile_definitions(cloud_files_ui_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(cloud_files_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(cloud_files_ui_tests cloud_files_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(cloud_files_ui_tests cloud_files_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(cloud_files_ui_tests "cloud_files_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(cloud_files_ui_tests)
  add_dependencies(cloud_files_ui_tests glancelot-decoder)
  add_test(NAME cloud_files_ui COMMAND cloud_files_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/cloud_files_ui-results.txt,txt" -o -,txt)
  set_tests_properties(cloud_files_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
  glancelot_test_labels(cloud_files_ui LABELS ui process)
endif()
