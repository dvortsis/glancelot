# The TIFF reader: the qtiff plugin of Qt Image Formats 6.8.3, built with libtiff 4.7.2 instead of the 4.7.0 in Qt's
# binary package. libtiff's source is unchanged (cmake/TiffSources.cmake). The plugin's has one
# change, made below: each tile starts empty.
#
# Every build makes its own, so the tests run on the plugin that ships:
#   * <build>/qt/plugins is a copy of Qt's plugin folder with this one in place of Qt's qtiff. A qt.conf beside the
#     executables points Qt there. The installed Qt is never changed.
#   * Packages take the file from there (cmake/ImagePlugins.cmake lists what they hold).
# zlib is the one that the installed Qt was built with: its bundled copy on Windows, the system's on Linux.
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/TiffSources.cmake")
enable_language(C)
find_package(Qt6 6.8.3 EXACT REQUIRED COMPONENTS Gui OPTIONAL_COMPONENTS ZlibPrivate) # the plugin's source and the installed Qt must be one version
if(TARGET Qt6::ZlibPrivate)
  set(tiff_zlib Qt6::ZlibPrivate)
  set(tiff_zlib_origin qt)
elseif(WIN32)
  message(FATAL_ERROR "The installed Qt has no ZlibPrivate module, which the TIFF plugin needs.")
else() # Qt's Linux binaries use the system's zlib and carry no headers for it
  find_package(ZLIB REQUIRED)
  set(tiff_zlib ZLIB::ZLIB)
  set(tiff_zlib_origin system)
endif()

set(GLANCELOT_SOURCE_CACHE "" CACHE PATH "Folder for the verified source archives (cmake/TiffSources.cmake)")
set(source_cache "${GLANCELOT_SOURCE_CACHE}")
if(NOT source_cache)
  set(source_cache "$ENV{GLANCELOT_SOURCE_CACHE}")
endif()
if(NOT source_cache AND IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.tools")
  set(source_cache "${CMAKE_CURRENT_SOURCE_DIR}/.tools/sources")
elseif(NOT source_cache)
  set(source_cache "${CMAKE_CURRENT_BINARY_DIR}/_sources")
endif()
file(TO_CMAKE_PATH "${source_cache}" source_cache)

# Unpacked into the build folder, only the parts that are compiled. The stamp names the exact archive.
set(tiff_dir "${CMAKE_CURRENT_BINARY_DIR}/tiff-plugin")
set(qtimageformats_parts "*/src/plugins/imageformats/tiff/*" "*/src/3rdparty/libtiff/libtiff/tif_config.h" "*/src/3rdparty/libtiff/libtiff/tiffconf.h")
set(libtiff_parts "tiff-*/libtiff/*")
foreach(name IN LISTS GLANCELOT_TIFF_SOURCES)
  glancelot_source_archive(archive ${name} "${source_cache}")
  set(stamp "${tiff_dir}/${name}.stamp")
  set(unpacked)
  if(EXISTS "${stamp}")
    file(READ "${stamp}" unpacked)
  endif()
  if(NOT unpacked STREQUAL GLANCELOT_${name}_SHA256)
    file(REMOVE_RECURSE "${tiff_dir}/${name}" "${stamp}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${tiff_dir}/${name}"
      PATTERNS ${${name}_parts})
    file(WRITE "${stamp}" "${GLANCELOT_${name}_SHA256}")
  endif()
endforeach()
set(qtiff_source "${tiff_dir}/qtimageformats/qtimageformats-everywhere-src-6.8.3/src/plugins/imageformats/tiff")
set(libtiff_source "${tiff_dir}/libtiff/tiff-4.7.2/libtiff")
# Qt's configuration of libtiff, alone in a folder: the one it comes from also holds the headers of libtiff 4.7.0.
foreach(header tif_config.h tiffconf.h)
  configure_file("${tiff_dir}/qtimageformats/qtimageformats-everywhere-src-6.8.3/src/3rdparty/libtiff/libtiff/${header}"
    "${tiff_dir}/config/${header}" COPYONLY)
endforeach()

# The change, in a copy: the archive's own file stays as it is. An update of Qt that no longer has the line stops here.
set(qtiff_changed "${tiff_dir}/changed/qtiffhandler.cpp")
set(qtiff_line "                    if (TIFFReadTile(tiff, buf, x, y, 0, 0) < 0) {\n")
file(READ "${qtiff_source}/qtiffhandler.cpp" qtiff_code)
string(REPLACE "\r\n" "\n" qtiff_code "${qtiff_code}")
string(REPLACE "${qtiff_line}" "" qtiff_rest "${qtiff_code}")
string(LENGTH "${qtiff_code}" qtiff_length)
string(LENGTH "${qtiff_rest}" qtiff_rest_length)
string(LENGTH "${qtiff_line}" qtiff_line_length)
math(EXPR qtiff_removed "${qtiff_length} - ${qtiff_rest_length}")
if(NOT qtiff_removed EQUAL qtiff_line_length)
  message(FATAL_ERROR "qtiffhandler.cpp of Qt Image Formats has not exactly one place that reads a tile, so cmake/TiffPlugin.cmake can't change it.")
endif()
string(REPLACE "${qtiff_line}" "                    ::memset(buf, 0, byteTileSize); // Glancelot: each tile starts empty\n${qtiff_line}" qtiff_code "${qtiff_code}")
string(PREPEND qtiff_code "// Changed by the Glancelot project on December 23, 2026: each tile starts empty (cmake/TiffPlugin.cmake).\n")
set(qtiff_written)
if(EXISTS "${qtiff_changed}")
  file(READ "${qtiff_changed}" qtiff_written)
endif()
if(NOT qtiff_written STREQUAL qtiff_code) # else an unchanged file would be compiled again
  file(WRITE "${qtiff_changed}" "${qtiff_code}")
endif()

# The same files that Qt's src/plugins/imageformats/tiff/CMakeLists.txt compiles.
set(libtiff_files tif_aux tif_close tif_codec tif_color tif_compress tif_dir tif_dirinfo tif_dirread tif_dirwrite
  tif_dumpmode tif_error tif_extension tif_fax3 tif_fax3sm tif_flush tif_getimage tif_hash_set tif_luv tif_lzw tif_next
  tif_open tif_packbits tif_pixarlog tif_predict tif_print tif_read tif_strip tif_swab tif_thunder tif_tile tif_version
  tif_warning tif_write tif_zip)
if(WIN32)
  list(APPEND libtiff_files tif_win32)
else()
  list(APPEND libtiff_files tif_unix)
endif()
list(TRANSFORM libtiff_files PREPEND "${libtiff_source}/")
list(TRANSFORM libtiff_files APPEND ".c")

qt_add_plugin(glancelot_qtiff SHARED CLASS_NAME QTiffPlugin PLUGIN_TYPE imageformats OUTPUT_NAME qtiff)
target_sources(glancelot_qtiff PRIVATE "${qtiff_source}/main.cpp" "${qtiff_changed}"
  "${qtiff_source}/qtiffhandler_p.h" ${libtiff_files})
target_include_directories(glancelot_qtiff PRIVATE "${tiff_dir}/config" "${libtiff_source}" "${qtiff_source}")
# The configuration header leaves this one out on little-endian machines, which are all that Glancelot supports.
target_compile_definitions(glancelot_qtiff PRIVATE WORDS_BIGENDIAN=0)
target_link_libraries(glancelot_qtiff PRIVATE Qt6::Core Qt6::Gui ${tiff_zlib})
set_target_properties(glancelot_qtiff PROPERTIES UNITY_BUILD OFF C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)

# The plugin folder of the build tree, and the qt.conf that names it. A Debug build on Windows loads qtiffd.dll.
get_filename_component(qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
set(GLANCELOT_PLUGIN_ROOT "${CMAKE_CURRENT_BINARY_DIR}/qt/plugins")
file(COPY "${qt_prefix}/plugins/" DESTINATION "${GLANCELOT_PLUGIN_ROOT}" PATTERN "*qtiff*" EXCLUDE PATTERN "*.pdb" EXCLUDE)
if(NOT WIN32) # Qt's plugins look for Qt's libraries in ../../lib
  file(CREATE_LINK "${qt_prefix}/lib" "${CMAKE_CURRENT_BINARY_DIR}/qt/lib" SYMBOLIC)
  # So do the programs: that link here, and qt/lib beside the folder bin in the Linux package (tools/platform/stage_linux.py).
  set_target_properties(glancelot glancelot-decoder PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/qt/lib;$ORIGIN/../qt/lib")
  foreach(program glancelot glancelot-decoder) # the linker doesn't follow $ORIGIN to the libraries that Qt's own ones need
    target_link_options(${program} PRIVATE "LINKER:-rpath-link,${qt_prefix}/lib")
  endforeach()
endif()
if(WIN32)
  set_target_properties(glancelot_qtiff PROPERTIES DEBUG_POSTFIX d)
else() # the run path of Qt's own plugins, so that a package holds no path of the build machine
  set_target_properties(glancelot_qtiff PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/../../lib")
endif()
set_target_properties(glancelot_qtiff PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${GLANCELOT_PLUGIN_ROOT}/imageformats$<0:>" RUNTIME_OUTPUT_DIRECTORY "${GLANCELOT_PLUGIN_ROOT}/imageformats$<0:>")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:glancelot>/qt.conf" CONTENT "[Paths]\nPrefix=${qt_prefix}\nPlugins=${GLANCELOT_PLUGIN_ROOT}\n")
add_dependencies(glancelot glancelot_qtiff)
add_dependencies(glancelot-decoder glancelot_qtiff)

# For tools/platform/qt_sbom.py.
set(sources_json "{}")
foreach(name IN LISTS GLANCELOT_TIFF_SOURCES)
  string(JSON sources_json SET "${sources_json}" ${name} "{\"version\": \"${GLANCELOT_${name}_VERSION}\", \"url\": \"${GLANCELOT_${name}_URL}\", \"sha256\": \"${GLANCELOT_${name}_SHA256}\"}")
endforeach()
string(JSON sources_json SET "${sources_json}" zlib "\"${tiff_zlib_origin}\"")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/tiff-sources.json" "${sources_json}\n")

if(BUILD_TESTING)
  qt_add_executable(tiff_plugin_tests tests/tiff_plugin_tests.cpp)
  target_link_libraries(tiff_plugin_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
  target_compile_definitions(tiff_plugin_tests PRIVATE GLANCELOT_PLUGIN_ROOT="${GLANCELOT_PLUGIN_ROOT}"
    GLANCELOT_DECODER_PATH="$<TARGET_FILE:glancelot-decoder>")
  add_dependencies(tiff_plugin_tests glancelot-decoder glancelot_qtiff)
  add_test(NAME tiff_plugin COMMAND tiff_plugin_tests -o "${CMAKE_CURRENT_BINARY_DIR}/tiff_plugin-results.txt,txt" -o -,txt)
  set_tests_properties(tiff_plugin PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  glancelot_test_labels(tiff_plugin LABELS process)
  if(TARGET animation_tests)
    add_dependencies(animation_tests glancelot_qtiff) # it opens a TIFF in its own process
  endif()

  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME qt_sources COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/platform/test_qt_sources.py")
    set_tests_properties(qt_sources PROPERTIES TIMEOUT 120)
    glancelot_test_labels(qt_sources LABELS process)
    add_test(NAME packaging_checks COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/platform/test_packaging_checks.py")
    set_tests_properties(packaging_checks PROPERTIES ENVIRONMENT "GLANCELOT_CMAKE=${CMAKE_COMMAND}" TIMEOUT 120)
    glancelot_test_labels(packaging_checks LABELS process)
  endif()
endif()
