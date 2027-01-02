# SAFETY-01: bounds-safe metadata parsing and terminal launch.
# Included from the root CMakeLists.txt inside the GLANCELOT_BUILD_VIEWER block.
if(BUILD_TESTING)
  # Hostile EXIF/TIFF, PNG and WebP payloads built in code, parsed through the header parser
  # and once end to end through MetadataParser::parse.
  qt_add_executable(metadata_safety_tests tests/metadata_safety_tests.cpp src/app/metadata_payload.hpp)
  target_include_directories(metadata_safety_tests PRIVATE include src/app)
  target_link_libraries(metadata_safety_tests PRIVATE glancelot_platform Qt6::Gui Qt6::Test)
  add_test(NAME metadata_safety COMMAND metadata_safety_tests -o "${CMAKE_CURRENT_BINARY_DIR}/metadata_safety-results.txt,txt" -o -,txt)
  set_tests_properties(metadata_safety PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

  # The "Open terminal here" launch plan for Windows and Unix, as pure data.
  qt_add_executable(platform_terminal_launch_tests tests/terminal_launch_tests.cpp src/app/terminal_launch.hpp)
  target_include_directories(platform_terminal_launch_tests PRIVATE src/app)
  target_link_libraries(platform_terminal_launch_tests PRIVATE Qt6::Core Qt6::Test)
  add_test(NAME platform_terminal_launch COMMAND platform_terminal_launch_tests -o "${CMAKE_CURRENT_BINARY_DIR}/platform_terminal_launch-results.txt,txt" -o -,txt)
  set_tests_properties(platform_terminal_launch PROPERTIES TIMEOUT 30)

  # SAFETY-02: ui/ shows text literally and the QML engine loads nothing remote. Sources mirror command_handlers_ui.
  qt_add_executable(literal_text_ui_tests tests/literal_text_ui_tests.cpp src/app/offline_engine.hpp
    src/app/selection_export_service.cpp src/app/selection_export_service.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    ${GLANCELOT_VIEWER_CONTEXT_SOURCES}
    src/app/pane_layout.cpp include/glancelot/pane_layout.hpp
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp
    src/app/theme_manager.cpp include/glancelot/theme_manager.hpp
    src/app/filmstrip_model.cpp include/glancelot/filmstrip_model.hpp
    src/app/folder_tree_model.cpp include/glancelot/folder_tree_model.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp
    src/render/image_canvas.cpp src/render/image_canvas.hpp)
  target_include_directories(literal_text_ui_tests PRIVATE include src/app src/render)
  target_compile_definitions(literal_text_ui_tests PRIVATE GLANCELOT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(literal_text_ui_tests PRIVATE glancelot_core glancelot_platform Qt6::Quick Qt6::QuickControls2 Qt6::GuiPrivate Qt6::Test Qt6::Concurrent)
  qt_add_resources(literal_text_ui_tests literal_text_theme_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json ${ui_fonts})
  qt_add_resources(literal_text_ui_tests literal_text_brand_assets PREFIX "/" BASE assets FILES
    assets/brand/icons/app/dark/glancelot-64.png assets/brand/icons/app/light/glancelot-64.png
    assets/brand/mascots/transparent/01_mascot_standing.png)
  qt_add_shaders(literal_text_ui_tests "literal_text_canvas_shaders" PREFIX "/shaders" FILES src/render/image.vert src/render/image.frag)
  glancelot_attach_monitor_customization(literal_text_ui_tests)
  add_dependencies(literal_text_ui_tests glancelot-decoder)
  add_test(NAME literal_text_ui COMMAND literal_text_ui_tests -o "${CMAKE_CURRENT_BINARY_DIR}/literal_text_ui-results.txt,txt" -o -,txt)
  set_tests_properties(literal_text_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software" TIMEOUT 300)
  glancelot_test_labels(literal_text_ui LABELS ui process)

  # F4: what tools/perf/soak.py needs beside the app. Built only on request, never installed, and no test of ctest:
  #   cmake --build build --target glancelot glancelot-decoder glancelot_soak_driver glancelot-perf-fixtures
  qt_add_plugin(glancelot_soak_driver SHARED CLASS_NAME SoakPlugin PLUGIN_TYPE generic)
  target_sources(glancelot_soak_driver PRIVATE tools/perf/soak_driver.cpp)
  target_link_libraries(glancelot_soak_driver PRIVATE Qt6::Gui Qt6::Quick)
  set_target_properties(glancelot_soak_driver PROPERTIES EXCLUDE_FROM_ALL ON # Qt looks in generic/
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/soak/generic$<0:>" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/soak/generic$<0:>")
  add_executable(glancelot-perf-fixtures EXCLUDE_FROM_ALL tools/perf/generate_fixtures.cpp)
  target_link_libraries(glancelot-perf-fixtures PRIVATE Qt6::Core Qt6::Gui)
endif()

# libFuzzer targets for what comes from outside: metadata, .xmp files, a decoder's answers, settings. Off by default; never part of ctest.
#   cmake -S . -B build-fuzz -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DGLANCELOT_FUZZ=ON -DBUILD_TESTING=OFF
#   cmake --build build-fuzz --target metadata_fuzz xmp_fuzz ipc_fuzz settings_fuzz
option(GLANCELOT_FUZZ "Build the libFuzzer targets (clang only, ASan + UBSan)" OFF)
if(GLANCELOT_FUZZ)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR "GLANCELOT_FUZZ needs clang with the GNU-style driver (libFuzzer).")
  endif()
  # The parser is compiled into the target so libFuzzer's coverage instrumentation covers it.
  qt_add_executable(metadata_fuzz tests/fuzz/metadata_fuzz.cpp
    src/app/metadata_parser.cpp src/app/metadata_payload.hpp include/glancelot/metadata_parser.hpp
    src/app/raw_preview.cpp include/glancelot/raw_preview.hpp)
  target_include_directories(metadata_fuzz PRIVATE include src/app)
  target_link_libraries(metadata_fuzz PRIVATE Qt6::Core Qt6::Gui)
  set(glancelot_fuzz_flags -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_compile_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
  target_link_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags})
  # C1A: the XMP sidecar engine, compiled in for the same reason.
  qt_add_executable(xmp_fuzz tests/fuzz/xmp_fuzz.cpp src/app/xmp_engine.cpp src/app/xmp_engine.hpp)
  target_include_directories(xmp_fuzz PRIVATE include src/app)
  target_link_libraries(xmp_fuzz PRIVATE Qt6::Core)
  target_compile_options(xmp_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
  target_link_options(xmp_fuzz PRIVATE ${glancelot_fuzz_flags})
  # F4: what a decoder process says to the viewer. -fno-access-control: the target hands the answers to the readers' private parts.
  qt_add_executable(ipc_fuzz tests/fuzz/ipc_fuzz.cpp src/app/decode_client.cpp src/app/decode_client.hpp
    include/glancelot/thumbnail_service.hpp)
  target_include_directories(ipc_fuzz PRIVATE include src/app)
  target_link_libraries(ipc_fuzz PRIVATE glancelot_core glancelot_platform Qt6::Core Qt6::Gui Qt6::Concurrent)
  target_compile_options(ipc_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1 -fno-access-control)
  target_link_options(ipc_fuzz PRIVATE ${glancelot_fuzz_flags})
  # F4: settings.json, and a file that is imported or restored.
  qt_add_executable(settings_fuzz tests/fuzz/settings_fuzz.cpp src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/settings_policy.cpp src/app/settings_recovery.cpp)
  target_include_directories(settings_fuzz PRIVATE include src/app)
  target_link_libraries(settings_fuzz PRIVATE Qt6::Core Qt6::Gui)
  target_compile_options(settings_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
  target_link_options(settings_fuzz PRIVATE ${glancelot_fuzz_flags})
  qt_add_resources(settings_fuzz settings_fuzz_theme PREFIX "/" BASE assets FILES assets/themes/catalog.json)
endif()
