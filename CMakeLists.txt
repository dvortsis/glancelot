cmake_minimum_required(VERSION 3.24)
project(Glancelot VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
include(GNUInstallDirs)
find_package(Threads REQUIRED)
option(GLANCELOT_BUILD_VIEWER "Build the Qt viewer" ON)
# EN-03: glancelot_test_labels() helper for feature cmake files; include before any add_test.
include(cmake/TestLabels.cmake)
# BUILD-ONCE: at most four links at a time (Ninja only), so that scripts/build.ps1 can compile with every thread.
set_property(GLOBAL APPEND PROPERTY JOB_POOLS glancelot_links=4)
set(CMAKE_JOB_POOL_LINK glancelot_links)
add_library(glancelot_core src/core/navigation.cpp src/core/directory_listing.cpp src/core/file_operations.cpp src/core/perf_trace.cpp)
target_include_directories(glancelot_core PUBLIC include)
if(MSVC)
  target_compile_options(glancelot_core PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(glancelot_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
include(cmake/ExportTests.cmake)
if(BUILD_TESTING)
  # PERF-MEASURE-01: pre-approved core recorder and dedicated test target.
  add_executable(perf_trace_tests tests/perf_trace_tests.cpp)
  target_link_libraries(perf_trace_tests PRIVATE glancelot_core Threads::Threads)
  add_test(NAME perf_trace COMMAND perf_trace_tests)
  add_executable(navigation_tests tests/navigation_tests.cpp)
  target_link_libraries(navigation_tests PRIVATE glancelot_core Threads::Threads)
  add_test(NAME navigation COMMAND navigation_tests)
  add_executable(directory_listing_tests tests/directory_listing_tests.cpp)
  target_link_libraries(directory_listing_tests PRIVATE glancelot_core Threads::Threads)
  add_test(NAME directory_listing COMMAND directory_listing_tests)
  add_executable(file_operations_tests tests/file_operations_tests.cpp)
  target_link_libraries(file_operations_tests PRIVATE glancelot_core Threads::Threads)
  add_test(NAME file_operations COMMAND file_operations_tests)
endif()
if(GLANCELOT_BUILD_VIEWER)
  find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2 ShaderTools Test Concurrent)
  # F054: translation catalogs are compiled with Qt's lrelease when it can be found (the Linguist CMake package is not needed);
  # without it the interface stays English.
  find_program(GLANCELOT_LRELEASE NAMES lrelease lrelease-qt6 HINTS "${Qt6_DIR}/../../../bin" "${Qt6_DIR}/../../../libexec" ENV PATH)
  qt_standard_project_setup(REQUIRES 6.8)
  add_library(glancelot_platform STATIC src/app/platform_integration.cpp include/glancelot/platform_integration.hpp
    src/app/io_scheduler.cpp include/glancelot/io_scheduler.hpp
    src/app/metadata_parser.cpp include/glancelot/metadata_parser.hpp
    src/app/metadata_model.cpp include/glancelot/metadata_model.hpp
    src/app/animation_controller.cpp include/glancelot/animation_controller.hpp
    src/app/mutation_service.cpp include/glancelot/mutation_service.hpp
    src/app/copy_move_service.cpp include/glancelot/copy_move_service.hpp
    src/app/raw_preview.cpp include/glancelot/raw_preview.hpp
    src/app/display_manager.cpp include/glancelot/display_manager.hpp
    src/app/asset_group.cpp include/glancelot/asset_group.hpp src/app/asset_group_internal.hpp # B1
    src/app/numbered_name.cpp src/app/numbered_name.hpp # B1
    src/app/asset_snapshot.cpp src/app/file_name_rules.cpp # apart from the services, so that the decoder stays small
    # E1: RESOURCE-LEDGER
    src/app/resource_ledger.cpp include/glancelot/resource_ledger.hpp src/app/resource_ledger_setup.hpp
    src/app/resource_limit_probe.cpp src/app/resource_limit_probe.hpp)
  target_include_directories(glancelot_platform PUBLIC include)
  target_link_libraries(glancelot_platform PUBLIC Qt6::Core Qt6::Gui Qt6::Concurrent)
  target_link_libraries(glancelot_platform PUBLIC glancelot_core) # B1: asset grouping uses snapshotTarget
  if(WIN32)
    target_link_libraries(glancelot_platform PUBLIC shell32 ole32)
  endif()
  include(cmake/ViewerSources.cmake)
  qt_add_executable(glancelot app/main.cpp ${GLANCELOT_VIEWER_SOURCES} src/app/theme_manager.cpp include/glancelot/theme_manager.hpp src/render/presentation_window.cpp src/render/presentation_window.hpp src/render/image_canvas.cpp src/render/image_canvas.hpp
    src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/thumbnail_provider.cpp src/app/thumbnail_provider.hpp src/app/thumbnail_id.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/window_slot.cpp include/glancelot/window_slot.hpp
    src/app/favorites_model.cpp include/glancelot/favorites_model.hpp
    src/app/folder_history.cpp include/glancelot/folder_history.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp src/app/file_operation_wiring.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/restart_report.cpp src/app/restart_report.hpp) # B2-SLIM-B
  target_include_directories(glancelot PRIVATE include src/render src/app)
  target_link_libraries(glancelot PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Concurrent)
  include(cmake/StartupWindowGeometryTests.cmake)
  set_source_files_properties(ui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
  qt_add_qml_module(glancelot URI Glancelot VERSION 1.0 QML_FILES ui/Main.qml ui/Theme.qml ui/ThemePicker.qml ui/Filmstrip.qml ui/FolderTree.qml ui/PhotoGrid.qml
    ui/PaneArrangement.qml ui/SettingsDialog.qml ui/SettingRow.qml ui/UiButton.qml ui/UiComboBox.qml ui/UiDialog.qml ui/UiIcon.qml ui/UiScrollBar.qml ui/UiSwitch.qml ui/UiTextField.qml ui/DeleteFlow.qml ui/ShortcutCheatSheet.qml ui/MetadataHud.qml ui/AnimationBar.qml ui/RenameFlow.qml ui/TransferHud.qml ui/CommandMenuItem.qml ui/ShortcutRecorder.qml
    ui/CompareFlow.qml ui/CompareView.qml # C3
    ui/AssetCompanions.qml ui/TransferFlow.qml ui/UiRadioButton.qml ui/RatingBadge.qml # B1, RATING-BADGE
    ui/ChoiceButton.qml # E6-PART2
    ui/RestartReport.qml # B2-SLIM-B
    ui/CullingBar.qml ui/MarkGlyph.qml ui/MarkChips.qml ui/LabelMark.qml ui/SavingMarks.qml # C2A
    ui/MarkFilterMenu.qml ui/ShownPhotos.qml) # C2B
  # Interface typefaces (SIL OFL 1.1, assets/fonts/geist/OFL.txt), registered at startup.
  set(ui_fonts assets/fonts/geist/Geist-Light.ttf assets/fonts/geist/Geist-Regular.ttf assets/fonts/geist/Geist-Medium.ttf assets/fonts/geist/Geist-SemiBold.ttf assets/fonts/geist/GeistMono-Regular.ttf)
  qt_add_resources(glancelot ui_fonts PREFIX "/" BASE assets FILES ${ui_fonts})
  file(GLOB_RECURSE brand_resources RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/assets" "assets/brand/icons/*.png" "assets/brand/icons/*.svg" "assets/brand/mascots/transparent/01_mascot_standing.png")
  qt_add_resources(glancelot brand_assets PREFIX "/" BASE assets FILES assets/themes/catalog.json)
  foreach(asset IN LISTS brand_resources)
    list(APPEND brand_files "assets/${asset}")
  endforeach()
  qt_add_resources(glancelot brand_images PREFIX "/" BASE assets FILES ${brand_files})
  if(WIN32)
    enable_language(RC)
    target_sources(glancelot PRIVATE app/glancelot.rc)
  endif()
  # REL-01: build provenance (docs/RELEASING.md "Build provenance"). The version is project() plus GLANCELOT_VERSION_SUFFIX;
  # the Git SHA, one UTC build time and the build kind live in one generated translation unit (src/app/build_info.*), so a
  # new commit rebuilds that file only. A release or rc build without a SHA fails here, at configure time.
  include(cmake/Provenance.cmake)
  glancelot_add_build_info(glancelot_build_info)
  target_link_libraries(glancelot PRIVATE glancelot_build_info)
  qt_target_qml_sources(glancelot QML_FILES ui/AboutBuildInfo.qml)
  qt_target_qml_sources(glancelot QML_FILES ui/ChangedPhotoNotice.qml)
  if(WIN32)
    glancelot_provenance_windows_rc(glancelot_version_rc)
    target_sources(glancelot PRIVATE "${glancelot_version_rc}")
  endif()
  file(GLOB glancelot_ts "${CMAKE_CURRENT_SOURCE_DIR}/translations/glancelot_*.ts")
  if(GLANCELOT_LRELEASE AND glancelot_ts)
    set(glancelot_qm)
    foreach(ts IN LISTS glancelot_ts)
      get_filename_component(name "${ts}" NAME_WE)
      set(qm "${CMAKE_CURRENT_BINARY_DIR}/translations/${name}.qm")
      add_custom_command(OUTPUT "${qm}" COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/translations"
        COMMAND "${GLANCELOT_LRELEASE}" "${ts}" -qm "${qm}" DEPENDS "${ts}" VERBATIM)
      list(APPEND glancelot_qm "${qm}")
    endforeach()
    set_source_files_properties(${glancelot_qm} PROPERTIES GENERATED TRUE)
    qt_add_resources(glancelot glancelot_translations PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}/translations" FILES ${glancelot_qm})
  endif()
  qt_add_shaders(glancelot "canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  qt_add_executable(glancelot-decoder src/worker/main.cpp)
  target_include_directories(glancelot-decoder PRIVATE include)
  target_link_libraries(glancelot-decoder PRIVATE glancelot_platform Qt6::Core Qt6::Gui)
  include(cmake/RecoverySources.cmake)
  if(BUILD_TESTING)
    qt_add_executable(acceptance_tests tests/acceptance_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(acceptance_tests PRIVATE include)
    target_link_libraries(acceptance_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(acceptance_tests glancelot-decoder)
    add_test(NAME viewer_acceptance COMMAND acceptance_tests -o "${CMAKE_CURRENT_BINARY_DIR}/acceptance-results.txt,txt" -o -,txt)
    set_tests_properties(viewer_acceptance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    qt_add_executable(thumbnail_tests tests/thumbnail_tests.cpp src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp src/app/thumbnail_provider.cpp src/app/thumbnail_provider.hpp)
    target_include_directories(thumbnail_tests PRIVATE include src/app)
    target_compile_definitions(thumbnail_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
    target_link_libraries(thumbnail_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::Gui Qt6::Test)
    add_dependencies(thumbnail_tests glancelot-decoder)
    add_test(NAME thumbnails COMMAND thumbnail_tests -o "${CMAKE_CURRENT_BINARY_DIR}/thumbnails-results.txt,txt" -o -,txt)
    set_tests_properties(thumbnails PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
    qt_add_executable(folder_tree_tests tests/folder_tree_tests.cpp src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(folder_tree_tests PRIVATE include)
    target_link_libraries(folder_tree_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(folder_tree_tests glancelot-decoder)
    add_test(NAME folder_tree COMMAND folder_tree_tests -o "${CMAKE_CURRENT_BINARY_DIR}/folder_tree-results.txt,txt" -o -,txt)
    set_tests_properties(folder_tree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
    qt_add_executable(pane_layout_tests tests/pane_layout_tests.cpp src/app/pane_layout.cpp include/glancelot/pane_layout.hpp src/app/settings_file.cpp include/glancelot/settings_file.hpp)
    target_include_directories(pane_layout_tests PRIVATE include src/app)
    target_link_libraries(pane_layout_tests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME pane_layout COMMAND pane_layout_tests -o "${CMAKE_CURRENT_BINARY_DIR}/pane_layout-results.txt,txt" -o -,txt)
    qt_add_executable(window_slot_tests tests/window_slot_tests.cpp src/app/window_slot.cpp include/glancelot/window_slot.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(window_slot_tests PRIVATE include)
    target_link_libraries(window_slot_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(window_slot_tests glancelot-decoder)
    add_test(NAME window_slots COMMAND window_slot_tests -o "${CMAKE_CURRENT_BINARY_DIR}/window_slots-results.txt,txt" -o -,txt)
    set_tests_properties(window_slots PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
    qt_add_executable(grid_ui_tests tests/grid_ui_tests.cpp
      ${GLANCELOT_VIEWER_SOURCES}
      ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
      src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
      src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
      src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
      src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
      src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
      src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(grid_ui_tests PRIVATE include src/render)
    target_compile_definitions(grid_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(grid_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(grid_ui_tests grid_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(grid_ui_tests grid_brand_assets PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(grid_ui_tests "grid_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    add_dependencies(grid_ui_tests glancelot-decoder)
    add_test(NAME folder_grid COMMAND grid_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/folder_grid-results.txt,txt" -o -,txt)
    set_tests_properties(folder_grid PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 600)
    # INPUT-02: scoped keys, chords, holds, wheel matrix and context menus (its own file; grid_ui_tests stays untouched).
    qt_add_executable(input_ui_tests tests/input_ui_tests.cpp
      ${GLANCELOT_VIEWER_SOURCES}
      ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
      src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
      src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
      src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
      src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
      src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
      src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(input_ui_tests PRIVATE include src/render)
    target_compile_definitions(input_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(input_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(input_ui_tests input_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(input_ui_tests input_brand_assets PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(input_ui_tests "input_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    add_dependencies(input_ui_tests glancelot-decoder)
    add_test(NAME input_ui COMMAND input_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/input_ui-results.txt,txt" -o -,txt)
    set_tests_properties(input_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
    # F002: breadcrumbs and path completion (its own file; grid_ui_tests stays untouched).
    qt_add_executable(pathbar_ui_tests tests/pathbar_ui_tests.cpp
      ${GLANCELOT_VIEWER_SOURCES}
      ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
      src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
      src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
      src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
      src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
      src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
      src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(pathbar_ui_tests PRIVATE include src/render)
    target_compile_definitions(pathbar_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(pathbar_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
    qt_add_resources(pathbar_ui_tests input_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
    qt_add_resources(pathbar_ui_tests input_brand_assets PREFIX "/" BASE assets FILES
      assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
      assets/brand/mascots/transparent/01_mascot_standing.png)
    qt_add_shaders(pathbar_ui_tests "input_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    add_dependencies(pathbar_ui_tests glancelot-decoder)
    add_test(NAME pathbar_ui COMMAND pathbar_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/pathbar_ui-results.txt,txt" -o -,txt)
    set_tests_properties(pathbar_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 240)
    qt_add_executable(file_operation_service_tests tests/file_operation_service_tests.cpp src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
    target_include_directories(file_operation_service_tests PRIVATE include src/app)
    target_link_libraries(file_operation_service_tests PRIVATE glancelot_core Qt6::Core Qt6::Test Qt6::Concurrent)
    add_test(NAME file_operation_service COMMAND file_operation_service_tests -o "${CMAKE_CURRENT_BINARY_DIR}/file_operation_service-results.txt,txt" -o -,txt)
    set_tests_properties(file_operation_service PROPERTIES TIMEOUT 120)
    qt_add_executable(directory_model_tests tests/directory_model_tests.cpp src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
    target_include_directories(directory_model_tests PRIVATE include src/app)
    target_link_libraries(directory_model_tests PRIVATE glancelot_core Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_test(NAME directory_model COMMAND directory_model_tests -o "${CMAKE_CURRENT_BINARY_DIR}/directory_model-results.txt,txt" -o -,txt)
    set_tests_properties(directory_model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    qt_add_executable(canvas_tests tests/canvas_tests.cpp src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(canvas_tests PRIVATE src/render)
    target_link_libraries(canvas_tests PRIVATE glancelot_core Qt6::Quick Qt6::GuiPrivate Qt6::Test)
    add_test(NAME viewport COMMAND canvas_tests -o "${CMAKE_CURRENT_BINARY_DIR}/viewport-results.txt,txt" -o -,txt)
    set_tests_properties(viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(theme_tests tests/theme_tests.cpp src/app/theme_manager.cpp include/glancelot/theme_manager.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(theme_tests PRIVATE include)
    target_compile_definitions(theme_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(theme_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    qt_add_resources(theme_tests theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json)
    add_test(NAME themes COMMAND theme_tests -o "${CMAKE_CURRENT_BINARY_DIR}/themes-results.txt,txt" -o -,txt)
    set_tests_properties(themes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(platform_integration_tests tests/platform_integration_tests.cpp)
    target_include_directories(platform_integration_tests PRIVATE include)
    include(cmake/PlatformTestFixtures.cmake)
    add_test(NAME platform_integration COMMAND platform_integration_tests
      -o "${CMAKE_CURRENT_BINARY_DIR}/platform-integration-results.txt,txt" -o -,txt)
    set_tests_properties(platform_integration PROPERTIES TIMEOUT 30)
    qt_add_executable(grid_search_tests tests/grid_search_tests.cpp src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
    target_include_directories(grid_search_tests PRIVATE include src/app)
    target_link_libraries(grid_search_tests PRIVATE glancelot_core Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_test(NAME grid_search COMMAND grid_search_tests -o "${CMAKE_CURRENT_BINARY_DIR}/grid_search-results.txt,txt" -o -,txt)
    set_tests_properties(grid_search PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(grid_density_tests tests/grid_density_tests.cpp src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
    target_include_directories(grid_density_tests PRIVATE include src/app)
    target_link_libraries(grid_density_tests PRIVATE glancelot_core Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_test(NAME grid_density COMMAND grid_density_tests -o "${CMAKE_CURRENT_BINARY_DIR}/grid_density-results.txt,txt" -o -,txt)
    set_tests_properties(grid_density PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(ui_settings_tests tests/ui_settings_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(ui_settings_tests PRIVATE include src/app)
    target_link_libraries(ui_settings_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(ui_settings_tests glancelot-decoder)
    add_test(NAME ui_settings COMMAND ui_settings_tests -o "${CMAKE_CURRENT_BINARY_DIR}/ui_settings-results.txt,txt" -o -,txt)
    set_tests_properties(ui_settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    include(cmake/FSWatchTests.cmake)
    qt_add_executable(favorites_tests tests/favorites_tests.cpp src/app/favorites_model.cpp include/glancelot/favorites_model.hpp src/app/settings_file.cpp include/glancelot/settings_file.hpp)
    target_include_directories(favorites_tests PRIVATE include src/app)
    target_link_libraries(favorites_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(favorites_tests glancelot-decoder)
    add_test(NAME favorites COMMAND favorites_tests -o "${CMAKE_CURRENT_BINARY_DIR}/favorites-results.txt,txt" -o -,txt)
    set_tests_properties(favorites PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(folder_history_tests tests/folder_history_tests.cpp src/app/folder_history.cpp include/glancelot/folder_history.hpp)
    target_include_directories(folder_history_tests PRIVATE include src/app)
    target_link_libraries(folder_history_tests PRIVATE glancelot_core Qt6::Gui Qt6::Test)
    add_test(NAME folder_history COMMAND folder_history_tests -o "${CMAKE_CURRENT_BINARY_DIR}/folder_history-results.txt,txt" -o -,txt)
    set_tests_properties(folder_history PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(shortcuts_help_tests tests/shortcuts_help_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(shortcuts_help_tests PRIVATE include src/app)
    target_link_libraries(shortcuts_help_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(shortcuts_help_tests glancelot-decoder)
    add_test(NAME shortcuts_help COMMAND shortcuts_help_tests -o "${CMAKE_CURRENT_BINARY_DIR}/shortcuts_help-results.txt,txt" -o -,txt)
    set_tests_properties(shortcuts_help PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(filter_tests tests/filter_tests.cpp src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(filter_tests PRIVATE include src/app)
    target_link_libraries(filter_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(filter_tests glancelot-decoder)
    add_test(NAME filter COMMAND filter_tests -o "${CMAKE_CURRENT_BINARY_DIR}/filter-results.txt,txt" -o -,txt)
    set_tests_properties(filter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    qt_add_executable(cache_tests tests/cache_tests.cpp src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(cache_tests PRIVATE include src/app)
    target_link_libraries(cache_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(cache_tests glancelot-decoder)
    target_compile_definitions(cache_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
    add_test(NAME cache COMMAND cache_tests -o "${CMAKE_CURRENT_BINARY_DIR}/cache-results.txt,txt" -o -,txt)
    set_tests_properties(cache PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
    qt_add_executable(io_scheduler_tests tests/io_scheduler_tests.cpp src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp ${GLANCELOT_VIEWER_SOURCES} src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
    target_include_directories(io_scheduler_tests PRIVATE include src/app)
    target_compile_definitions(io_scheduler_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
    target_link_libraries(io_scheduler_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(io_scheduler_tests glancelot-decoder)
    add_test(NAME io_scheduler COMMAND io_scheduler_tests -o "${CMAKE_CURRENT_BINARY_DIR}/io_scheduler-results.txt,txt" -o -,txt)
    set_tests_properties(io_scheduler PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    qt_add_executable(metadata_tests tests/metadata_tests.cpp)
    target_include_directories(metadata_tests PRIVATE include src/app)
    target_link_libraries(metadata_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_test(NAME metadata COMMAND metadata_tests -o "${CMAKE_CURRENT_BINARY_DIR}/metadata-results.txt,txt" -o -,txt)
    set_tests_properties(metadata PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    qt_add_executable(animation_tests tests/animation_tests.cpp)
    target_include_directories(animation_tests PRIVATE include src/app)
    target_link_libraries(animation_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(animation_tests glancelot-decoder)
    add_test(NAME animation COMMAND animation_tests -o "${CMAKE_CURRENT_BINARY_DIR}/animation-results.txt,txt" -o -,txt)
    set_tests_properties(animation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    qt_add_executable(mutation_tests tests/mutation_tests.cpp src/app/folder_history.cpp include/glancelot/folder_history.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(mutation_tests PRIVATE include src/app)
    target_link_libraries(mutation_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(mutation_tests glancelot-decoder)
    add_test(NAME mutation COMMAND mutation_tests -o "${CMAKE_CURRENT_BINARY_DIR}/mutation-results.txt,txt" -o -,txt)
    set_tests_properties(mutation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    qt_add_executable(copy_move_tests tests/copy_move_tests.cpp src/app/folder_history.cpp include/glancelot/folder_history.hpp ${GLANCELOT_VIEWER_SOURCES})
    target_include_directories(copy_move_tests PRIVATE include src/app)
    target_link_libraries(copy_move_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(copy_move_tests glancelot-decoder)
    add_test(NAME copy_move COMMAND copy_move_tests -o "${CMAKE_CURRENT_BINARY_DIR}/copy_move-results.txt,txt" -o -,txt)
    set_tests_properties(copy_move PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    include(cmake/CopySafetyTests.cmake) # COPY-SAFETY-01 round 1
    include(cmake/OperationJournalTests.cmake) # B2-SLIM-A
    qt_add_executable(format_tests tests/format_tests.cpp)
    target_include_directories(format_tests PRIVATE include src/app)
    target_compile_definitions(format_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
    target_link_libraries(format_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
    add_dependencies(format_tests glancelot-decoder)
    add_test(NAME format COMMAND format_tests -o "${CMAKE_CURRENT_BINARY_DIR}/format-results.txt,txt" -o -,txt)
    set_tests_properties(format PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    qt_add_executable(monitor_output_tests tests/monitor_output_tests.cpp
      ${GLANCELOT_VIEWER_SOURCES}
      src/render/presentation_window.cpp src/render/presentation_window.hpp
      src/render/image_canvas.cpp src/render/image_canvas.hpp)
    target_include_directories(monitor_output_tests PRIVATE include src/app src/render)
    target_link_libraries(monitor_output_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::Test Qt6::Concurrent)
    qt_add_shaders(monitor_output_tests "monitor_output_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
    add_dependencies(monitor_output_tests glancelot-decoder)
    add_test(NAME monitor_output COMMAND monitor_output_tests -o "${CMAKE_CURRENT_BINARY_DIR}/monitor_output-results.txt,txt" -o -,txt)
    set_tests_properties(monitor_output PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    include(cmake/RecoveryTests.cmake)
    include(cmake/TabsRecoveryTests.cmake)
    include(cmake/CloseCleanSlowTests.cmake) # CLOSE-CLEAN-SLOW
    include(cmake/Phase2ContractTests.cmake)
  endif()
  # MONITOR-CUSTOM-01 production wiring is required independently of BUILD_TESTING.
  include(cmake/MonitorCustomization.cmake)
  if(BUILD_TESTING)
    include(cmake/CommandRoutingTests.cmake) # EN-06; needs the monitor-customization helper above
    include(cmake/CommandHandlersTests.cmake) # EN-07; needs the same helper
    include(cmake/PerfEnumTests.cmake) # A1 PERF-ENUM + F016
  endif()
  include(cmake/ReferencePinTests.cmake)
  include(cmake/LastingNoticeTests.cmake) # COPY-DURABLE
  include(cmake/AssetGroupTests.cmake) # B1; also adds src/app/asset_group.cpp to glancelot_platform
  include(cmake/B1FollowupTests.cmake)
  include(cmake/ExportUiTests.cmake) # B3 (F070)
  include(cmake/E6Tests.cmake) # E6 (F052/F053)
  include(cmake/StackConfirmTests.cmake)
  include(cmake/SingleInstanceTests.cmake) # B8A
  include(cmake/ProvenanceTests.cmake) # REL-01
  include(cmake/OwnPluginsTests.cmake) # OWN-PLUGINS-FIRST
  include(cmake/ResourceLedgerTests.cmake) # E1
  include(cmake/CapabilityTests.cmake) # D2
  include(cmake/RecoveryUxTests.cmake) # E4
  include(cmake/ReaderLimitsTests.cmake) # READER-LIMITS
  include(cmake/LongPathsTests.cmake) # LONG-PATHS
  include(cmake/SafetyTests.cmake) # SAFETY-01
  include(cmake/DiagnosticsFolderTests.cmake) # DIAG-OPEN-FOLDER
  include(cmake/En12Tests.cmake) # EN-12 (lead grant)
  include(cmake/DecodeTierTests.cmake) # D1A
  include(cmake/BudgetSelfTest.cmake) # GATE-HERMETIC
  include(cmake/FailedOpenTests.cmake) # FAILED-OPEN-CLEAR
  include(cmake/XmpTests.cmake) # C1A
  include(cmake/SidecarTests.cmake) # C1B; also adds src/app/sidecar_service.cpp to glancelot_platform
  include(cmake/KeptFilesClearTests.cmake) # KEPT-FILES-CLEAR; needs the helper of OperationJournalTests.cmake
  include(cmake/DiagnosticsTests.cmake) # DIAG
  include(cmake/TabFileNameTests.cmake) # TAB-FILE-NAME
  include(cmake/InfoPaneTests.cmake) # INFO-PANE-FIX
  include(cmake/MetadataInspectorTests.cmake) # META-01-FULL; also adds src/app/metadata_inspector_model.cpp to glancelot_platform
  include(cmake/DockerStartTests.cmake) # DOCKER-START
  include(cmake/FormatFixtureTests.cmake) # FMT-FIXTURES
  include(cmake/MetaRolesTests.cmake) # A2; also adds src/app/metadata_keys.cpp to glancelot_platform
  include(cmake/StepWithoutListingTests.cmake) # STEP-WITHOUT-LISTING
  include(cmake/FormatGapsTests.cmake) # FORMAT-GAPS
  include(cmake/OpenFilterTests.cmake) # OPEN-FILTER-STRINGS
  include(cmake/CommandListTests.cmake) # COMMAND-LIST-ENTER
  include(cmake/ShortcutsHelpUiTests.cmake) # CHEATSHEET-LABELS
  include(cmake/GifClearPixelsTests.cmake) # GIF-CLEAR-PIXELS
  include(cmake/AnimationStreamTests.cmake) # ANIMATION-STREAM
  include(cmake/RatingBadgeTests.cmake) # RATING-BADGE
  include(cmake/DialogFrameTests.cmake) # DIALOG-FRAME
  include(cmake/AboutPageTests.cmake) # ABOUT-PAGE
  include(cmake/BackdropKeepTests.cmake) # BACKGROUND-PRESET-KEEP
  include(cmake/HiddenItemsTests.cmake) # A7A
  include(cmake/SidecarTilesTests.cmake) # SIDECARS
  include(cmake/SidecarMoveTests.cmake) # SIDECARS; needs the helper of OperationJournalTests.cmake
  include(cmake/SidecarDefaultTests.cmake) # SIDECARS; needs the helper of OperationJournalTests.cmake
  include(cmake/InputLayoutTests.cmake) # E5-REQ; also adds src/app/key_input.cpp to glancelot_platform
  include(cmake/OpenInFileManagerTests.cmake) # OPEN-IN-FILE-MANAGER
  include(cmake/ExportQuestionTests.cmake) # EXPORT-QUESTION-TIMING
  include(cmake/ContrastUiTests.cmake) # CONTRAST-AFTER-E6
  include(cmake/A11yLayoutTests.cmake) # E6-PART2
  include(cmake/LocaleTests.cmake) # LOCALE
  include(cmake/MakeFolderTests.cmake) # MKPATH-RACE
  include(cmake/RawDatesTests.cmake) # RAW-DATES
  include(cmake/FileSafety02Tests.cmake) # FILE-SAFETY-02
  include(cmake/CullingTests.cmake) # C2A; also adds src/app/culling_controller.cpp to glancelot_platform
  include(cmake/ShownFileIdentityTests.cmake) # SHOWN-FILE-IDENTITY
  include(cmake/ComparePanesTests.cmake) # C3
  include(cmake/GridHeaderTests.cmake) # GRID-HEADER-STATES
  include(cmake/MarkFilterTests.cmake) # C2B
  include(cmake/FolderPanelTests.cmake) # FOLDER-PANEL-OVERLAY
  include(cmake/MenuTargetTests.cmake) # MENU-TARGET
  include(cmake/OpenFasterTests.cmake) # NO-NEEDLESS-RESTART, OPEN-BEFORE-THUMBNAILS, GRID-KEEPS-LIST, DECODER-AHEAD
  include(cmake/B9Tests.cmake) # B9 (F057)
  include(cmake/KeptMarksTests.cmake) # MARKS-AT-FORCED-EXIT
  include(cmake/PersistedFormatTests.cmake) # F6
  include(cmake/ViewQualityTests.cmake) # VIEW-05-07
  include(cmake/RenderReuseTests.cmake) # D3
  include(cmake/CloudFilesTests.cmake) # CLOUD-FILES
  include(cmake/Batch26JoinTests.cmake) # batch 26
  include(cmake/QmlMemoryStartTests.cmake) # QML-GC-CRASH
  include(cmake/WindowStartTests.cmake) # WINDOW-START-COST
  include(cmake/Batch27JoinTests.cmake) # batch 27
  include(cmake/KeysTests.cmake) # BUTTON-SPACE, BACK-STOPS-FOLDER-STEP, KEY-REPEAT-PAN
  include(cmake/ClipboardUiTests.cmake) # CLIPBOARD-FIX; uses a function of the line above
  include(cmake/AdobeRgbTests.cmake) # ADOBE-RGB-EXIF
  include(cmake/IncompletePhotoTests.cmake) # INCOMPLETE-PHOTO
  include(cmake/DisplayNamesTests.cmake) # CLEAN-TEXT; also adds src/app/display_names.hpp to glancelot_platform
  include(cmake/UnreadablePresetsTests.cmake) # PRESETS-UNREADABLE
  glancelot_attach_recovery_consumers()
  install(TARGETS glancelot glancelot-decoder RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  if(NOT GLANCELOT_FUZZ) # the fuzz target opens no images
    include(cmake/TiffPlugin.cmake)
  endif()
  # BUILD-HARDENING: the binaries that ship, and our own libraries in them. Call it when everything is linked.
  include(cmake/BuildHardening.cmake)
  glancelot_harden(glancelot glancelot-decoder glancelot_qtiff)
  include(cmake/BuildHardeningTests.cmake)
  if(WIN32)
    # F6: the C++ runtime goes beside the program as plain files. Qt's tool would add Microsoft's installer for it, which needs an
    # administrator. Direct3D's shader compiler is part of Windows, and nothing here asks for the software OpenGL library.
    set(deploy_options NO_COMPILER_RUNTIME DEPLOY_TOOL_OPTIONS --exclude-plugins qicns,qtiff # qtiff is installed below, from this build
      --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw)
  endif()
  if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    include(InstallRequiredSystemLibraries)
  endif()
  qt_generate_deploy_qml_app_script(TARGET glancelot OUTPUT_SCRIPT deploy_script NO_UNSUPPORTED_PLATFORM_ERROR ${deploy_options})
  install(SCRIPT ${deploy_script})
  if(WIN32 AND TARGET glancelot_qtiff) # the package holds exactly the listed image-format plugins
    install(FILES "$<TARGET_FILE:glancelot_qtiff>" DESTINATION plugins/imageformats)
    install(CODE "include(\"${CMAKE_CURRENT_SOURCE_DIR}/cmake/ImagePlugins.cmake\")
      glancelot_check_image_plugins(\"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/plugins/imageformats\" \"$<$<CONFIG:Debug>:d>\")
      file(STRINGS \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/qt.conf\" build_paths REGEX \"^(Plugins|Prefix) *= *[^. ]\")
      if(build_paths)
        message(FATAL_ERROR \"The package's qt.conf points outside the package: \${build_paths}\")
      endif()")
  endif()
  if(BUILD_TESTING)
    add_test(NAME image_plugin_list COMMAND "${CMAKE_COMMAND}" "-DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/cmake/ImagePlugins.cmake"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/image_plugin_list" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/packaging/image_plugins_test.cmake")
    set_tests_properties(image_plugin_list PROPERTIES TIMEOUT 120)
    glancelot_test_labels(image_plugin_list LABELS process)
    # BUILD-ONCE: the test programs share the app's compiled sources. Keep this after the last target and its definitions.
    include(cmake/SharedTestObjects.cmake)
    glancelot_share_test_objects()
  endif()
endif()
# EN-03: computed fast label and declared labels/locks; must stay the last step.
if(BUILD_TESTING)
  glancelot_finalize_test_labels()
endif()
