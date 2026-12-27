# Qualification beyond the registered suites, on Linux x86_64, and the defects of
# macOS on macOS. Run from the root.
#
#   cmake -Dpart=PART -Dwork=DIR [-Djobs=N] [-Dshard=N -Dshards=M] [-Dsystem=ON]
#     -P tooling/exhaustive.cmake
#
# campaigns  every program of the four campaigns through the C backend as well
# mutation   longer mutation, model and differential runs with other counts
# defects    tests/defects.cmake, or shard N of M of it. With system=ON only the defects that need
#            the system of this host, which is how macOS runs it
#
# DIR must not exist. The registered suites are not run again: see gates.cmake.
cmake_minimum_required(VERSION 4.5)
if(NOT work OR EXISTS "${work}")
  message(FATAL_ERROR "work must name a directory that does not exist")
endif()
get_filename_component(work "${work}" ABSOLUTE)
if(NOT DEFINED jobs)
  set(jobs 2)
endif()
function(step seconds)
  execute_process(COMMAND ${ARGN} TIMEOUT ${seconds} COMMAND_ERROR_IS_FATAL ANY)
endfunction()
if(part STREQUAL "defects")
  if(NOT DEFINED shards)
    set(shard 0)
    set(shards 1)
  endif()
  step(36000 "${CMAKE_COMMAND}" "-Dwork=${work}" -Dpart=${shard} -Dparts=${shards}
    -Dsystem=${system}
    -P tests/defects.cmake)
  return()
endif()
if(NOT part MATCHES "^(campaigns|mutation)$")
  message(FATAL_ERROR "part is campaigns, mutation or defects")
endif()
set(build "${work}/build")
step(180 "${CMAKE_COMMAND}" -S . -B "${build}" -DCMAKE_BUILD_TYPE=Release -DEXHAUSTIVE=ON)
step(900 "${CMAKE_COMMAND}" --build "${build}" --parallel ${jobs})
if(part STREQUAL "campaigns")
  step(14400 "${CMAKE_CTEST_COMMAND}" --test-dir "${build}" -R "^campaign_" --parallel ${jobs}
    --no-tests=error --output-on-failure)
  return()
endif()
file(MAKE_DIRECTORY "${work}/mutants")
step(3600 "${build}/mutant_test" "${build}/erydan" "${work}/mutants" 10 1)
step(3600 "${build}/flow_test" 2000000 2)
step(3600 "${build}/context_test" 200000)
step(3600 "${build}/separate_test" 1000000)
step(3600 "${build}/streams_generated" 1000000 4)
step(3600 "${build}/access_generated" 1000000 4)
message(STATUS "exhaustive mutation runs passed")
