# CLIPBOARD-FIX: cut, copy and paste agree with the system's clipboard. The class is part of the app, so it is added outside BUILD_TESTING.
include_guard(GLOBAL)
target_sources(glancelot_platform PRIVATE src/app/file_clipboard.cpp src/app/file_clipboard.hpp)
if(BUILD_TESTING)
  glancelot_keys_ui_test(clipboard_ui clipboard) # cmake/KeysTests.cmake
endif()
