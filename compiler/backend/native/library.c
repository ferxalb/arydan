/* What a library gives to C: the public functions of the root module whose
   parameters and result C can state, and a header that declares them. The entry
   of each is in x64/library.c.

   A program with an operation on the host is refused as a whole, since the
   process, its streams and its signals belong to whoever calls the library. So
   is one with a public function that C cannot call: nothing is left out
   silently. Generic functions have no code until something uses them and are
   not exported. */
#include "backend/native/native.h"
#include <inttypes.h>
#include <stdio.h>
static bool number(unsigned t) { return is_integer(t) || t == BOOL; }
static bool stated(const IR *p, const Function *f) {
  if (f->elem || (f->returns != UNIT && !number(f->returns)))
    return false;
  for (unsigned k = 0; k < f->arity; k++) {
    const Inst *i = &p->ins[f->first + k];
    if (!number(i->type) &&
        !((i->type == VIEW || i->type == LOAN) && is_integer(i->elem)))
      return false;
  }
  return true;
}
static bool uses_host(unsigned op) {
  return op == READ_IN || op == WRITE_OUT || op == WRITE_ERR || is_access(op) ||
         is_net(op) || is_netx(op);
}
/* Whether a span is a name in the source, which the caller of the interface
   could have mistaken for another. */
static bool is_name(const Source *root, Span at) {
  if (at.start >= at.end || at.end > root->bytes)
    return false;
  for (uint32_t k = at.start; k < at.end; k++) {
    const unsigned char c = root->text[k];
    if (c != '_' && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
        (k == at.start || c < '0' || c > '9'))
      return false;
  }
  return true;
}
bool exports_of(const Program *program, const Source *root,
                uint32_t list[FUNCS], uint32_t *count, Error *e) {
  const IR *p = &program->ir;
  *count = 0;
  for (unsigned k = 0; k < p->nf; k++)
    for (unsigned j = p->f[k].first; j < p->f[k].end; j++)
      if (uses_host(p->ins[j].op)) {
        *e = (Error){507, p->ins[j].at, "a library has no operations on a host",
                     module_source(program, p->f[k].module)};
        return false;
      }
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!f->shared || f->specialized || k == p->main_id ||
        f->module != p->f[p->main_id].module)
      continue;
    bool named = is_name(root, f->name);
    for (unsigned x = 0; x < f->arity; x++)
      named = named && is_name(root, p->ins[f->first + x].at);
    if (!named || !stated(p, f) || *count == FUNCS) {
      *e = (Error){506, f->name, "public function has no form in C", 0};
      return false;
    }
    list[(*count)++] = k;
  }
  if (!*count)
    *e = (Error){508, {0, 0}, "library has no public function", 0};
  return *count;
}
static const char *spelled(unsigned t) {
  static const char *const names[PRIMITIVES] = {
      [U64] = "uint64_t", [BOOL] = "bool",    [U8] = "uint8_t",
      [U16] = "uint16_t", [U32] = "uint32_t", [I8] = "int8_t",
      [I16] = "int16_t",  [I32] = "int32_t",  [I64] = "int64_t"};
  return names[t];
}
/* Each name of a parameter gets an end that no keyword and no macro of the
   headers has, and that keeps it apart from the names made here. */
static void parameter(const Source *root, const Inst *i, FILE *to) {
  const int n = (int)(i->at.end - i->at.start);
  const char *name = (const char *)root->text + i->at.start;
  if (i->type == VIEW || i->type == LOAN)
    fprintf(to, "%s%s *%.*s_, size_t %.*s_count",
            i->type == VIEW ? "const " : "", spelled(i->elem), n, name, n,
            name);
  else
    fprintf(to, "%s %.*s_", spelled(i->type), n, name);
}
bool emit_header(const Program *program, const Source *root, FILE *to,
                 Error *e) {
  const IR *p = &program->ir;
  uint32_t list[FUNCS], count;
  if (!exports_of(program, root, list, &count, e))
    return false;
  fputs(
      "/* Made by erydan. Every function returns what stopped it: a code of 0\n"
      "   means that it returned, and only then its result is stored. Slices\n"
      "   are an address and a count of at most 1048576 elements. One that is\n"
      "   not const overlaps no other argument. */\n"
      "#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\n"
      "/* The version of this contract: the types, the names, the order of the\n"
      "   parameters, EryTrap and the trap codes. It changes if one of them\n"
      "   does. The library keeps no address and returns none: every buffer is\n"
      "   the caller's, before, during and after a call. */\n"
      "#ifndef ERY_ABI_VERSION\n#define ERY_ABI_VERSION 1\n#endif\n"
      "#ifndef ERY_TRAP\n#define ERY_TRAP\n"
      "/* The code, and where in the source. The module is 0 for the root, "
      "and\n"
      "   otherwise 1 more than its number. */\n"
      "typedef struct EryTrap {\n  uint32_t code, start, end, module;\n"
      "} EryTrap;\n#endif\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n",
      to);
  for (uint32_t k = 0; k < count; k++) {
    const Function *f = &p->f[list[k]];
    fprintf(to, "EryTrap ery_%.*s(", (int)(f->name.end - f->name.start),
            (const char *)root->text + f->name.start);
    for (unsigned x = 0; x < f->arity; x++) {
      fputs(x ? ", " : "", to);
      parameter(root, &p->ins[f->first + x], to);
    }
    if (f->returns != UNIT)
      fprintf(to, "%s%s *result", f->arity ? ", " : "", spelled(f->returns));
    else if (!f->arity)
      fputs("void", to);
    fputs(");\n", to);
  }
  fputs("#ifdef __cplusplus\n}\n#endif\n", to);
  if (ferror(to)) {
    *e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
    return false;
  }
  return true;
}
