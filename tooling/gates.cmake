cmake_minimum_required(VERSION 4.5)
function(gate)
  execute_process(COMMAND ${ARGV} TIMEOUT 180 COMMAND_ERROR_IS_FATAL ANY)
endfunction()
gate("${CMAKE_COMMAND}" -P tooling/public.cmake)
foreach(mode release sanitizer)
  set(dir "${prefix}build-${mode}")
  if(mode STREQUAL "release")
    gate("${CMAKE_COMMAND}" -S . -B "${dir}" -DCMAKE_BUILD_TYPE=Release -DSANITIZE=OFF)
  else()
    gate("${CMAKE_COMMAND}" -S . -B "${dir}" -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=ON)
  endif()
  gate("${CMAKE_COMMAND}" --build "${dir}" --parallel 4)
  # The longest suites are steps of their own so that each fits the step limit.
  gate("${CMAKE_CTEST_COMMAND}" --test-dir "${dir}" --output-on-failure
    -E "^(campaign_[a-z]+|heap|runtime_[0-3]|context|memory_native|resource_native|compose_native|typed_native|typed_programs|modules_native|streams_[a-z]+|mutate|mutants_[a-z]+|native_code|witness|scalar_native_[0-3])$")
  foreach(suite heap runtime_0 runtime_1 runtime_2 runtime_3 context campaign_memory campaign_resource campaign_compose campaign_typed memory_native resource_native compose_native typed_native typed_programs modules_native
      streams_generated streams_programs streams_random
      mutate mutants_files mutants_types mutants_owners native_code witness scalar_native_0 scalar_native_1 scalar_native_2 scalar_native_3)
    gate("${CMAKE_CTEST_COMMAND}" --test-dir "${dir}" --output-on-failure -R "^${suite}$")
  endforeach()
endforeach()
