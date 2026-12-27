# The server of examples/backend, linked by the driver with the runtime of
# std::netx, and then changed by the test wherever its own code or a call leads.
# Inputs: cli, target, root and tool (the test).
include("${CMAKE_CURRENT_LIST_DIR}/common.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/macho-netx-cases")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
set(source "${root}/examples/backend/api.ery")
expect(0 "^$" build "${source}" ${direct_to} --app --allow-net --allow-files --out "${work}/api")
execute_process(COMMAND "${tool}" "${source}" "${work}/api" ${target} TIMEOUT 100
  COMMAND_ERROR_IS_FATAL ANY)
