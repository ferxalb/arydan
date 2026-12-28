# The version of the driver, and the keys whose releases `ery update` accepts
# (included from CMakeLists.txt). tooling/release.pub has one public key of
# minisign after another, each as the two lines that minisign writes. Without it
# the driver has no key and refuses to update.
file(GLOB release_pub CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/tooling/release.pub)
set(release_keys "")
if(release_pub)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${release_pub})
  file(STRINGS ${release_pub} lines)
  foreach(line IN LISTS lines)
    if(line MATCHES "^untrusted comment: ")
      continue()
    endif()
    string(LENGTH "${line}" length)
    if(NOT length EQUAL 56 OR NOT line MATCHES "^RW[A-Za-z0-9+/]+$")
      message(FATAL_ERROR "tooling/release.pub: not a public key of minisign")
    endif()
    string(APPEND release_keys "${line} ")
  endforeach()
  string(LENGTH "${release_keys}" length)
  if(length EQUAL 0 OR length GREATER 228) # driver/update.c has room for four
    message(FATAL_ERROR "tooling/release.pub has no key or more than four")
  endif()
endif()
set_property(SOURCE driver/identity.c APPEND PROPERTY COMPILE_DEFINITIONS
  ERYDAN_VERSION="${PROJECT_VERSION}" "RELEASE_KEYS=\"${release_keys}\"")
