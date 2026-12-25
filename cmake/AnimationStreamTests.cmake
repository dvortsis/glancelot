# ANIMATION-STREAM: every picture of a long animation is played, read ahead on a worker and within a limit of memory.
if(BUILD_TESTING)
  qt_add_executable(animation_stream_tests tests/animation_stream_tests.cpp)
  target_include_directories(animation_stream_tests PRIVATE include src/app)
  target_link_libraries(animation_stream_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(animation_stream_tests glancelot-decoder) # for the TIFF reader that comes with it
  add_test(NAME animation_stream COMMAND animation_stream_tests -o "${CMAKE_CURRENT_BINARY_DIR}/animation_stream-results.txt,txt" -o -,txt)
  set_tests_properties(animation_stream PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240)
endif()
