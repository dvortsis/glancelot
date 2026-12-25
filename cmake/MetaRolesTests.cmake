# A2 META-ROLES. The reader is part of the app too, so it is added outside BUILD_TESTING.
target_sources(glancelot_platform PRIVATE src/app/metadata_keys.cpp src/app/metadata_keys.hpp)
if(BUILD_TESTING)
  # The grid's model reads sort keys through glancelot_platform.
  foreach(target directory_model_tests grid_search_tests grid_density_tests perf_enum_tests)
    target_link_libraries(${target} PRIVATE glancelot_platform)
  endforeach()
  # GLANCELOT_PERF_ENUM_TESTING: the listing's tuning, so that a test decides when rows may show.
  qt_add_executable(meta_roles_tests tests/meta_roles_tests.cpp tests/meta_roles_test_support.hpp
    ${GLANCELOT_VIEWER_SOURCES}
    src/app/directory_entry_model.cpp include/glancelot/directory_entry_model.hpp)
  target_include_directories(meta_roles_tests PRIVATE include src/app tests)
  target_compile_definitions(meta_roles_tests PRIVATE GLANCELOT_PERF_ENUM_TESTING)
  target_link_libraries(meta_roles_tests PRIVATE glancelot_core glancelot_platform Qt6::Gui Qt6::Test Qt6::Concurrent)
  qt_add_resources(meta_roles_tests meta_roles_catalog PREFIX "/" BASE assets FILES assets/themes/catalog.json) # settings_policy needs it
  add_dependencies(meta_roles_tests glancelot-decoder)
  add_test(NAME meta_roles COMMAND meta_roles_tests -o "${CMAKE_CURRENT_BINARY_DIR}/meta_roles-results.txt,txt" -o -,txt)
  set_tests_properties(meta_roles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(meta_roles LABELS process)
endif()
