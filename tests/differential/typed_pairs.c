#include "typed.h"
/* Every u8 and i8 operand pair that does not trap, in native code: shift counts
   stop below the width and the unary operators appear once per pair. Each
   program folds the results of one group of operations over all pairs; guards
   written in the program exclude exactly the pairs that would trap. Traps of
   native code are only sampled, by typed.cmake and the generated programs. */
typedef struct {
  Operation op;
  const char *expression, *guard;
} Case;
enum { GROUPS = 4, CASES = 6 };
static const Case groups[2][GROUPS][CASES] = {
    {{{W_WADD, "wrapping_add(a,b)", NULL},
      {W_WSUB, "wrapping_sub(a,b)", NULL},
      {W_WMUL, "wrapping_mul(a,b)", NULL},
      {W_AND, "a&b", NULL},
      {W_OR, "a|b", NULL},
      {W_XOR, "a^b", NULL}},
     {{W_EQ, "a==b", NULL},
      {W_NE, "a!=b", NULL},
      {W_LT, "a<b", NULL},
      {W_LE, "a<=b", NULL},
      {W_GT, "a>b", NULL},
      {W_GE, "a>=b", NULL}},
     {{W_ADD, "a+b", "b<=255u8-a"},
      {W_SUB, "a-b", "b<=a"},
      {W_MUL, "a*b", "cast(u16,a)*cast(u16,b)<=255u16"},
      {W_DIV, "a/b", "b!=0u8"},
      {W_REM, "a%b", "b!=0u8"},
      {W_NOT, "~a", NULL}},
     {{W_SHL, "a<<n", "cast(u16,a)<<n<=255u16"}, {W_SHR, "a>>n", NULL}}},
    /* The shift groups hold fewer than half a group of cases. */
    {{{W_WADD, "wrapping_add(a,b)", NULL},
      {W_WSUB, "wrapping_sub(a,b)", NULL},
      {W_WMUL, "wrapping_mul(a,b)", NULL},
      {W_AND, "a&b", NULL},
      {W_OR, "a|b", NULL},
      {W_XOR, "a^b", NULL}},
     {{W_EQ, "a==b", NULL},
      {W_NE, "a!=b", NULL},
      {W_LT, "a<b", NULL},
      {W_LE, "a<=b", NULL},
      {W_GT, "a>b", NULL},
      {W_GE, "a>=b", NULL}},
     {{W_ADD, "a+b", "fits(cast(i64,a)+cast(i64,b))"},
      {W_SUB, "a-b", "fits(cast(i64,a)-cast(i64,b))"},
      {W_MUL, "a*b", "fits(cast(i64,a)*cast(i64,b))"},
      {W_DIV, "a/b", "b!=0i8&&(a!=-128i8||b!=-1i8)"},
      {W_REM, "a%b", "b!=0i8&&(a!=-128i8||b!=-1i8)"},
      {W_NOT, "~a", NULL}},
     {{W_SHL, "a<<n", "fits(cast(i64,a)<<n)"},
      {W_SHR, "a>>n", NULL},
      {W_NEG, "-a", "a!=-128i8"}}}};
/* Half a group at a time keeps each program within the interpreter's fuel. */
void exhaustive(const char *dir) {
  unsigned written = 0;
  for (unsigned t = 0; t < 2; t++)
    for (unsigned g = 0; g < 2 * GROUPS; g++) {
      const Kind *k = &kinds[t ? 4 : 0];
      const Case *c = groups[t][g / 2] + (g % 2) * (CASES / 2);
      bool shifts = g / 2 == GROUPS - 1, compares = g / 2 == 1;
      if (g % 2 && !c->expression)
        continue;
      if (g % 2 && shifts && !groups[t][g / 2][CASES / 2].expression)
        continue;
      length = 0;
      say("fn p(m:i64)->u64{if m<0i64{return 9223372036854775808+cast(u64,"
          "m+9223372036854775807i64+1i64)}cast(u64,m)}\n"
          "fn fits(m:i64)->bool{let mut r=true if m<-128i64||m>127i64{r=false}"
          "r}\nfn main()->u64{let mut h=0 let mut i=0\nwhile i<256{\n");
      say(t ? "let a=cast(i8,cast(i64,i)-128i64)\n" : "let a=cast(u8,i)\n");
      say("let mut j=0\nwhile j<%u{\n", shifts ? 8u : 256u);
      if (shifts)
        say("let n=j\n");
      else
        say(t ? "let b=cast(i8,cast(i64,j)-128i64)\n" : "let b=cast(u8,j)\n");
      for (unsigned o = 0; o < CASES / 2 && c[o].expression; o++) {
        if (c[o].guard)
          say("if %s{", c[o].guard);
        if (compares)
          say("h=wrapping_mul(h,31) if %s{h=wrapping_add(h,1)}",
              c[o].expression);
        else
          say("h=wrapping_add(wrapping_mul(h,31),%s%s%s)",
              t ? "p(cast(i64," : "cast(u64,", c[o].expression, t ? "))" : ")");
        say(c[o].guard ? "}\n" : "\n");
      }
      say("j=j+1}\ni=i+1}\nh}\n");
      uint64_t h = 0;
      for (unsigned i = 0; i < 256; i++)
        for (unsigned j = 0; j < (shifts ? 8u : 256u); j++) {
          uint64_t a = t ? (uint64_t)i - UINT64_C(128) : i;
          uint64_t b = !shifts && t ? (uint64_t)j - UINT64_C(128) : j;
          for (unsigned o = 0; o < CASES / 2 && c[o].expression; o++) {
            uint64_t v = 0;
            if (!oracle_apply(c[o].op, k, a, b, &v))
              h = h * 31 + v;
          }
        }
      Error e = {0};
      uint64_t got = 0;
      Program *p = compile((const unsigned char *)written_text, length, &e);
      if (!p || !evaluate(p, &got, &e) || got != h) {
        fprintf(stderr, "exhaustive %s %u: E%03u %u got %" PRIu64 "\n%s",
                k->name, g, e.code, e.at.start, got, written_text);
        exit(1);
      }
      release(p);
      char want[32];
      snprintf(want, sizeof want, "%" PRIu64 "\n", h);
      save(dir, written, "ery", written_text);
      save(dir, written++, "expected", want);
    }
  printf("exhaustive u8 and i8: %u programs\n", written);
}
