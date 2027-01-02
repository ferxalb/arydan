cmake_minimum_required(VERSION 4.5)
project(erydan VERSION 0.20.0 LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
option(SANITIZE "Enable ASan and UBSan" OFF)
option(EXHAUSTIVE "Larger campaigns, for tooling/exhaustive.cmake" OFF)
# What a suite starts at once is what it takes of CTest's places.
set(ERYDAN_LANES 2 CACHE STRING "C compilers that one scalar or campaign suite runs at once")
if(NOT ERYDAN_LANES MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "ERYDAN_LANES is a positive number")
endif()
if(MSVC)
  add_compile_options(/W4 /WX)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow)
  # Keep the local checkout path out of debug info and __FILE__.
  include(CheckCCompilerFlag)
  check_c_compiler_flag("-ffile-prefix-map=${PROJECT_SOURCE_DIR}=." HAS_PREFIX_MAP)
  if(HAS_PREFIX_MAP)
    add_compile_options("-ffile-prefix-map=${PROJECT_SOURCE_DIR}=.")
  endif()
  if(SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()
add_library(ery STATIC compiler/compile.c compiler/ir/arena.c compiler/ir/graph.c
  compiler/frontend/link.c compiler/frontend/scope.c compiler/frontend/generic.c
  compiler/frontend/lexer.c compiler/frontend/lower.c
  compiler/frontend/expr.c compiler/frontend/access.c compiler/frontend/call.c
  compiler/frontend/apart.c
  compiler/frontend/owner.c compiler/frontend/storage.c
  compiler/frontend/types.c compiler/frontend/statement.c compiler/frontend/function.c
  compiler/frontend/head.c compiler/frontend/edition.c compiler/frontend/method.c
  compiler/frontend/template.c compiler/frontend/serve.c compiler/frontend/model.c compiler/frontend/model_list.c
  compiler/frontend/parser.c
  compiler/semantic/names.c compiler/semantic/infer.c compiler/ir/validate.c
  compiler/ir/rules.c compiler/ir/flow.c compiler/ir/separate.c compiler/ir/layout.c compiler/ir/streams.c
  interpreter/eval.c interpreter/owning.c interpreter/host.c interpreter/access.c
  interpreter/network.c interpreter/netx.c
  compiler/backend/c/emit.c compiler/backend/c/part.c
  compiler/backend/c/scalar.c compiler/backend/c/storage.c compiler/backend/c/runtime.c
  compiler/backend/c/access.c
  compiler/backend/c/network.c compiler/backend/c/ready.c
  compiler/backend/c/netx.c compiler/backend/c/netx_sup.c compiler/backend/c/netx_tls.c
  compiler/backend/x64.c
  compiler/backend/check/decode.c compiler/backend/check/reciprocal.c
  compiler/backend/check/term.c
  compiler/backend/check/machine.c compiler/backend/check/memory.c
  compiler/backend/check/machine_arm64.c compiler/backend/check/decode_arm64.c
  compiler/backend/check/storage.c compiler/backend/check/lifetime.c
  compiler/backend/check/together.c compiler/backend/check/facts.c
  compiler/backend/check/parts.c compiler/backend/check/digest.c compiler/backend/check/meaning.c
  compiler/backend/check/witness.c compiler/backend/check/object.c
  compiler/backend/check/library.c compiler/backend/check/library_arm64.c
  compiler/backend/check/runtimes.c
  compiler/backend/check/inline.c
  compiler/backend/check/macho.c
  compiler/backend/check/macho_netx.c compiler/backend/check/linked.c
  compiler/backend/native/target.c compiler/backend/native/profile.c
  compiler/backend/native/reciprocal.c
  compiler/backend/native/parts.c compiler/backend/native/orders.c
  compiler/backend/native/facts.c compiler/backend/native/carry.c
  compiler/backend/native/live.c compiler/backend/native/turn.c
  compiler/backend/native/allocate.c
  compiler/backend/native/x64/storage.c compiler/backend/native/x64/call.c
  compiler/backend/native/x64/steady.c
  compiler/backend/native/x64/memory.c
  compiler/backend/native/x64/select.c compiler/backend/native/x64/encode.c
  compiler/backend/native/arm64/encode.c compiler/backend/native/arm64/runtime.c
  compiler/backend/native/arm64/kept.c compiler/backend/native/arm64/access.c
  compiler/backend/native/arm64/network.c compiler/backend/native/arm64/export.c
  compiler/backend/native/arm64/bulk.c
  compiler/backend/native/x64/runtime.c compiler/backend/native/x64/host.c
  compiler/backend/native/x64/access.c compiler/backend/native/x64/network.c
  compiler/backend/native/x64/queue.c compiler/backend/native/x64/linked.c
  compiler/backend/native/x64/kept.c
  compiler/backend/native/x64/library.c compiler/backend/native/library.c
  compiler/backend/native/elf.c compiler/backend/native/inline.c compiler/backend/native/macho.c
  compiler/backend/native/image.c compiler/backend/native/x64/darwin.c
  compiler/backend/native/x64/bulk.c
  compiler/backend/check/bulk.c
  compiler/backend/native/native.c)
target_include_directories(ery PUBLIC include PRIVATE compiler)
# The standard library is Erydan text that the compiler holds as bytes.
foreach(name io args fs text net http json netx web core console model site serve)
  set(library_source ${PROJECT_SOURCE_DIR}/compiler/std/${name}.ery)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${library_source})
  file(READ ${library_source} ${name}_BYTES HEX)
  string(REGEX REPLACE "(..)" "0x\\1," ${name}_BYTES "${${name}_BYTES}")
endforeach()
configure_file(compiler/std/library.c.in ${CMAKE_CURRENT_BINARY_DIR}/library.c @ONLY)
target_sources(ery PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/library.c)
# What of the driver is written in Erydan. The compiler, which is a library here,
# makes it, so a build starts from a C compiler alone and nothing that `stage`
# links with depends on what it makes. On a host with native libraries it makes a
# verified object and its header, and elsewhere C. A cross build runs `stage` by
# CMAKE_CROSSCOMPILING_EMULATOR.
option(ERYDAN_C_PARTS "Build the parts in Erydan by way of C, for reference" OFF)
set(parts_target)
if(NOT ERYDAN_C_PARTS AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SIZEOF_VOID_P EQUAL 8
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64|arm64)$")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
    set(parts_target x86_64-linux)
  elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64" AND
         (NOT CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL "arm64"))
    set(parts_target aarch64-macos)
  elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND
         (NOT CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64"))
    set(parts_target x86_64-macos)
  endif()
endif()
add_executable(stage tooling/stage.c)
target_link_libraries(stage PRIVATE ery)
set(made ${CMAKE_CURRENT_BINARY_DIR}/made)
file(MAKE_DIRECTORY ${made})
# erydan_part(FILE.c ROOT [MODULE...]): FILE.c includes what is made of these
# files of tooling/erydan, and what links FILE.c links ${ROOT_object} too.
set(parts)
function(erydan_part file root)
  list(TRANSFORM ARGN PREPEND ${PROJECT_SOURCE_DIR}/tooling/erydan/)
  list(TRANSFORM ARGN APPEND .ery)
  set(sources ${PROJECT_SOURCE_DIR}/tooling/erydan/${root}.ery ${ARGN})
  if(parts_target)
    set(out ${made}/${root}_part.o ${made}/${root}_part.h)
    set(how --native ${parts_target} ${out})
    set(${root}_object ${made}/${root}_part.o PARENT_SCOPE)
  else()
    set(out ${made}/${root}_part.c)
    set(how ${out})
  endif()
  add_custom_command(OUTPUT ${out}
    COMMAND stage ${how} ${sources} DEPENDS stage ${sources} VERBATIM)
  set_source_files_properties(${file} PROPERTIES OBJECT_DEPENDS "${out}"
    INCLUDE_DIRECTORIES "${made};${PROJECT_SOURCE_DIR}/tooling/erydan")
  set(parts ${parts} ${out} PARENT_SCOPE)
endfunction()
erydan_part(driver/sha256.c revision sha256)
erydan_part(driver/archive.c archive)
erydan_part(driver/inspect.c inspect)
erydan_part(driver/command.c command)
erydan_part(driver/project.c manifest)
erydan_part(driver/format.c format)
erydan_part(compiler/backend/wasm/emit.c wasm_module wasm_function wasm_code wasm_flow wasm_bytes)
erydan_part(compiler/backend/wasm/check.c wasm_check wasm_body wasm_read)
if(parts_target)
  set_property(SOURCE driver/sha256.c driver/archive.c driver/inspect.c driver/command.c
    driver/project.c driver/format.c
    compiler/backend/wasm/emit.c compiler/backend/wasm/check.c APPEND PROPERTY
    COMPILE_DEFINITIONS ERYDAN_NATIVE_PARTS)
endif()
add_custom_target(made DEPENDS ${parts})
# The WebAssembly backend is written in Erydan, so it is a library of its own that
# `stage` does not link.
add_library(ery_wasm STATIC compiler/backend/wasm/lower.c
  compiler/backend/wasm/emit.c compiler/backend/wasm/check.c)
target_include_directories(ery_wasm PRIVATE compiler)
target_link_libraries(ery_wasm PUBLIC ery ${wasm_module_object} ${wasm_check_object})
add_dependencies(ery_wasm made)
add_executable(erydan driver/main.c driver/act.c driver/command.c driver/inspect.c driver/sha256.c
  driver/identity.c)
add_dependencies(erydan made)
target_link_libraries(erydan PRIVATE ery_wasm ery ${revision_object} ${inspect_object}
  ${command_object})
include(cmake/identity.cmake)
if(UNIX)
  add_library(ery_netx STATIC runtime/netx/netx_core.c runtime/netx/netx_dns.c
    runtime/netx/netx_supervisor.c runtime/netx/netx_tls.c runtime/netx/netx_abi.c)
  target_include_directories(ery_netx PUBLIC include PRIVATE runtime/netx)
  # Programs for Linux that have it are loaded wherever the kernel puts them.
  set_target_properties(ery_netx PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_sources(erydan PRIVATE driver/modules.c driver/streams.c driver/files.c
    driver/network.c driver/netx.c)
  target_link_libraries(erydan PRIVATE ery_netx)
  if(APPLE)
    target_compile_options(ery_netx PRIVATE "-mmacosx-version-min=13.0")
    target_link_libraries(ery_netx PUBLIC "-framework Security" "-framework CoreFoundation")
    target_link_libraries(erydan PRIVATE "-framework Security" "-framework CoreFoundation")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
      target_link_libraries(ery_netx PUBLIC OpenSSL::SSL OpenSSL::Crypto)
      target_compile_definitions(ery_netx PRIVATE ERY_USE_OPENSSL=1)
      target_link_libraries(erydan PRIVATE OpenSSL::SSL OpenSSL::Crypto)
      target_compile_definitions(erydan PRIVATE ERY_USE_OPENSSL=1)
      target_compile_definitions(erydan PRIVATE HOST_TLS_OPENSSL=1)
    endif()
  endif()
  target_compile_definitions(erydan PRIVATE MODULE_HOST)
  if(SANITIZE)
    # The driver has the instrumented runtime. A native program has nothing of a
    # sanitizer to link with, so the archive that programs get is made without.
    set_target_properties(ery_netx PROPERTIES OUTPUT_NAME ery_netx_sanitized)
    get_target_property(netx_sources ery_netx SOURCES)
    add_library(ery_netx_plain STATIC ${netx_sources})
    set_target_properties(ery_netx_plain PROPERTIES OUTPUT_NAME ery_netx
      POSITION_INDEPENDENT_CODE ON)
    target_include_directories(ery_netx_plain PUBLIC include PRIVATE runtime/netx)
    target_compile_options(ery_netx_plain PRIVATE $<TARGET_PROPERTY:ery_netx,COMPILE_OPTIONS>
      -fno-sanitize=all)
    target_compile_definitions(ery_netx_plain PRIVATE
      $<TARGET_PROPERTY:ery_netx,COMPILE_DEFINITIONS>)
    add_dependencies(erydan ery_netx_plain)
  endif()
endif()
if(UNIX AND NOT CMAKE_CROSSCOMPILING)
  target_sources(erydan PRIVATE driver/posix.c driver/archive.c driver/develop.c
    driver/project.c driver/cache.c driver/start.c driver/human.c driver/format.c
    driver/update.c driver/release.c driver/minisign.c driver/ed25519.c driver/digest64.c)
  target_link_libraries(erydan PRIVATE ${archive_object} ${manifest_object} ${format_object})
  target_compile_definitions(erydan PRIVATE HOST_CC="${CMAKE_C_COMPILER}")
  # The native backend needs only a linker, and only for the target that is here.
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_LINKER AND
     CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND
     CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(direct ON)
    target_compile_definitions(erydan PRIVATE HOST_LD="${CMAKE_LINKER}"
      HOST_TARGET="x86_64-linux" HOST_NETX=1)
  endif()
  # On macOS the linker and SDK are resolved on the destination host via xcrun
  # rather than baking build-machine paths into the binary.
  if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|arm64)$" AND
     (NOT CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL CMAKE_SYSTEM_PROCESSOR))
    execute_process(COMMAND /usr/bin/xcrun --sdk macosx --find ld OUTPUT_QUIET
      ERROR_QUIET RESULT_VARIABLE no_ld)
    execute_process(COMMAND /usr/bin/xcrun --sdk macosx --show-sdk-path OUTPUT_QUIET
      ERROR_QUIET RESULT_VARIABLE no_sdk)
    if(no_ld STREQUAL "0" AND no_sdk STREQUAL "0")
      if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        set(macos_target aarch64-macos)
      else()
        set(macos_target x86_64-macos)
      endif()
      target_compile_definitions(erydan PRIVATE HOST_MACOS_TOOLCHAIN=1
        HOST_ARCH="${CMAKE_SYSTEM_PROCESSOR}" HOST_TARGET="${macos_target}")
      target_compile_definitions(erydan PRIVATE HOST_NETX=1)
    endif()
  endif()
  set(native ON)
endif()
# Whether the driver links native code for this host, and what that target is.
set(links ${direct})
set(host_target x86_64-linux)
# Linux on ARM64 has a name of its own, for which nothing is linked: the backend
# refuses that target.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(host_target aarch64-linux)
endif()
if(macos_target)
  set(links ON)
  set(host_target ${macos_target})
endif()
# And whether that code can have arguments, files, sockets and libraries.
set(links_all ${links})
include(CTest)
if(BUILD_TESTING)
  # For tests of native code.
  add_library(once STATIC tests/conformance/once.c tests/conformance/arm64_machine.c
    tests/conformance/arm64_vector.c)
  target_link_libraries(once PUBLIC ery)
  target_include_directories(once PRIVATE compiler)

  add_executable(core_test tests/conformance/core.c)
  target_link_libraries(core_test PRIVATE ery)
  target_include_directories(core_test PRIVATE compiler)
  add_test(NAME core COMMAND core_test)
  add_test(NAME protocol COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -P ${PROJECT_SOURCE_DIR}/tests/differential/cli.cmake)
  set_tests_properties(core protocol PROPERTIES TIMEOUT 120)
  add_executable(edition_test tests/conformance/edition.c)
  target_link_libraries(edition_test PRIVATE ery)
  # Each changes one program at every byte.
  add_test(NAME edition COMMAND edition_test ${PROJECT_SOURCE_DIR}/examples/edition/tour.ery)
  add_test(NAME edition_web COMMAND edition_test ${PROJECT_SOURCE_DIR}/examples/edition/api.ery)
  set_tests_properties(edition edition_web PROPERTIES TIMEOUT 60)
  if(SANITIZE)
    set_tests_properties(edition edition_web PROPERTIES TIMEOUT 170)
  endif()
  add_executable(control_test tests/conformance/control.c)
  target_link_libraries(control_test PRIVATE ery)
  target_include_directories(control_test PRIVATE compiler)
  add_test(NAME control COMMAND control_test)
  set_tests_properties(control PROPERTIES TIMEOUT 120)
  add_executable(memory_test tests/conformance/memory.c)
  target_link_libraries(memory_test PRIVATE ery)
  target_include_directories(memory_test PRIVATE compiler)
  add_test(NAME memory COMMAND memory_test)
  set_tests_properties(memory PROPERTIES TIMEOUT 170)
  add_executable(resource_test tests/conformance/resource.c)
  target_link_libraries(resource_test PRIVATE ery)
  target_include_directories(resource_test PRIVATE compiler)
  add_test(NAME resource COMMAND resource_test)
  set_tests_properties(resource PROPERTIES TIMEOUT 120)
  add_executable(compose_test tests/conformance/compose.c)
  target_link_libraries(compose_test PRIVATE ery)
  target_include_directories(compose_test PRIVATE compiler)
  add_test(NAME compose COMMAND compose_test)
  set_tests_properties(compose PROPERTIES TIMEOUT 120)
  add_executable(hostile_test tests/conformance/hostile.c)
  target_link_libraries(hostile_test PRIVATE ery)
  target_include_directories(hostile_test PRIVATE compiler)
  add_test(NAME hostile COMMAND hostile_test)
  set_tests_properties(hostile PROPERTIES TIMEOUT 120)
  add_executable(separate_test tests/conformance/separate.c)
  target_link_libraries(separate_test PRIVATE ery)
  target_include_directories(separate_test PRIVATE compiler)
  add_test(NAME separate COMMAND separate_test 100000)
  set_tests_properties(separate PROPERTIES TIMEOUT 120)
  add_executable(native_test tests/conformance/native.c)
  target_link_libraries(native_test PRIVATE once ery)
  target_include_directories(native_test PRIVATE compiler)
  add_test(NAME native_code COMMAND native_test)
  add_executable(reciprocal_test tests/conformance/reciprocal.c)
  target_link_libraries(reciprocal_test PRIVATE once ery)
  target_include_directories(reciprocal_test PRIVATE compiler)
  add_test(NAME reciprocal COMMAND reciprocal_test)
  set_tests_properties(reciprocal PROPERTIES TIMEOUT 120)
  add_executable(facts_test tests/conformance/facts.c)
  target_link_libraries(facts_test PRIVATE once ery)
  target_include_directories(facts_test PRIVATE compiler)
  add_test(NAME facts COMMAND facts_test)
  set_tests_properties(facts PROPERTIES TIMEOUT 120)
  add_executable(witness_test tests/conformance/witness.c)
  target_link_libraries(witness_test PRIVATE once ery)
  target_include_directories(witness_test PRIVATE compiler)
  add_test(NAME witness COMMAND witness_test 0 3)
  add_test(NAME witness_1 COMMAND witness_test 1 3)
  add_test(NAME witness_2 COMMAND witness_test 2 3)
  add_executable(bulk_test tests/conformance/bulk.c tests/conformance/emulate.c)
  target_link_libraries(bulk_test PRIVATE once ery)
  target_include_directories(bulk_test PRIVATE compiler)
  add_test(NAME bulk COMMAND bulk_test)
  add_executable(arm64_test tests/conformance/arm64.c)
  target_link_libraries(arm64_test PRIVATE once ery)
  target_include_directories(arm64_test PRIVATE compiler)
  add_test(NAME arm64 COMMAND arm64_test)
  add_executable(image_test tests/conformance/image.c)
  target_link_libraries(image_test PRIVATE ery)
  target_include_directories(image_test PRIVATE compiler)
  add_test(NAME image COMMAND image_test)
  add_executable(macho_test tests/conformance/macho.c)
  target_link_libraries(macho_test PRIVATE ery)
  target_include_directories(macho_test PRIVATE compiler)
  add_test(NAME macho COMMAND macho_test)
  add_executable(darwin_test tests/conformance/darwin.c)
  target_link_libraries(darwin_test PRIVATE unkept ery)
  target_include_directories(darwin_test PRIVATE compiler)
  add_test(NAME darwin COMMAND darwin_test)
  # Mappings that are kept on Linux, and what puts the calls of the system back
  # for the suites that follow the runtime itself.
  add_library(unkept STATIC tests/conformance/unkept.c)
  target_include_directories(unkept PUBLIC tests/conformance)
  add_executable(kept_test tests/conformance/kept.c tests/conformance/emulate.c)
  target_link_libraries(kept_test PRIVATE unkept ery)
  target_include_directories(kept_test PRIVATE compiler)
  add_test(NAME kept COMMAND kept_test)
  set_tests_properties(kept PROPERTIES TIMEOUT 170)
  if(macos_target)
    add_test(NAME macho_programs COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dtool=$<TARGET_FILE:macho_test> -Dtarget=${host_target}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/macho.cmake)
    # The same for one with the runtime of std::netx.
    add_executable(macho_netx_test tests/conformance/macho_netx.c)
    target_link_libraries(macho_netx_test PRIVATE ery)
    target_include_directories(macho_netx_test PRIVATE compiler)
    add_test(NAME macho_netx COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dtool=$<TARGET_FILE:macho_netx_test> -Dtarget=${host_target} -Droot=${PROJECT_SOURCE_DIR}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/macho_netx.cmake)
    set_tests_properties(macho_netx PROPERTIES TIMEOUT 120)
  endif()
  # What the linker of Linux makes when something is loaded with it: the same
  # programs there, and libraries, which library_programs gives to this test.
  add_executable(elf_linked_test tests/conformance/elf_linked.c)
  target_link_libraries(elf_linked_test PRIVATE ery)
  target_include_directories(elf_linked_test PRIVATE compiler)
  if(direct)
    add_test(NAME elf_linked COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dtool=$<TARGET_FILE:elf_linked_test> -Droot=${PROJECT_SOURCE_DIR}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/elf_linked.cmake)
    set_tests_properties(elf_linked PROPERTIES TIMEOUT 170)
  endif()
  add_executable(spared_test tests/conformance/spared.c)
  target_link_libraries(spared_test PRIVATE once ery)
  target_include_directories(spared_test PRIVATE compiler)
  add_test(NAME spared COMMAND spared_test)
  # Short functions in the place of their calls, by the generator and the witness.
  add_executable(inline_test tests/conformance/inline.c)
  target_link_libraries(inline_test PRIVATE once ery)
  target_include_directories(inline_test PRIVATE compiler)
  add_test(NAME inline COMMAND inline_test)
  add_executable(forged_test tests/conformance/forged.c)
  target_link_libraries(forged_test PRIVATE ery)
  target_include_directories(forged_test PRIVATE compiler)
  add_test(NAME forged COMMAND forged_test)
  add_executable(forged_memory_test tests/conformance/forged_memory.c)
  target_link_libraries(forged_memory_test PRIVATE ery)
  target_include_directories(forged_memory_test PRIVATE compiler)
  add_test(NAME forged_memory COMMAND forged_memory_test)
  add_executable(forged_streams_test tests/conformance/forged_streams.c)
  target_link_libraries(forged_streams_test PRIVATE ery)
  target_include_directories(forged_streams_test PRIVATE compiler)
  add_test(NAME forged_streams COMMAND forged_streams_test)
  add_executable(streams_test tests/conformance/streams.c)
  target_link_libraries(streams_test PRIVATE ery)
  target_include_directories(streams_test PRIVATE compiler)
  add_test(NAME streams COMMAND streams_test)
  add_executable(forged_access_test tests/conformance/forged_access.c)
  target_link_libraries(forged_access_test PRIVATE ery)
  target_include_directories(forged_access_test PRIVATE compiler)
  add_test(NAME forged_access COMMAND forged_access_test)
  add_executable(access_test tests/conformance/access.c)
  target_link_libraries(access_test PRIVATE ery)
  target_include_directories(access_test PRIVATE compiler)
  add_test(NAME access COMMAND access_test)
  add_executable(forged_network_test tests/conformance/forged_network.c)
  target_link_libraries(forged_network_test PRIVATE ery)
  target_include_directories(forged_network_test PRIVATE compiler)
  add_test(NAME forged_network COMMAND forged_network_test)
  add_executable(network_test tests/conformance/network.c)
  target_link_libraries(network_test PRIVATE ery)
  target_include_directories(network_test PRIVATE compiler)
  add_test(NAME network COMMAND network_test)
  set_tests_properties(forged_streams streams forged_access access forged_network network
    PROPERTIES TIMEOUT 60)
  add_executable(http_test tests/conformance/http.c)
  target_link_libraries(http_test PRIVATE once ery)
  target_include_directories(http_test PRIVATE compiler)
  add_executable(backend_core_test tests/conformance/backend_core.c)
  target_link_libraries(backend_core_test PRIVATE ery)
  target_include_directories(backend_core_test PRIVATE compiler)
  add_test(NAME backend_core COMMAND backend_core_test)
  set_tests_properties(backend_core PROPERTIES TIMEOUT 60)
  add_executable(netx_test tests/conformance/netx.c)
  target_link_libraries(netx_test PRIVATE ery_netx)
  add_test(NAME netx COMMAND netx_test)
  set_tests_properties(netx PROPERTIES TIMEOUT 60)
  if(SANITIZE)
    set(http_requests 20000)
  else()
    set(http_requests 200000)
  endif()
  add_test(NAME http COMMAND http_test ${http_requests})
  set_tests_properties(http PROPERTIES TIMEOUT 120)
  add_executable(reach_test tests/conformance/reach.c)
  target_link_libraries(reach_test PRIVATE ery)
  target_include_directories(reach_test PRIVATE compiler)
  add_test(NAME reach COMMAND reach_test)
  set_tests_properties(reach PROPERTIES TIMEOUT 60)
  add_executable(heap_test tests/conformance/heap.c)
  target_link_libraries(heap_test PRIVATE once ery)
  target_include_directories(heap_test PRIVATE compiler)
  add_test(NAME heap COMMAND heap_test)
  set_tests_properties(heap PROPERTIES TIMEOUT 120)
  add_executable(runtime_test tests/conformance/runtime.c tests/conformance/world.c
    tests/conformance/granted.c
    tests/conformance/excused.c tests/conformance/emulate.c)
  target_link_libraries(runtime_test PRIVATE unkept ery)
  target_include_directories(runtime_test PRIVATE compiler)
  # Eight, so that a host at a third of the usual speed ends each in time.
  set(parts 8)
  if(SANITIZE) # every sixth instruction: the rest shows nothing new of the test itself
    set(parts 48)
  endif()
  foreach(shard RANGE 7)
    set(mine ${shard})
    if(SANITIZE AND shard GREATER 3) # 24 to 27
      math(EXPR mine "${shard} + 20")
    endif()
    add_test(NAME runtime_${shard} COMMAND runtime_test ${mine} ${parts})
    set_tests_properties(runtime_${shard} PROPERTIES TIMEOUT 170)
  endforeach()
  # The routines for sockets, followed in the same way, with changes of their own.
  add_executable(sockets_test tests/conformance/sockets.c tests/conformance/emulate.c
    tests/conformance/excused_network.c)
  target_link_libraries(sockets_test PRIVATE unkept ery)
  target_include_directories(sockets_test PRIVATE compiler)
  add_test(NAME sockets COMMAND sockets_test 0 2)
  add_test(NAME sockets_1 COMMAND sockets_test 1 2)
  set_tests_properties(sockets sockets_1 PROPERTIES TIMEOUT 170)
  add_executable(revision_test tests/conformance/revision.c driver/sha256.c)
  add_dependencies(revision_test made)
  target_link_libraries(revision_test PRIVATE ${revision_object})
  add_test(NAME revision COMMAND revision_test)
  set_tests_properties(revision PROPERTIES TIMEOUT 120)
  add_executable(archive_test tests/conformance/archive.c driver/archive.c)
  target_link_libraries(archive_test PRIVATE ery ${archive_object})
  add_dependencies(archive_test made)
  add_test(NAME archive COMMAND archive_test)
  set_tests_properties(archive PROPERTIES TIMEOUT 120)
  add_executable(inspect_test tests/conformance/inspect.c driver/inspect.c driver/sha256.c)
  target_link_libraries(inspect_test PRIVATE ery ${revision_object} ${inspect_object})
  add_dependencies(inspect_test made)
  add_executable(command_test tests/conformance/command.c driver/command.c)
  target_link_libraries(command_test PRIVATE ery ${command_object})
  add_dependencies(command_test made)
  add_test(NAME command COMMAND command_test)
  set_tests_properties(command PROPERTIES TIMEOUT 60)
  add_test(NAME inspect COMMAND inspect_test)
  set_tests_properties(inspect PROPERTIES TIMEOUT 120)
  add_executable(library_test tests/conformance/library.c)
  target_link_libraries(library_test PRIVATE unkept ery)
  target_include_directories(library_test PRIVATE compiler)
  add_test(NAME library COMMAND library_test)
  set_tests_properties(library PROPERTIES TIMEOUT 120)
  add_executable(abi_test tests/conformance/abi.c)
  target_link_libraries(abi_test PRIVATE once ery)
  add_test(NAME abi COMMAND abi_test)
  set_tests_properties(abi PROPERTIES TIMEOUT 120)
  add_executable(guard_test tests/conformance/guard.c)
  target_link_libraries(guard_test PRIVATE once ery)
  target_include_directories(guard_test PRIVATE compiler)
  add_test(NAME guard COMMAND guard_test)
  set_tests_properties(guard PROPERTIES TIMEOUT 60)
  set_tests_properties(native_code witness witness_1 witness_2 PROPERTIES TIMEOUT 170)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(oom_test tests/conformance/oom.c)
    target_link_libraries(oom_test PRIVATE once ery
      "-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free")
    target_include_directories(oom_test PRIVATE compiler)
    add_test(NAME oom COMMAND oom_test)
    set_tests_properties(oom PROPERTIES TIMEOUT 120)
  endif()
  add_executable(infer_test tests/conformance/infer.c)
  target_link_libraries(infer_test PRIVATE ery)
  target_include_directories(infer_test PRIVATE compiler)
  # Sources whose header annotations must not matter.
  file(GLOB annotated CONFIGURE_DEPENDS examples/*.ery examples/*/*.ery benchmarks/kernels/*.ery)
  # modules and portable hold programs of several files, whose modules are no
  # programs by themselves, and the types of a library are its interface for C,
  # which nothing in it decides.
  list(FILTER annotated EXCLUDE REGEX "/examples/(modules|library|portable)/")
  # The suite takes annotations of Classic away.
  list(FILTER annotated EXCLUDE REGEX "/edition/")
  add_test(NAME infer COMMAND infer_test ${annotated})
  set_tests_properties(infer PROPERTIES TIMEOUT 120)
  add_executable(context_test tests/conformance/context.c)
  target_link_libraries(context_test PRIVATE once ery)
  target_include_directories(context_test PRIVATE compiler)
  add_test(NAME context COMMAND context_test)
  add_executable(whole_test tests/conformance/whole.c)
  target_link_libraries(whole_test PRIVATE once ery)
  target_include_directories(whole_test PRIVATE compiler)
  add_test(NAME whole COMMAND whole_test)
  set_tests_properties(context whole PROPERTIES TIMEOUT 120)
  add_executable(types_test tests/conformance/types.c)
  target_link_libraries(types_test PRIVATE ery)
  target_include_directories(types_test PRIVATE compiler)
  add_test(NAME types COMMAND types_test)
  set_tests_properties(types PROPERTIES TIMEOUT 120)
  add_executable(mutate_test tests/conformance/mutate.c)
  target_link_libraries(mutate_test PRIVATE ery)
  target_include_directories(mutate_test PRIVATE compiler)
  set(typed_seeds)
  foreach(name buffers bytes convert crc32 header literals loans records signed structs)
    list(APPEND typed_seeds ${PROJECT_SOURCE_DIR}/examples/types/${name}.ery)
  endforeach()
  foreach(name batches merge pipeline sieve stack)
    list(APPEND typed_seeds ${PROJECT_SOURCE_DIR}/examples/resources/${name}.ery)
  endforeach()
  foreach(name frames halves table)
    list(APPEND typed_seeds ${PROJECT_SOURCE_DIR}/examples/composition/${name}.ery)
  endforeach()
  add_test(NAME mutate COMMAND mutate_test 160000 160000 ${typed_seeds})
  set_tests_properties(mutate PROPERTIES TIMEOUT 170)
  add_executable(modules_test tests/conformance/modules.c)
  target_link_libraries(modules_test PRIVATE ery)
  target_include_directories(modules_test PRIVATE compiler)
  add_test(NAME modules COMMAND modules_test)
  set_tests_properties(modules PROPERTIES TIMEOUT 120)
  add_executable(flow_test tests/conformance/flow.c)
  target_link_libraries(flow_test PRIVATE ery)
  target_include_directories(flow_test PRIVATE compiler)
  add_test(NAME flow COMMAND flow_test)
  set_tests_properties(flow PROPERTIES TIMEOUT 120)
  # Compared between two builds by hand. See DEVELOPMENT.md.
  add_executable(observe_tool tests/differential/observe.c)
  target_link_libraries(observe_tool PRIVATE ery)
  target_include_directories(observe_tool PRIVATE compiler)
  if(native)
    add_executable(driver_test tests/conformance/driver.c driver/posix.c)
    target_link_libraries(driver_test PRIVATE ery)
    target_compile_definitions(driver_test PRIVATE
      ERY_FIXED_TOOLS=1 HOST_CC="$<TARGET_FILE:driver_test>" TOOL_DEADLINE_MS=1000)
    if(direct)
      add_executable(mutant_test tests/conformance/mutant.c)
      target_link_libraries(mutant_test PRIVATE once ery)
      target_include_directories(mutant_test PRIVATE compiler)
      foreach(part files types owners)
        add_test(NAME mutants_${part} COMMAND mutant_test $<TARGET_FILE:erydan>
          ${CMAKE_CURRENT_BINARY_DIR}/test-work/mutants_${part} ${part})
        set_tests_properties(mutants_${part} PROPERTIES TIMEOUT 170)
      endforeach()
    endif()
    if(direct)
      # The stand-in for the linker starts the real one. Its writes can be cut.
      target_compile_definitions(driver_test PRIVATE
        HOST_LD="$<TARGET_FILE:driver_test>" REAL_LD="${CMAKE_LINKER}" WRAPS_WRITE=1)
      target_link_options(driver_test PRIVATE "-Wl,--wrap=write")
    endif()
    add_test(NAME driver COMMAND driver_test)
    set_tests_properties(driver PROPERTIES TIMEOUT 60)
  endif()
  add_executable(generated_tool tests/differential/generated.c)
  target_link_libraries(generated_tool PRIVATE ery)
  if(NOT MSVC)
    set(strict ON)
  endif()
  if(SANITIZE AND NOT MSVC)
    set(generated_sanitize "-fsanitize=address,undefined;-fno-sanitize-recover=all")
  endif()
  add_test(NAME native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:generated_tool> -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native}
    -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/native.cmake)
  set_tests_properties(native PROPERTIES TIMEOUT 170)
  add_test(NAME modules_native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Demitter=$<TARGET_FILE:modules_test> -Dnative=${native}
    -Droot=${PROJECT_SOURCE_DIR} -Ddirect=${links} -Dtarget=${host_target}
    -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/modules.cmake)
  set_tests_properties(modules_native PROPERTIES TIMEOUT 170)
  add_executable(memory_generated tests/differential/memory.c)
  target_link_libraries(memory_generated PRIVATE once ery)
  target_include_directories(memory_generated PRIVATE compiler)
  add_test(NAME memory_native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:generated_tool> -Dgenerator=$<TARGET_FILE:memory_generated>
    -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Dcc=${CMAKE_C_COMPILER}
    -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/memory.cmake)
  set_tests_properties(memory_native PROPERTIES TIMEOUT 170)
  add_executable(resource_generated tests/differential/resource.c)
  target_link_libraries(resource_generated PRIVATE once ery)
  target_include_directories(resource_generated PRIVATE compiler)
  add_test(NAME resource_native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:generated_tool> -Dgenerator=$<TARGET_FILE:resource_generated>
    -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Dcc=${CMAKE_C_COMPILER}
    -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/resource.cmake)
  set_tests_properties(resource_native PROPERTIES TIMEOUT 170)
  add_executable(compose_generated tests/differential/compose.c tests/differential/composed.c)
  target_link_libraries(compose_generated PRIVATE once ery)
  target_include_directories(compose_generated PRIVATE compiler)
  add_test(NAME compose_native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:generated_tool> -Dgenerator=$<TARGET_FILE:compose_generated>
    -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Dcc=${CMAKE_C_COMPILER}
    -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/compose.cmake)
  add_test(NAME compose_random COMMAND ${CMAKE_COMMAND} -Dpart=random -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:generated_tool> -Dgenerator=$<TARGET_FILE:compose_generated>
    -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Dcc=${CMAKE_C_COMPILER}
    -Dstrict=${strict} "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/compose.cmake)
  set_tests_properties(compose_native compose_random PROPERTIES TIMEOUT 170)
  add_executable(typed_generated tests/differential/typed.c tests/differential/typed_program.c
    tests/differential/typed_run.c tests/differential/typed_pairs.c)
  target_link_libraries(typed_generated PRIVATE once ery)
  add_executable(typed_reference tests/differential/reference.c)
  add_test(NAME typed_native COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:typed_generated> -Demit=$<TARGET_FILE:generated_tool>
    -Dreference=$<TARGET_FILE:typed_reference> -Droot=${PROJECT_SOURCE_DIR}
    -Dnative=${native} -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict}
    "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/typed.cmake)
  add_test(NAME typed_random COMMAND ${CMAKE_COMMAND} -Dpart=random -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:typed_generated> -Demit=$<TARGET_FILE:generated_tool>
    -Dreference=$<TARGET_FILE:typed_reference> -Droot=${PROJECT_SOURCE_DIR}
    -Dnative=${native} -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict}
    "-Dsanitize=${generated_sanitize}"
    -P ${PROJECT_SOURCE_DIR}/tests/differential/typed.cmake)
  add_test(NAME typed_programs COMMAND typed_generated . 10000 0 10000 0)
  set_tests_properties(typed_native typed_random typed_programs PROPERTIES TIMEOUT 170)
  add_executable(wasm_test tests/conformance/wasm.c)
  target_link_libraries(wasm_test PRIVATE ery_wasm ery)
  target_include_directories(wasm_test PRIVATE compiler)
  add_test(NAME wasm COMMAND wasm_test)
  set_tests_properties(wasm PROPERTIES TIMEOUT 60)
  # The same programs as WebAssembly. An engine is no requirement of the build, so
  # the suite that runs them exists where there is one.
  add_executable(wasm_generated tests/differential/wasm.c tests/differential/typed_program.c
    tests/differential/typed_run.c)
  target_link_libraries(wasm_generated PRIVATE once ery_wasm ery)
  find_program(NODE node)
  if(NODE AND native)
    set(in_engine ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan> -Dnode=${NODE}
      -Droot=${PROJECT_SOURCE_DIR})
    add_test(NAME wasm_modules COMMAND ${in_engine} -Dpart=modules -Dcount=2000
      -Dtest=$<TARGET_FILE:wasm_test> -Dtool=$<TARGET_FILE:wasm_generated>
      -P ${PROJECT_SOURCE_DIR}/tests/differential/wasm.cmake)
    add_test(NAME wasm_host COMMAND ${in_engine} -Dpart=host -Dstage=$<TARGET_FILE:stage>
      -Dcc=${CMAKE_C_COMPILER} -Dlibrary=${links_all}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/wasm.cmake)
    set_tests_properties(wasm_modules wasm_host PROPERTIES TIMEOUT 170)
  endif()
  add_test(NAME direct COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Droot=${PROJECT_SOURCE_DIR} -Ddirect=${links} -Dtarget=${host_target}
    -P ${PROJECT_SOURCE_DIR}/tests/differential/direct.cmake)
  set_tests_properties(direct PROPERTIES TIMEOUT 120)
  # Programs that use the standard streams: many inside the test, and the examples
  # and some more through the driver, with files, pipes and closed streams.
  add_executable(streams_generated tests/differential/streams.c)
  target_link_libraries(streams_generated PRIVATE once ery)
  target_include_directories(streams_generated PRIVATE compiler)
  if(SANITIZE)
    set(stream_programs 10000)
  else()
    set(stream_programs 100000)
  endif()
  add_test(NAME streams_generated COMMAND streams_generated ${stream_programs} 2)
  set(stream_suites streams_generated)
  if(NOT WIN32)
    # Built like the driver, to know what closing a stream does in its process.
    add_executable(closed_probe tests/differential/closed.c)
    foreach(part programs random)
      add_test(NAME streams_${part} COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
        -Dgenerator=$<TARGET_FILE:streams_generated> -Dclosed=$<TARGET_FILE:closed_probe>
        -Droot=${PROJECT_SOURCE_DIR}
        -Dnative=${native} -Ddirect=${links} -Dtarget=${host_target} -Dpart=${part} -Dsanitized=${SANITIZE}
        -P ${PROJECT_SOURCE_DIR}/tests/differential/streams.cmake)
      list(APPEND stream_suites streams_${part})
    endforeach()
  endif()
  set_tests_properties(${stream_suites} PROPERTIES TIMEOUT 120)
  if(NOT WIN32)
    # A stream that stays open where no sanitizer of macOS is must not pass.
    add_test(NAME streams_probe COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dclosed=false -Droot=${PROJECT_SOURCE_DIR} -Dpart=programs -Dsanitized=OFF
      -P ${PROJECT_SOURCE_DIR}/tests/differential/streams.cmake)
    set_tests_properties(streams_probe PROPERTIES TIMEOUT 120
      PASS_REGULAR_EXPRESSION "only a sanitizer of macOS may")
  endif()
  # The same for arguments and files.
  add_executable(access_generated tests/differential/access.c)
  target_link_libraries(access_generated PRIVATE once ery)
  target_include_directories(access_generated PRIVATE compiler)
  if(SANITIZE)
    set(access_programs 10000)
  else()
    set(access_programs 60000)
  endif()
  add_test(NAME access_generated COMMAND access_generated ${access_programs} 2)
  set_tests_properties(access_generated PROPERTIES TIMEOUT 120)
  if(NOT WIN32)
    set(faults)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND native AND NOT SANITIZE)
      # Makes files fail under programs that call the C library, which a
      # sanitizer already does in its own way.
      add_library(access_faults SHARED tests/differential/faults.c)
      set(faults $<TARGET_FILE:access_faults>)
    endif()
    add_test(NAME access_programs COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Ddirect=${links_all} -Dtarget=${host_target} -Dfaults=${faults}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/access.cmake)
    set_tests_properties(access_programs PROPERTIES TIMEOUT 120)
  endif()
  # The same for sockets.
  add_executable(network_generated tests/differential/network.c)
  target_link_libraries(network_generated PRIVATE once ery)
  target_include_directories(network_generated PRIVATE compiler)
  if(SANITIZE)
    set(network_programs 10000)
  else()
    set(network_programs 60000)
  endif()
  add_test(NAME network_generated COMMAND network_generated ${network_programs} 2)
  set_tests_properties(network_generated PROPERTIES TIMEOUT 120)
  if(NOT WIN32)
    # Real sockets of this host, with a client that sends what no program should.
    add_executable(network_client tests/differential/client.c)
    # And of a host without memory to wait for more than one of them.
    set(starved "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
      add_executable(starved tests/differential/starved.c)
      set(starved $<TARGET_FILE:starved>)
    endif()
    add_test(NAME network_programs COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dclient=$<TARGET_FILE:network_client> -Dstarved=${starved} -Droot=${PROJECT_SOURCE_DIR}
      -Dnative=${native} -Ddirect=${links_all} -Dtarget=${host_target}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/network.cmake)
    set_tests_properties(network_programs PROPERTIES TIMEOUT 170)
    if(native)
      # What a wait of generated C answers, beside `poll`.
      add_test(NAME ready COMMAND ${CMAKE_COMMAND} -Dcc=${CMAKE_C_COMPILER}
        -Dtool=$<TARGET_FILE:generated_tool> -Droot=${PROJECT_SOURCE_DIR} -Dstrict=${strict}
        "-Dsanitize=${generated_sanitize}" -Drounds=3000
        -P ${PROJECT_SOURCE_DIR}/tests/differential/ready.cmake)
      set_tests_properties(ready PROPERTIES TIMEOUT 170)
    endif()
    # What tooling/erydan has, against the same tools of others.
    add_test(NAME tools COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native} -Ddirect=${links} -Dtarget=${host_target}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/tools.cmake)
    set_tests_properties(tools PROPERTIES TIMEOUT 170)
    add_test(NAME library_programs COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
      -Dcc=${CMAKE_C_COMPILER} -Droot=${PROJECT_SOURCE_DIR} -Dnative=${native}
      -Ddirect=${links_all} -Dtarget=${host_target} -Ddylib=$<TARGET_FILE:dylib_test>
      -Dloaded=$<TARGET_FILE:elf_linked_test>
      -P ${PROJECT_SOURCE_DIR}/tests/differential/library.cmake)
    set_tests_properties(library_programs PROPERTIES TIMEOUT 170)
    add_executable(dylib_test tests/conformance/dylib.c)
    target_link_libraries(dylib_test PRIVATE ery)
  endif()
  if(UNIX)
    # The deadline that the benchmarks share, under inherited signal settings.
    add_executable(watch_test tests/conformance/watch.c benchmarks/watch.c)
    add_test(NAME watch COMMAND watch_test)
    set_tests_properties(watch PROPERTIES TIMEOUT 120)
  endif()
  add_executable(scalar_generated tests/differential/scalar.c)
  target_link_libraries(scalar_generated PRIVATE once ery)
  # Sanitizers slow the generator, the C and the builds, so they get a part.
  if(SANITIZE)
    set(scalar_programs 20000)
    set(scalar_hosted 50)
  else()
    set(scalar_programs 100000)
    set(scalar_hosted 250)
  endif()
  foreach(shard RANGE 3)
    add_test(NAME scalar_native_${shard} COMMAND ${CMAKE_COMMAND}
      -Dcli=$<TARGET_FILE:erydan> -Dtool=$<TARGET_FILE:scalar_generated>
      -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict} -Ddirect=${links} -Dtarget=${host_target}
      -Dshard=${shard} -Dshards=4 -Dcount=${scalar_programs} -Dunits=8
      -Dhosted=${scalar_hosted} -Dlanes=${ERYDAN_LANES}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/scalar.cmake)
    set_tests_properties(scalar_native_${shard} PROPERTIES TIMEOUT 170)
  endforeach()
  # Programs that hold storage and owners. Of the resource and compose seeds a
  # part makes programs that are refused, which are checked but run nowhere. The
  # C of all of them takes long: DEVELOPMENT.md says how to run that by hand.
  if(SANITIZE)
    set(campaign_share 10)
  else()
    set(campaign_share 1)
  endif()
  # suite:generator:programs:least. compose takes too long for one deadline on a
  # slow host, so compose_rest runs the second half of its range.
  foreach(campaign "memory:memory:26000:26000" "resource:resource:44000:25500"
      "compose:compose:17250:12750" "compose_rest:compose:17250:12750"
      "typed:typed:26000:26000")
    string(REPLACE ":" ";" campaign "${campaign}")
    list(GET campaign 0 name)
    list(GET campaign 1 generator)
    list(GET campaign 2 programs)
    list(GET campaign 3 least)
    math(EXPR programs "${programs} / ${campaign_share}")
    set(first 100000)
    set(compiled 800)
    set(hosted 40)
    if(name STREQUAL "compose_rest") # the first half has done these
      math(EXPR first "100000 + ${programs}")
      set(compiled 0)
      set(hosted 0)
    endif()
    set(units 8)
    set(limit 170)
    if(EXHAUSTIVE) # the C of all of them, about 1,000 to a file
      set(compiled ${programs})
      math(EXPR units "(${programs} + 999) / 1000")
      set(limit 3600)
    endif()
    if(SANITIZE) # a part of a small number varies more
      math(EXPR least "${least} * 9 / 100")
    endif()
    add_test(NAME campaign_${name} COMMAND ${CMAKE_COMMAND}
      -Dcli=$<TARGET_FILE:erydan> -Dtool=$<TARGET_FILE:${generator}_generated>
      -Dname=${name} -Dcc=${CMAKE_C_COMPILER} -Dstrict=${strict}
      -Ddirect=${links} -Dtarget=${host_target} -Dfirst=${first} -Dcount=${programs} -Dcompiled=${compiled}
      -Dunits=${units} -Dhosted=${hosted} -Dleast=${least} -Dlanes=${ERYDAN_LANES}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/campaign.cmake)
    set_tests_properties(campaign_${name} PROPERTIES TIMEOUT ${limit})
  endforeach()
  if(native)
    add_executable(bench_runner benchmarks/bench.c)
    target_link_libraries(bench_runner PRIVATE ery)
    target_include_directories(bench_runner PRIVATE compiler)
    add_custom_target(bench
      COMMAND bench_runner $<TARGET_FILE:erydan> $<TARGET_FILE:generated_tool>
        ${CMAKE_C_COMPILER} ${PROJECT_SOURCE_DIR}/benchmarks ${CMAKE_CURRENT_BINARY_DIR}/bench-work
      DEPENDS erydan generated_tool USES_TERMINAL VERBATIM)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      add_executable(core_bench benchmarks/core.c)
      target_link_libraries(core_bench PRIVATE ery
        "-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free")
      target_include_directories(core_bench PRIVATE compiler)
    endif()
    # These load code for x86-64 into their own process.
    if(links_all AND host_target MATCHES "^x86_64-")
      add_executable(bench_native benchmarks/native.c)
      target_link_libraries(bench_native PRIVATE ery ${CMAKE_DL_LIBS})
      target_include_directories(bench_native PRIVATE compiler)
      add_executable(bench_bytes benchmarks/bench_bytes.c)
      target_link_libraries(bench_bytes PRIVATE ery ${CMAKE_DL_LIBS})
      target_include_directories(bench_bytes PRIVATE compiler)
    endif()
    if(direct)
      add_executable(bench_streams benchmarks/streams.c benchmarks/watch.c)
      add_executable(bench_files benchmarks/files.c benchmarks/watch.c)
      find_package(Threads REQUIRED)
      add_executable(bench_http benchmarks/http.c)
      target_link_libraries(bench_http PRIVATE Threads::Threads)
      add_executable(http_c benchmarks/http_c.c)
    endif()
    # Whole processes, for the ARM Lab (tooling/arm_lab.cmake).
    add_executable(arm_bench benchmarks/arm_bench.c)
    target_link_libraries(arm_bench PRIVATE ery)
    target_include_directories(arm_bench PRIVATE compiler)
    add_executable(bench_compare benchmarks/compare.c)
    add_executable(bench_scale benchmarks/scale.c)
    target_link_libraries(bench_scale PRIVATE ery)
    target_include_directories(bench_scale PRIVATE compiler)
  endif()
endif()

if(BUILD_TESTING)
  add_executable(x64_test tests/conformance/x64.c)
  target_link_libraries(x64_test PRIVATE ery)
  add_test(NAME x64_selection COMMAND x64_test)
  set_tests_properties(x64_selection PROPERTIES TIMEOUT 5)
  if(native AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND
     CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Linux)$")
    add_test(NAME x64_native COMMAND ${CMAKE_COMMAND}
      -Dgenerator=$<TARGET_FILE:x64_test> -Dcc=${CMAKE_C_COMPILER}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/x64.cmake)
    set_tests_properties(x64_native PROPERTIES TIMEOUT 50)
  endif()
endif()

if(BUILD_TESTING AND UNIX AND NOT CMAKE_CROSSCOMPILING)
  find_program(node_for_projects node)
  add_test(NAME project COMMAND ${CMAKE_COMMAND} -Dcli=$<TARGET_FILE:erydan>
    -Droot=${PROJECT_SOURCE_DIR} -Dbuild=${PROJECT_BINARY_DIR} -Dcompiles=${native}
    -Dnode=$<$<BOOL:${node_for_projects}>:${node_for_projects}>
    -P ${PROJECT_SOURCE_DIR}/tests/differential/project.cmake)
  set_tests_properties(project PROPERTIES TIMEOUT 170)
  add_executable(serve_test tests/differential/serve.c)
  add_test(NAME serve COMMAND serve_test $<TARGET_FILE:erydan>
    ${PROJECT_SOURCE_DIR}/examples/edition/api.ery)
  # Each looks for programs that the other may be running.
  set_tests_properties(serve project PROPERTIES RESOURCE_LOCK running_program)
  set_tests_properties(serve PROPERTIES TIMEOUT 90)
  # Where the runtime has TLS and the clients of the test are there.
  find_program(openssl_for_tls openssl PATHS /usr/bin NO_DEFAULT_PATH)
  find_program(curl_for_tls curl PATHS /usr/bin NO_DEFAULT_PATH)
  if(openssl_for_tls AND curl_for_tls AND (APPLE OR OpenSSL_FOUND))
    set(tls_clients ON)
    add_executable(serve_tls_test tests/differential/serve_tls.c)
    add_test(NAME serve_tls COMMAND serve_tls_test $<TARGET_FILE:erydan>
      ${openssl_for_tls} ${curl_for_tls})
    set_tests_properties(serve_tls PROPERTIES TIMEOUT 90 RESOURCE_LOCK running_program)
  endif()
  add_executable(format_test tests/conformance/format.c driver/format.c)
  add_dependencies(format_test made)
  target_link_libraries(format_test PRIVATE ery ${format_object})
  file(GLOB_RECURSE laid_out CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/examples/*.ery
    ${PROJECT_SOURCE_DIR}/compiler/std/*.ery ${PROJECT_SOURCE_DIR}/tooling/erydan/*.ery)
  add_test(NAME format COMMAND format_test ${laid_out})
  set_tests_properties(format PROPERTIES TIMEOUT 60)
endif()

if(BUILD_TESTING)
  include(tests/preview.cmake)
  include(tests/updates.cmake)
  # Last: it checks that every suite above is listed, and states how each runs.
  include(tests/profiles.cmake)
endif()

include(cmake/install.cmake)
