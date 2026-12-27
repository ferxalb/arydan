/* What the generators of memory, resource, compose and typed programs do with a
   program once their own evaluator and the interpreter agree on it: run it as
   native code inside this process, also with a failure of each mapping that the
   runtime asks for, and add its C to a unit that holds many programs and checks
   them itself. */
#ifndef CAMPAIGN_H
#define CAMPAIGN_H
#include "../conformance/arm64_machine.h"
#include "../conformance/once.h"
#include "mappings.h"
#include "run.h"
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
static struct {
  const char *dir;
  unsigned units, unit, rows, native, faults, arm64, id[1 << 16];
  uint64_t count;
  char want[1 << 16][48];
  FILE *out;
} campaign;
static unsigned campaign_program; /* for a signal */
static const char *campaign_text;
static void campaign_crashed(int number) {
  fprintf(stderr, "program %u: signal %d\n%s\n", campaign_program, number,
          campaign_text);
  _Exit(1);
}
static void campaign_open(const char *dir, unsigned count, unsigned units) {
  static const int fatal_signals[] = {SIGSEGV, SIGILL, SIGABRT, SIGFPE};
  for (unsigned k = 0; k < sizeof fatal_signals / sizeof *fatal_signals; k++)
    signal(fatal_signals[k], campaign_crashed);
  campaign.dir = dir;
  campaign.count = count;
  campaign.units = units;
}
static bool campaign_differs(const char *got, const char *want) {
  fprintf(stderr, "program %u: native %s, expected %s\n%s\n", campaign_program,
          got, want, campaign_text);
  return false;
}
/* The program as native code, where that runs. `want` ends with a newline. */
static bool campaign_native(const Program *p, const char *want,
                            const Mappings *m) {
  Object o;
  Error e;
  if (!emit_once(p, find_target("x86_64-linux"), &o, &e))
    return campaign_differs(e.message, want);
#if RUNS_NATIVE
  static Loaded loaded;
  static const uint64_t none[8];
  char got[96], fault[96];
  if (!run_load(&loaded, &o, NULL, 0))
    return campaign_differs("cannot map the code", want);
  run_guarded = true;
  for (unsigned k = 0; k <= m->n && k <= MAPS; k++) {
    run_fail_at = k;
    Outcome x = run_call(&loaded, loaded.main, none);
    if (x.trapped)
      snprintf(got, sizeof got, "E%u %u %u\n", x.code, x.start, x.end);
    else
      snprintf(got, sizeof got, "%" PRIu64 "\n", x.value);
    if (k) {
      snprintf(fault, sizeof fault, "E406 %u %u\n", m->at[k - 1],
               m->end[k - 1]);
      want = fault;
      campaign.faults++;
    }
    if (strcmp(got, want))
      return campaign_differs(got, want);
    if (x.broken || x.held || x.kept || x.module || x.maps != (k ? k : m->n))
      return campaign_differs("a wrong number of mappings or registers", want);
  }
  run_fail_at = 0;
  campaign.native++;
#else
  (void)m;
#endif
  free_object(&o);
  return true;
}
/* What a unit starts and ends with. A trap leaves by a jump, and every program
   has to release what it allocates. */
static const char campaign_head[] =
    "#include <inttypes.h>\n#include <setjmp.h>\n#include <stdarg.h>\n"
    "#include <stddef.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
    "#include <string.h>\n"
    "static jmp_buf out;static char got[64];static long live;\n"
    "static int say(const char*f,...){va_list a;va_start(a,f);"
    "int n=vsnprintf(got,sizeof got,f,a);va_end(a);"
    "got[strcspn(got,\"\\n\")]=0;return n;}\n"
    "static void leave(int n){longjmp(out,n+1);}\n"
    "static void*take(size_t n){live++;return calloc(n,8);}\n"
    "static void give(void*p){live--;free(p);}\n"
    "#define ERY_ALLOC(n) take(n)\n#define ERY_FREE(p) give(p)\n"
    "#define puts(s) say(\"%s\",s)\n#define printf say\n"
    "#define exit(n) leave(n)\n";
static const char campaign_tail[] =
    "#undef printf\n#undef exit\n"
    "int main(void){unsigned n=sizeof all/sizeof*all;\n"
    "for(unsigned k=0;k<n;k++){live=0;int s=setjmp(out);"
    "if(!s)s=all[k].run()?9:1;\n"
    "if(strcmp(got,all[k].want)||s!=(*got=='E')+1||live){\n"
    "fprintf(stderr,\"program %u: C gave %s, expected %s, left %ld\\n\","
    "all[k].id,got,all[k].want,live);return 1;}}\n"
    "return printf(\"%u\\n\",n)<0;}\n";
/* Whether a name in emitted C belongs to one program: those of functions, types
   and members, and all that begin like the runtime's. */
static bool campaign_own(const char *s, size_t n) {
  if ((n == 4 && !memcmp(s, "main", 4)) || (n > 4 && !memcmp(s, "ery_", 4)))
    return true;
  bool digits = n > 1 && (*s == 'f' || *s == 't');
  for (size_t k = 1; k < n; k++)
    digits &= s[k] >= '0' && s[k] <= '9';
  return digits;
}
static bool campaign_c(const Program *p) {
  static FILE *memory; /* one for all, written again from its start */
  if (!memory && !(memory = tmpfile()))
    return campaign_differs("no file", "C");
  rewind(memory);
  if (!emit_c(p, memory))
    return campaign_differs("no C", "C");
  long bytes = ftell(memory);
  char *c = malloc((size_t)bytes + 1);
  rewind(memory);
  if (!c || fread(c, 1, (size_t)bytes, memory) != (size_t)bytes)
    return campaign_differs("no C", "C");
  c[bytes] = 0;
  char *at = c;
  while (!strncmp(at, "#include", 8))
    at = strchr(at, '\n') + 1;
  bool quoted = false;
  while (*at) {
    size_t n = 0;
    while ((at[n] >= 'a' && at[n] <= 'z') || (at[n] >= 'A' && at[n] <= 'Z') ||
           (at[n] >= '0' && at[n] <= '9') || at[n] == '_')
      n++;
    quoted ^= !n && *at == '"';
    fwrite(at, 1, n ? n : 1, campaign.out);
    if (!quoted && campaign_own(at, n))
      fprintf(campaign.out, "_%u", campaign_program);
    at += n ? n : 1;
  }
  free(c);
  return true;
}
/* One of so many programs is made for ARM64 as well, and followed. */
enum { ARM64_SHARE = 10 };
/* Program k of the run. False after the first disagreement. */
static bool campaign_check(const Program *p, unsigned k, unsigned id,
                           const char *source, const char *want,
                           const Mappings *m) {
  campaign_program = id;
  campaign_text = source;
  if (!campaign_native(p, want, m))
    return false;
  if (id % ARM64_SHARE == 0) {
    const char *why = arm64_differs(p, want, m->n);
    if (why)
      return campaign_differs(why, want);
    campaign.arm64++;
  }
  if (!campaign.units)
    return true;
  uint64_t unit = (uint64_t)k * campaign.units / campaign.count;
  if (campaign.out && unit != campaign.unit)
    return campaign_differs("a unit was not closed", want);
  if (!campaign.out) {
    char path[4096];
    snprintf(path, sizeof path, "%s/unit%u.c", campaign.dir, (unsigned)unit);
    campaign.out = fopen(path, "wb");
    if (!campaign.out)
      return campaign_differs("cannot write a unit", want);
    fputs(campaign_head, campaign.out);
    campaign.unit = (unsigned)unit;
    campaign.rows = 0;
  }
  if (campaign.rows == sizeof campaign.id / sizeof *campaign.id)
    return campaign_differs("a unit is full", want);
  snprintf(campaign.want[campaign.rows], sizeof *campaign.want, "%.*s",
           (int)strcspn(want, "\n"), want);
  campaign.id[campaign.rows++] = id;
  return campaign_c(p);
}
/* After program k, whether or not it was one to check. */
static bool campaign_step(unsigned k) {
  if (!campaign.out ||
      (k + 1 < campaign.count &&
       (uint64_t)(k + 1) * campaign.units / campaign.count == campaign.unit))
    return true;
  fputs("static const struct{unsigned id;int(*run)(void);const char*want;}"
        "all[]={\n",
        campaign.out);
  for (unsigned r = 0; r < campaign.rows; r++)
    fprintf(campaign.out, "{%u,main_%u,\"%s\"},\n", campaign.id[r],
            campaign.id[r], campaign.want[r]);
  fputs("};\n", campaign.out);
  fputs(campaign_tail, campaign.out);
  bool ok = !ferror(campaign.out) && !fclose(campaign.out);
  campaign.out = NULL;
  return ok;
}
static void campaign_report(void) {
  printf("native %u, failed mappings %u, followed for arm64 %u\n",
         campaign.native, campaign.faults, campaign.arm64);
}
#endif
