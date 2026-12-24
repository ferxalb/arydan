/* The only gate to execution and emission. */
#include "ir/validator.h"
#include <stdlib.h>
#include <string.h>
/* The type table: contiguous members, earlier field types, unique member names
   and discriminants, and layouts within their limits. Recomputed here, so
   nothing is trusted from the frontend. graph.c checks the names of the types
   themselves. */
static bool types(const IR *p, Layout *layout) {
  unsigned fields = 0, variants = 0;
  for (unsigned k = 0; k < p->nt; k++) {
    const Type *t = &p->types[k];
    if (t->module >= module_count(p) ||
        !inside(t->name, module_bytes(p, t->module)) || !t->count)
      return false;
    if (t->kind == STRUCT) {
      if (t->backing || t->first != fields || t->count > MEMBERS ||
          fields + t->count > p->nfields)
        return false;
      for (unsigned a = fields; a < fields + t->count; a++)
        for (unsigned b = fields; b < a; b++)
          if (p->field_name[a] == p->field_name[b])
            return false;
      fields += t->count;
    } else if (t->kind == ENUM) {
      if (!is_integer(t->backing) || is_signed(t->backing) ||
          t->first != variants || t->count > VARIANTS ||
          variants + t->count > p->nvariants)
        return false;
      for (unsigned a = variants; a < variants + t->count; a++) {
        if (p->variant_value[a] > type_mask(t->backing))
          return false;
        for (unsigned b = variants; b < a; b++)
          if (p->variant_name[a] == p->variant_name[b] ||
              p->variant_value[a] == p->variant_value[b])
            return false;
      }
      variants += t->count;
    } else
      return false;
    if (layout_type(p, k, layout) != LAYOUT_OK)
      return false;
  }
  return fields == p->nfields && variants == p->nvariants;
}
/* Struct registers and slots together hold at most AGG_CELLS scalar members.
   Only a program that declares types has any, so this pass is separate from the
   walk every program pays for. It runs after that walk has checked each type.
 */
static bool members_fit(const IR *p, const Layout *layout) {
  uint64_t members = 0;
  for (unsigned s = 0; s < p->ns; s++)
    if (is_struct(p, p->slots[s]))
      members += layout->type[p->slots[s] - TYPE_FIRST].leaves;
  for (unsigned j = 0; j < p->count; j++)
    if (is_struct(p, p->ins[j].type))
      members += layout->type[p->ins[j].type - TYPE_FIRST].leaves;
  return members <= AGG_CELLS;
}
/* Everything about the program that does not depend on paths. */
static bool structure(const IR *p, Flow *o, Layout *layout) {
  if (!types(p, layout))
    return false;
  /* By function: instructions it expands to, and the most functions active
     while it runs. */
  uint32_t *cost = o->cost, *depth = o->depth;
  unsigned next = 0, block = 0, cell = 0, used = 0;
  uint64_t elements = 0;
  bool entered[REGIONS + 1] = {false};
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (f->module >= module_count(p))
      return false;
    unsigned bytes = module_bytes(p, f->module), operands = used;
    if (!inside(f->name, bytes) || !valid_result(p, f) || f->first != next ||
        f->end < next || f->end > p->count || f->end - next > OPS ||
        f->block != block || f->block_end <= block || f->block_end > p->nb ||
        f->block_end - block > BLOCKS || f->slot != cell || f->slot_end < cell ||
        f->slot_end > p->ns || f->slot_end - cell > SLOTS || f->arity > ARGS ||
        f->inferred & ~(((1u << f->arity) - 1) | 1u << ARGS) ||
        f->arity > p->blocks[block].end - next)
      return false;
    for (; cell < f->slot_end; cell++)
      if (!is_value(p, p->slots[cell]) || is_owner(p, layout, p->slots[cell]))
        return false;
    cost[k] = depth[k] = 1;
    for (; block < f->block_end; block++) {
      const Block *b = &p->blocks[block];
      if (!inside(b->at, bytes) || b->first != next || b->end < next ||
          b->end > f->end || !valid_block(p, layout, k, b, &used))
        return false;
      for (; next < b->end; next++) {
        const Inst *i = &p->ins[next];
        switch (i->op) {
        case CALL:
          cost[k] += cost[i->target];
          if (depth[i->target] >= depth[k])
            depth[k] = depth[i->target] + 1;
          if (depth[k] > CALL_DEPTH)
            return false;
          break;
        case ARRAY:
        case COPY: {
          /* A COPY operand is an earlier ARRAY or COPY. */
          uint64_t size = i->op == ARRAY ? i->value : o->extent[i->arg[0]];
          elements += size;
          if (elements > ARRAY_CELLS)
            return false;
          o->extent[next] = (uint32_t)size;
          break;
        }
        case PARAM:
          if (i->type != VIEW && i->type != LOAN)
            break;
          /* fallthrough */
        case SLICE:
        case BORROW:
          o->windows[k] = 1;
          break;
        case REGION_ENTER:
          if (entered[i->target])
            return false;
          entered[i->target] = true;
          break;
        default:
          break;
        }
        /* Both terms are at most WORK before the addition. */
        if (++cost[k] > WORK)
          return false;
      }
    }
    if (next != f->end || used - operands > OPERANDS)
      return false;
  }
  for (unsigned r = 1; r <= p->nr; r++)
    if (!entered[r])
      return false;
  return next == p->count && block == p->nb && cell == p->ns &&
         used == p->noperands && (!p->nt || members_fit(p, layout));
}
/* The header bounds every later loop and every workspace, and keeps each count
   inside the room that its table has. */
static bool header(const IR *p) {
  if (p->bytes > BYTES || p->nm > MODULES || p->nf > PROGRAM_FUNCS ||
      p->nf > p->cap.f || p->main_id >= p->nf || p->count > PROGRAM_OPS ||
      p->count > p->cap.ins || p->nb > PROGRAM_BLOCKS || p->nb > p->cap.blocks ||
      p->ns > PROGRAM_SLOTS || p->ns > p->cap.slots || p->nr > REGIONS ||
      p->noperands > PROGRAM_OPERANDS || p->noperands > p->cap.operands ||
      p->nt > TYPES || p->nfields > FIELDS || p->nvariants > VARIANTS)
    return false;
  /* An atom takes at least a byte of source. */
  uint64_t bytes = 0;
  for (unsigned m = 0; m < module_count(p); m++)
    bytes += module_bytes(p, m);
  return p->terms && p->terms <= bytes && p->terms <= (uint64_t)p->nf * TERMS &&
         !p->f[p->main_id].arity && p->f[p->main_id].returns == U64 &&
         valid_modules(p);
}
static Verdict check(const IR *p, Flow *o) {
  Layout layout;
  if (!structure(p, o, &layout))
    return IR_INVALID;
  o->layout = &layout;
  for (unsigned k = 0; k < p->nt; k++)
    o->structs |= p->types[k].kind == STRUCT && layout.type[k].buffers;
  /* The facts of the widest function times its blocks, in one allocation. */
  size_t words = 1;
  for (unsigned k = 0; k < p->nf; k++) {
    o->f = &p->f[k];
    set_widths(o);
    size_t need = (size_t)(o->f->block_end - o->f->block) *
                  (o->facts + o->stale);
    if (need > words)
      words = need;
  }
  uint64_t *scratch = malloc(words * sizeof *scratch);
  if (!scratch)
    return IR_NO_MEMORY;
  Verdict verdict = valid_identities(p);
  for (unsigned k = 0; k < p->nf && verdict == IR_VALID; k++) {
    o->f = &p->f[k];
    set_widths(o);
    trace_origins(o);
    if ((o->loans && !valid_separation(o)) || !valid_paths(o, scratch))
      verdict = IR_INVALID;
  }
  free(scratch);
  return verdict;
}
Verdict check_ir(const IR *p) {
  if (!header(p))
    return IR_INVALID;
  size_t ops = p->count, blocks = p->nb, functions = p->nf;
  Flow o = {.p = p};
  uint32_t *space =
      calloc(1, (5 * ops + 3 * blocks + 2 * functions) * sizeof *space + blocks +
                    functions + 1);
  if (!space)
    return IR_NO_MEMORY;
  o.root = space;
  o.view_head = o.root + ops;
  o.view_next = o.view_head + ops;
  o.region_next = o.view_next + ops;
  o.extent = o.region_next + ops;
  o.open = o.extent + ops;
  o.order = o.open + blocks;
  o.stack = o.order + blocks;
  o.cost = o.stack + blocks;
  o.depth = o.cost + functions;
  o.mark = (unsigned char *)(o.depth + functions);
  o.windows = o.mark + blocks;
  Verdict verdict = check(p, &o);
  free(space);
  return verdict;
}
bool validate(const IR *p) { return check_ir(p) == IR_VALID; }
