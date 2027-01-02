# BUILD-HARDENING: the shipped binaries of this build have the protections that cmake/BuildHardening.cmake asks for.
if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter) # standard library only
  set(hardening_check "${CMAKE_CURRENT_SOURCE_DIR}/tools/platform/check_hardening.py")
  glancelot_hardening_enabled(hardening_enabled)
  if(hardening_enabled) # not in Debug or sanitizer builds, which stay as they are
    set(hardening_options)
    if(CMAKE_GENERATOR MATCHES "Ninja|Makefiles") # the generators that list the compile options
      get_property(hardened_targets GLOBAL PROPERTY GLANCELOT_HARDENED_TARGETS)
      set(hardening_options --compile-commands "${CMAKE_BINARY_DIR}/compile_commands.json")
      foreach(target IN LISTS hardened_targets)
        list(APPEND hardening_options --target ${target})
      endforeach()
    endif()
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(hardening_configs)
    if(multi_config)
      set(hardening_configs CONFIGURATIONS ${GLANCELOT_HARDENED_CONFIGS})
    endif()
    add_test(NAME build_hardening COMMAND "${Python3_EXECUTABLE}" "${hardening_check}" "$<TARGET_FILE:glancelot>"
      "$<TARGET_FILE:glancelot-decoder>" "$<TARGET_FILE:glancelot_qtiff>" ${hardening_options} ${hardening_configs})
    set_tests_properties(build_hardening PROPERTIES TIMEOUT 120)
    glancelot_test_labels(build_hardening LABELS process)
  endif()
  add_test(NAME build_hardening_tool COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/platform/test_check_hardening.py")
  set_tests_properties(build_hardening_tool PROPERTIES TIMEOUT 120)
  glancelot_test_labels(build_hardening_tool LABELS process)
endif()
