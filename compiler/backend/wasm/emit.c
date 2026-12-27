/* From validated EryIR to a WebAssembly module. This file decides which
   functions a module needs, puts them in order and hands each, as the table of
   lower.c, to the emitter. All that makes bytes of a module is
   tooling/erydan/wasm_module.ery and what it imports.

   Nothing here is linked into `stage`, which makes the emitter. */
#include "backend/wasm/unit.h"
#include <stdlib.h>
#include <string.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "wasm_module_part.h"
#include "part.h"
#define ASK(result, name, ...) ran(ery_wasm_##name(__VA_ARGS__, &(result)))
#else
#include "wasm_module_part.c"
#define ASK(result, name, ...) (result) = erydan_wasm_##name(__VA_ARGS__)
#endif
enum { HELPERS = 7, EXPORT = 3, PARAMETERS = 500 };
static bool refuse(Unit *u, unsigned code, const Function *f, Span at,
                   const char *what) {
  *u->e = (Error){code, at, what, f ? module_source(u->program, f->module) : 0};
  return false;
}
/* Whether a span is a name in the source, which the caller could have mistaken
   for another. */
static bool named(const Source *root, Span at) {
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
/* A public function of the root module, or main. */
static bool offered(const IR *p, unsigned k) {
  const Function *f = &p->f[k];
  return k == p->main_id || (f->shared && !f->specialized &&
                             f->module == p->f[p->main_id].module);
}
static bool choose(Unit *u) {
  const IR *p = u->p;
  bool *used = calloc(p->nf, sizeof *used);
  if (!used)
    return refuse(u, 4, NULL, (Span){0, 0}, "allocation failed");
  bool ok = true;
  for (unsigned k = 0; ok && k < p->nf; k++) {
    if (!offered(p, k))
      continue;
    const Function *f = &p->f[k];
    ok = named(u->root, f->name) && u->exported <= FUNCS &&
         (f->returns == UNIT || is_primitive(f->returns));
    for (unsigned x = 0; ok && x < f->arity; x++) {
      const Inst *i = &p->ins[f->first + x];
      ok = is_primitive(i->type) ||
           ((i->type == VIEW || i->type == LOAN) && is_integer(i->elem));
    }
    if (!ok)
      refuse(u, 506, f, f->name, "public function has no form in C");
    used[k] = true;
    u->exports[u->exported++] = k;
  }
  /* A call reaches only an earlier function, so one pass finds all. */
  for (unsigned k = p->nf; ok && k-- > 0;)
    for (unsigned j = p->f[k].first; ok && used[k] && j < p->f[k].end; j++) {
      const Inst *i = &p->ins[j];
      if (!wasm_takes(u, i))
        ok = refuse(u, 509, &p->f[k], i->at,
                    "operation is outside the wasm32-core profile");
      else if (i->op == CALL)
        used[i->target] = true;
    }
  for (unsigned k = 0; ok && k < p->nf; k++)
    if (used[k]) {
      u->order[u->needed++] = k;
      u->position[k] = u->needed;
      for (unsigned j = p->f[k].first; j < p->f[k].end; j++)
        if (p->ins[j].op == ALLOC)
          u->allocates = true;
        else if (p->ins[j].op == ARRAY || p->ins[j].op == COPY)
          u->arrays += wasm_storage(p, &p->ins[j]);
      if (is_struct(p, p->f[k].returns)) {
        const uint32_t bytes = 8 * wasm_leaves(u, p->f[k].returns, NULL);
        u->results = bytes > u->results ? bytes : u->results;
      }
    }
  u->marks = WASM_STATIC + u->results;
  free(used);
  return ok;
}
static bool large(Unit *u) {
  return refuse(u, 509, NULL, (Span){0, 0},
                "program is too large for the wasm32-core profile");
}
/* The n bytes of the body as the next function. */
static bool append(Unit *u, uint64_t n) {
  unsigned char size[8];
  uint64_t s = 0;
  if (n > sizeof u->body)
    return large(u);
  ASK(s, size, n, size, sizeof size);
  if (n + s > sizeof u->code - u->coded)
    return large(u);
  memcpy(u->code + u->coded, size, (size_t)s);
  memcpy(u->code + u->coded + s, u->body, (size_t)n);
  u->coded += (size_t)(s + n);
  return true;
}
static bool functions_of(Unit *u) {
  uint64_t n = 0;
  for (uint64_t k = 0; k < HELPERS; k++) {
    ASK(n, helper, k, u->body, sizeof u->body);
    if (!append(u, n))
      return false;
  }
  uint32_t fixed = u->marks + 16 * u->p->nr;
  const uint64_t literals = fixed + (uint64_t)u->arrays;
  for (unsigned k = 0; k < u->needed; k++) {
    const Function *f = &u->p->f[u->order[k]];
    if (!wasm_table(u, u->order[k], &fixed))
      return refuse(u, 4, NULL, (Span){0, 0}, "allocation failed");
    /* What engines take of one function, and the emitter as one slice. */
    if (u->size > WASM_BYTES || u->table[4] > PARAMETERS ||
        2 * u->table[0] + u->table[2] >= WASM_LOCALS)
      return large(u);
    ASK(n, constants, u->table, u->size, u->pool, sizeof u->pool, u->pooled,
        literals);
    u->pooled = (size_t)n;
    const size_t work = 5 * (size_t)(f->block_end - f->block) + 8;
    ASK(n, function, u->table, u->size, u->work, work, u->body, sizeof u->body);
    if (!n)
      return refuse(u, 509, f, f->name,
                    "control flow is outside the wasm32-core profile");
    if (!append(u, n))
      return false;
  }
  return true;
}
/* The numbers about the module as a whole: how many functions and exports, the
   pages, where the exchange memory begins and its size, where the list of
   exports begins, where the buffers of regions begin or 0,
   and from 8 on where the signature of each function is. One is
   how many parameters, the result and their types. An export is the position of
   its function and where its name begins and ends. */
static size_t facts_of(Unit *u, unsigned char *names, size_t *named,
                       WasmExport offers[FUNCS + 1]) {
  const IR *p = u->p;
  uint32_t *facts = u->facts;
  const uint32_t base =
      (u->marks + 16 * p->nr + u->arrays + (uint32_t)u->pooled + 15) / 16 * 16;
  facts[0] = u->needed;
  facts[1] = u->exported;
  facts[3] = base;
  facts[4] = WASM_EXCHANGE;
  /* Behind it, all that regions can hold: the budget in the widest elements. */
  const uint32_t end = base + WASM_EXCHANGE;
  facts[6] = u->allocates ? end : 0;
  facts[2] = (end + (u->allocates ? 8 * (HEAP_CELLS + ALLOCS) : 0) + WASM_PAGE -
              1) /
             WASM_PAGE;
  size_t at = HEAD + u->needed;
  for (unsigned k = 0; k < u->needed; k++) {
    const Function *f = &p->f[u->order[k]];
    facts[HEAD + k] = (uint32_t)at;
    uint32_t *s = facts + at, n = 0;
    s[1] = is_struct(p, f->returns) ? 0 : wasm_scalar(p, f->returns);
    for (unsigned x = 0; x < f->arity; x++) {
      const Inst *i = &p->ins[f->first + x];
      if (is_struct(p, i->type))
        n += wasm_leaves(u, i->type, s + 2 + n);
      else
        s[2 + n++] = wasm_value(p, i);
    }
    s[0] = n;
    at += 2 + (size_t)n;
  }
  facts[5] = (uint32_t)at;
  *named = 0;
  for (unsigned k = 0; k < u->exported; k++, at += EXPORT) {
    const Span name = p->f[u->exports[k]].name;
    const uint32_t bytes = name.end - name.start;
    facts[at] = u->position[u->exports[k]] - 1;
    facts[at + 1] = (uint32_t)*named;
    memcpy(names + *named, u->root->text + name.start, bytes);
    offers[k] = (WasmExport){names + *named, bytes,
                             facts + facts[HEAD + facts[at]]};
    *named += bytes;
    facts[at + 2] = (uint32_t)*named;
  }
  return at;
}
static bool assemble(Unit *u, unsigned char *names, Object *o) {
  WasmExport offers[FUNCS + 1];
  size_t named;
  if (!functions_of(u))
    return false;
  const size_t size = facts_of(u, names, &named, offers);
  if (size > WASM_BYTES)
    return large(u);
  uint64_t n = 0, tail = 0;
  for (uint64_t k = 0; k < u->exported; k++) {
    ASK(n, entry, u->facts, size, k, u->body, sizeof u->body);
    if (!append(u, n))
      return false;
  }
  ASK(n, head, u->facts, size, names, named, u->coded, u->head, sizeof u->head);
  const uint64_t literals = u->marks + 16 * (uint64_t)u->p->nr + u->arrays;
  ASK(tail, data, literals, u->pooled, u->body, sizeof u->body);
  const uint64_t whole = n + u->coded + tail + u->pooled;
  if (n > sizeof u->head || whole > WASM_BYTES)
    return large(u);
  unsigned char *bytes = malloc((size_t)whole);
  if (!bytes)
    return refuse(u, 4, NULL, (Span){0, 0}, "allocation failed");
  memcpy(bytes, u->head, (size_t)n);
  memcpy(bytes + n, u->code, u->coded);
  memcpy(bytes + n + u->coded, u->body, (size_t)tail);
  memcpy(bytes + n + u->coded + tail, u->pool, u->pooled);
  if (!check_wasm(bytes, (size_t)whole, offers, u->exported, u->facts[3],
                  u->facts[4])) {
    free(bytes);
    return refuse(u, 510, NULL, (Span){0, 0},
                  "WebAssembly module failed its independent check");
  }
  *o = (Object){bytes, (size_t)whole};
  return true;
}
/* Room for everything that depends on which functions are needed. */
static bool make(Unit *u, Object *o) {
  const IR *p = u->p;
  size_t blocks = 0, facts = HEAD + EXPORT * (size_t)u->exported;
  for (unsigned k = 0; k < u->needed; k++) {
    const Function *f = &p->f[u->order[k]];
    if (f->block_end - f->block > blocks)
      blocks = f->block_end - f->block;
    facts += 3;
    for (unsigned x = 0; x < f->arity; x++)
      facts += is_struct(p, p->ins[f->first + x].type)
                   ? wasm_leaves(u, p->ins[f->first + x].type, NULL)
                   : 1;
  }
  if (facts > WASM_BYTES) /* the most elements of a slice */
    return large(u);
  u->work = calloc(5 * blocks + 8, sizeof *u->work);
  u->facts = calloc(facts, sizeof *u->facts);
  size_t named_bytes = 1;
  for (unsigned k = 0; k < u->exported; k++) {
    const Span at = p->f[u->exports[k]].name;
    named_bytes += at.end - at.start;
  }
  unsigned char *names = malloc(named_bytes);
  const bool ok = u->work && u->facts && names && assemble(u, names, o);
  free(names);
  free(u->facts);
  free(u->work);
  free(u->table);
  return ok;
}
bool emit_wasm(const Program *program, const Source *root, Object *o,
               Error *e) {
  *o = (Object){0};
  *e = (Error){4, {0, 0}, "allocation failed", 0};
  Unit *u = calloc(1, sizeof *u);
  if (!u)
    return false;
  u->program = program;
  u->p = &program->ir;
  u->root = root;
  u->e = e;
  if (u->p->nt)
    layout_all(u->p, &u->layout);
  const bool ok = choose(u) && make(u, o);
  free(u);
  if (ok)
    *e = (Error){0};
  return ok;
}
