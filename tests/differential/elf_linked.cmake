# Programs with std::netx, linked by the driver for Linux with the runtime of
# that and the C library. First the server of examples/backend, changed by the
# test wherever its own code, a call or the loader leads. Then one program for
# each runtime that it can have, which has to do here what the interpreter does:
# its arguments come from another place than in a program that is static.
# Inputs: cli, root and tool (the test).
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
string(RANDOM LENGTH 16 name)
set(work "${CMAKE_CURRENT_BINARY_DIR}/elf-linked-${name}")
file(MAKE_DIRECTORY "${work}")
set(source "${root}/examples/backend/api.ery")
expect(0 "^$" build "${source}" --native --app --allow-net --allow-files --out "${work}/api")
execute_process(COMMAND "${tool}" program "${source}" "${work}/api" TIMEOUT 150
  COMMAND_ERROR_IS_FATAL ANY)
# No linker makes such a program in one step, and nothing is left behind.
expect(1 E504 build "${source}" --native --app --allow-net --allow-files
  --out "${work}/alone" --no-linker)
if(EXISTS "${work}/alone")
  message(FATAL_ERROR "a file without a linker")
endif()
# What the status, the output and the errors have to be, for the arguments that
# follow. The interpreter and the program are both compared with it.
function(same case permissions status out err text)
  set(file "${work}/${case}.ery")
  set(exe "${work}/${case}")
  file(WRITE "${file}" "${text}")
  expect(0 "\"target\":\"x86_64-linux\"" build "${file}" --native --app ${permissions}
    --out "${exe}" --json)
  foreach(by interpreter program)
    set(run "${exe}" ${ARGN})
    if(by STREQUAL "interpreter")
      set(run "${cli}" run "${file}" --app ${permissions} -- ${ARGN})
    endif()
    execute_process(COMMAND ${run} WORKING_DIRECTORY "${work}" TIMEOUT 20
      RESULT_VARIABLE rc OUTPUT_VARIABLE got ERROR_VARIABLE said)
    if(NOT "${rc}" STREQUAL "${status}" OR NOT got STREQUAL "${out}" OR
       NOT "${said}" MATCHES "${err}")
      message(FATAL_ERROR "${case}, ${by}: ${rc} (${got}) (${said})")
    endif()
    file(REMOVE "${work}/made.txt")
  endforeach()
endfunction()
set(echo "fn echo() {
    let mut buffer = own(u8, 64)
    let mut k = 0
    while k < args::count() {
        let r = args::get(k, buffer)
        if r.status != args::Status::Ok { return false }
        if io::write_all(buffer[..r.count]).status != io::Status::Ok { return false }
        if io::write_all(b\"|\").status != io::Status::Ok { return false }
        k = k + 1
    }
    args::get(k, buffer).status == args::Status::Missing
}
")
set(netx "import std::netx\n")
set(reads "${netx}import std::args\nimport std::io\n")
same(memory --allow-net 7 "" "^$" "${netx}
fn main() { if netx::live_count() == 0 { return 7 } 1 }")
same(streams --allow-net 0 "up\n" "^$" "${netx}import std::io
fn main() {
    if netx::capacity() == 0 { return 1 }
    if io::write_all(b\"up\\n\").status != io::Status::Ok { return 2 }
    0
}")
same(arguments --allow-net 0 "a|two words| |~|" "^$" "${reads}${echo}
fn main() { if echo() && netx::capacity() > 0 { return 0 } 1 }"
  a "two words" " " "~")
same(none --allow-net 0 "" "^$" "${reads}${echo}
fn main() { if echo() && netx::capacity() > 0 { return 0 } 1 }")
same(files "--allow-net;--allow-files" 0 "made.txt|" "^$" "${reads}import std::fs\n${echo}
fn main() {
    let mut path = own(u8, 64)
    let mut back = own(u8, 64)
    let n = args::get(0, path)
    if fs::create_file(path[..n.count], b\"kept\").status != fs::Status::Ok { return 1 }
    let r = fs::read_file(path[..n.count], back)
    if r.status != fs::Status::Ok || r.count != 4 || back[3] != 't' { return 2 }
    if echo() && netx::capacity() > 0 { return 0 }
    3
}" made.txt)
same(sockets --allow-net 0 "x|" "^$" "${reads}import std::net\n${echo}
fn main() {
    let mut s = net::socket()
    if net::listen(s, net::address(127, 0, 0, 1), 0).status != net::Status::Ok { return 1 }
    let n = netx::listen(b\"127.0.0.1\", 0, netx::flag_ipv4())
    if n.status != netx::Status::Ok || netx::port(n.count).count == 0 { return 2 }
    if netx::close(n.count).status != netx::Status::Ok { return 3 }
    if echo() && netx::live_count() == 0 { return 0 }
    4
}" x)
same(everything "--allow-net;--allow-files" 0 "a|b|" "^$"
  "${reads}import std::net\nimport std::fs\n${echo}
fn main() {
    let mut s = net::socket()
    if net::listen(s, net::address(127, 0, 0, 1), 0).status != net::Status::Ok { return 1 }
    if fs::create_file(b\"made.txt\", b\"\").status != fs::Status::Ok { return 2 }
    if echo() && netx::capacity() > 0 { return 0 }
    3
}" a b)
# A trap ends it as it ends every other program.
same(trap --allow-net 121 "" "^E402 65 66\n$" "${netx}
fn main() { let n = netx::live_count() (n + 5) / n }")
file(REMOVE_RECURSE "${work}")
message(STATUS "elf_linked: taken, changed and run")
