# C2B, portions: the .xmp files of a folder are found with one listing. Only for tests. The program runs the decoder's sidecar mode itself,
# to count the listings, so it links the engine. Included after cmake/MarkFilterTests.cmake, which names what a CullingController needs.
if(BUILD_TESTING)
  qt_add_executable(marks_portions_tests tests/marks_portions_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_JOURNAL_SOURCES} src/app/settings_file.cpp include/glancelot/settings_file.hpp
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(marks_portions_tests PRIVATE include src/app tests)
  target_compile_definitions(marks_portions_tests PRIVATE
    GLANCELOT_XMP_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/xmp")
  target_link_libraries(marks_portions_tests PRIVATE glancelot_core glancelot_platform glancelot_xmp Qt6::Test Qt6::Concurrent)
  add_test(NAME marks_portions COMMAND marks_portions_tests -o "${CMAKE_CURRENT_BINARY_DIR}/marks_portions-results.txt,txt" -o -,txt)
  set_tests_properties(marks_portions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  glancelot_test_labels(marks_portions LABELS native process)
endif()
