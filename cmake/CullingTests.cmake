# C2A: rating and sorting. The controller is part of the app, so it is added outside BUILD_TESTING. It uses the settings, so a program
# that creates one compiles src/app/settings_file.cpp, as every user of GLANCELOT_VIEWER_SOURCES does.
target_sources(glancelot_platform PRIVATE src/app/culling_controller.cpp src/app/culling_controller.hpp
  src/app/kept_marks.cpp src/app/kept_marks.hpp) # MARKS-AT-FORCED-EXIT
if(BUILD_TESTING)
  # On a real journal, with the real decoder and a stand-in for the viewer.
  qt_add_executable(culling_controller_tests tests/culling_controller_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(culling_controller_tests PRIVATE include src/app tests)
  target_compile_definitions(culling_controller_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>"
    GLANCELOT_XMP_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/xmp")
  target_link_libraries(culling_controller_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_dependencies(culling_controller_tests glancelot-decoder)
  add_test(NAME culling_controller COMMAND culling_controller_tests -o "${CMAKE_CURRENT_BINARY_DIR}/culling_controller-results.txt,txt" -o -,txt)
  set_tests_properties(culling_controller PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  glancelot_test_labels(culling_controller LABELS native process)

  # In the shipped Main.qml: the keys, the culling bar and the grid. And apart from them, what takes time in a folder of 20,000 photos.
  set(culling_large_ui_functions allOfThemAreTakenBack portionsAreWrittenWhileTheGridShows)
  foreach(culling_ui IN ITEMS culling_ui culling_large_ui)
    qt_add_executable(${culling_ui}_tests tests/${culling_ui}_tests.cpp tests/culling_ui_support.hpp tests/meta_roles_test_support.hpp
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
    target_include_directories(${culling_ui}_tests PRIVATE include src/app src/render tests)
    target_compile_definitions(${culling_ui}_tests PRIVATE GLANCELOT_FS_WATCH_TESTING GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
      GLANCELOT_XMP_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/xmp")
    target_link_libraries(${culling_ui}_tests PRIVATE glancelot_core glancelot_platform
      Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(${culling_ui}_tests ${culling_ui}_theme PREFIX "/" BASE assets
      FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(${culling_ui}_tests ${culling_ui}_brand PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(${culling_ui}_tests "${culling_ui}_shaders" PREFIX "/shaders"
      FILES src/render/image.vert src/render/image.frag)
    glancelot_attach_monitor_customization(${culling_ui}_tests)
    add_dependencies(${culling_ui}_tests glancelot-decoder)
    add_test(NAME ${culling_ui} COMMAND ${culling_ui}_tests ${${culling_ui}_functions} -o "${CMAKE_CURRENT_BINARY_DIR}/${culling_ui}-results.txt,txt" -o -,txt)
    set_tests_properties(${culling_ui} PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
    glancelot_test_labels(${culling_ui} LABELS ui process)
  endforeach()
  # B8A: a photo that another process hands over while the window waits for its marks (cmake/SingleInstanceTests.cmake is included before).
  target_sources(culling_ui_tests PRIVATE ${glancelot_instance_sources} src/app/open_requests.cpp src/app/open_requests.hpp)
  target_link_libraries(culling_ui_tests PRIVATE Threads::Threads)
  # The same program, apart: 1,000 pairs are rejected and picked. Each of the entries stays under about 200 s.
  add_test(NAME culling_pairs_ui COMMAND culling_large_ui_tests rejectedPairsGetTheirStarsBack
    -o "${CMAKE_CURRENT_BINARY_DIR}/culling_pairs_ui-results.txt,txt" -o -,txt)
  set_tests_properties(culling_pairs_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(culling_pairs_ui LABELS ui process)
  # And apart again: the question of "Delete rejected photos" in a folder of nearly 100,000 files (C2B).
  add_test(NAME culling_question_ui COMMAND culling_large_ui_tests theQuestionInALargeFolder
    -o "${CMAKE_CURRENT_BINARY_DIR}/culling_question_ui-results.txt,txt" -o -,txt)
  set_tests_properties(culling_question_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(culling_question_ui LABELS ui process)
endif()
