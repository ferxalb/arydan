# Modules on disk: the interpreter and the native program against results worked
# out here, and the module graphs that the loader must refuse. Inputs: cli,
# emitter (the module test), native, cc, strict and sanitize.
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/module-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
# A fresh directory for one program.
function(program name)
  set(dir "${work}/${name}" PARENT_SCOPE)
  file(MAKE_DIRECTORY "${work}/${name}")
endfunction()

# Structs, generics at several widths and owners across three modules.
program(sum)
file(WRITE "${dir}/geometry.ery"
  "pub struct Box{w:u32,h:u32}\npub generic fn area(b){b.w*b.h}\n"
  "pub generic fn largest(a,b){if a>b{return a} b}\n")
file(WRITE "${dir}/store.ery"
  "import geometry\n"
  "pub fn squares(n:u64)->own u64[]{let mut a=own(n) let mut i=0 "
  "while i<n{a[i]=geometry::largest(i*i,0) i=i+1} move(a)}\n")
file(WRITE "${dir}/main.ery"
  "import store\nimport geometry\n"
  "generic fn total(xs){let mut s=0 let mut i=0 while i<len(xs){"
  "s=s+cast(u64,xs[i]) i=i+1} s}\n"
  "fn main()->u64{let a=store::squares(50) let small=[7u8,250u8]\n"
  "let box=geometry::Box{w:6u32,h:7u32}\n"
  "total(a[..])+total(small[..])+cast(u64,geometry::area(box))}\n")
set(expected 0)
foreach(i RANGE 49)
  math(EXPR expected "${expected}+${i}*${i}")
endforeach()
math(EXPR expected "${expected}+7+250+6*7")
compare("${dir}/main.ery" "${expected}")

# A trap inside an imported module names it, in both engines.
program(trap)
file(WRITE "${dir}/part.ery" "pub generic fn minus(a,b){a-b}\n")
file(WRITE "${dir}/main.ery" "import part\nfn main()->u64{part::minus(1,2)}\n")
file(READ "${dir}/part.ery" part)
string(FIND "${part}" "-" start)
math(EXPR end "${start}+1")
expect(1 "E401.*\"module\":\"part\".*\"end\":${end},\"start\":${start}},\"version\":2"
  run "${dir}/main.ery" --json)
if(native)
  expect(0 "^$" build "${dir}/main.ery" --backend c --out "${dir}/program")
  run_native("${dir}/program" 1 "E401 ${start} ${end} m0")
endif()
# The same through the runtime, which reports a buffer budget.
program(budget)
file(WRITE "${dir}/part.ery" "pub fn big(n:u64)->u64{let a=own(n) len(a)}\n")
file(WRITE "${dir}/main.ery"
  "import part\nfn main()->u64{part::big(1000000000000)}\n")
expect(1 "E405.*\"module\":\"part\"" run "${dir}/main.ery" --json)
if(native)
  expect(0 "^$" build "${dir}/main.ery" --backend c --out "${dir}/program")
  execute_process(COMMAND "${dir}/program" TIMEOUT 5 RESULT_VARIABLE rc
    OUTPUT_VARIABLE got)
  if(NOT rc STREQUAL "1" OR NOT got MATCHES "^E405 [0-9]+ [0-9]+ m0\n$")
    message(FATAL_ERROR "budget trap: ${rc} ${got}")
  endif()
endif()

# The C of a program of several modules is clean, well defined when optimized,
# and the same on every run.
if(native AND strict)
  execute_process(COMMAND "${emitter}" --emit "${work}/unit.c" TIMEOUT 35
    OUTPUT_VARIABLE value OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${cc}" -std=c17 -O2 -Wall -Wextra -Wpedantic -Werror
    -Wno-unused -Wno-unused-parameter -Wno-tautological-compare
    ${sanitize} "${work}/unit.c" -o "${work}/optimized"
    TIMEOUT 90 COMMAND_ERROR_IS_FATAL ANY)
  run_native("${work}/optimized" 0 "${value}")
endif()

# Inspection names every module with the revision of the bytes compiled.
file(SHA256 "${work}/sum/geometry.ery" revision)
expect(0 "\"name\":\"geometry\",\"revision\":\"sha256:${revision}\""
  inspect "${work}/sum/main.ery" --json --schema 5)
set(first "${last}")
expect(0 "\"symbol\":\"geometry::area\"" inspect "${work}/sum/main.ery" --json
  --schema 5)
if(NOT last STREQUAL first)
  message(FATAL_ERROR "unstable inspection")
endif()
expect(2 "E013.*inspection version 5" inspect "${work}/sum/main.ery" --json
  --schema 4)
expect(0 "\"version\":1}" inspect "${work}/sum/main.ery" --json)
# A lone file with a generic needs version 5 too.
program(lone)
file(WRITE "${dir}/main.ery" "generic fn id(a){a} fn main()->u64{id(1)}\n")
expect(2 "E013" inspect "${dir}/main.ery" --json --schema 2)
expect(0 "\"specialized\":true.*\"name\":\"root\"" inspect "${dir}/main.ery"
  --json --schema 5)

# What the loader and the module order refuse.
function(refused name code text)
  set(dir "${work}/${name}")
  file(MAKE_DIRECTORY "${dir}")
  file(WRITE "${dir}/main.ery" "${text}")
  set(status 1)
  if(code MATCHES "E01[023]")
    set(status 2)
  endif()
  expect(${status} "\"code\":\"${code}\"" check "${dir}/main.ery" --json)
endfunction()
set(use "import m\nfn main()->u64{m::f()}\n")
set(body "pub fn f()->u64{1}\n")
refused(missing E014 "${use}")
refused(path E103 "import ../m\nfn main()->u64{0}\n")
refused(separator E014 "import a/m\nfn main()->u64{0}\n")
refused(absolute E103 "import /etc\nfn main()->u64{0}\n")
file(MAKE_DIRECTORY "${work}/twice")
file(WRITE "${work}/twice/m.ery" "${body}")
refused(twice E236 "import m\nimport m\nfn main()->u64{0}\n")
# A file that differs from the name only in case is another file.
file(MAKE_DIRECTORY "${work}/cased")
file(WRITE "${work}/cased/M.ery" "${body}")
refused(cased E014 "${use}")
file(MAKE_DIRECTORY "${work}/directory/m.ery")
refused(directory E014 "${use}")
# Links would let two names, or a name outside the directory, reach a file.
file(WRITE "${work}/outside.ery" "${body}")
file(MAKE_DIRECTORY "${work}/linked")
file(CREATE_LINK "${work}/outside.ery" "${work}/linked/m.ery" SYMBOLIC)
refused(linked E014 "${use}")
file(MAKE_DIRECTORY "${work}/aliased")
file(WRITE "${work}/aliased/a.ery" "${body}")
file(CREATE_LINK "${work}/aliased/a.ery" "${work}/aliased/m.ery")
refused(aliased E014 "import a\n${use}")
# The root is one of those files.
refused(itself E014 "import main\nfn main()->u64{0}\n")
find_program(mkfifo mkfifo)
if(mkfifo)
  file(MAKE_DIRECTORY "${work}/pipe")
  execute_process(COMMAND "${mkfifo}" "${work}/pipe/m.ery" TIMEOUT 10
    COMMAND_ERROR_IS_FATAL ANY)
  refused(pipe E014 "${use}")
endif()
file(MAKE_DIRECTORY "${work}/cycle")
file(WRITE "${work}/cycle/m.ery" "import n\n${body}")
file(WRITE "${work}/cycle/n.ery" "import m\npub fn g()->u64{1}\n")
refused(cycle E235 "${use}")
file(MAKE_DIRECTORY "${work}/large")
string(REPEAT " " 65536 padding)
file(WRITE "${work}/large/m.ery" "${body}${padding}")
refused(large E001 "${use}")
# A module's own errors say which module.
file(MAKE_DIRECTORY "${work}/broken")
file(WRITE "${work}/broken/m.ery" "pub fn f()->u64{true}\n")
refused(broken E208 "${use}")
expect(1 "\"module\":\"m\"" check "${work}/broken/main.ery" --json)
# A link to the root file is followed, as it was before there were modules, and
# modules are read from the directory named on the command line.
file(MAKE_DIRECTORY "${work}/entry")
file(CREATE_LINK "${work}/sum/main.ery" "${work}/entry/main.ery" SYMBOLIC)
expect(1 "E014" check "${work}/entry/main.ery" --json)
file(REMOVE_RECURSE "${work}")
