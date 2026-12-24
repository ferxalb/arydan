/* What holds between modules and between functions: the import table, one
   identity for each name of a module and for each instance of a generic. Who
   may call whom is decided with each CALL, in rules.c. Nothing here trusts the
   frontend's scopes. */
#include "ir/validator.h"
#include <stdlib.h>
bool valid_modules(const IR *p) {
  unsigned n = module_count(p);
  if (n > MODULES)
    return false;
  /* A module imports only modules before it, so no import closes a cycle. */
  for (unsigned m = 0; n > 1 && m < n; m++) {
    if (p->mod[m].bytes > BYTES)
      return false;
    for (unsigned other = m; other < MODULES; other++)
      if (imported(p, m, other))
        return false;
  }
  return n == 1 || (p->f[p->main_id].module == n - 1 &&
                    p->mod[n - 1].bytes == p->bytes);
}
/* Two instances of one generic differ in the type of some parameter. A loan and
   a shared slice are the same type: the body decides between them. */
static bool same_types(const IR *p, const Function *a, const Function *b) {
  if (a->arity != b->arity)
    return false;
  for (unsigned x = 0; x < a->arity; x++) {
    const Inst *i = &p->ins[a->first + x], *j = &p->ins[b->first + x];
    unsigned t = i->type == LOAN ? VIEW : i->type,
             u = j->type == LOAN ? VIEW : j->type;
    if (t != u || i->elem != j->elem)
      return false;
  }
  return true;
}
/* A name of a module is one type, one function, or one generic with its
   instances. Parameters are checked before this. */
Verdict valid_identities(const IR *p) {
  if (p->nt + p->nf <= 1)
    return IR_VALID;
  unsigned slots = 16;
  while (slots < 2 * (p->nf + p->nt))
    slots *= 2;
  /* By slot: a function plus one, or a type plus PROGRAM_FUNCS plus one.
     By function: the previous instance of the same generic, plus one. */
  uint32_t *table = calloc(slots + p->nf + 1, sizeof *table);
  if (!table)
    return IR_NO_MEMORY;
  uint32_t *chain = table + slots;
  unsigned specialized = 0;
  Verdict verdict = IR_VALID;
  for (unsigned n = 0; n < p->nt + p->nf && verdict == IR_VALID; n++) {
    bool type = n < p->nt;
    unsigned k = type ? n : n - p->nt;
    if (!type && p->f[k].specialized && ++specialized > SPECIALIZATIONS) {
      verdict = IR_INVALID;
      break;
    }
    uint32_t module = type ? p->types[k].module : p->f[k].module,
             symbol = type ? p->types[k].symbol : p->f[k].symbol;
    uint32_t at = ((module << 16 ^ symbol) * UINT32_C(2654435761) >> 12) &
                  (slots - 1);
    for (;; at = (at + 1) & (slots - 1)) {
      uint32_t held = table[at];
      if (!held)
        break;
      bool other_type = held > PROGRAM_FUNCS;
      unsigned other = held - 1 - (other_type ? PROGRAM_FUNCS : 0);
      uint32_t om = other_type ? p->types[other].module : p->f[other].module,
               os = other_type ? p->types[other].symbol : p->f[other].symbol;
      if (om != module || os != symbol)
        continue;
      /* Only instances of one generic may share a name. */
      if (type || other_type || !p->f[k].specialized ||
          !p->f[other].specialized || p->f[k].shared != p->f[other].shared)
        verdict = IR_INVALID;
      for (uint32_t j = held; verdict == IR_VALID && j; j = chain[j - 1])
        if (same_types(p, &p->f[k], &p->f[j - 1]))
          verdict = IR_INVALID;
      chain[k] = held;
      break;
    }
    table[at] = type ? PROGRAM_FUNCS + k + 1 : k + 1;
  }
  free(table);
  return verdict;
}
