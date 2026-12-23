# Typed programs natively: the examples against handwritten C, every 8-bit
# operand pair, generated programs and failed typed allocations. Inputs: cli,
# tool (the generator), emit (emits C), reference, root, native, cc, strict
# (GCC or Clang), sanitize and count (generated programs run natively).
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/typed-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}/random" "${work}/exhaustive")

# The emitted C, optimized under strict warnings with the release-counting hook.
function(hooked source fail_at result)
  if(NOT native OR NOT strict)
    return()
  endif()
  set(status 0)
  if(result MATCHES "^E")
    set(status 1)
  endif()
  execute_process(COMMAND "${emit}" --emit "${source}" "${work}/unit.c"
    TIMEOUT 35 COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${cc}" -std=c17 -O2 -Wall -Wextra -Wpedantic -Werror
    -Wno-unused -Wno-unused-parameter -Wno-tautological-compare ${sanitize}
    -DFAIL_AT=${fail_at} -include "${root}/tests/differential/hook.h"
    "${work}/unit.c" -o "${work}/hooked"
    TIMEOUT 60 COMMAND_ERROR_IS_FATAL ANY)
  run_native("${work}/hooked" ${status} "${result}")
endfunction()
function(both source result)
  compare("${source}" "${result}")
  hooked("${source}" 0 "${result}")
endfunction()

# The reference prints one "name value" line for each example.
execute_process(COMMAND "${reference}" TIMEOUT 10 OUTPUT_VARIABLE lines
  COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[a-z0-9]+ [0-9]+" pairs "${lines}")
list(LENGTH pairs examples)
if(NOT examples EQUAL 8)
  message(FATAL_ERROR "reference printed ${lines}")
endif()
foreach(pair IN LISTS pairs)
  string(REPLACE " " ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 result)
  both("${root}/examples/types/${name}.ery" "${result}")
endforeach()

# Every u8 and i8 operand pair. The generator has already checked the
# interpreter against its own oracle.
execute_process(COMMAND "${tool}" "${work}/exhaustive" exhaustive TIMEOUT 60
  COMMAND_ERROR_IS_FATAL ANY)
file(GLOB sweeps "${work}/exhaustive/*.ery")
list(LENGTH sweeps sweep_count)
if(NOT sweep_count EQUAL 14)
  message(FATAL_ERROR "expected 14 sweeps, got ${sweep_count}")
endif()
foreach(source IN LISTS sweeps)
  string(REGEX REPLACE "\\.ery$" ".expected" expected "${source}")
  file(READ "${expected}" result)
  string(STRIP "${result}" result)
  both("${source}" "${result}")
endforeach()

# 20000 programs checked against the interpreter, the first ones natively too.
if(NOT DEFINED count)
  set(count 24)
endif()
execute_process(COMMAND "${tool}" "${work}/random" 20000 ${count} TIMEOUT 120
  COMMAND_ERROR_IS_FATAL ANY)
math(EXPR last_case "${count} - 1")
foreach(i RANGE ${last_case})
  file(READ "${work}/random/typed${i}.expected" result)
  string(STRIP "${result}" result)
  both("${work}/random/typed${i}.ery" "${result}")
endforeach()

# A failed host allocation of each typed buffer is reported at its own call and
# releases the others.
set(before "fn main()->u64{region{let a=")
set(first "alloc")
set(middle "(u8,3) region{let b=")
set(second "alloc")
set(third_before "(i16,5) if len(a)==3{let c=")
set(third "alloc")
set(after "(bool,2) return len(b)+len(c)}}} 0}")
file(WRITE "${work}/fail.ery"
  "${before}${first}${middle}${second}${third_before}${third}${after}")
both("${work}/fail.ery" 7)
set(prefix "")
set(k 1)
foreach(piece before middle third_before)
  string(APPEND prefix "${${piece}}")
  string(LENGTH "${prefix}" start)
  math(EXPR end "${start} + 5")
  hooked("${work}/fail.ery" ${k} "E406 ${start} ${end}")
  string(APPEND prefix "alloc")
  math(EXPR k "${k} + 1")
endforeach()

file(GLOB leftovers ".ery-*" "${work}/.ery-*")
if(leftovers)
  message(FATAL_ERROR "scratch files left behind: ${leftovers}")
endif()
