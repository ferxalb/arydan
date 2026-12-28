# Differential check for examples/edition/json_models.ery across interpreter,
# native, and C backends, plus conformance unit tests for negative/boundary cases.
execute_process(COMMAND "${tool}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "json_models_test failed (${rc}):\n${out}\n${err}")
endif()

foreach(mode "--app;--edition;2026" "--release;--backend;native" "--release;--backend;c")
  execute_process(COMMAND "${cli}" run "${source}" ${mode}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 60)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "json_models failed with ${mode} (${rc}):\n${out}\n${err}")
  endif()
  if(NOT out STREQUAL "ok\n")
    message(FATAL_ERROR "json_models unexpected output for ${mode}: [${out}]")
  endif()
endforeach()
