/* Seeded random typed programs from typed_program.c as WebAssembly. What each
   gives comes from the evaluator in typed_run.c, and the interpreter and native
   code have to give the same, native code where it runs. The modules go into one
   file, which tests/differential/wasm.mjs runs in an engine.

   wasm FILE FIRST COUNT

   The file has for each module its length and that of the expected line, four
   bytes each with the lowest first, then both. */
#include "typed.h"
#include "campaign.h"
void save(const char *dir, unsigned n, const char *suffix, const char *data) {
  (void)dir, (void)n, (void)suffix, (void)data;
}
static void put(FILE *f, const void *bytes, size_t n) {
  if (fwrite(bytes, 1, n, f) != n)
    fatal("cannot write");
}
static void put_length(FILE *f, size_t n) {
  const unsigned char b[4] = {(unsigned char)n, (unsigned char)(n >> 8),
                              (unsigned char)(n >> 16),
                              (unsigned char)(n >> 24)};
  put(f, b, sizeof b);
}
int main(int argc, char **argv) {
  if (argc != 4)
    fatal("usage");
  FILE *f = fopen(argv[1], "wb");
  if (!f)
    fatal("cannot write");
  const unsigned first = (unsigned)strtoul(argv[2], NULL, 10),
                 count = (unsigned)strtoul(argv[3], NULL, 10);
  campaign_open(".", count, 0);
  unsigned made = 0, seen[10] = {0};
  for (unsigned n = 0; n < count; n++) {
    char want[64], got[64];
    program(first + n);
    expect(want, sizeof want);
    Error e = {0};
    Program *p = compile((const unsigned char *)written_text, length, &e);
    if (!p)
      fatal(e.message);
    uint64_t value = 0;
    if (evaluate(p, &value, &e))
      snprintf(got, sizeof got, "%" PRIu64 "\n", value);
    else
      snprintf(got, sizeof got, "E%03u %u %u\n", e.code, e.at.start, e.at.end);
    if (strcmp(got, want) ||
        !campaign_check(p, n, first + n, written_text, want, &state.maps) ||
        !campaign_step(n)) {
      fprintf(stderr, "program %u: interpreter %s, expected %s%s", first + n,
              got, want, written_text);
      return 1;
    }
    const Source root = {NULL, (const unsigned char *)written_text, length};
    Object o, again;
    if (!emit_wasm(p, &root, &o, &e) || !emit_wasm(p, &root, &again, &e)) {
      fprintf(stderr, "program %u: E%03u %u %s\n%s", first + n, e.code,
              e.at.start, e.message, written_text);
      return 1;
    }
    if (o.size != again.size || memcmp(o.bytes, again.bytes, o.size))
      fatal("one program gives two modules");
    put_length(f, o.size);
    put_length(f, strlen(want));
    put(f, o.bytes, o.size);
    put(f, want, strlen(want));
    seen[state.code ? state.code - 400 : 0]++;
    made++;
    free_object(&o);
    free_object(&again);
    release(p);
  }
  if (fclose(f))
    fatal("cannot write");
  printf("modules %u: %u values, E401 %u, E402 %u, E403 %u, E404 %u, E407 %u, "
         "E408 %u, E409 %u, native %u\n",
         made, seen[0], seen[1], seen[2], seen[3], seen[4], seen[7], seen[8],
         seen[9], campaign.native);
  campaign_report();
  for (unsigned k = 0; k < 10; k++)
    if (k != 5 && k != 6 && !seen[k])
      return 1;
  return 0;
}
