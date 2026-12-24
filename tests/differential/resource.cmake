# Programs that own buffers, natively at both supported levels: the examples, a
# trap with buffers held in every way, and generated programs. Inputs: cli, tool
# (emits C), generator, root, native, cc, strict (GCC or Clang) and sanitize.
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/hooked.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/resource-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

# Results known without running them: primes below 10,000; the sum of the first
# 100 squares and the capacity 128; sorted digits; 7 * (1 + 3 + 5 + 7 + 9) and 5
# elements; 4,950 twice in 7 and 4 batches.
both("${root}/examples/resources/sieve.ery" 1229)
both("${root}/examples/resources/stack.ery" 338350128)
both("${root}/examples/resources/merge.ery" 1235789)
both("${root}/examples/resources/pipeline.ery" 1755)
both("${root}/examples/resources/batches.ery" 990011)

set(m "fn main()->u64{")
set(end "fn end(b:own u64[]){}")
# With buffers in the caller, the callee, an argument already moved in, a region
# and a temporary.
trap(E403 "fn f(a,b){let mut c=move(a) let d=own(u8,3) region{let r=alloc(2) c" "["
  "9]=b[0] } move(c)}${m}let x=own(2) let y=own(3) let z=f(move(x),y[..]) 0}")
trap(E404 "fn two(a,n){let b=move(a) len(b)+n}fn n(a){len(a)}${m}let x=own(2) two(own(4),n(x[2"
  ".." "1]))}")
trap(E402 "${end}${m}let mut a=own(3) end(move(a)) a=own(2) let b=move(a) 1" "/" "b[1]}")
trap(E401 "fn f(){let a=own(2) a[1]" "-" "1} fn main(){let b=own(1) region{let c=alloc(1) return f()}}")
# One budget for regions and owned buffers, on both sides of its edge, of
# elements and of allocations.
file(WRITE "${work}/edge.ery" "${m}let a=own(u8,1048575) region{let b=alloc(1) return len(a)+len(b)}}")
both("${work}/edge.ery" 1048576)
trap(E405 "${m}let a=own(u8,1048575) region{let b=" "alloc" "(2)} 0}")
trap(E405 "${m}region{let b=alloc(u8,1048575) let a=" "own" "(2)} 0}")
trap(E405 "${m}let a=" "own" "(18446744073709551615) 0}")
file(WRITE "${work}/many.ery"
  "${m}let a=own(0) region{let mut i=0 while i<4094{let b=alloc(0) i=i+1} let c=own(0) return i}}")
both("${work}/many.ery" 4094)
trap(E405 "${m}let a=own(0) region{let mut i=0 while i<4095{let b=alloc(0) i=i+1} let c=" "own"
  "(0) return i}}")
trap(E405 "${m}let a=own(0) region{while true{let b=" "alloc" "(0)}} 0}")

# A loop that makes and gives away buffers and never ends stays running.
if(native)
  file(WRITE "${work}/forever.ery" "${end}fn main(){while true{let a=own(1) end(move(a))} 0}")
  expect(1 "E003" run "${work}/forever.ery" --json)
  expect(0 "^$" build "${work}/forever.ery" --backend c --out "${work}/forever")
  execute_process(COMMAND "${work}/forever" TIMEOUT 1 RESULT_VARIABLE rc OUTPUT_VARIABLE got)
  if(NOT rc MATCHES "timeout" OR got)
    message(FATAL_ERROR "expected a timeout: ${rc} ${got}")
  endif()
endif()

generated(10000 24)
no_leftovers()
