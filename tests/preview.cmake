# Focused tests for 0.18.0 runtime reliability, streaming, and typed JSON models.
if(UNIX AND NOT CMAKE_CROSSCOMPILING)
  add_executable(serve_conc_test tests/differential/serve_conc.c)
  add_test(NAME serve_conc COMMAND serve_conc_test $<TARGET_FILE:erydan>
    ${PROJECT_SOURCE_DIR}/examples/edition/concurrent_api.ery)
  set_tests_properties(serve_conc PROPERTIES TIMEOUT 120 RESOURCE_LOCK running_program)

  add_executable(stream_web_test tests/differential/stream_web.c)
  add_test(NAME stream_web COMMAND stream_web_test $<TARGET_FILE:erydan>
    ${PROJECT_SOURCE_DIR}/examples/edition/storage.ery)
  set_tests_properties(stream_web PROPERTIES TIMEOUT 120 RESOURCE_LOCK running_program)

  add_executable(json_models_test tests/conformance/json_models.c)
  target_link_libraries(json_models_test PRIVATE ery)
  add_test(NAME json_models COMMAND ${CMAKE_COMMAND}
    -Dcli=$<TARGET_FILE:erydan>
    -Dtool=$<TARGET_FILE:json_models_test>
    -Dsource=${PROJECT_SOURCE_DIR}/examples/edition/json_models.ery
    -P ${PROJECT_SOURCE_DIR}/tests/differential/json_models.cmake)
  set_tests_properties(json_models PROPERTIES TIMEOUT 120 RESOURCE_LOCK running_program)
endif()
