# OWN-PLUGINS-FIRST: both processes use the image plugins that ship with the app when QT_PLUGIN_PATH names another folder.
# That folder holds two plugins made from the test's own source: an image plugin and one of a kind that isn't shipped.
if(BUILD_TESTING)
  set(own_plugins_folder "${CMAKE_CURRENT_BINARY_DIR}/own-plugins")
  file(WRITE "${own_plugins_folder}/keys/imageformats.json" "{\"Keys\": [\"tiff\", \"tif\"], \"MimeTypes\": [\"image/tiff\", \"image/tiff\"]}\n")
  file(WRITE "${own_plugins_folder}/keys/generic.json" "{\"Keys\": [\"ownpluginstest\"]}\n")
  foreach(kind imageformats generic)
    if(kind STREQUAL "imageformats")
      set(class OtherTiffPlugin)
      set(file qtiff)
    else()
      set(class OtherKindPlugin)
      set(file ownpluginstest)
    endif()
    qt_add_plugin(own_plugins_${kind} SHARED CLASS_NAME ${class} PLUGIN_TYPE ${kind} OUTPUT_NAME ${file})
    target_sources(own_plugins_${kind} PRIVATE tests/own_plugins_tests.cpp)
    string(TOUPPER ${kind} define)
    target_compile_definitions(own_plugins_${kind} PRIVATE OWN_PLUGINS_${define})
    target_include_directories(own_plugins_${kind} PRIVATE "${own_plugins_folder}/keys") # for Q_PLUGIN_METADATA
    target_link_libraries(own_plugins_${kind} PRIVATE Qt6::Gui)
    set_target_properties(own_plugins_${kind} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${own_plugins_folder}/${kind}$<0:>"
      RUNTIME_OUTPUT_DIRECTORY "${own_plugins_folder}/${kind}$<0:>")
    if(WIN32)
      set_target_properties(own_plugins_${kind} PROPERTIES DEBUG_POSTFIX d)
    endif()
  endforeach()

  qt_add_executable(own_plugins_tests tests/own_plugins_tests.cpp)
  target_link_libraries(own_plugins_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
  target_compile_definitions(own_plugins_tests PRIVATE OWN_PLUGINS_FOLDER="${own_plugins_folder}"
    OWN_PLUGINS_IMAGE_FILE="$<TARGET_FILE:own_plugins_imageformats>"
    GLANCELOT_APP_PATH="$<TARGET_FILE:glancelot>" GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  add_dependencies(own_plugins_tests glancelot glancelot-decoder own_plugins_imageformats own_plugins_generic)
  add_test(NAME own_plugins COMMAND own_plugins_tests -o "${CMAKE_CURRENT_BINARY_DIR}/own_plugins-results.txt,txt" -o -,txt)
  set_tests_properties(own_plugins PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  glancelot_test_labels(own_plugins LABELS process)
endif()
