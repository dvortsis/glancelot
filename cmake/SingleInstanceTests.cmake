# B8A: files from the file manager go to the window that was used last, the setting for it, and the tests.
include_guard(GLOBAL)
set(glancelot_instance_sources
  src/app/instance_router.cpp src/app/instance_router.hpp
  src/app/instance_router_line.cpp src/app/instance_router_line.hpp)
set(glancelot_opening_sources
  src/app/open_requests.cpp src/app/open_requests.hpp
  src/app/file_opening.cpp src/app/file_opening.hpp)
set(glancelot_association_sources
  src/app/shell_associations.cpp src/app/shell_associations.hpp
  src/app/file_associations.cpp src/app/file_associations.hpp)
target_sources(glancelot PRIVATE ${glancelot_instance_sources} ${glancelot_opening_sources} ${glancelot_association_sources})
qt_target_qml_sources(glancelot QML_FILES ui/FileOpeningSettings.qml)

if(BUILD_TESTING)
  # The router between real processes: this program as its own child, and the real app. Each run has a folder, and so an endpoint, of its own.
  qt_add_executable(single_instance_tests tests/single_instance_tests.cpp ${glancelot_instance_sources})
  target_include_directories(single_instance_tests PRIVATE include src/app)
  target_link_libraries(single_instance_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test Threads::Threads)
  target_compile_definitions(single_instance_tests PRIVATE GLANCELOT_INSTANCE_TESTING GLANCELOT_APP_PATH="$<TARGET_FILE:glancelot>")
  add_dependencies(single_instance_tests glancelot glancelot-decoder)
  add_test(NAME single_instance COMMAND single_instance_tests -o "${CMAKE_CURRENT_BINARY_DIR}/single_instance-results.txt,txt" -o -,txt)
  set_tests_properties(single_instance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 600
    RUN_SERIAL TRUE) # the real app's own short waits (300 ms) are in it; ALONE says the same once the tests run side by side
  glancelot_test_labels(single_instance LABELS process)

  # The entry in the file manager, in a place of the test's own: a key that it makes and removes on Windows, a temporary folder elsewhere.
  qt_add_executable(shell_associations_tests tests/shell_associations_tests.cpp tests/association_scratch.hpp
    src/app/shell_associations.cpp src/app/shell_associations.hpp)
  target_include_directories(shell_associations_tests PRIVATE include src/app)
  target_link_libraries(shell_associations_tests PRIVATE glancelot_core Qt6::Core Qt6::Test)
  qt_add_resources(shell_associations_tests shell_associations_icon PREFIX "/" BASE assets FILES assets/brand/icons/app/dark/glancelot-256.png)
  add_test(NAME shell_associations COMMAND shell_associations_tests -o "${CMAKE_CURRENT_BINARY_DIR}/shell_associations-results.txt,txt" -o -,txt)
  set_tests_properties(shell_associations PROPERTIES TIMEOUT 120)

  # What a window does with the files, and the setting, through the shipped Main.qml.
  qt_add_executable(file_opening_ui_tests tests/file_opening_ui_tests.cpp
    ${glancelot_instance_sources} ${glancelot_opening_sources} ${glancelot_association_sources}
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(file_opening_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(file_opening_ui_tests PRIVATE GLANCELOT_INSTANCE_TESTING GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(file_opening_ui_tests PRIVATE glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent Threads::Threads)
  qt_add_resources(file_opening_ui_tests file_opening_ui_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(file_opening_ui_tests file_opening_ui_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-256.png assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(file_opening_ui_tests "file_opening_ui_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(file_opening_ui_tests)
  add_dependencies(file_opening_ui_tests glancelot-decoder)
  add_test(NAME file_opening_ui COMMAND file_opening_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/file_opening_ui-results.txt,txt" -o -,txt)
  set_tests_properties(file_opening_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(file_opening_ui LABELS ui process)
endif()
