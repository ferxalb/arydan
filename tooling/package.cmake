# Reproducible relocatable release archive builder for Erydan.
# Usage:
#   cmake -Dbuild=build-release -Dout=dist -Dtarget=x86_64-macos -P tooling/package.cmake
cmake_minimum_required(VERSION 4.5)

if(NOT DEFINED build OR NOT DEFINED out OR NOT DEFINED target)
  message(FATAL_ERROR "usage: cmake -Dbuild=DIR -Dout=DIR -Dtarget=NAME -P tooling/package.cmake")
endif()
if(NOT DEFINED version)
  set(version "0.18.0")
endif()
if(NOT DEFINED signed)
  set(signed "false")
endif()

set(root "${CMAKE_CURRENT_LIST_DIR}/..")
set(name "erydan-${version}-${target}")
get_filename_component(out_abs "${out}" ABSOLUTE)
set(stage_root "${out_abs}/.ery-pkg-${name}")
set(stage "${stage_root}/${name}")
file(REMOVE_RECURSE "${stage_root}")
file(MAKE_DIRECTORY "${out_abs}")
file(MAKE_DIRECTORY "${stage_root}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${build}" --prefix "${stage}"
  COMMAND_ERROR_IS_FATAL ANY)

# Preserve the built static archive verbatim (macOS install-time ranlib
# rewrites the __.SYMDEF timestamp on each invocation).
if(EXISTS "${build}/libery_netx.a" AND EXISTS "${stage}/lib/erydan/libery_netx.a")
  file(COPY_FILE "${build}/libery_netx.a" "${stage}/lib/erydan/libery_netx.a")
endif()

file(COPY "${root}/tooling/install.sh" DESTINATION "${stage}"
  FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
file(COPY "${root}/LICENSE" DESTINATION "${stage}")

# Collect regular files deterministically (excluding the ery symlink).
file(GLOB_RECURSE raw_files RELATIVE "${stage}" "${stage}/*")
set(files "")
foreach(rel IN LISTS raw_files)
  if(IS_SYMLINK "${stage}/${rel}" OR IS_DIRECTORY "${stage}/${rel}")
    continue()
  endif()
  list(APPEND files "${rel}")
endforeach()
list(SORT files)

set(sums "")
set(entries "")
set(first TRUE)
foreach(rel IN LISTS files)
  file(SHA256 "${stage}/${rel}" digest)
  file(SIZE "${stage}/${rel}" bytes)
  string(APPEND sums "${digest}  ${rel}\n")
  if(NOT first)
    string(APPEND entries ",\n")
  endif()
  set(first FALSE)
  string(APPEND entries "    {\"bytes\":${bytes},\"path\":\"${rel}\",\"sha256\":\"${digest}\"}")
endforeach()

set(req_tools "\"C17 compiler (optional, for --backend c)\"")
if(target MATCHES "macos$")
  set(req_tools "\"Apple developer tools (xcrun, ld, macOS SDK)\"")
elseif(target STREQUAL "x86_64-linux")
  set(req_tools "\"system linker (ld) for native; C17 compiler + optional OpenSSL for --backend c\"")
endif()

string(CONCAT manifest
  "{\n"
  "  \"abi_version\": 1,\n"
  "  \"archive\": \"${name}.tar.gz\",\n"
  "  \"files\": [\n"
  "${entries}\n"
  "  ],\n"
  "  \"kind\": \"release-manifest\",\n"
  "  \"requires_system_tools\": [${req_tools}],\n"
  "  \"signed\": ${signed},\n"
  "  \"target\": \"${target}\",\n"
  "  \"version\": \"${version}\"\n"
  "}\n")

file(WRITE "${stage}/manifest.json" "${manifest}")
file(SHA256 "${stage}/manifest.json" manifest_digest)
string(APPEND sums "${manifest_digest}  manifest.json\n")
file(WRITE "${stage}/SHA256SUMS" "${sums}")

set(archive "${out_abs}/${name}.tar.gz")
set(tar_path "${out_abs}/${name}.tar")
file(REMOVE "${archive}" "${archive}.sha256" "${tar_path}")
find_program(gzip_tool gzip)
if(gzip_tool)
  file(ARCHIVE_CREATE
    OUTPUT "${tar_path}"
    PATHS "${name}"
    WORKING_DIRECTORY "${stage_root}"
    FORMAT gnutar
    MTIME "2026-01-01 00:00:00 UTC")
  execute_process(
    COMMAND "${gzip_tool}" -n -9 "${tar_path}"
    COMMAND_ERROR_IS_FATAL ANY)
else()
  file(ARCHIVE_CREATE
    OUTPUT "${archive}"
    PATHS "${name}"
    WORKING_DIRECTORY "${stage_root}"
    FORMAT gnutar
    COMPRESSION GZip
    MTIME "2026-01-01 00:00:00 UTC")
endif()

file(SHA256 "${archive}" archive_digest)
file(WRITE "${archive}.sha256" "${archive_digest}  ${name}.tar.gz\n")
file(WRITE "${out_abs}/${name}.manifest.json" "${manifest}")
file(REMOVE_RECURSE "${stage_root}")
message(STATUS "packaged ${archive} (${archive_digest})")
