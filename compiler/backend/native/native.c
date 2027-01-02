/* Validated EryIR to a relocatable object. Each function is analyzed, placed,
   selected and encoded, and then read back by the witness before the next one
   starts, so the workspace is that of the largest function. Nothing leaves here
   that the witness refused. */
#include "backend/native/native.h"
#include <stdlib.h>
#include <string.h>
enum { ALIGN = 16, FILL = 0xcc };
bool code_reserve(Code *c, uint32_t bytes, uint32_t links) {
  /* Both counts of what is there are far below 2^31. */
  uint64_t need = (uint64_t)c->size + bytes + ALIGN,
           link_need = (uint64_t)c->nlinks + links;
  if (need > TEXT_MOST) {
    c->full = true;
    return false;
  }
  if (need > c->room) {
    uint64_t room = c->room ? (uint64_t)c->room * 2 : 4096;
    room = room < need ? need : room > TEXT_MOST ? TEXT_MOST : room;
    unsigned char *grown = realloc(c->text, (size_t)room);
    if (!grown)
      return false;
    c->text = grown;
    c->room = (uint32_t)room;
  }
  if (link_need > c->link_room) {
    /* A link takes at least 4 bytes of text, so this stays below TEXT_MOST too.
     */
    uint64_t room = c->link_room ? (uint64_t)c->link_room * 2 : 256;
    room = room < link_need ? link_need : room;
    Link *grown = realloc(c->links, (size_t)room * sizeof *grown);
    if (!grown)
      return false;
    c->links = grown;
    c->link_room = (uint32_t)room;
  }
  return true;
}
/* One allocation for the arrays of Work, sized to the largest function. */
static void *workspace(Work *w) {
  const IR *p = w->p;
  size_t registers = 0, values = 0, blocks = 0, slots = 0, rows = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    size_t n = f->end - f->first, s = f->slot_end - f->slot,
           b = f->block_end - f->block, v = n + s;
    /* Whatever is more than one value. */
    for (unsigned r = f->first; r < f->end; r++)
      if (p->ins[r].type > BOOL)
        v += parts_of(w, p->ins[r].type) - 1;
    for (unsigned r = f->slot; r < f->slot_end; r++)
      v += parts_of(w, p->slots[r]) - 1;
    size_t row = b * ((v + 63) / 64);
    registers = n > registers ? n : registers;
    slots = s > slots ? s : slots;
    values = v > values ? v : values;
    blocks = b > blocks ? b : blocks;
    rows = row > rows ? row : rows;
  }
  enum { BY_VALUE = 14 };
  size_t words = BY_VALUE * values + 2 * slots + 3 * registers +
                 (registers + 1) + (2 * registers + 3) + 3 * (blocks + 1),
         facts = blocks * FACTS * sizeof(Fact);
  /* Validation bounds the leaves of all structs, so this stays below 48 MiB. */
  uint64_t *space = malloc(
      4 * rows * sizeof(uint64_t) + facts + inference_size(values, blocks) +
      words * sizeof(uint32_t) + 3 * values + registers + 1);
  if (!space)
    return NULL;
  w->live = space;
  w->kill = w->live + rows;
  w->known = w->kill + rows;
  w->made = w->known + rows;
  unsigned char *next = (unsigned char *)(w->made + rows);
  w->fact = (Fact *)(void *)next;
  next += facts;
  w->inference = inference_at(next, values, blocks);
  next += inference_size(values, blocks);
  uint32_t *at = (uint32_t *)(void *)next;
  uint32_t **by_value[BY_VALUE] = {&w->uses,   &w->last, &w->home, &w->same,
                                   &w->dense,  &w->from, &w->to,   &w->weight,
                                   &w->place,  &w->hint, &w->near, &w->next,
                                   &w->global, &w->alias};
  for (unsigned k = 0; k < BY_VALUE; k++, at += values)
    *by_value[k] = at;
  w->seen = at;
  w->slot_base = w->seen + slots;
  w->base = w->slot_base + slots;
  w->extent = w->base + registers;
  w->partner = w->extent + registers;
  w->calls = w->partner + registers;
  w->head = w->calls + registers + 1;
  w->nest = w->head + 2 * registers + 3;
  w->turn = w->nest + blocks + 1;
  w->offset = w->turn + blocks + 1;
  w->role = (unsigned char *)(w->offset + blocks + 1);
  w->crosses = w->role + values;
  w->spoken = w->crosses + values;
  w->omit = w->spoken + values;
  return space;
}
static void begin(const Observer *o, Stage stage) {
  if (o && o->begin)
    o->begin(o->context, stage);
}
/* Makes the code of a function and has it checked. `refused` says whether it
   was the witness that did not accept it, and not a want of memory or room. */
static bool attempt(Work *w, Selection *s, Witness *witness, Code *c,
                    unsigned k, bool arm64, Observer *o, Error *e,
                    bool *refused) {
  *refused = false;
  begin(o, STAGE_ANALYZE);
  analyze(w, k);
  begin(o, STAGE_ALLOCATE);
  const Registers *lent =
      arm64         ? w->stateful ? &arm64_fewer_registers : &arm64_registers
      : w->stateful ? &x64_fewer_registers
                    : &x64_registers;
  allocate(w, lent);
  x64_steady(w, lent);
  lay_out(w, lent);
  arrange(w);
  begin(o, STAGE_SELECT);
  if (!x64_select(s, w)) {
    e->code = 505;
    return false;
  }
  begin(o, STAGE_ENCODE);
  uint32_t start = c->start[k] = c->size, first = c->nlinks;
  if (!(arm64 ? arm64_encode : x64_encode)(s, w, c))
    return false;
  begin(o, STAGE_CHECK);
  uint32_t nlinks = c->nlinks - first;
  for (uint32_t n = first; n < c->nlinks; n++)
    c->links[n].at -= start;
  Claim claim = {.code = c->text + start,
                 .size = c->size - start,
                 .links = c->links + first,
                 .nlinks = nlinks,
                 .values = w->values,
                 .blocks = w->f->block_end - w->f->block,
                 .block = w->offset,
                 .turn = w->turn,
                 .place = w->place,
                 .global = w->global,
                 .nglobal = w->nglobal,
                 .live = w->live,
                 .words = w->words,
                 .known = w->leaves_out && w->speaks ? w->known : NULL,
                 .omit = w->leaves_out ? w->omit : NULL,
                 .facts = w->fact,
                 .nfacts = w->nfacts,
                 .steady = w->steady,
                 .nsteady = w->nsteady};
  if (o) {
    for (unsigned v = 0; v < w->values; v++)
      o->values += w->role[v] == ROLE_PLACE;
    o->spilled += w->spills;
    if (o->claimed)
      o->claimed(o->context, k, &claim);
  }
  if (!witness_function(witness, k, &claim)) {
    if (o)
      o->reason = witness_reason(witness);
    *refused = true;
    return false;
  }
  for (uint32_t n = first; n < c->nlinks; n++)
    c->links[n].at += start;
  c->end[k] = c->size;
  while (c->size % ALIGN)                  /* there is room: see code_reserve */
    c->text[c->size++] = arm64 ? 0 : FILL; /* undefined or int3 */
  return true;
}
/* What is left out has to be shown by the witness alone. Where it does not find
   the reasons that the generator had, the function gets every check instead,
   and that code is checked in the same way. There is no third attempt. */
static bool function(Work *w, Selection *s, Witness *witness, Code *c,
                     unsigned k, bool arm64, Observer *o, Error *e) {
  uint32_t size = c->size, nlinks = c->nlinks;
  bool refused;
  w->every_check = false;
  if (attempt(w, s, witness, c, k, arm64, o, e, &refused))
    return true;
  if (refused && (w->leaves_out || w->nsteady)) {
    c->size = size;
    c->nlinks = nlinks;
    if (o)
      o->repeated++;
    w->every_check = true;
    if (attempt(w, s, witness, c, k, arm64, o, e, &refused))
      return true;
  }
  if (refused)
    *e = (Error){505, w->f->name, "native code failed its independent check",
                 w->f->module};
  return false;
}
/* What a library exports, and the source that has the names. */
typedef struct {
  const Source *root;
  uint32_t list[FUNCS], count;
} Exports;
static bool finish(const Work *w, Code *c, Needs needs, const Target *target,
                   const Exports *x, Object *out, Object *image, Observer *o,
                   Error *e) {
  const IR *p = w->p;
  const System system = target->system;
  const bool arm64 = target->isa == ISA_AARCH64;
  Text t = {.start = c->start,
            .end = c->end,
            .nf = p->nf,
            .main_id = p->main_id,
            .system = system,
            .isa = target->isa,
            .mode = needs.mode,
            .p = p};
  begin(o, STAGE_OBJECT);
  if (x->root) {
    t.exported = x->list;
    t.nexported = x->count;
    t.source = x->root->text;
    t.source_bytes = x->root->bytes;
    for (uint32_t k = 0; k < x->count; k++) {
      c->start[p->nf + k] = c->size;
      if (!(arm64 ? arm64_export : x64_export)(c, p, x->list[k]))
        return false;
      c->end[p->nf + k] = c->size;
      while (c->size % ALIGN)
        c->text[c->size++] = arm64 ? 0 : FILL;
    }
    if (!(arm64 ? arm64_library_runtime(c, &t.entry, t.routine)
                : x64_library_runtime(c, system, &t.entry, t.routine)))
      return false;
  } else if (!(arm64 ? arm64_runtime(c, needs, p->main_id, &t.entry, t.routine)
                     : x64_runtime(c, needs, system, p->main_id, &t.entry,
                                   t.routine)))
    return false;
  if (arm64 && c->size >= ARM64_REACH) {
    c->full = true;
    return false;
  }
  t.text = c->text;
  t.size = c->size;
  t.links = c->links;
  t.nlinks = c->nlinks;
  const bool macos = system == OS_MACOS;
  if (!(macos ? write_macho : write_elf)(&t, &out->bytes, &out->size) ||
      (image && !write_image(&t, &image->bytes, &image->size)))
    return false;
  begin(o, STAGE_CHECK);
  if (!(macos ? witness_macho : witness_object)(&t, out->bytes, out->size) ||
      (image &&
       !witness_direct(out->bytes, out->size, image->bytes, image->size))) {
    e->code = 505;
    return false;
  }
  return true;
}
/* The two systems that x86-64 code is made for and the one for ARM64, each with
   its own object and its own runtime. Every part of a target has to be the one
   that is meant. */
static bool taken(const Target *t) {
  if (t && t->supported && t->isa == ISA_AARCH64)
    return t->abi == ABI_AAPCS64_DARWIN && t->system == OS_MACOS &&
           !t->features && t->object == OBJECT_MACHO64 &&
           t->runtime == RUNTIME_MACOS_PROCESS;
  if (!t || !t->supported || t->isa != ISA_X86_64 || t->abi != ABI_SYSV_AMD64 ||
      t->features != FEATURE_X86_64_BASELINE)
    return false;
  return t->system == OS_LINUX
             ? t->object == OBJECT_ELF64 && t->runtime == RUNTIME_LINUX_PROCESS
         : t->system == OS_MACOS ? t->object == OBJECT_MACHO64 &&
                                       t->runtime == RUNTIME_MACOS_PROCESS
                                 : false;
}
/* `root` is the source of the root module for a library, and NULL for a program
   that is a process. `image` is NULL if no executable is wanted. */
static bool emit(const Program *program, const Target *target, Mode mode,
                 const Source *root, Object *out, Object *image, Error *e,
                 Observer *o) {
  const IR *p = &program->ir;
  IR *made = NULL;
  *out = (Object){0};
  if (image)
    *image = (Object){0};
  *e = (Error){0};
  if (!taken(target)) {
    *e = (Error){503, {0, 0}, "native target is not supported", 0};
    return false;
  }
  if (image && target->system != OS_LINUX) {
    *e = (Error){503, {0, 0}, "native target needs a linker", 0};
    return false;
  }
  const bool arm64 = target->isa == ISA_AARCH64;
  /* Its runtime is an archive, so a program that has it needs a linker. */
  const bool with_netx = !image;
  if (!in_profile(program, with_netx, e))
    return false;
  Exports x = {.root = root};
  if (root && !exports_of(program, root, x.list, &x.count, e))
    return false;
  Layout layout;
  layout_all(p, &layout);
  if (!inline_calls(p, &made)) {
    *e = (Error){4, {0, 0}, "allocation failed", 0};
    return false;
  }
  Work w = {.p = made ? made : p,
            .layout = &layout,
            .stateful = root || allocates(p)};
  Code c = {0};
  void *space = workspace(&w);
  Selection *s = selection_open(&w, arm64);
  Witness *witness = witness_open(p, &layout);
  if (root && witness)
    witness_library(witness);
  if (arm64 && witness)
    witness_arm64(witness);
  const size_t starts = (size_t)p->nf + x.count;
  c.start = malloc(2 * starts * sizeof *c.start);
  /* Both parts of `c` exist from here on, though the first functions may add no
     links. */
  bool ok = space && s && witness && c.start && code_reserve(&c, 0, 1);
  if (ok)
    c.end = c.start + starts;
  for (unsigned k = 0; ok && k < p->nf; k++)
    ok = function(&w, s, witness, &c, k, arm64, o, e);
  bool legacy_net = false, netx = false;
  for (unsigned j = 0; j < p->count; j++) {
    legacy_net |= is_net(p->ins[j].op);
    netx |= is_netx(p->ins[j].op);
  }
  ok = ok && finish(&w, &c,
                    (Needs){.memory = w.stateful,
                            .streams = uses_streams(program),
                            .mode = mode,
                            .arguments = uses_effect(program, EFFECT_ARGUMENTS),
                            .files = uses_effect(program, EFFECT_READ_FILE) ||
                                     uses_effect(program, EFFECT_CREATE_FILE),
                            .network = legacy_net,
                            .linked = netx && target->system == OS_LINUX},
                    target, &x, out, image, o, e);
  begin(o, STAGES);
  if (!ok) {
    free_object(out);
    if (image)
      free_object(image);
    if (e->code == 505)
      *e = (Error){505, e->at, "native code failed its independent check",
                   e->at.end ? module_source(program, e->source) : 0};
    else if (c.full)
      *e = (Error){504, {0, 0}, "native code exceeds its size limit", 0};
    else
      *e = (Error){4, {0, 0}, "allocation failed", 0};
  }
  free(space);
  free(made);
  selection_close(s);
  witness_close(witness);
  free(c.text);
  free(c.links);
  free(c.start);
  return ok;
}
bool emit_observed_mode(const Program *program, const Target *target, Mode mode,
                        Object *out, Error *e, Observer *o) {
  return emit(program, target, mode, NULL, out, NULL, e, o);
}
bool emit_library(const Program *program, const Target *target,
                  const Source *root, Object *out, Error *e) {
  return emit(program, target, MODE_RESULT, root, out, NULL, e, NULL);
}
bool emit_program(const Program *program, const Target *target, Mode mode,
                  Object *object, Object *image, Error *e) {
  return emit(program, target, mode, NULL, object, image, e, NULL);
}
bool emit_observed(const Program *program, const Target *target, Object *out,
                   Error *e, Observer *o) {
  return emit_observed_mode(program, target, MODE_RESULT, out, e, o);
}
bool emit_native_mode(const Program *program, const Target *target, Mode mode,
                      Object *out, Error *e) {
  return emit_observed_mode(program, target, mode, out, e, NULL);
}
bool emit_native(const Program *program, const Target *target, Object *out,
                 Error *e) {
  return emit_observed(program, target, out, e, NULL);
}
bool matches_object(const Object *object, const unsigned char *image,
                    size_t size) {
  /* The first byte tells the two forms apart, and each reader looks again. */
  const bool macos = object->size && object->bytes[0] == 0xcf;
  return (macos ? witness_macho_image
                : witness_image)(object->bytes, object->size, image, size);
}
bool matches_library(const Object *object, const unsigned char *image,
                     size_t size, const char *install) {
  if (!object->size)
    return false;
  return (object->bytes[0] == 0xcf ? witness_macho_dylib : witness_elf_shared)(
      object->bytes, object->size, image, size, install);
}
void free_object(Object *object) {
  free(object->bytes);
  *object = (Object){0};
}
