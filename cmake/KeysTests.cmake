# BUTTON-SPACE, BACK-STOPS-FOLDER-STEP, KEY-REPEAT-PAN: what keys and the wheel do.
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/HeldStep.qml) # KEY-REPEAT-PAN
if(BUILD_TESTING)
  # In the shipped Main.qml with the real decoder, one window for all.
  function(glancelot_keys_ui_test name)
    qt_add_executable(${name}_tests tests/${name}_tests.cpp tests/culling_ui_support.hpp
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
    target_include_directories(${name}_tests PRIVATE include src/app src/render tests)
    target_compile_definitions(${name}_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${name}_tests PRIVATE glancelot_core glancelot_platform
      Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(${name}_tests ${name}_theme PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(${name}_tests ${name}_brand PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(${name}_tests "${name}_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    glancelot_attach_monitor_customization(${name}_tests)
    add_dependencies(${name}_tests glancelot-decoder)
    add_test(NAME ${name} COMMAND ${name}_tests -o "${CMAKE_CURRENT_BINARY_DIR}/${name}-results.txt,txt" -o -,txt)
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
    glancelot_test_labels(${name} LABELS ui process ${ARGN})
  endfunction()
  glancelot_keys_ui_test(keys_ui)
endif()
