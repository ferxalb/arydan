# Defects of what the witness knows of ARM64 beyond single functions: the entries
# of a library, the runtimes, the calls of the runtime for `std::netx` and the
# linked files. Included by defects.cmake, which says what `plant` does.
set(f compiler/backend/check/library_arm64.c)
plant(${f} "  r->ok = r->ok && r->end - r->at >= 4 && here(r->t, r->at) == want;" "  r->ok = r->ok && r->end - r->at >= 4 && (here(r->t, r->at) ^ want) < UINT32_MAX;")
plant(${f} "    is(&r, 0xf144001f | (x < BY_C ? x : LAST) << 5); /* with 1048576 */" "    r.at += 4;")
plant(${f} "      r.ok = here(t, check[x]) == (0x54000008 | (r.at - check[x]) / 4 << 5);" "      r.ok = check[x] < r.at;")
plant(${f} "  for (unsigned x = 0; x < own && x < TAKEN; x++)
    whole(&r, x, word[x]);" "  for (unsigned x = 0; x < own && x < TAKEN; x++)
    r.at += word[x].bytes < 8 ? 4 : 0;")
plant(${f} "  return r.ok && r.at == r.end;" "  return r.ok;")
set(f compiler/backend/check/storage.c)
plant(${f} "  const unsigned result = w->arm64 ? R_DI : R_AX;" "  const unsigned result = R_AX;")
set(f compiler/backend/check/decode_arm64.c)
plant(${f} "    0x6b0700bf, 0x54ffff40, 0x14000002, 0xd2800028,
};
static const uint32_t prefix_arm64[]" "    0x6b0700bf, 0x54ffff40, 0x14000002, 0xd2800008,
};
static const uint32_t prefix_arm64[]")
set(f compiler/backend/check/runtimes.c)
plant(${f} "    {ARM64_ARGUMENTS(0x14), ARM64_SOCKETS(0x7e0)},
     {0x6337acf4" "    {ARM64_ARGUMENTS(0x18), ARM64_SOCKETS(0x7e0)},
     {0x6337acf4")
# Only macOS links these, so elsewhere no suite could notice.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(f compiler/backend/check/macho_netx.c)
  plant(${f} "!(slot_val >> 63) || slot_val >> 24 & 0x7ffffff" "!(slot_val >> 63)")
  plant(${f} "text_vm != code->vmaddr + text_at ||" "")
  plant(${f} "got_vm != consts->vmaddr + (got_at - consts->fileoff)" "false")
  plant(${f} "sym_val != text_base + target" "false")
  plant(${f} "ord != libsystem_ord || strcmp(imp_name, want) != 0" "false")
  plant(${f} "uget(f, at + 8, 4) == 0xd61f0200" "true")
  plant(${f} "field >> 26 == 0x25 && at % 4 == 0" "true")
  set(f compiler/backend/check/macho.c)
plant(${f} "!x->command[START] && !x->command[SIGNATURE] == !arm64;" "!x->command[START];")
endif()
