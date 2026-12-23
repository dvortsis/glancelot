# B1-FOLLOWUP: what commands act on, the destructive menu rows, closing during a batch and the safe rename. Service cases and the
# shipped Main.qml, and what the commands act on and every way a photo opens in two more programs so that each stays well inside its time limit; sources and environment mirror asset_group_ui.
if(BUILD_TESTING)
  foreach(b1_suite IN ITEMS b1_followup_ui b1_followup_targets_ui b1_followup_opened_ui)
    qt_add_executable(${b1_suite}_tests tests/${b1_suite}_tests.cpp
      ${GLANCELOT_VIEWER_SOURCES}
      ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
      src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
      src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
      src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
      src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
      src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
      src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(${b1_suite}_tests PRIVATE include src/app src/render)
    target_compile_definitions(${b1_suite}_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${b1_suite}_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(${b1_suite}_tests ${b1_suite}_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(${b1_suite}_tests ${b1_suite}_brand_assets PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(${b1_suite}_tests "${b1_suite}_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    glancelot_attach_monitor_customization(${b1_suite}_tests)
    add_dependencies(${b1_suite}_tests glancelot-decoder)
    add_test(NAME ${b1_suite} COMMAND ${b1_suite}_tests -o "${CMAKE_CURRENT_BINARY_DIR}/${b1_suite}-results.txt,txt" -o -,txt)
    set_tests_properties(${b1_suite} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 400)
    glancelot_test_labels(${b1_suite} LABELS ui process)
  endforeach()
  # A1's seam for listings that arrive row by row.
  target_compile_definitions(b1_followup_opened_ui_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING)
  # The long table of ways a photo opens is a test of its own for each pane, with one tab and with one more.
  set_property(TEST b1_followup_opened_ui APPEND PROPERTY ENVIRONMENT "GLANCELOT_B1FU_SPLIT=1")
  foreach(b1_run IN ITEMS Grid:1 Grid:2 Preview:1 Preview:2)
    string(REPLACE ":" ";" b1_run "${b1_run}")
    list(GET b1_run 0 b1_pane)
    list(GET b1_run 1 b1_tabs)
    string(TOLOWER "b1_followup_opened_${b1_pane}_${b1_tabs}_ui" b1_table)
    add_test(NAME ${b1_table} COMMAND b1_followup_opened_ui_tests theOpenedPhotoIsShownAndTakenFromThe${b1_pane}
      -o "${CMAKE_CURRENT_BINARY_DIR}/${b1_table}-results.txt,txt" -o -,txt)
    set_tests_properties(${b1_table} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;GLANCELOT_B1FU_TABS=${b1_tabs}" TIMEOUT 400)
    glancelot_test_labels(${b1_table} LABELS ui process)
  endforeach()
endif()
