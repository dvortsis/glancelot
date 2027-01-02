# ANIMATION-STREAM: every picture of a long animation is played, read ahead on a worker and within a limit of memory.
if(BUILD_TESTING)
  qt_add_executable(animation_stream_tests tests/animation_stream_tests.cpp)
  target_include_directories(animation_stream_tests PRIVATE include src/app)
  target_link_libraries(animation_stream_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(animation_stream_tests glancelot-decoder) # for the TIFF reader that comes with it
  add_test(NAME animation_stream COMMAND animation_stream_tests -o "${CMAKE_CURRENT_BINARY_DIR}/animation_stream-results.txt,txt" -o -,txt)
  set_tests_properties(animation_stream PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 400 COST 133)

  # The same through the shipped Main.qml: only while the photo can be seen. Sources and environment mirror command_routing.
  qt_add_executable(animation_visibility_ui_tests tests/animation_visibility_ui_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(animation_visibility_ui_tests PRIVATE include src/render)
  target_compile_definitions(animation_visibility_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(animation_visibility_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(animation_visibility_ui_tests animation_visibility_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(animation_visibility_ui_tests animation_visibility_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(animation_visibility_ui_tests "animation_visibility_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(animation_visibility_ui_tests)
  add_dependencies(animation_visibility_ui_tests glancelot-decoder)
  add_test(NAME animation_visibility_ui COMMAND animation_visibility_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/animation_visibility_ui-results.txt,txt" -o -,txt)
  set_tests_properties(animation_visibility_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 120)
  glancelot_test_labels(animation_visibility_ui LABELS ui process)
endif()
