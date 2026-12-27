# The gates on a POSIX host: the publication check, then a Release and a
# sanitizer build, each with the suites of a profile. No step needs a person, and
# no suite is named here: tests/profiles.cmake has them.
#
#   cmake [-Dprofile=local|fast|pr|full] [-Djobs=N] [-Dprefix=DIR/] [-Dgenerator=NAME]
#     -P tooling/gates.cmake
#
# profile    full (the default) is every suite. fast leaves out the sanitizer build.
#            local is host-relevant Release suites, run one suite at a time.
# jobs       how many places CTest and the build have, 2 unless stated.
#            local always runs one test suite at a time.
# prefix     put before the names build-release and build-sanitizer.
# generator  of CMake, for a tree that has none yet. Ninja where it is found,
#            else what CMake chooses. A tree that exists keeps its own.
#
# The build trees are kept, so a second run builds only what changed. A compiler
# cache is used if CMAKE_C_COMPILER_LAUNCHER names one in the environment.
cmake_minimum_required(VERSION 4.5)
if(NOT DEFINED profile)
  set(profile full)
endif()
if(NOT DEFINED jobs)
  set(jobs 2)
endif()
if(NOT profile MATCHES "^(local|fast|pr|full)$" OR NOT jobs MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "profile is local, fast, pr or full, and jobs a positive number")
endif()
if(NOT DEFINED generator)
  find_program(NINJA NAMES ninja)
  if(NINJA)
    set(generator Ninja)
  endif()
endif()
# A limit of a step only ends one that hangs. Each suite has its own in CTest.
# Each step says how long it took.
function(gate name seconds)
  string(TIMESTAMP from "%s")
  execute_process(COMMAND ${ARGN} TIMEOUT ${seconds} COMMAND_ERROR_IS_FATAL ANY)
  string(TIMESTAMP to "%s")
  math(EXPR took "${to} - ${from}")
  message(STATUS "gate ${name}: ${took} s")
endfunction()
set(only "")
if(NOT profile STREQUAL "full")
  set(only -L "^${profile}$")
endif()
set(modes release sanitizer)
set(test_jobs ${jobs})
if(profile STREQUAL "fast")
  set(modes release)
elseif(profile STREQUAL "local")
  set(modes release)
  set(test_jobs 1)
  if(jobs GREATER 2)
    set(jobs 2)
  endif()
endif()
gate(public 180 "${CMAKE_COMMAND}" -P tooling/public.cmake)
foreach(mode IN LISTS modes)
  set(dir "${prefix}build-${mode}")
  set(with "")
  if(DEFINED generator AND NOT EXISTS "${dir}/CMakeCache.txt")
    set(with -G "${generator}")
  endif()
  if(mode STREQUAL "release")
    set(type Release)
    set(sanitize OFF)
  else()
    set(type Debug)
    set(sanitize ON)
  endif()
  gate("configure ${mode}" 180 "${CMAKE_COMMAND}" -S . -B "${dir}" ${with}
    -DCMAKE_BUILD_TYPE=${type} -DSANITIZE=${sanitize})
  gate("build ${mode}" 900 "${CMAKE_COMMAND}" --build "${dir}" --parallel ${jobs})
  # All suites in one run. One that fails does not keep the others from running.
  gate("test ${mode}" 3600 "${CMAKE_CTEST_COMMAND}" --test-dir "${dir}" --parallel ${test_jobs}
    ${only} --no-tests=error --output-on-failure)
endforeach()
message(STATUS "gates passed: profile ${profile}")
