# ABOUT-PAGE: the About page of the settings with its links and the license texts, and its test through the shipped Main.qml.
# The test never opens a browser. LICENSE and THIRD_PARTY_NOTICES.md are part of the program, so the build needs both files.
include_guard(GLOBAL)
target_sources(glancelot PRIVATE src/app/about_links.cpp src/app/about_links.hpp)
qt_target_qml_sources(glancelot QML_FILES ui/AboutPage.qml ui/AboutTextView.qml)
qt_add_resources(glancelot about_texts PREFIX "/about" FILES LICENSE THIRD_PARTY_NOTICES.md)

if(BUILD_TESTING)
  qt_add_executable(about_page_ui_tests tests/about_page_ui_tests.cpp
    src/app/about_links.cpp src/app/about_links.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(about_page_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(about_page_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(about_page_ui_tests PRIVATE glancelot_build_info glancelot_core glancelot_platform
    Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(about_page_ui_tests about_page_texts PREFIX "/about" FILES LICENSE THIRD_PARTY_NOTICES.md)
  qt_add_resources(about_page_ui_tests about_page_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(about_page_ui_tests about_page_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/icons/app/dark/glancelot-128.png assets/brand/icons/app/light/glancelot-128.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(about_page_ui_tests "about_page_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(about_page_ui_tests)
  add_test(NAME about_page_ui COMMAND about_page_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/about_page_ui-results.txt,txt" -o -,txt)
  set_tests_properties(about_page_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 120)
  glancelot_test_labels(about_page_ui LABELS ui clipboard)
endif()
