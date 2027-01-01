# NO-NEEDLESS-RESTART: the watcher's first look at a folder leaves a running decode of the same file alone.
if(BUILD_TESTING)
  qt_add_executable(needless_restart_tests tests/needless_restart_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(needless_restart_tests PRIVATE include src/app)
  target_compile_definitions(needless_restart_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(needless_restart_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(needless_restart_tests glancelot-decoder fs_watch_decoder_fixture)
  add_test(NAME needless_restart COMMAND needless_restart_tests -o "${CMAKE_CURRENT_BINARY_DIR}/needless_restart-results.txt,txt" -o -,txt)
  set_tests_properties(needless_restart PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(needless_restart LABELS process)
endif()

# OPEN-BEFORE-THUMBNAILS: no thumbnail starts beside a photo that is being opened, and what the codec holds for one is counted.
if(BUILD_TESTING)
  qt_add_executable(thumbnail_order_tests tests/thumbnail_order_tests.cpp
    src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp)
  target_include_directories(thumbnail_order_tests PRIVATE include src/app)
  target_compile_definitions(thumbnail_order_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(thumbnail_order_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test)
  add_dependencies(thumbnail_order_tests glancelot-decoder)
  add_test(NAME thumbnail_order COMMAND thumbnail_order_tests -o "${CMAKE_CURRENT_BINARY_DIR}/thumbnail_order-results.txt,txt" -o -,txt)
  set_tests_properties(thumbnail_order PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(thumbnail_order LABELS process)
endif()

# GRID-KEEPS-LIST: between Grid and Both the grid keeps its rows and its tiles.
if(BUILD_TESTING)
  qt_add_executable(grid_keeps_list_ui_tests tests/grid_keeps_list_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(grid_keeps_list_ui_tests PRIVATE include src/app src/core src/render tests)
  target_compile_definitions(grid_keeps_list_ui_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(grid_keeps_list_ui_tests PRIVATE glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(grid_keeps_list_ui_tests grid_keeps_list_ui_theme PREFIX "/" BASE assets
    FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(grid_keeps_list_ui_tests grid_keeps_list_ui_brand PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(grid_keeps_list_ui_tests "grid_keeps_list_ui_shaders" PREFIX "/shaders"
    FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(grid_keeps_list_ui_tests)
  add_dependencies(grid_keeps_list_ui_tests glancelot-decoder)
  add_test(NAME grid_keeps_list_ui COMMAND grid_keeps_list_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/grid_keeps_list_ui-results.txt,txt" -o -,txt)
  set_tests_properties(grid_keeps_list_ui PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 180)
  glancelot_test_labels(grid_keeps_list_ui LABELS ui process)
endif()

# DECODER-AHEAD: one decoder process waits for the next photo.
if(BUILD_TESTING)
  qt_add_executable(decoder_ahead_tests tests/decoder_ahead_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(decoder_ahead_tests PRIVATE include src/app)
  target_compile_definitions(decoder_ahead_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(decoder_ahead_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(decoder_ahead_tests glancelot-decoder)
  add_test(NAME decoder_ahead COMMAND decoder_ahead_tests -o "${CMAKE_CURRENT_BINARY_DIR}/decoder_ahead-results.txt,txt" -o -,txt)
  set_tests_properties(decoder_ahead PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(decoder_ahead LABELS process)
endif()
