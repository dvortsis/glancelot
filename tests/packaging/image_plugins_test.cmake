# The package check in cmake/ImagePlugins.cmake, on disposable folders of empty files.
#   cmake -DCHECK=<cmake/ImagePlugins.cmake> -DWORK=<scratch folder> -P image_plugins_test.cmake
set(shipped qgif qico qjpeg qtga qtiff qwbmp qwebp) # written out on purpose: a change of the list must be a decision

function(run_case name expected suffix pattern)
  set(folder "${WORK}/${name}")
  file(REMOVE_RECURSE "${folder}")
  file(MAKE_DIRECTORY "${folder}")
  foreach(file IN LISTS ARGN)
    file(TOUCH "${folder}/${file}")
  endforeach()
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DGLANCELOT_PLUGIN_DIR=${folder}" "-DGLANCELOT_PLUGIN_SUFFIX=${suffix}" -P "${CHECK}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output TIMEOUT 60)
  if(result EQUAL 0)
    set(outcome pass)
  else()
    set(outcome fail)
  endif()
  string(REGEX REPLACE "[ \r\n]+" " " output "${output}") # CMake wraps long messages
  if(NOT outcome STREQUAL expected OR NOT output MATCHES "${pattern}")
    message(SEND_ERROR "${name}: expected ${expected} with '${pattern}', got ${outcome}: ${output}")
  else()
    message(STATUS "${name}: ${outcome}, as expected")
  endif()
endfunction()

list(TRANSFORM shipped APPEND ".dll" OUTPUT_VARIABLE windows)
list(TRANSFORM shipped APPEND "d.dll" OUTPUT_VARIABLE windows_debug)
list(TRANSFORM shipped PREPEND "lib" OUTPUT_VARIABLE linux)
list(TRANSFORM linux APPEND ".so")
set(windows_short ${windows})
list(REMOVE_ITEM windows_short qtiff.dll)
set(linux_short ${linux})
list(REMOVE_ITEM linux_short libqwebp.so)

run_case(windows pass "" "match the list" ${windows})
run_case(windows_debug pass "d" "match the list" ${windows_debug})
run_case(linux pass "" "match the list" ${linux})
run_case(windows_extra fail "" "Missing: \\[\\]\\. Not on the list: \\[qicns\\.dll\\]" ${windows} qicns.dll)
run_case(linux_extra fail "" "Missing: \\[\\]\\. Not on the list: \\[libqicns\\.so\\]" ${linux} libqicns.so)
run_case(debug_in_release fail "" "Not on the list: \\[qgifd\\.dll\\]" ${windows} qgifd.dll)
run_case(windows_missing fail "" "Missing: \\[qtiff\\]" ${windows_short})
run_case(linux_missing fail "" "Missing: \\[qwebp\\]" ${linux_short})
run_case(empty fail "" "Missing: \\[qgif;qico;qjpeg;qtga;qtiff;qwbmp;qwebp\\]")
