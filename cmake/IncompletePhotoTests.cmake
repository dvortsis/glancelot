# INCOMPLETE-PHOTO: photos whose data ends early, in the decoder process and through the shipped Main.qml.
if(BUILD_TESTING)
  qt_add_executable(picture_end_tests tests/picture_end_tests.cpp)
  target_include_directories(picture_end_tests PRIVATE include src/app tests)
  target_compile_definitions(picture_end_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(picture_end_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(picture_end_tests glancelot-decoder)
  add_test(NAME picture_end COMMAND picture_end_tests -o "${CMAKE_CURRENT_BINARY_DIR}/picture_end-results.txt,txt" -o -,txt)
  set_tests_properties(picture_end PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(picture_end LABELS process)

  qt_add_executable(incomplete_photo_ui_tests tests/incomplete_photo_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(incomplete_photo_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(incomplete_photo_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(incomplete_photo_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(incomplete_photo_ui_tests incomplete_photo_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(incomplete_photo_ui_tests incomplete_photo_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(incomplete_photo_ui_tests "incomplete_photo_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(incomplete_photo_ui_tests)
  add_dependencies(incomplete_photo_ui_tests glancelot-decoder)
  add_test(NAME incomplete_photo_ui COMMAND incomplete_photo_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/incomplete_photo_ui-results.txt,txt" -o -,txt)
  set_tests_properties(incomplete_photo_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 200)
  glancelot_test_labels(incomplete_photo_ui LABELS ui process)
endif()
