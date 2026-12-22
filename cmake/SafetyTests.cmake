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
endif()

# libFuzzer target for the metadata header parser. Off by default; never part of ctest.
#   cmake -S . -B build-fuzz -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DGLANCELOT_FUZZ=ON -DBUILD_TESTING=OFF
#   cmake --build build-fuzz --target metadata_fuzz
option(GLANCELOT_FUZZ "Build the libFuzzer metadata target (clang only, ASan + UBSan)" OFF)
if(GLANCELOT_FUZZ)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR "GLANCELOT_FUZZ needs clang with the GNU-style driver (libFuzzer).")
  endif()
  # The parser is compiled into the target so libFuzzer's coverage instrumentation covers it.
  qt_add_executable(metadata_fuzz tests/fuzz/metadata_fuzz.cpp
    src/app/metadata_parser.cpp src/app/metadata_payload.hpp include/glancelot/metadata_parser.hpp)
  target_include_directories(metadata_fuzz PRIVATE include src/app)
  target_link_libraries(metadata_fuzz PRIVATE Qt6::Core Qt6::Gui)
  set(glancelot_fuzz_flags -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  target_compile_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
  target_link_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags})
endif()
