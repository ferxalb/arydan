# Native checks that count releases, for programs that allocate. Inputs: those of
# common.cmake, tool (emits C), generator, root, cc, strict, sanitize and work.
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
# Compiles the emitted C with the release-counting hook and runs it.
function(hooked source level fail_at result)
  set(status 0)
  if(result MATCHES "^E")
    set(status 1)
  endif()
  execute_process(COMMAND "${tool}" --emit "${source}" "${work}/unit.c" TIMEOUT 35
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${cc}" -std=c17 ${level} -Wall -Wextra -Wpedantic -Werror
    -Wno-unused -Wno-unused-parameter -Wno-tautological-compare ${sanitize}
    -DFAIL_AT=${fail_at} -include "${root}/tests/differential/hook.h"
    "${work}/unit.c" -o "${work}/hooked"
    TIMEOUT 60 COMMAND_ERROR_IS_FATAL ANY)
  run_native("${work}/hooked" ${status} "${result}")
endfunction()
# Interpreter and shipped driver at both levels, then the hooked units.
function(both source result)
  compare("${source}" "${result}")
  if(native AND strict)
    hooked("${source}" -O0 0 "${result}")
    hooked("${source}" -O2 0 "${result}")
  endif()
endfunction()
# One trap, located independently of the compiler.
function(trap code before token after)
  file(WRITE "${work}/trap.ery" "${before}${token}${after}")
  string(LENGTH "${before}" start)
  string(LENGTH "${before}${token}" end)
  both("${work}/trap.ery" "${code} ${start} ${end}")
endfunction()
# Checks many programs in the generator and the first `count` of them natively,
# each also with one host failure injected.
function(generated checked count)
  # Half of them at a time, so that each half has the limit to itself.
  math(EXPR half "${checked} / 2")
  execute_process(COMMAND "${generator}" "${work}" ${half} 0 ${half} 0 TIMEOUT 60
    OUTPUT_VARIABLE summary COMMAND_ERROR_IS_FATAL ANY)
  message(STATUS "${summary}")
  execute_process(COMMAND "${generator}" "${work}" ${half} ${count} TIMEOUT 60
    OUTPUT_VARIABLE summary COMMAND_ERROR_IS_FATAL ANY)
  message(STATUS "${summary}")
  math(EXPR last_case "${count} - 1")
  set(injected 0)
  foreach(i RANGE ${last_case})
    file(READ "${work}/case${i}.expected" result)
    string(STRIP "${result}" result)
    both("${work}/case${i}.ery" "${result}")
    file(READ "${work}/case${i}.inject" inject)
    if(native AND strict AND inject MATCHES "^([1-9][0-9]*) (E406 [0-9]+ [0-9]+)")
      hooked("${work}/case${i}.ery" -O2 ${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
      math(EXPR injected "${injected} + 1")
    endif()
  endforeach()
  if(native AND strict AND injected EQUAL 0)
    message(FATAL_ERROR "no native host failure was injected")
  endif()
  message(STATUS "native cases ${count}, injected ${injected}")
endfunction()
function(no_leftovers)
  file(GLOB leftovers ".ery-*" "${work}/.ery-*")
  if(leftovers)
    message(FATAL_ERROR "scratch files left behind: ${leftovers}")
  endif()
endfunction()
