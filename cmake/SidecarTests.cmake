# C1B: sidecar writes. The service is part of the app and the decoder's sidecar mode ships, so both are added outside BUILD_TESTING.
# Only the decoder links the XMP engine: a call of it in the viewer doesn't link.
target_sources(glancelot_platform PRIVATE src/app/sidecar_service.cpp src/app/sidecar_service.hpp)
target_link_libraries(glancelot-decoder PRIVATE glancelot_xmp)
if(BUILD_TESTING)
  # On a real journal, with the real decoder. Starts itself as a child that is killed in the middle of a write, and as a decoder that
  # misbehaves. It has counting stand-ins for the engine's two functions, so it must not link glancelot_xmp.
  qt_add_executable(sidecar_write_tests tests/sidecar_write_tests.cpp ${GLANCELOT_JOURNAL_SOURCES}
    src/app/file_operation_service.cpp include/glancelot/file_operation_service.hpp src/app/platform_trash.hpp)
  target_include_directories(sidecar_write_tests PRIVATE include src/app tests)
  target_compile_definitions(sidecar_write_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>"
    GLANCELOT_XMP_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/corpus/xmp")
  target_link_libraries(sidecar_write_tests PRIVATE glancelot_core glancelot_platform Qt6::Test Qt6::Concurrent)
  add_dependencies(sidecar_write_tests glancelot-decoder)
  add_test(NAME sidecar_write COMMAND sidecar_write_tests -o "${CMAKE_CURRENT_BINARY_DIR}/sidecar_write-results.txt,txt" -o -,txt)
  set_tests_properties(sidecar_write PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
  glancelot_test_labels(sidecar_write LABELS native process)
endif()
