# The suites of `ery update` (included from CMakeLists.txt).
if(UNIX AND NOT CMAKE_CROSSCOMPILING)
  # The hashes, the curve and the format, and the signer for the suite below.
  add_executable(minisign_test tests/conformance/minisign.c tests/conformance/signer.c
    driver/minisign.c driver/ed25519.c driver/digest64.c)
  add_test(NAME minisign COMMAND minisign_test)
  set(limit 60)
  if(SANITIZE) # most of a minute there, with nothing else running
    set(limit 170)
  endif()
  set_tests_properties(minisign PROPERTIES TIMEOUT ${limit})
  add_executable(release_test tests/conformance/release.c driver/release.c)
  add_test(NAME release COMMAND release_test)
  set_tests_properties(release PROPERTIES TIMEOUT 60)
  # The driver as it is, object for object, but of another version, with two keys
  # of the signer and with a program of the suite in the place of curl.
  add_executable(fetch_tool tests/differential/fetch.c)
  foreach(kind older newer)
    set(version_older 1.9.3)
    set(version_newer 1.10.0)
    add_executable(${kind}_erydan tests/conformance/identity.c
      "$<FILTER:$<TARGET_OBJECTS:erydan>,EXCLUDE,identity[.]c[.]>")
    add_dependencies(${kind}_erydan erydan)
    target_link_libraries(${kind}_erydan PRIVATE $<TARGET_PROPERTY:erydan,LINK_LIBRARIES>)
    target_compile_definitions(${kind}_erydan PRIVATE
      TEST_VERSION="${version_${kind}}" TEST_FETCHER="$<TARGET_FILE:fetch_tool>")
  endforeach()
  foreach(suite update installer)
    add_test(NAME ${suite} COMMAND ${CMAKE_COMMAND}
      -Dolder=$<TARGET_FILE:older_erydan> -Dnewer=$<TARGET_FILE:newer_erydan>
      -Dplain=$<TARGET_FILE:erydan> -Dsigner=$<TARGET_FILE:minisign_test>
      -Droot=${PROJECT_SOURCE_DIR} -Dtarget=${host_target}
      -P ${PROJECT_SOURCE_DIR}/tests/differential/${suite}.cmake)
    set_tests_properties(${suite} PROPERTIES TIMEOUT 120)
  endforeach()
endif()
