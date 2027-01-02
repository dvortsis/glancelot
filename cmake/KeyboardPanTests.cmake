# KEYBOARD-PAN: the commands that move a zoomed photo.
include_guard(GLOBAL)
qt_target_qml_sources(glancelot QML_FILES ui/KeyboardPan.qml)
if(BUILD_TESTING)
  glancelot_keys_ui_test(keyboard_pan_ui) # cmake/KeysTests.cmake
endif()
