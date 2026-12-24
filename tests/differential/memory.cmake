# Memory workloads, traps and generated programs, natively at both supported
# levels. Inputs: cli, tool (emits C), generator, root, native, cc, strict (GCC or
# Clang) and sanitize.
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/hooked.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/memory-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

both("${root}/examples/memory/sum.ery" 523814050083101)
both("${root}/examples/memory/minmax.ery" 3091)
both("${root}/examples/memory/reverse.ery" 7654321)
both("${root}/examples/memory/prefix.ery" 50500155)
both("${root}/examples/memory/histogram.ery" 166167314)
both("${root}/examples/memory/nested.ery" 6142200)
both("${root}/examples/memory/window.ery" 632460)
both("${root}/examples/memory/sort.ery" 1235789)

# The debug profile preserves the same observations.
if(native)
  foreach(level 0 2)
    set(exe "${work}/profile-${level}")
    expect(0 "\"flags\":\\[\"-std=c17\",\"-O${level}\"\\]" build
      "${root}/examples/memory/nested.ery" --backend c --out "${exe}" --opt ${level} --json)
    run_native("${exe}" 0 6142200)
  endforeach()
  expect(2 E012 build "${root}/examples/answer.ery" --backend c --out "${work}/no" --opt 3)
  expect(2 E012 build "${root}/examples/answer.ery" --backend c --out "${work}/no" --opt)
  expect(2 E012 build "${root}/examples/answer.ery" --backend c --out "${work}/no" --json --json)
endif()

# One trap of each kind, located independently of the compiler.
set(m "fn main()->u64{")
trap(E403 "${m}region{let b=alloc(3) let mut i=0 let mut s=0 while true{s=s+b" "["
  "i] i=i+1}} 0}")
# A bad index in the callee and a bad range in the caller, both under a loan.
trap(E403 "fn w(a){a" "[" "1]=1 0} fn main(){region{let mut b=alloc(1) return w(b[..])}}")
trap(E404 "fn w(a){a[0]=1 0} fn main(){region{let mut b=alloc(1) return w(b[2" ".." "])}}")
trap(E404 "${m}region{let b=alloc(3) region{let c=alloc(1) return len(b[2" ".."
  "1])}}}")
trap(E405 "${m}region{while true{let b=" "alloc" "(1000)}} 0}")

# Allocation in a loop that never ends stays running, also when optimized.
if(native)
  file(WRITE "${work}/forever.ery" "${m}while true{region{let b=alloc(1)}} 0}")
  expect(1 "E003" run "${work}/forever.ery" --json)
  expect(0 "^$" build "${work}/forever.ery" --backend c --out "${work}/forever")
  execute_process(COMMAND "${work}/forever" TIMEOUT 1 RESULT_VARIABLE rc OUTPUT_VARIABLE got)
  if(NOT rc MATCHES "timeout" OR got)
    message(FATAL_ERROR "expected a timeout: ${rc} ${got}")
  endif()
endif()

generated(4000 24)
no_leftovers()
