# RAW-DATES: the date taken in CR3, RAF, ORF and RW2 files. The reader is a header (src/app/metadata_raw_date.hpp).
if(BUILD_TESTING)
  qt_add_executable(raw_dates_tests tests/raw_dates_tests.cpp tests/meta_roles_test_support.hpp src/app/metadata_raw_date.hpp)
  target_include_directories(raw_dates_tests PRIVATE include src/app tests)
  target_link_libraries(raw_dates_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  add_test(NAME raw_dates COMMAND raw_dates_tests -o "${CMAKE_CURRENT_BINARY_DIR}/raw_dates-results.txt,txt" -o -,txt)
  set_tests_properties(raw_dates PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()
