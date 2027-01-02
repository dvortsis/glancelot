# MARKS-AT-FORCED-EXIT: marks that couldn't be written before the app had to close. src/app/kept_marks.cpp is in glancelot_platform, beside
# the culling controller (cmake/CullingTests.cmake).
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/KeptMarks.qml)
if(BUILD_TESTING)
  # The file, the question whether a mark may still be written, and the controller over several starts, with the real service, journal and decoder.
  qt_add_executable(kept_marks_tests tests/kept_marks_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(kept_marks_tests PRIVATE include src/app tests)
  target_compile_definitions(kept_marks_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(kept_marks_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_dependencies(kept_marks_tests glancelot-decoder)
  add_test(NAME kept_marks COMMAND kept_marks_tests -o "${CMAKE_CURRENT_BINARY_DIR}/kept_marks-results.txt,txt" -o -,txt)
  set_tests_properties(kept_marks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(kept_marks LABELS native process)

  # The offer in the shipped Main.qml.
  qt_add_executable(kept_marks_ui_tests tests/kept_marks_ui_tests.cpp tests/culling_ui_support.hpp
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
  target_include_directories(kept_marks_ui_tests PRIVATE include src/app src/render tests)
  target_compile_definitions(kept_marks_ui_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(kept_marks_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(kept_marks_ui_tests kept_marks_ui_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(kept_marks_ui_tests kept_marks_ui_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(kept_marks_ui_tests "kept_marks_ui_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(kept_marks_ui_tests)
  add_dependencies(kept_marks_ui_tests glancelot-decoder)
  add_test(NAME kept_marks_ui COMMAND kept_marks_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/kept_marks_ui-results.txt,txt" -o -,txt)
  set_tests_properties(kept_marks_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(kept_marks_ui LABELS ui process)
endif()
