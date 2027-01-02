# The one list of the registered suites: which profile runs each, where it is
# registered, and how CTest has to schedule it. Include after the last add_test.
#
# A configure fails unless the suites that were registered are exactly those
# that this table expects on the host. A new suite has to be listed here, and one
# that is lost or renamed is missed.
#
# Profiles, as CTest labels. FULL is every suite, so it takes no label.
#   local host-relevant suites for local development (Release, 1 suite at a time;
#         excludes arm64, Linux-only, cross-target, campaigns and large generators)
#   fast  quick checks while working: ctest -L '^fast$'
#   pr    what a pull request has to pass: ctest -L '^pr$'
# `fast` is part of `pr`. `local` does not change CI profiles or coverage.
# tooling/exhaustive.cmake goes beyond FULL.
#
# Each line is name, tier, cost, need. The tier is fast, pr or full. The cost is
# roughly the seconds of a Release run, by which CTest starts long suites first.
# It changes no result and no limit.
set(suites
  core:fast:1:all
  protocol:fast:1:all
  edition:pr:4:all
  edition_web:pr:5:all
  format:fast:2:native
  project:pr:10:native
  serve:pr:20:native
  serve_conc:pr:25:native
  stream_web:pr:20:native
  json_models:pr:10:native
  serve_tls:pr:6:tls
  minisign:fast:3:native
  release:fast:1:native
  update:pr:25:native
  installer:pr:15:native
  control:fast:1:all
  memory:fast:1:all
  resource:fast:1:all
  compose:fast:1:all
  hostile:fast:1:all
  separate:fast:1:all
  native_code:fast:2:all
  reciprocal:fast:2:all
  facts:fast:1:all
  witness:pr:3:all
  witness_1:pr:3:all
  witness_2:pr:3:all
  bulk:fast:3:all
  arm64:fast:2:all
  image:fast:1:all
  macho:fast:1:all
  darwin:fast:1:all
  kept:fast:20:all
  macho_programs:fast:3:macos
  macho_netx:fast:3:macos
  elf_linked:fast:5:direct
  spared:fast:1:all
  inline:fast:1:all
  forged:fast:1:all
  forged_memory:fast:1:all
  forged_streams:fast:1:all
  streams:fast:1:all
  forged_access:fast:1:all
  access:fast:1:all
  forged_network:fast:1:all
  network:fast:1:all
  http:fast:5:all
  backend_core:fast:2:all
  netx:fast:2:all
  sockets:pr:6:all
  sockets_1:pr:6:all
  reach:fast:1:all
  heap:fast:1:all
  runtime_0:pr:13:all
  runtime_1:pr:13:all
  runtime_2:pr:13:all
  runtime_3:pr:13:all
  runtime_4:pr:13:all
  runtime_5:pr:13:all
  runtime_6:pr:13:all
  runtime_7:pr:13:all
  library:fast:1:all
  revision:fast:1:all
  archive:fast:1:all
  wasm:fast:2:all
  wasm_modules:fast:5:engine
  wasm_host:fast:3:engine
  inspect:fast:1:all
  command:fast:3:all
  abi:fast:1:all
  guard:fast:1:all
  oom:fast:1:linux
  infer:fast:1:all
  context:fast:3:all
  whole:fast:1:all
  types:fast:1:all
  mutate:pr:6:all
  modules:fast:1:all
  flow:fast:3:all
  mutants_files:fast:4:direct
  mutants_types:fast:2:direct
  mutants_owners:fast:4:direct
  driver:fast:7:native
  native:fast:6:all
  modules_native:fast:1:all
  memory_native:pr:8:all
  resource_native:pr:12:all
  compose_native:pr:8:all
  compose_random:pr:8:all
  typed_native:pr:8:all
  typed_random:pr:5:all
  typed_programs:pr:6:all
  direct:fast:1:all
  streams_generated:pr:12:all
  streams_programs:fast:2:posix
  streams_random:fast:2:posix
  access_generated:pr:7:all
  access_programs:fast:3:posix
  network_generated:pr:17:all
  network_programs:pr:30:posix
  ready:fast:8:native
  library_programs:fast:3:posix
  tools:fast:2:posix
  scalar_native_0:pr:29:all
  scalar_native_1:pr:29:all
  scalar_native_2:pr:29:all
  scalar_native_3:pr:29:all
  campaign_memory:pr:14:all
  campaign_resource:pr:17:all
  campaign_compose:pr:30:all
  campaign_compose_rest:pr:30:all
  campaign_typed:pr:21:all
  x64_selection:fast:1:all
  x64_native:fast:1:x64
  watch:pr:9:posix
  streams_probe:fast:2:posix)

# Where a suite exists, stated apart from the conditions that register it.
set(need_all TRUE)
set(need_posix FALSE)
set(need_native FALSE)
set(need_linux FALSE)
set(need_direct FALSE)
set(need_x64 FALSE)
set(need_macos FALSE)
set(need_engine FALSE)
set(need_tls FALSE)
if(tls_clients) # programs of the host that no build needs
  set(need_tls TRUE)
endif()
if(NODE AND native) # which no build needs, so only the host can say
  set(need_engine TRUE)
endif()
if(macos_target) # the linker and the SDK are there, which only the host can say
  set(need_macos TRUE)
endif()
if(UNIX)
  set(need_posix TRUE)
  if(NOT CMAKE_CROSSCOMPILING)
    set(need_native TRUE)
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND
       CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Linux)$")
      set(need_x64 TRUE)
    endif()
  endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(need_linux TRUE)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND
     CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_CROSSCOMPILING)
    set(need_direct TRUE)
  endif()
endif()

# Host-relevant local development profile (excludes arm64, Linux-only suites,
# cross-target checks, exhaustive campaigns and large generated workloads).
set(local_suites
  core edition edition_web format project serve serve_conc stream_web json_models serve_tls minisign release update installer protocol control memory resource compose hostile separate
  native_code reciprocal facts bulk image macho darwin kept macho_programs macho_netx elf_linked
  spared inline forged forged_memory forged_streams streams forged_access
  access forged_network network http backend_core reach heap library revision archive wasm wasm_modules wasm_host inspect command abi netx
  guard infer context whole types modules flow driver native modules_native
  direct streams_programs access_programs network_programs ready
  library_programs tools x64_selection x64_native streams_probe)

get_property(registered DIRECTORY PROPERTY TESTS)
set(expected "")
foreach(suite IN LISTS suites)
  if(NOT suite MATCHES "^([a-z0-9_]+):(fast|pr|full):([0-9]+):([a-z0-9]+)$")
    message(FATAL_ERROR "tests/profiles.cmake: not a line of the table: ${suite}")
  endif()
  set(name ${CMAKE_MATCH_1})
  set(tier ${CMAKE_MATCH_2})
  set(cost ${CMAKE_MATCH_3})
  if(NOT DEFINED need_${CMAKE_MATCH_4})
    message(FATAL_ERROR "tests/profiles.cmake: unknown need: ${suite}")
  endif()
  if(NOT need_${CMAKE_MATCH_4})
    continue()
  endif()
  if(name IN_LIST expected)
    message(FATAL_ERROR "tests/profiles.cmake: listed twice: ${name}")
  endif()
  list(APPEND expected ${name})
  if(NOT name IN_LIST registered)
    message(FATAL_ERROR "expected suite is not registered: ${name}")
  endif()

  set(labels "")
  if(tier STREQUAL "fast")
    set(labels fast pr)
  elseif(tier STREQUAL "pr")
    set(labels pr)
  endif()
  if(name IN_LIST local_suites)
    list(APPEND labels local)
  endif()
  # A directory of its own, so that suites can run at the same time. One build
  # tree still takes one ctest at a time.
  set(work "${CMAKE_CURRENT_BINARY_DIR}/test-work/${name}")
  file(MAKE_DIRECTORY "${work}")
  set_tests_properties(${name} PROPERTIES LABELS "${labels}" COST ${cost}
    WORKING_DIRECTORY "${work}")
  get_test_property(${name} TIMEOUT limit)
  if(limit STREQUAL "NOTFOUND")
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
  endif()
endforeach()
foreach(name IN LISTS registered)
  if(NOT name IN_LIST expected)
    message(FATAL_ERROR "suite is not listed in tests/profiles.cmake: ${name}")
  endif()
endforeach()

# A suite takes a place for each compiler that it starts at once, so that CTest
# never runs more of them than it has places. CTest lets a suite that asks for
# more places than there are run alone.
foreach(name IN LISTS expected)
  if(name MATCHES "^(scalar_native|campaign)_")
    set_tests_properties(${name} PROPERTIES PROCESSORS ${ERYDAN_LANES})
  endif()
endforeach()
# It times its stand-in tools against one second, which a full host can exceed.
if("driver" IN_LIST expected)
  set_tests_properties(driver PROPERTIES RUN_SERIAL TRUE)
endif()
