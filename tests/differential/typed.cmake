# Typed programs natively: the examples against handwritten C, the 8-bit operand
# pairs that do not trap, one trap of each kind, sources older than suffixed
# numbers, generated programs and failed typed allocations. Inputs: cli,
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

if(part STREQUAL "random")
  # 10000 programs checked against the interpreter, the first ones natively too. The
  # suite typed_programs checks the next 10000.
  if(NOT DEFINED count)
    set(count 24)
  endif()
  execute_process(COMMAND "${tool}" "${work}/random" 10000 ${count} TIMEOUT 120
    COMMAND_ERROR_IS_FATAL ANY)
  math(EXPR last_case "${count} - 1")
  foreach(i RANGE ${last_case})
    file(READ "${work}/random/case${i}.expected" result)
    string(STRIP "${result}" result)
    both("${work}/random/case${i}.ery" "${result}")
  endforeach()
  file(GLOB leftovers ".ery-*" "${work}/.ery-*")
  if(leftovers)
    message(FATAL_ERROR "scratch files left behind: ${leftovers}")
  endif()
  return()
endif()

# The reference prints one "name value" line for each example.
execute_process(COMMAND "${reference}" TIMEOUT 10 OUTPUT_VARIABLE lines
  COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[a-z0-9]+ [0-9]+" pairs "${lines}")
list(LENGTH pairs examples)
if(NOT examples EQUAL 10)
  message(FATAL_ERROR "reference printed ${lines}")
endif()
foreach(pair IN LISTS pairs)
  string(REPLACE " " ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 result)
  both("${root}/examples/types/${name}.ery" "${result}")
endforeach()

# Every u8 and i8 operand pair that does not trap. The generator has already checked the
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

# Native traps are sampled: each kind at an 8-bit type, not every operand pair
# that traps. The program is before, token and after; the trap is at the token.
function(trap code before token after)
  set(source "${before}${token}${after}")
  file(WRITE "${work}/trap.ery" "${source}")
  string(LENGTH "${before}" start)
  string(LENGTH "${before}${token}" end)
  both("${work}/trap.ery" "${code} ${start} ${end}")
endfunction()
set(main "fn main()->u64{")
set(unsigned "${main}let a=255u8 let b=1u8 let z=0u8 let x=")
set(signed "${main}let a=-128i8 let b=-1i8 let z=0i8 let x=")
trap(E401 "${unsigned}a" "+" "b 0}")
trap(E401 "${unsigned}z" "-" "b 0}")
trap(E401 "${unsigned}a" "*" "a 0}")
trap(E402 "${unsigned}a" "/" "z 0}")
trap(E402 "${unsigned}a" "%" "z 0}")
trap(E401 "${unsigned}a" "<<" "1 0}")
trap(E408 "${unsigned}b" "<<" "8 0}")
trap(E408 "${unsigned}b" ">>" "8 0}")
trap(E401 "${signed}a" "+" "b 0}")
trap(E401 "${signed}a" "-" "1i8 0}")
trap(E401 "${signed}a" "*" "b 0}")
trap(E401 "${signed}a" "/" "b 0}")
trap(E401 "${signed}a" "%" "b 0}")
trap(E402 "${signed}a" "/" "z 0}")
trap(E402 "${signed}a" "%" "z 0}")
trap(E401 "${signed}a" "<<" "1 0}")
trap(E408 "${signed}b" "<<" "8 0}")
trap(E408 "${signed}b" ">>" "8 0}")
trap(E401 "${signed}" "-" "a 0}")
trap(E407 "${signed}" "cast" "(u8,a) 0}")
trap(E409 "enum E:u8{A=1}${main}let v=2u8 let x=" "cast" "(E,v) 0}")
trap(E403 "${main}let a=[1u8,2u8] let s=a[1..1] let x=s" "[" "0] 0}")
trap(E404 "${main}let a=[1u8,2u8] let s=a[2" ".." "1] 0}")

# Sources from before numbers had prefixes and suffixes, where a number ended at
# its first letter. The result is worked out from that rule.
function(legacy result source)
  file(WRITE "${work}/legacy.ery" "${source}")
  both("${work}/legacy.ery" "${result}")
endfunction()
legacy(2 "${main}let u8=2 let x=1u8}")
legacy(4 "fn u64(x:u64)->u64{x+1}${main}let a=5u64(3)}")
legacy(15 "fn x1(x:u64)->u64{x+10}${main}let a=0x1(5)}")
legacy(15 "fn b1(x:u64)->u64{x+10}${main}let a=0b1(5)}")
legacy(5 "${main}let u64=5u64}")
legacy(7 "${main}let mut b1=1 let y=0b1=7 b1+y}")
legacy(3 "${main}let x1g=3 let y=0x1g}")
legacy(4 "${main}let xffu8=3 let y=0xffu8+1}")
legacy(9 "${main}let mut b1=[1,2] if true{let y=0b1[0]=9} b1[0]}")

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
