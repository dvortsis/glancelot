# C2B: tags and the filter by marks. The controller is in cmake/CullingTests.cmake.
if(BUILD_TESTING)
  qt_add_executable(mark_filter_tests tests/mark_filter_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(mark_filter_tests PRIVATE include src/app tests)
  # GLANCELOT_PERF_ENUM_TESTING: a made-up folder of 100,000 photos.
  target_compile_definitions(mark_filter_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>"
    GLANCELOT_XMP_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/xmp")
  target_link_libraries(mark_filter_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_dependencies(mark_filter_tests glancelot-decoder)
  add_test(NAME mark_filter COMMAND mark_filter_tests -o "${CMAKE_CURRENT_BINARY_DIR}/mark_filter-results.txt,txt" -o -,txt)
  set_tests_properties(mark_filter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  glancelot_test_labels(mark_filter LABELS native process)

  qt_add_executable(mark_filter_ui_tests tests/mark_filter_ui_tests.cpp tests/culling_ui_support.hpp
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
  target_include_directories(mark_filter_ui_tests PRIVATE include src/app src/render tests)
  target_compile_definitions(mark_filter_ui_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(mark_filter_ui_tests PRIVATE glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(mark_filter_ui_tests mark_filter_ui_theme PREFIX "/" BASE assets
    FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(mark_filter_ui_tests mark_filter_ui_brand PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(mark_filter_ui_tests "mark_filter_ui_shaders" PREFIX "/shaders"
    FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(mark_filter_ui_tests)
  add_dependencies(mark_filter_ui_tests glancelot-decoder)
  add_test(NAME mark_filter_ui COMMAND mark_filter_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/mark_filter_ui-results.txt,txt" -o -,txt)
  set_tests_properties(mark_filter_ui PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(mark_filter_ui LABELS ui process clipboard)
endif()
