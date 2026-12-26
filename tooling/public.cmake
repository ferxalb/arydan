# Rejects private or environment data in files Git would publish. Run from the root.
cmake_minimum_required(VERSION 4.5)

set(rules
  "/(Users|home)/[A-Za-z0-9._-]+"
  "[A-Za-z]:[\\\\/]+Users[\\\\/]+[A-Za-z0-9._-]+"
  "/(private/)?tmp/[A-Za-z0-9._-]+"
  "/private/var/[A-Za-z0-9._-]+"
  "[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z][A-Za-z]+"
  "BEGIN [A-Z ]*PRIVATE KEY"
  "(ghp|gho|ghs|github_pat)_[A-Za-z0-9_][A-Za-z0-9_][A-Za-z0-9_][A-Za-z0-9_]"
  "AKIA[0-9A-Z][0-9A-Z][0-9A-Z][0-9A-Z][0-9A-Z][0-9A-Z][0-9A-Z][0-9A-Z]"
  "(macOS|Darwin|Ubuntu|Clang|GCC|CMake) [0-9]+\\.[0-9]+\\.[0-9]+"
  "(macOS|Darwin|Ubuntu|Windows) [0-9]+\\.[0-9]+"
  "[0-9]+ ?(GB|GiB) (of )?(RA[M]|memory)"
  "Intel Cor[e]|Cor[e] i[3579]|i[3579]-[0-9][0-9][0-9]|Ry[z]en|Xeo[n]|EPY[C]|Apple M[0-9]"
  "MacBoo[k]|iMa[c]|Mac[ ]?min[i]|ThinkPa[d]"
  "[Ee]t a[l]\\.|[Aa]rXi[v]|[Dd]oi\\.or[g]|PLD[I]|POP[L]|OOPSL[A]|[Ii]nspired b[y]"
  "https?://[^ )\"'>]+")
# Identifiers that are part of a standard, not links to projects.
set(allowed "https://json-schema.org/draft/2020-12/schema")

function(scan text out)
  string(REPLACE "${allowed}" "" text "${text}")
  set(found "")
  foreach(rule IN LISTS rules)
    if(text MATCHES "${rule}")
      set(found "${CMAKE_MATCH_0}")
      break()
    endif()
  endforeach()
  set(${out} "${found}" PARENT_SCOPE)
endfunction()

# Self-test. Samples are split so this file passes its own scan.
foreach(sample "/Us@ers/someone/x" "C:\\Us@ers\\someone" "/tm@p/tool/bin" "a.person@@example.org"
    "BEGIN RSA PRIVATE@ KEY" "ghp@_abcd1234" "AKIA@ABCD1234" "Darwin @1.2.3" "https:@//example.org/x"
    "macOS @26.1" "16 G@B RAM" "Ry@zen 7" "Apple @M2" "Mac@Book"
    "et @al." "ar@Xiv" "PL@DI" "inspired @by")
  string(REPLACE "@_" "_" bad "${sample}")
  string(REPLACE "@@" "%AT%" bad "${bad}")
  string(REPLACE "@" "" bad "${bad}")
  string(REPLACE "%AT%" "@" bad "${bad}")
  scan("${bad}" hit)
  if(hit STREQUAL "")
    message(FATAL_ERROR "publication rules missed: ${bad}")
  endif()
endforeach()
foreach(good "PATH=/usr/bin:/bin" "cmake -S . -B build" "CMake 4.5+" "${allowed}" "urn:erydan:run:1" "macOS 26 x86_64" "Ubuntu 24 arm64"
    "256 MiB memory")
  scan("${good}" hit)
  if(NOT hit STREQUAL "")
    message(FATAL_ERROR "publication rules rejected: ${good}")
  endif()
endforeach()

find_program(GIT git REQUIRED)
execute_process(COMMAND "${GIT}" -c core.quotePath=false ls-files --cached --others --exclude-standard
  OUTPUT_VARIABLE listing COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[^\n]+" files "${listing}")
set(failures "")
foreach(file IN LISTS files)
  if(NOT EXISTS "${file}")
    continue()
  endif()
  file(READ "${file}" text)
  scan("${text}" hit)
  if(NOT hit STREQUAL "")
    string(APPEND failures "\n  ${file}: ${hit}")
  endif()
endforeach()
# A staged copy can differ from the working file, so scan the index too. One whose
# bytes are those of the working file was scanned above. Git names both by their
# digests, each list in one process.
execute_process(COMMAND "${GIT}" -c core.quotePath=false ls-files --cached --stage
  OUTPUT_VARIABLE listing COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[^\n]+" entries "${listing}")
set(staged "")
set(digests "")
set(present "")
set(paths "")
foreach(entry IN LISTS entries)
  if(NOT entry MATCHES "^[0-7]+ ([0-9a-f]+) [0-3]\t(.+)$")
    message(FATAL_ERROR "not an entry of the index: ${entry}")
  endif()
  set(digest ${CMAKE_MATCH_1})
  set(file "${CMAKE_MATCH_2}")
  if(EXISTS "${file}" AND NOT IS_DIRECTORY "${file}" AND NOT IS_SYMLINK "${file}")
    list(APPEND present "${file}")
    list(APPEND digests ${digest})
    string(APPEND paths "${file}\n")
  else()
    list(APPEND staged "${file}")
  endif()
endforeach()
if(NOT paths STREQUAL "")
  string(RANDOM LENGTH 16 name)
  execute_process(COMMAND "${GIT}" rev-parse --git-path "ery-public-${name}"
    OUTPUT_VARIABLE scratch OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  file(WRITE "${scratch}" "${paths}")
  execute_process(COMMAND "${GIT}" hash-object --no-filters --stdin-paths
    INPUT_FILE "${scratch}" OUTPUT_VARIABLE listing RESULT_VARIABLE rc)
  file(REMOVE "${scratch}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git hash-object: ${rc}")
  endif()
  string(REGEX MATCHALL "[^\n]+" working "${listing}")
  foreach(file digest now IN ZIP_LISTS present digests working)
    if(NOT digest STREQUAL now)
      list(APPEND staged "${file}")
    endif()
  endforeach()
endif()
foreach(file IN LISTS staged)
  execute_process(COMMAND "${GIT}" cat-file blob ":${file}" OUTPUT_VARIABLE text
    COMMAND_ERROR_IS_FATAL ANY)
  scan("${text}" hit)
  if(NOT hit STREQUAL "")
    string(APPEND failures "\n  ${file} (staged): ${hit}")
  endif()
endforeach()
if(NOT failures STREQUAL "")
  message(FATAL_ERROR "private or external data found:${failures}")
endif()
message(STATUS "publication check passed")
