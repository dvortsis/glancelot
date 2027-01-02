# OWN-PLUGINS-FIRST: both processes use the image plugins that ship with the app when QT_PLUGIN_PATH names another folder.
# That folder holds plugins made from the test's own source: three image plugins, and two of kinds that aren't shipped. A platform plugin is in a folder of its own.
if(BUILD_TESTING)
  set(own_plugins_folder "${CMAKE_CURRENT_BINARY_DIR}/own-plugins")
  function(glancelot_own_plugin name kind class file keys)
    file(WRITE "${own_plugins_folder}/keys/${name}/keys.json" "{\"Keys\": [${keys}]}\n") # for Q_PLUGIN_METADATA
    qt_add_plugin(own_plugins_${name} SHARED CLASS_NAME ${class} PLUGIN_TYPE ${kind} OUTPUT_NAME ${file})
    target_sources(own_plugins_${name} PRIVATE tests/own_plugins_tests.cpp)
    string(TOUPPER ${kind} define)
    target_compile_definitions(own_plugins_${name} PRIVATE OWN_PLUGINS_${define} OWN_PLUGINS_NAME="${name}")
    target_include_directories(own_plugins_${name} PRIVATE "${own_plugins_folder}/keys/${name}")
    target_link_libraries(own_plugins_${name} PRIVATE Qt6::Gui Qt6::GuiPrivate)
    set_target_properties(own_plugins_${name} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${own_plugins_folder}/${kind}$<0:>"
      RUNTIME_OUTPUT_DIRECTORY "${own_plugins_folder}/${kind}$<0:>")
    if(WIN32)
      set_target_properties(own_plugins_${name} PROPERTIES DEBUG_POSTFIX d)
    endif()
  endfunction()
  glancelot_own_plugin(first imageformats OtherImagePlugin qtiff "\"tiff\", \"tif\"")
  glancelot_own_plugin(second imageformats OtherImagePlugin second "\"png\", \"bmp\"")
  glancelot_own_plugin(third imageformats OtherImagePlugin third "\"ownpluginstest\"")
  glancelot_own_plugin(generic generic OtherKindPlugin ownpluginstest "\"ownpluginstest\"")
  glancelot_own_plugin(input platforminputcontexts OtherInputPlugin ownpluginstest_input "\"ownpluginstest\"")
  glancelot_own_plugin(platform platforms OtherPlatformPlugin ownpluginstest_platform "\"ownpluginstest\"")
  set_target_properties(own_plugins_platform PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${own_plugins_folder}-platform$<0:>" # only QT_QPA_PLATFORM_PLUGIN_PATH names it
    RUNTIME_OUTPUT_DIRECTORY "${own_plugins_folder}-platform$<0:>")

  qt_add_executable(own_plugins_tests tests/own_plugins_tests.cpp)
  target_link_libraries(own_plugins_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
  target_compile_definitions(own_plugins_tests PRIVATE OWN_PLUGINS_FOLDER="${own_plugins_folder}" OWN_PLUGINS_PLATFORM_FOLDER="${own_plugins_folder}-platform"
    OWN_PLUGINS_SHIPPED="${CMAKE_CURRENT_BINARY_DIR}/qt/plugins" # cmake/TiffPlugin.cmake
    GLANCELOT_APP_PATH="$<TARGET_FILE:glancelot>" GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  add_dependencies(own_plugins_tests glancelot glancelot-decoder own_plugins_first own_plugins_second own_plugins_third
    own_plugins_generic own_plugins_input own_plugins_platform)
  add_test(NAME own_plugins COMMAND own_plugins_tests -o "${CMAKE_CURRENT_BINARY_DIR}/own_plugins-results.txt,txt" -o -,txt)
  set_tests_properties(own_plugins PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  glancelot_test_labels(own_plugins LABELS process)
endif()
