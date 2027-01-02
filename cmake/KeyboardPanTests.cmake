# KEYBOARD-PAN: the commands that move a zoomed photo. ANIMATION-PLACE: a playing animation stays where it was put.
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/KeyboardPan.qml)
if(BUILD_TESTING)
  glancelot_keys_ui_test(keyboard_pan_ui) # cmake/KeysTests.cmake
  glancelot_keys_ui_test(animation_place_ui)
  # The two tests that measure, on a display at 200 %. The program checks that the scale is on.
  add_test(NAME keyboard_pan_scaled_ui COMMAND keyboard_pan_ui_tests aPressShowsATenthMore theEdgeOfThePhotoStopsAtTheEdgeOfTheView
    -o "${CMAKE_CURRENT_BINARY_DIR}/keyboard_pan_scaled_ui-results.txt,txt" -o -,txt)
  set_tests_properties(keyboard_pan_scaled_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_SCALE_FACTOR=2" TIMEOUT 300)
  glancelot_test_labels(keyboard_pan_scaled_ui LABELS ui process)
endif()
