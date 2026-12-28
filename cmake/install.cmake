# Relocatable distribution install rules (included from CMakeLists.txt).
if(UNIX)
  include(GNUInstallDirs)
  install(TARGETS erydan RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(CODE "file(CREATE_LINK erydan$<TARGET_FILE_SUFFIX:erydan>
    \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/ery\" SYMBOLIC)")
  if(SANITIZE) # programs get the runtime without instruments here too
    install(TARGETS ery_netx_plain ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/erydan)
  else()
    install(TARGETS ery_netx ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}/erydan)
  endif()
  install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan)
  install(FILES
    docs/cli.md docs/projects.md docs/installation.md docs/quickstarts.md
    docs/security-model.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan/docs)
  install(FILES
    docs/language/edition.md docs/language/web.md docs/language/network.md
    docs/language/json.md docs/language/library.md docs/language/portable.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan/docs/language)
  install(FILES docs/internals/targets.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan/docs/internals)
  install(DIRECTORY
    examples/edition examples/backend examples/library examples/portable examples/system
    DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan/examples)
  install(DIRECTORY editors/vscode
    DESTINATION ${CMAKE_INSTALL_DATADIR}/erydan/editors)
endif()
