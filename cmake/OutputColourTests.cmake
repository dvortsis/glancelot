# D4: photos in the colours of the monitor they are on. output_colour draws the canvas and output_colour_app the app's own windows, both
# with the graphics card and, on Linux, on an X server of their own. output_colour_displays moves a window between generated screens.
include_guard(GLOBAL)
if(BUILD_TESTING)
  qt_add_executable(output_colour_tests tests/output_colour_tests.cpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(output_colour_tests PRIVATE include src/app src/render)
  target_compile_definitions(output_colour_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_CANVAS_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(output_colour_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::QuickPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(output_colour_tests output_colour_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(output_colour_tests output_colour_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(output_colour_tests "output_colour_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(output_colour_tests)
  add_dependencies(output_colour_tests glancelot-decoder)
  if(UNIX AND NOT APPLE)
    find_program(OUTPUT_COLOUR_XVFB Xvfb REQUIRED)
    target_compile_definitions(output_colour_tests PRIVATE OUTPUT_COLOUR_XVFB="${OUTPUT_COLOUR_XVFB}")
  endif()
  add_test(NAME output_colour COMMAND output_colour_tests -o "${CMAKE_CURRENT_BINARY_DIR}/output-colour-results.txt,txt" -o -,txt)
  set_tests_properties(output_colour PROPERTIES TIMEOUT 200 ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(output_colour LABELS ui native process)
  add_test(NAME output_colour_app COMMAND output_colour_tests -o "${CMAKE_CURRENT_BINARY_DIR}/output-colour-app-results.txt,txt" -o -,txt)
  set_tests_properties(output_colour_app PROPERTIES TIMEOUT 200 ENVIRONMENT "OUTPUT_COLOUR_PART=app" ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(output_colour_app LABELS ui native process)
  add_test(NAME output_colour_displays COMMAND output_colour_tests -o "${CMAKE_CURRENT_BINARY_DIR}/output-colour-displays-results.txt,txt" -o -,txt)
  set_tests_properties(output_colour_displays PROPERTIES TIMEOUT 200 ENVIRONMENT "OUTPUT_COLOUR_PART=displays" ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=unset:;QT_QUICK_BACKEND=unset:")
  glancelot_test_labels(output_colour_displays LABELS ui native process)
endif()
