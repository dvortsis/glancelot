# DOCKER-START: which browser connections the Docker desktop accepts, and that docker/start.py asks for the check.
# Python only, no container. The Docker build stage has no copy of docker/, so the test is registered elsewhere only.
if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/docker/start.py")
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME docker_start COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/docker/docker_start_test.py" "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(docker_start PROPERTIES TIMEOUT 120)
  endif()
endif()
