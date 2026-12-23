# Algorithms, traps, non-termination and generated programs. Inputs: cli, tool
# (the generator), root, native, cc and strict (GCC or Clang).
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/native-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

# The backend's C must also be clean and well defined when optimized.
function(optimized source result)
  if(NOT native OR NOT strict)
    return()
  endif()
  set(status 0)
  if(result MATCHES "^E")
    set(status 1)
  endif()
  execute_process(COMMAND "${tool}" --emit "${source}" "${work}/unit.c" TIMEOUT 35
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${cc}" -std=c17 -O2 -Wall -Wextra -Wpedantic -Werror
    -Wno-unused -Wno-unused-parameter -Wno-tautological-compare
    ${sanitize} "${work}/unit.c" -o "${work}/optimized"
    TIMEOUT 60 COMMAND_ERROR_IS_FATAL ANY)
  run_native("${work}/optimized" ${status} "${result}")
endfunction()
function(both source result)
  compare("${source}" "${result}")
  optimized("${source}" "${result}")
endfunction()

both("${root}/examples/fibonacci.ery" 2880067194370816120)
both("${root}/examples/gcd.ery" 21)
both("${root}/examples/factorial.ery" 2432902008176640000)
both("${root}/examples/primes.ery" 1229)
both("${root}/examples/nested.ery" 871179)
# Multiplication around 2^32.
function(product a b result)
  file(WRITE "${work}/product.ery" "fn f(a:u64,b:u64)->u64{a*b} fn main()->u64{f(${a},${b})}")
  both("${work}/product.ery" "${result}")
endfunction()
product(4294967295 4294967297 18446744073709551615)
product(4294967296 4294967295 18446744069414584320)
product(4294967296 4294967296 "E401 24 25")
product(2 9223372036854775807 18446744073709551614)
product(2 9223372036854775808 "E401 24 25")

# One trap of each kind, at the operator, located independently of the compiler.
function(trap code before token after)
  file(WRITE "${work}/trap.ery" "${before}${token}${after}")
  string(LENGTH "${before}" start)
  string(LENGTH "${before}${token}" end)
  both("${work}/trap.ery" "${code} ${start} ${end}")
endfunction()
set(m "fn main()->u64{")
trap(E401 "${m}let mut r=1 let mut i=1 while i<=21{r=r" "*" "i i=i+1} r}")
trap(E401 "${m}let mut n=3 while true{n=n" "-" "1} 0}")
trap(E402 "${m}let mut d=3 let mut s=0 while true{s=s+100" "/" "d d=d-1} 0}")
trap(E402 "${m}if true&&1" "%" "0==0{return 1} 0}")
# A branch that is not taken may trap without effect.
file(WRITE "${work}/untaken.ery" "${m}let mut x=1 if x==0{x=1/0}else if false&&1%0==0{x=0-1} x}")
both("${work}/untaken.ery" 1)

# A program that never terminates stays running, also when optimized. The
# interpreter reports its own budget instead.
file(WRITE "${work}/forever.ery" "${m}while true{} 1/0}")
expect(1 "E003" run "${work}/forever.ery" --json)
function(hangs exe)
  execute_process(COMMAND "${exe}" TIMEOUT 1 RESULT_VARIABLE rc OUTPUT_VARIABLE got)
  if(NOT rc MATCHES "timeout" OR got)
    message(FATAL_ERROR "expected a timeout from ${exe}: ${rc} ${got}")
  endif()
endfunction()
if(native)
  expect(0 "^$" build "${work}/forever.ery" --backend c --out "${work}/forever")
  hangs("${work}/forever")
  if(strict)
    execute_process(COMMAND "${tool}" --emit "${work}/forever.ery" "${work}/forever.c"
      TIMEOUT 35 COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${cc}" -std=c17 -O2 "${work}/forever.c" -o "${work}/forever-o2"
      TIMEOUT 60 COMMAND_ERROR_IS_FATAL ANY)
    hangs("${work}/forever-o2")
  endif()
endif()

set(count 40)
execute_process(COMMAND "${tool}" "${work}" 4000 ${count} TIMEOUT 60
  COMMAND_ERROR_IS_FATAL ANY)
math(EXPR last_case "${count} - 1")
foreach(i RANGE ${last_case})
  file(READ "${work}/case${i}.expected" result)
  string(STRIP "${result}" result)
  both("${work}/case${i}.ery" "${result}")
endforeach()
file(GLOB leftovers ".ery-*" "${work}/.ery-*")
if(leftovers)
  message(FATAL_ERROR "scratch files left behind: ${leftovers}")
endif()
