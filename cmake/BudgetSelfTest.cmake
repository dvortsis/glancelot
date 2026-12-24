# GATE-HERMETIC (audit F-110): the self-test of tests/budget_assert.hpp, once per mode. Each registration sets the mode
# itself, because hosted CI sets GLANCELOT_BUDGET_ADVISORY=1 for the whole job.
if(BUILD_TESTING)
  qt_add_executable(budget_assert_selftest tests/budget_assert_selftest.cpp)
  target_link_libraries(budget_assert_selftest PRIVATE Qt6::Core Qt6::Test)
  foreach(mode IN ITEMS strict advisory)
    add_test(NAME budget_selftest_${mode} COMMAND budget_assert_selftest
      -o "${CMAKE_CURRENT_BINARY_DIR}/budget_selftest_${mode}-results.txt,txt" -o -,txt)
  endforeach()
  # Strict: a missed budget must fail the program, so CTest expects a failure.
  set_tests_properties(budget_selftest_strict PROPERTIES ENVIRONMENT "GLANCELOT_BUDGET_ADVISORY=0" TIMEOUT 30 WILL_FAIL TRUE)
  set_tests_properties(budget_selftest_advisory PROPERTIES ENVIRONMENT "GLANCELOT_BUDGET_ADVISORY=1" TIMEOUT 30)
endif()
