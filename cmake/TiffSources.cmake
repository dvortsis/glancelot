# The pinned sources of the TIFF plugin (cmake/TiffPlugin.cmake), and the function that puts them in a cache folder.
# The archives are used unmodified. Their addresses and checksums also go into the package's SBOM.
#
# GLANCELOT_SOURCE_CACHE  the folder, as a cache variable or an environment variable. Default: .tools/sources when the
#                         checkout has a .tools folder, else _sources in the build folder. scripts/build.ps1 passes the
#                         main checkout's .tools/sources.
# To fill a cache without configuring a build:
#   cmake -DGLANCELOT_SOURCE_CACHE=<folder> -P cmake/TiffSources.cmake
#
# An archive counts only when its size and SHA-256 match, on every configure. One that doesn't match is replaced once,
# then the build stops.
cmake_policy(VERSION 3.24) # `cmake -P` and install scripts start without the policies of the project
set(GLANCELOT_TIFF_SOURCES qtimageformats libtiff)
set(GLANCELOT_qtimageformats_VERSION 6.8.3)
set(GLANCELOT_qtimageformats_URL https://download.qt.io/archive/qt/6.8/6.8.3/submodules/qtimageformats-everywhere-src-6.8.3.tar.xz)
set(GLANCELOT_qtimageformats_SIZE 2035140)
set(GLANCELOT_qtimageformats_SHA256 049bfb99845e4801672aca07c3c4fc4c140f932a3a33faa899419579e33ef1c8)
set(GLANCELOT_qtimageformats_REDIRECT --allow-redirect) # download.qt.io hands every request to one of its mirrors
set(GLANCELOT_libtiff_VERSION 4.7.2)
set(GLANCELOT_libtiff_URL https://download.osgeo.org/libtiff/tiff-4.7.2.tar.gz)
set(GLANCELOT_libtiff_SIZE 4083368)
set(GLANCELOT_libtiff_SHA256 672bd7d10aee4606171afb864f3570b83340f6a33e2c186dc0512f7145ffdf6a)
set(GLANCELOT_libtiff_REDIRECT)

set(GLANCELOT_TIFF_SOURCES_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(glancelot_source_matches out archive name)
  set(${out} FALSE PARENT_SCOPE)
  if(EXISTS "${archive}")
    file(SIZE "${archive}" size)
    file(SHA256 "${archive}" sha256)
    if(size EQUAL GLANCELOT_${name}_SIZE AND sha256 STREQUAL GLANCELOT_${name}_SHA256)
      set(${out} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Sets <out> to the path of the verified archive in the cache folder.
function(glancelot_source_archive out name cache)
  get_filename_component(file "${GLANCELOT_${name}_URL}" NAME)
  set(archive "${cache}/${file}")
  glancelot_source_matches(verified "${archive}" ${name})
  if(NOT verified)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    file(REMOVE "${archive}") # a file that doesn't match its pin is never kept
    message(STATUS "Downloading ${file} to ${cache}")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -I "${GLANCELOT_TIFF_SOURCES_DIR}/../tools/platform/fetch_source.py"
      --url "${GLANCELOT_${name}_URL}" --output "${archive}" --size ${GLANCELOT_${name}_SIZE}
      --sha256 ${GLANCELOT_${name}_SHA256} ${GLANCELOT_${name}_REDIRECT} RESULT_VARIABLE result)
    glancelot_source_matches(verified "${archive}" ${name})
    if(NOT result EQUAL 0 OR NOT verified)
      set(files)
      foreach(source IN LISTS GLANCELOT_TIFF_SOURCES)
        string(APPEND files "\n  ${GLANCELOT_${source}_URL}\n    ${GLANCELOT_${source}_SIZE} bytes, SHA-256 ${GLANCELOT_${source}_SHA256}")
      endforeach()
      message(FATAL_ERROR "${file} could not be downloaded and verified. The viewer build needs two source archives. Without network access, put these files, with their names unchanged, into\n  ${cache}${files}")
    endif()
  endif()
  set(${out} "${archive}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  if(NOT GLANCELOT_SOURCE_CACHE)
    message(FATAL_ERROR "Pass -DGLANCELOT_SOURCE_CACHE=<folder>.")
  endif()
  get_filename_component(cache "${GLANCELOT_SOURCE_CACHE}" ABSOLUTE)
  foreach(name IN LISTS GLANCELOT_TIFF_SOURCES)
    glancelot_source_archive(archive ${name} "${cache}")
    message(STATUS "Verified ${archive}")
  endforeach()
endif()
