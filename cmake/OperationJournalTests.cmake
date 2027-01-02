# B2-SLIM-A: the operation journal engine against generated files and a fake trash. Restarts itself as a child process that is
# killed at a journal step, and runs icacls on Windows.
qt_add_executable(operation_journal_tests tests/operation_journal_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(operation_journal_tests PRIVATE include src/app tests)
target_link_libraries(operation_journal_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME operation_journal COMMAND operation_journal_tests -o "${CMAKE_CURRENT_BINARY_DIR}/operation_journal-results.txt,txt" -o -,txt)
set_tests_properties(operation_journal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(operation_journal LABELS native process)

# B2-SLIM-B2: the three file services recording into a real journal, with a fake trash. Restarts itself as a child process that is
# killed in the middle of an operation.
qt_add_executable(operation_journal_service_tests tests/operation_journal_service_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
  src/app/restart_report.cpp src/app/restart_report.hpp
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(operation_journal_service_tests PRIVATE include src/app tests)
target_link_libraries(operation_journal_service_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME operation_journal_service COMMAND operation_journal_service_tests -o "${CMAKE_CURRENT_BINARY_DIR}/operation_journal_service-results.txt,txt" -o -,txt)
set_tests_properties(operation_journal_service PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(operation_journal_service LABELS native process)

# B2-SLIM-B3: the report service on a real journal, with a fake trash. Restarts itself as a child process that ends during a check.
qt_add_executable(restart_report_tests tests/restart_report_tests.cpp ${GLANCELOT_JOURNAL_SOURCES} src/app/restart_report.cpp src/app/restart_report.hpp
  src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
target_include_directories(restart_report_tests PRIVATE include src/app tests)
target_link_libraries(restart_report_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
add_test(NAME restart_report COMMAND restart_report_tests -o "${CMAKE_CURRENT_BINARY_DIR}/restart_report-results.txt,txt" -o -,txt)
set_tests_properties(restart_report PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
glancelot_test_labels(restart_report LABELS native process)

# B2-SLIM-B3: the file dialogs of the shipped Main.qml with a journal that can't record. The journal and the trash are fakes. The sources
# that glancelot_attach_monitor_customization would add are listed here, because this file is included before it.
function(glancelot_journal_ui_test name)
  set(target ${name}_tests)
  qt_add_executable(${target} tests/${target}.cpp ${ARGN}
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/app/monitor_customization.cpp include/glancelot/monitor_customization.hpp
    src/app/startup_window_geometry.cpp src/app/startup_window_geometry.hpp
    src/render/presentation_window.cpp src/render/presentation_window.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(${target} PRIVATE include src/app src/render tests)
  target_compile_definitions(${target} PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(${target} PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(${target} ${name}_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(${target} ${name}_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(${target} "${name}_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  add_dependencies(${target} glancelot-decoder)
  add_test(NAME ${name} COMMAND ${target} -o "${CMAKE_CURRENT_BINARY_DIR}/${name}-results.txt,txt" -o -,txt)
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(${name} LABELS ui process)
endfunction()
glancelot_journal_ui_test(operation_journal_ui)

# B2-SLIM-B: the window for files kept after an interruption, in the shipped Main.qml.
glancelot_journal_ui_test(restart_report_ui ${GLANCELOT_JOURNAL_SOURCES} src/app/restart_report.cpp src/app/restart_report.hpp)
