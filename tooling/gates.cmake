# The gates on a POSIX host: the publication check, then a Release and a
# sanitizer build, each with the suites of a profile. No step needs a person, and
# no suite is named here: tests/profiles.cmake has them.
#
#   cmake [-Dprofile=fast|pr|full] [-Djobs=N] [-Dprefix=DIR/] -P tooling/gates.cmake
#
# profile  full (the default) is every suite. fast leaves out the sanitizer build.
# jobs     how many places CTest and the build have, 2 unless stated.
# prefix   put before the names build-release and build-sanitizer.
cmake_minimum_required(VERSION 4.5)
if(NOT DEFINED profile)
  set(profile full)
endif()
if(NOT DEFINED jobs)
  set(jobs 2)
endif()
if(NOT profile MATCHES "^(fast|pr|full)$" OR NOT jobs MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "profile is fast, pr or full, and jobs a positive number")
endif()
# A limit of a step only ends one that hangs. Each suite has its own in CTest.
function(gate seconds)
  execute_process(COMMAND ${ARGN} TIMEOUT ${seconds} COMMAND_ERROR_IS_FATAL ANY)
endfunction()
set(only "")
if(NOT profile STREQUAL "full")
  set(only -L "^${profile}$")
endif()
set(modes release sanitizer)
if(profile STREQUAL "fast")
  set(modes release)
endif()
gate(180 "${CMAKE_COMMAND}" -P tooling/public.cmake)
foreach(mode IN LISTS modes)
  set(dir "${prefix}build-${mode}")
  if(mode STREQUAL "release")
    gate(180 "${CMAKE_COMMAND}" -S . -B "${dir}" -DCMAKE_BUILD_TYPE=Release -DSANITIZE=OFF)
  else()
    gate(180 "${CMAKE_COMMAND}" -S . -B "${dir}" -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=ON)
  endif()
  gate(900 "${CMAKE_COMMAND}" --build "${dir}" --parallel ${jobs})
  # All suites in one run. One that fails does not keep the others from running.
  gate(3600 "${CMAKE_CTEST_COMMAND}" --test-dir "${dir}" --parallel ${jobs} ${only}
    --no-tests=error --output-on-failure)
endforeach()
message(STATUS "gates passed: profile ${profile}")
