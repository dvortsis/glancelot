# LONG-PATHS: folders and files whose names end in a dot or a space, and very long paths. Every file is made, and removed
# again, inside a folder of the test's own.
if(BUILD_TESTING)
  qt_add_executable(distinct_names_tests tests/distinct_names_tests.cpp tests/system_path_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp)
  target_include_directories(distinct_names_tests PRIVATE include src/app src/core tests)
  target_compile_definitions(distinct_names_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(distinct_names_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Qml Qt6::Test Qt6::Concurrent)
  add_dependencies(distinct_names_tests glancelot-decoder)
  add_test(NAME distinct_names COMMAND distinct_names_tests -o "${CMAKE_CURRENT_BINARY_DIR}/distinct_names-results.txt,txt" -o -,txt)
  set_tests_properties(distinct_names PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(distinct_names LABELS native process LOCKS drive-letters)
  # What the viewer hands to other programs: the clipboard, the file manager and a terminal.
  qt_add_executable(handed_paths_tests tests/handed_paths_tests.cpp tests/system_path_test_support.hpp app/startup_intent.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(handed_paths_tests PRIVATE include src/app tests)
  target_compile_definitions(handed_paths_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(handed_paths_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Test Qt6::Concurrent)
  add_dependencies(handed_paths_tests glancelot-decoder)
  add_test(NAME handed_paths COMMAND handed_paths_tests -o "${CMAKE_CURRENT_BINARY_DIR}/handed-paths-results.txt,txt" -o -,txt)
  set_tests_properties(handed_paths PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(handed_paths LABELS native)
  # Very long paths, and photos in folders whose names end in a dot or a space, through the viewer and its decoder.
  qt_add_executable(long_paths_tests tests/long_paths_tests.cpp tests/system_path_test_support.hpp ${GLANCELOT_VIEWER_SOURCES}
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp)
  target_include_directories(long_paths_tests PRIVATE include src/app tests)
  target_compile_definitions(long_paths_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(long_paths_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Test Qt6::Concurrent)
  add_dependencies(long_paths_tests glancelot-decoder)
  add_test(NAME long_paths COMMAND long_paths_tests -o "${CMAKE_CURRENT_BINARY_DIR}/long-paths-results.txt,txt" -o -,txt)
  set_tests_properties(long_paths PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(long_paths LABELS native process LOCKS drive-letters)
  # The same photos in the operation journal. Restarts itself as a child process that is killed in the middle of a copy.
  qt_add_executable(long_paths_journal_tests tests/long_paths_journal_tests.cpp tests/system_path_test_support.hpp ${GLANCELOT_JOURNAL_SOURCES}
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(long_paths_journal_tests PRIVATE include src/app tests)
  target_link_libraries(long_paths_journal_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_test(NAME long_paths_journal COMMAND long_paths_journal_tests -o "${CMAKE_CURRENT_BINARY_DIR}/long-paths-journal-results.txt,txt" -o -,txt)
  set_tests_properties(long_paths_journal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(long_paths_journal LABELS native process)
  if(WIN32) # what the dialogs say about such paths, through the shipped Main.qml
    qt_add_executable(long_paths_ui_tests tests/long_paths_ui_tests.cpp tests/system_path_test_support.hpp
      ${GLANCELOT_VIEWER_SOURCES}
      ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
      src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
      src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
      src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
      src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
      src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
      src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(long_paths_ui_tests PRIVATE include src/render src/app tests)
    target_compile_definitions(long_paths_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(long_paths_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(long_paths_ui_tests long_paths_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(long_paths_ui_tests long_paths_brand_assets PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(long_paths_ui_tests "long_paths_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    glancelot_attach_monitor_customization(long_paths_ui_tests)
    add_dependencies(long_paths_ui_tests glancelot-decoder)
    add_test(NAME long_paths_ui COMMAND long_paths_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/long_paths_ui-results.txt,txt" -o -,txt)
    set_tests_properties(long_paths_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
    glancelot_test_labels(long_paths_ui LABELS ui process)
  endif()
  # Every place in the sources that writes, renames or removes something asks about the name or has a reason not to.
  qt_add_executable(path_writes_tests tests/path_writes_tests.cpp)
  target_compile_definitions(path_writes_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(path_writes_tests PRIVATE Qt6::Core Qt6::Test)
  add_test(NAME path_writes COMMAND path_writes_tests -o "${CMAKE_CURRENT_BINARY_DIR}/path-writes-results.txt,txt" -o -,txt)
  set_tests_properties(path_writes PROPERTIES TIMEOUT 120)
  glancelot_test_labels(path_writes LABELS native)
endif()
