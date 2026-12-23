# The Qt image-format plugins that Glancelot ships, and the check that a package holds exactly these. Every packaging
# path runs it: `cmake --install` on Windows (scripts/build.ps1 -Package, tools/platform/stage_windows.py), the
# Dockerfile and tools/platform/stage_linux.py.
#
#   cmake -DGLANCELOT_PLUGIN_DIR=<plugins/imageformats> [-DGLANCELOT_PLUGIN_SUFFIX=d] -P cmake/ImagePlugins.cmake
#
# The suffix is for a Windows Debug install, whose plugins end in "d". Qt's own ICNS plugin is left out, because
# Glancelot doesn't read that format.
cmake_policy(VERSION 3.24) # `cmake -P` and install scripts start without the policies of the project
set(GLANCELOT_IMAGE_PLUGINS qgif qico qjpeg qtga qtiff qwbmp qwebp)

function(glancelot_check_image_plugins folder suffix)
  file(GLOB found RELATIVE "${folder}" "${folder}/*")
  set(missing)
  foreach(plugin IN LISTS GLANCELOT_IMAGE_PLUGINS)
    set(windows "${plugin}${suffix}.dll")
    set(linux "lib${plugin}.so")
    if(windows IN_LIST found)
      list(REMOVE_ITEM found "${windows}")
    elseif(linux IN_LIST found)
      list(REMOVE_ITEM found "${linux}")
    else()
      list(APPEND missing "${plugin}")
    endif()
  endforeach()
  if(missing OR found)
    message(FATAL_ERROR "Image-format plugins in ${folder} differ from the list in cmake/ImagePlugins.cmake. Missing: [${missing}]. Not on the list: [${found}].")
  endif()
  message(STATUS "Image-format plugins match the list: ${GLANCELOT_IMAGE_PLUGINS}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  if(NOT GLANCELOT_PLUGIN_DIR)
    message(FATAL_ERROR "Pass -DGLANCELOT_PLUGIN_DIR=<folder>.")
  endif()
  glancelot_check_image_plugins("${GLANCELOT_PLUGIN_DIR}" "${GLANCELOT_PLUGIN_SUFFIX}")
endif()
