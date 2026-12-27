# Programs whose structs own buffers, natively at both supported levels: the
# examples, traps with owners held in every way, loans of neighbouring ranges,
# the order of release and generated programs. Inputs: those of resource.cmake
# and part, `random` for the generated programs and otherwise for the rest.
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/hooked.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/compose-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

if(part STREQUAL "random")
  generated(10000 24)
  no_leftovers()
  return()
endif()

# Results known without running them. For frames, c(n) is the checksum
# s = s * 31 + k % 7 + 3 modulo 65,521 of the first n bytes: c(40) = 13,686 and
# c(8) = 51,396, and 9 bytes are counted twice. 5 6 are exchanged for 2 3 and so
# on, then 6 1 are written over the first two. The sum 55, and 12, 20 and 3.
both("${root}/examples/composition/frames.ery" 1368651414)
both("${root}/examples/composition/halves.ery" 6161237)
both("${root}/examples/composition/table.ery" 55035)

set(p "struct P{n:u64,b:own u8[]}struct Q{p:P,a:own u64[]}")
set(q "Q{p:P{n:7,b:own(u8,3)},a:own(2)}")
set(m "fn main()->u64{")
# With owners in the caller, the callee, an argument already moved in, a region
# and a member that has just been replaced.
trap(E403 "${p}fn f(x,y:Q){let mut c=move(x) let d=move(y) c.p.b=own(u8,1) region{let r=alloc(2) c.p.b"
  "[" "9]=1u8} move(c)}${m}let k=own(4) let z=f(${q},${q}) 0}")
trap(E402 "${p}fn f(x:Q,n){n+x.p.n}${m}let mut k=${q} let n=0 f(move(k),1" "/" "n)}")
trap(E404 "${p}fn f(x:Q,n){n+x.p.n}${m}let k=${q} f(${q},len(k.a[2" ".." "1]))}")
trap(E401 "${p}${m}let k=Q{p:P{n:1,b:own(u8,3)},a:own(0" "-" "1)} 0}")
trap(E401 "${p}${m}let mut k=${q} k.p=P{b:own(u8,3),n:k.p.n" "-" "8} 0}")
trap(E405 "${p}${m}let k=Q{p:P{n:1,b:own(u8,1048575)},a:" "own" "(2)} 0}")
trap(E405 "${p}${m}let mut k=Q{p:P{n:1,b:own(u8,1048575)},a:own(1)} k.a=" "own" "(1) 0}")
# Ranges next to each other, one element each.
file(WRITE "${work}/apart.ery" "fn swap(a,b){let t=a[0] a[0]=b[0] b[0]=t}
fn sort(a){let mut n=len(a) while n>1{let mut i=0 while i+1<n{if a[i]>a[i+1]{swap(a[i..i+1],a[i+1..i+2])} i=i+1} n=n-1}}
fn main(){let mut a=[3,9,1,7,5,8,2,6,4] sort(a[..]) let mut v=0 let mut i=0 while i<9{v=v*10+a[i] i=i+1} v}")
both("${work}/apart.ery" 123456789)

# The number of each allocation, in the order of release.
function(ordered source order)
  if(NOT native OR NOT strict)
    return()
  endif()
  file(WRITE "${work}/order.ery" "${source}")
  execute_process(COMMAND "${tool}" --emit "${work}/order.ery" "${work}/unit.c" TIMEOUT 35
    COMMAND_ERROR_IS_FATAL ANY)
  foreach(level -O0 -O2)
    execute_process(COMMAND "${cc}" -std=c17 ${level} ${sanitize} -DFAIL_AT=0 -DORDER
      -include "${root}/tests/differential/hook.h" "${work}/unit.c" -o "${work}/ordered"
      TIMEOUT 60 COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${work}/ordered" TIMEOUT 5 OUTPUT_VARIABLE got ERROR_VARIABLE err)
    if(NOT got MATCHES "^${order} 0\n$" OR err MATCHES "unreleased")
      message(FATAL_ERROR "released in order ${got}${err}, expected ${order}")
    endif()
  endforeach()
endfunction()
ordered("${p}${m}let k=${q} let j=own(1) 0}" "3 2 1")
ordered("${p}${m}let mut k=${q} k.p.b=own(u8,1) 0}" "1 2 3")
ordered("${p}${m}let mut k=${q} k=${q} let j=move(k) 0}" "2 1 4 3")
ordered("${p}${m}let mut k=${q} k.p=P{b:own(u8,1),n:0} 0}" "1 2 3")

no_leftovers()
