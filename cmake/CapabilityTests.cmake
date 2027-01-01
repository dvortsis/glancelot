# D2 (docs/contracts/CAPABILITY.md): the capability model in the app, and its tests.
include_guard(GLOBAL)
# cmake/Phase2ContractTests.cmake runs qt_wrap_cpp over the frozen header, which takes it out of AUTOMOC. The app and the tests here
# compile the real class and need its moc output (cmake/ResourceLedgerTests.cmake does the same for the ledger).
set_source_files_properties(include/glancelot/capability_model.hpp PROPERTIES SKIP_AUTOMOC OFF)
target_sources(glancelot PRIVATE ${GLANCELOT_CAPABILITY_SOURCES})
qt_target_qml_sources(glancelot QML_FILES ui/CapabilityPage.qml)

if(BUILD_TESTING)
  # The model, the real decoder's answer, a decoder that misbehaves (this program itself), and what fills each section. No window.
  qt_add_executable(capability_tests tests/capability_tests.cpp
    ${GLANCELOT_CAPABILITY_SOURCES}
    ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(capability_tests PRIVATE include src/app src/render)
  target_compile_definitions(capability_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(capability_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  add_dependencies(capability_tests glancelot-decoder)
  add_test(NAME capability COMMAND capability_tests -o "${CMAKE_CURRENT_BINARY_DIR}/capability-results.txt,txt" -o -,txt)
  set_tests_properties(capability PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  glancelot_test_labels(capability LABELS process)

  # Settings, the metadata inspector and the reference window through the shipped Main.qml.
  qt_add_executable(capability_ui_tests tests/capability_ui_tests.cpp
    ${GLANCELOT_CAPABILITY_SOURCES}
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(capability_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(capability_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(capability_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(capability_ui_tests capability_ui_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(capability_ui_tests capability_ui_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(capability_ui_tests "capability_ui_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(capability_ui_tests)
  add_dependencies(capability_ui_tests glancelot-decoder)
  add_test(NAME capability_ui COMMAND capability_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/capability_ui-results.txt,txt" -o -,txt)
  set_tests_properties(capability_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(capability_ui LABELS ui process)
endif()
