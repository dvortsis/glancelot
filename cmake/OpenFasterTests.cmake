# NO-NEEDLESS-RESTART: the watcher's first look at a folder leaves a running decode of the same file alone.
if(BUILD_TESTING)
  qt_add_executable(needless_restart_tests tests/needless_restart_tests.cpp ${GLANCELOT_VIEWER_SOURCES})
  target_include_directories(needless_restart_tests PRIVATE include src/app)
  target_compile_definitions(needless_restart_tests PRIVATE GLANCELOT_FS_WATCH_TESTING)
  target_link_libraries(needless_restart_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_dependencies(needless_restart_tests glancelot-decoder fs_watch_decoder_fixture)
  add_test(NAME needless_restart COMMAND needless_restart_tests -o "${CMAKE_CURRENT_BINARY_DIR}/needless_restart-results.txt,txt" -o -,txt)
  set_tests_properties(needless_restart PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(needless_restart LABELS process)
endif()

# OPEN-BEFORE-THUMBNAILS: no thumbnail starts beside a photo that is being opened, and what the codec holds for one is counted.
if(BUILD_TESTING)
  qt_add_executable(thumbnail_order_tests tests/thumbnail_order_tests.cpp
    src/app/thumbnail_service.cpp include/glancelot/thumbnail_service.hpp)
  target_include_directories(thumbnail_order_tests PRIVATE include src/app)
  target_compile_definitions(thumbnail_order_tests PRIVATE GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  target_link_libraries(thumbnail_order_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test)
  add_dependencies(thumbnail_order_tests glancelot-decoder)
  add_test(NAME thumbnail_order COMMAND thumbnail_order_tests -o "${CMAKE_CURRENT_BINARY_DIR}/thumbnail_order-results.txt,txt" -o -,txt)
  set_tests_properties(thumbnail_order PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(thumbnail_order LABELS process)
endif()
