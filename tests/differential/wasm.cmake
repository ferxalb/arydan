# WebAssembly in an engine, which here is Node.js and only runs the standard
# interface. Inputs: part, cli, node, root, and for each part what it needs.
#   modules   test (conformance/wasm.c) and tool (wasm.c): results written out by
#             hand, changed modules that were accepted, and generated programs
#   host      calls of the exports with every wrong window, and the shared
#             application as native code and as WebAssembly: stage, cc, library
cmake_minimum_required(VERSION 4.5)
set(work "${CMAKE_CURRENT_BINARY_DIR}/wasm-${part}")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
function(run)
  execute_process(COMMAND ${ARGN} TIMEOUT 60 RESULT_VARIABLE status
    OUTPUT_VARIABLE got ERROR_VARIABLE err)
  if(NOT status STREQUAL "0")
    message(FATAL_ERROR "${ARGN}: ${status}\n${got}${err}")
  endif()
  message(STATUS "${got}")
endfunction()
set(tests "${root}/tests/differential")
if(part STREQUAL "modules")
  run("${test}" "${work}/written")
  run("${node}" "${tests}/wasm.mjs" "${work}/written" 100)
  run("${tool}" "${work}/generated" 0 ${count})
  run("${node}" "${tests}/wasm.mjs" "${work}/generated" ${count})
else()
  set(build --backend wasm --target wasm32-core --out)
  run("${cli}" build "${root}/tests/fixtures/portable.ery" ${build} "${work}/portable.wasm")
  run("${node}" "${tests}/exports.mjs" "${work}/portable.wasm")
  set(service "${root}/examples/portable/service.ery")
  run("${cli}" build "${service}" ${build} "${work}/service.wasm")
  run("${node}" "${tests}/portable.mjs" "${work}/service.wasm" "${work}/requests" "${work}/answers")
  if(library)
    run("${cli}" build "${service}" --host --library --out "${work}/libservice.a"
      --header "${work}/service.h")
    run("${cc}" -std=c17 -O2 "-I${work}" "${tests}/portable.c" "${work}/libservice.a"
      -o "${work}/service")
  else()
    run("${stage}" "${work}/service.c" "${service}" "${root}/examples/portable/exchange.ery")
    run("${cc}" -std=c17 -O2 "-DHANDLE_PART=\"${work}/service.c\"" "${tests}/portable.c"
      -o "${work}/service")
  endif()
  run("${work}/service" "${work}/requests" "${work}/native")
  run("${CMAKE_COMMAND}" -E compare_files "${work}/answers" "${work}/native")
endif()
file(REMOVE_RECURSE "${work}")
