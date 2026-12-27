# Programs that use arguments and files, through the shipped driver: as the
# interpreter runs them, as C and as native code, with files of every kind that
# can be made here, with limits of the system, and with failures that a library
# puts under the interpreter and under C. Inputs: cli, root, native (there is a C
# compiler), direct (the driver links native code) and faults (that library, or
# empty).
cmake_minimum_required(VERSION 4.5)
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/access-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}/in/directory")
set(ways run)
if(native)
  list(APPEND ways c)
endif()
if(direct)
  list(APPEND ways direct)
endif()
# A program by every way, as a command that takes its arguments.
function(made source name)
  if(native)
    expect(0 "^$" build "${source}" --backend c --app ${ARGN} --out "${work}/${name}-c")
  endif()
  if(direct)
    expect(0 "^$" build "${source}" ${direct_to} --app ${ARGN} --out "${work}/${name}-direct")
  endif()
  list(JOIN ARGN " " more)
  file(WRITE "${work}/${name}-run" "#!/bin/sh\nexec '${cli}' run '${source}' --app ${more} -- \"$@\"\n")
  file(CHMOD "${work}/${name}-run" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endfunction()
# A line of the shell, in the directory of the files, where `./name` is replaced
# by the program. It ends with this status after this output.
function(does way status output line)
  string(REGEX REPLACE "@([a-z]+)" "'${work}/\\1-${way}'" line "${line}")
  execute_process(COMMAND sh -c "${line}" WORKING_DIRECTORY "${work}/in" TIMEOUT 30
    RESULT_VARIABLE rc OUTPUT_VARIABLE got ERROR_VARIABLE err)
  if(NOT rc STREQUAL "${status}" OR NOT got STREQUAL "${output}" OR err)
    message(FATAL_ERROR "${way}: ${line}: status ${rc}, not ${status}, with\n${got}${err}\nand not\n${output}")
  endif()
endfunction()

set(system "${root}/examples/system")
made("${system}/args.ery" args)
made("${system}/number.ery" number)
made("${system}/filecat.ery" filecat --allow-files)
made("${system}/filecopy.ery" filecopy --allow-files)
# These say what the operation said, as its status and count, and what was read.
set(shows "import std::args import std::fs import std::io import std::text
fn show(s: u8, n: u64) {
    let mut line = array(u8, 24)
    let a = text::format_u64(cast(u64, s), line)
    line[a.count] = 32
    let b = text::format_u64(n, line[a.count + 1..])
    line[a.count + b.count + 1] = 10
    io::write_all(line[..a.count + b.count + 2]).count
}
")
file(WRITE "${work}/reads.ery" "${shows}
fn main() {
    let mut name = array(u8, 300)
    let n = args::get(0, name)
    let mut size = array(u8, 20)
    let m = args::get(1, size)
    let mut b = own(u8, text::parse_u64(size[..m.count]).value)
    let r = fs::read_file(name[..n.count], b)
    let done = show(cast(u8, r.status), r.count)
    if io::write_all(b[..r.count]).count != r.count || done == 0 { return 99 }
    0
}
")
file(WRITE "${work}/makes.ery" "${shows}
fn main() {
    let mut name = array(u8, 300)
    let n = args::get(0, name)
    let mut b = array(u8, 2000)
    let m = args::get(1, b)
    let r = fs::create_file(name[..n.count], b[..m.count])
    let done = show(cast(u8, r.status), r.count)
    if done == 0 { return 99 }
    0
}
")
made("${work}/reads.ery" reads --allow-files)
made("${work}/makes.ery" makes --allow-files)
# Many more files than the process may have open, in every way that a file can
# fail that is opened: 6 for the directory, 2 for a small buffer.
file(WRITE "${work}/many.ery" "import std::fs
fn main() {
    let mut b = array(u8, 4)
    let mut i = 0
    let mut t = 0
    while i < 40 {
        t = t + cast(u64, cast(u8, fs::read_file(b\"directory\", b).status))
        t = t + cast(u64, cast(u8, fs::read_file(b\"ten\", b).status))
        t = t + cast(u64, cast(u8, fs::read_file(b\"empty\", b).status))
        t = t + cast(u64, cast(u8, fs::create_file(b\"ten\", b).status))
        i = i + 1
    }
    if t == 40 * 13 { return 7 }
    0
}
")
made("${work}/many.ery" many --allow-files)

file(WRITE "${work}/in/ten" "0123456789")
file(WRITE "${work}/in/empty" "")
file(CREATE_LINK ten "${work}/in/link" SYMBOLIC)
file(CREATE_LINK nowhere "${work}/in/dangling" SYMBOLIC)
file(CREATE_LINK directory "${work}/in/way" SYMBOLIC)
execute_process(COMMAND sh -c "mkfifo pipe && ln ten hard && printf 'a\\000\\377b' >bytes &&
  head -c 1048576 /dev/zero >exact && cat exact empty >over && printf x >>over"
  WORKING_DIRECTORY "${work}/in" COMMAND_ERROR_IS_FATAL ANY)
string(REPEAT "n" 255 longest)
string(REPEAT "d" 1500 many)
execute_process(COMMAND id -u OUTPUT_VARIABLE user OUTPUT_STRIP_TRAILING_WHITESPACE)
foreach(way IN LISTS ways)
  # Arguments: none, an empty one, bytes that are no text, one that is an option
  # of the driver, the longest and one more.
  does(${way} 0 "0\n0\n" "@args")
  does(${way} 0 "1\n\n0\n" "@args ''")
  does(${way} 0 "4\n\na b\n--json\n--\n6\n" "@args '' 'a b' --json --")
  does(${way} 0 "" "@args \"$(printf '\\377\\376\\n.')\" >../got; printf '1\\n\\377\\376\\n.\\n4\\n' | cmp - ../got")
  does(${way} 0 "" "@args \"$(head -c 65536 exact | tr '\\0' x)\" | tail -n 1 >../got; echo 65536 | cmp - ../got")
  does(${way} 2 "1\n" "@args \"$(head -c 65537 exact | tr '\\0' x)\"")
  does(${way} 0 "" "@args $(seq 1 300) >../got; { echo 300; seq 1 300; echo 3; } | cmp - ../got")
  # Numbers.
  does(${way} 0 "0\n" "@number")
  does(${way} 0 "18446744073709551615\n" "@number 18446744073709551600 007 8")
  does(${way} 4 "" "@number 18446744073709551615 1")
  does(${way} 4 "" "@number 18446744073709551616")
  foreach(bad "''" "-1" "+1" "' 1'" "1a" "0x1")
    does(${way} 3 "" "@number 5 ${bad}")
  endforeach()
  # A file against the room for it.
  does(${way} 0 "0 10\n0123456789" "@reads ten 10")
  does(${way} 0 "0 10\n0123456789" "@reads ten 11")
  does(${way} 0 "2 9\n012345678" "@reads ten 9")
  does(${way} 0 "2 0\n" "@reads ten 0")
  does(${way} 0 "0 0\n" "@reads empty 0")
  does(${way} 0 "0 0\n" "@reads empty 5")
  does(${way} 0 "0 10\n0123456789" "@reads hard 10")
  does(${way} 0 "" "@filecat bytes | cmp - bytes")
  does(${way} 0 "" "@filecat exact | cmp - exact")
  does(${way} 12 "" "@filecat over")
  # Names, which no path is. The last is one byte too long.
  foreach(name "''" . .. / a/b ./ten ../in/ten directory/ /dev/null "\"${longest}n\"")
    does(${way} 0 "4 0\n" "@reads ${name} 5")
    does(${way} 0 "4 0\n" "@makes ${name} 5")
  endforeach()
  does(${way} 0 "1 0\n" "@reads ${longest} 5")
  if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin") # where a name is text
    does(${way} 0 "1 0\n" "@reads \"$(printf '\\377')\" 5")
  endif()
  does(${way} 0 "1 0\n" "@reads ... 5")
  # What is no regular file, without waiting for one that writes to the pipe.
  foreach(name directory link dangling way pipe)
    does(${way} 0 "6 0\n" "@reads ${name} 5")
  endforeach()
  foreach(name ten hard empty directory link dangling way pipe)
    does(${way} 0 "5 0\n" "@makes ${name} other")
  endforeach()
  does(${way} 1 "" "test -e nowhere")
  does(${way} 0 "0123456789" "cat ten")
  # A new file: what it has, who may use it, and that it is made once.
  does(${way} 0 "0 5\n5 0\nhello" "umask 027; @makes new hello; @makes new again; cat new; test -n \"$(find new -perm 640)\" && rm new")
  does(${way} 0 "0 0\n" "@makes new ''; test -f new && ! test -s new && rm new")
  # The argument after the last one is missing, and so nothing is written.
  does(${way} 0 "0 0\n" "@makes new; test -f new && ! test -s new && rm new")
  does(${way} 0 "0 1\n" "@makes ${longest} x; rm ${longest}")
  if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    does(${way} 0 "0 1\n" "n=\"$(printf 'a\\n\\377')\"; @makes \"$n\" x; rm \"$n\"")
  endif()
  does(${way} 0 "" "@filecopy exact new && cmp exact new && rm new")
  does(${way} 0 "" "@filecopy bytes new && cmp bytes new && rm new")
  does(${way} 12 "" "@filecopy over new")
  does(${way} 1 "" "test -e new")
  does(${way} 25 "" "@filecopy bytes ten")
  does(${way} 25 "" "@filecopy ten ten")
  does(${way} 0 "0123456789" "cat ten")
  does(${way} 2 "" "@filecopy ten")
  # A limit of the system in the middle of a file is an answer, not the end of
  # the process, and what was written stays. The limit is 512 bytes in some
  # shells and 1,024 in others.
  does(${way} 0 "" "(ulimit -f 1; @makes new ${many} | cat >../got)
    n=$(wc -c <new); test $n -gt 0 && test $n -lt 1500 && echo 7 $n | tr -s ' ' | cmp - ../got && rm new")
  does(${way} 7 "" "ulimit -n 20; @many")
  # Without a file descriptor to be had, which a loader of libraries needs too:
  # on macOS every program has one, and none starts like this.
  if(way STREQUAL "direct" AND target STREQUAL "x86_64-linux")
    does(${way} 0 "7 0\n" "ulimit -n 3; @reads ten 10")
    does(${way} 0 "7 0\n" "ulimit -n 3; @makes new 10")
  endif()
  if(NOT user STREQUAL "0")
    does(${way} 0 "7 0\n" "chmod 0 ten; @reads ten 5; chmod 644 ten")
    does(${way} 0 "7 0\n" "chmod 555 directory; cd directory; @makes new 5; chmod 755 .")
  endif()
  if(EXISTS /proc/self/mem)
    does(${way} 0 "7 0\n" "cd /proc/self; @reads mem 5") # its first page
    does(${way} 0 "2 5\nName:" "cd /proc/self; @reads status 5") # of size 0
    does(${way} 0 "6 0\n" "cd /dev; @reads zero 5")
    does(${way} 0 "5 0\n" "cd /dev; @makes null 5")
  endif()
endforeach()

if(faults)
  # Failures that no file here has. The words are those of faults.c.
  function(failing words output line)
    foreach(way run c)
      if(way IN_LIST ways)
        string(REGEX REPLACE "(@[a-z]+)" "LD_PRELOAD='${faults}' FAULT='${words}' \\1" with "${line}")
        does(${way} 0 "${output}" "${with}")
      endif()
    endforeach()
  endfunction()
  failing("" "0 10\n0123456789" "@reads ten 10")
  failing("part" "0 10\n0123456789" "@reads ten 10")
  failing("part" "2 9\n012345678" "@reads ten 9")
  failing("again" "0 10\n0123456789" "@reads ten 10")
  failing("part again" "2 8\n01234567" "@reads ten 8")
  failing("read1" "7 0\n" "@reads ten 20")
  failing("read2" "7 10\n0123456789" "@reads ten 20")
  failing("read2" "7 10\n0123456789" "@reads ten 10") # the one past the end
  failing("part read2" "7 7\n0123456" "@reads ten 10")
  failing("look" "7 0\n" "@reads ten 10")
  failing("look close" "7 0\n" "@reads ten 10")
  failing("close" "8 10\n0123456789" "@reads ten 10")
  failing("close" "8 0\n" "@reads empty 10")
  failing("close" "2 4\n0123" "@reads ten 4") # the first failure
  failing("close" "6 0\n" "@reads directory 4")
  failing("part read2 close" "7 7\n0123456" "@reads ten 10")
  failing("" "0 10\nabcdefghij" "@makes new abcdefghij; cat new; rm new")
  failing("part again" "0 10\nabcdefghij" "@makes new abcdefghij; cat new; rm new")
  failing("write1" "7 0\n" "@makes new abcdefghij; cat new; rm new")
  failing("none" "7 0\n" "@makes new abcdefghij; cat new; rm new")
  failing("part write2" "7 7\nabcdefg" "@makes new abcdefghij; cat new; rm new")
  failing("part write2 close" "7 7\nabcdefg" "@makes new abcdefghij; cat new; rm new")
  failing("close" "8 10\nabcdefghij" "@makes new abcdefghij; cat new; rm new")
  failing("close" "8 0\n" "@makes new ''; cat new; rm new")
endif()

# The commands. Each permission is asked for by name, and never without need of
# an application.
set(cat "${system}/filecat.ery")
set(args "${system}/args.ery")
set(hello "${system}/hello.ery")
file(WRITE "${work}/count.ery" "import std::args fn main(){args::count()}")
set(out "${work}/built")
function(refused status pattern)
  expect(${status} "${pattern}" ${ARGN})
  if(EXISTS "${out}")
    message(FATAL_ERROR "refused, but there is a program: ${ARGN}")
  endif()
endfunction()
function(quiet status pattern) # a run, whose diagnostic is on the other stream
  execute_process(COMMAND "${cli}" ${ARGN} TIMEOUT 30 RESULT_VARIABLE rc OUTPUT_VARIABLE got ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${status}" OR NOT "${got}${err}" MATCHES "${pattern}")
    message(FATAL_ERROR "${ARGN}: ${rc} ${got}${err}")
  endif()
endfunction()
quiet(2 "E016" run "${cat}" --app)
quiet(2 "E016" run "${cat}" --app -- ten)
quiet(2 "E016" run "${work}/count.ery" --json)
quiet(2 "E012" run "${cat}" --allow-files)
quiet(2 "E012" run "${cat}" --allow-files --app)
quiet(2 "E012" run "${cat}" --app --allow-files --allow-files)
quiet(2 "E012" run "${cat}" --app --allow-files ten)
quiet(2 "E012" run "${cat}" --app ten)
quiet(2 "E012" run "${cat}" --json --allow-files)
quiet(2 "E012" run "${cat}" --json -- ten)
quiet(0 "^$" run "${work}/count.ery" --app)
quiet(0 "^$" run "${work}/count.ery" --app --)
quiet(1 "^$" run "${work}/count.ery" --app -- --)
quiet(2 "^$" run "${work}/count.ery" --app -- a b)
quiet(0 "^Hello, world\n$" run "${hello}" --app --allow-files)
expect(0 "" check "${cat}" --json)
expect(2 E012 check "${cat}" --json --allow-files)
expect(2 E012 inspect "${cat}" --json --schema 7 --allow-files)
foreach(schema 2 3 4 5 6)
  expect(2 "E013.*needs inspection version 7" inspect "${cat}" --json --schema ${schema})
  expect(2 "E013.*needs inspection version 7" inspect "${work}/count.ery" --json --schema ${schema})
endforeach()
expect(0 "^{\"effects\":\\[\"arguments\",\"read_file\",\"stdout\"\\].*\"name\":\"std::fs\".*\"version\":7}\n$"
  inspect "${cat}" --json --schema 7)
expect(0 "^{\"effects\":\\[\"arguments\",\"create_file\",\"read_file\"\\]"
  inspect "${system}/filecopy.ery" --json --schema 7)
expect(0 "^{\"effects\":\\[\"arguments\"\\]" inspect "${work}/count.ery" --json --schema 7)
expect(0 "^{\"effects\":\\[\"stdout\"\\].*\"version\":7}\n$" inspect "${hello}" --json --schema 7)
# std::text has no effect, but its name is no identifier.
file(WRITE "${work}/text.ery" "import std::text fn main(){text::parse_u64(b\"7\").value}")
expect(0 "\"value\":\"7\"" run "${work}/text.ery" --json)
expect(2 "E013.*needs inspection version 6" inspect "${work}/text.ery" --json)
foreach(schema 2 3 4 5)
  expect(2 "E013.*needs inspection version 6.*\"version\":1}\n$" inspect "${work}/text.ery" --json --schema ${schema})
endforeach()
expect(0 "^{\"effects\":\\[\\].*\"name\":\"std::text\".*\"version\":6}\n$" inspect "${work}/text.ery" --json --schema 6)
file(WRITE "${work}/turns.ery" "import std::text fn main(){let b=b\"1\" while true{let n=text::parse_u64(b)} 0}")
expect(1 "^{\"code\":\"E003\".*\"module\":\"std::text\".*\"version\":3}\n$" run "${work}/turns.ery" --json)
if(native OR direct)
  set(kinds)
  if(native)
    list(APPEND kinds "--backend;c")
  endif()
  if(direct)
    list(APPEND kinds "--backend;native;--target;${target}")
  endif()
  while(kinds)
    list(POP_FRONT kinds option kind)
    set(to ${option} ${kind})
    if(kind STREQUAL "native")
      list(POP_FRONT kinds option target)
      list(APPEND to ${option} ${target})
    endif()
    refused(2 "E016.*permission for files" build "${cat}" ${to} --out "${out}")
    refused(2 "E016.*permission for files" build "${cat}" ${to} --app --out "${out}")
    refused(2 E012 build "${cat}" ${to} --allow-files --out "${out}")
    refused(2 E012 build "${cat}" ${to} --out "${out}" --allow-files)
    refused(2 E012 build "${cat}" ${to} --app --allow-files)
    refused(2 E012 build "${cat}" ${to} --app --allow-files --allow-files --out "${out}")
    # The record names a permission that was given, and no other build does.
    record_of(${kind} 4 version)
    expect(0 "^{\"backend\":\"${kind}\",.*\"mode\":\"application\",.*\"permissions\":\\[\"files\"\\].*\"version\":${version}}\n$"
      build "${cat}" ${to} --app --allow-files --out "${out}" --json)
    file(SHA256 "${out}" one)
    expect(1 E501 build "${cat}" ${to} --app --allow-files --out "${out}")
    file(SHA256 "${out}" two)
    if(NOT one STREQUAL two)
      message(FATAL_ERROR "an output was replaced")
    endif()
    file(REMOVE "${out}")
    record_of(${kind} 3 version)
    expect(0 "\"mode\":\"application\".*\"version\":${version}}\n$" build "${args}" ${to} --app --out "${out}" --json)
    file(REMOVE "${out}")
    # Outside of an application the result is what is written.
    expect(0 "^$" build "${work}/count.ery" ${to} --out "${out}")
    does(run 0 "3\n" "'${out}' a '' c")
    file(REMOVE "${out}")
  endwhile()
endif()
