#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
static bool inside(Span s, unsigned n) { return s.start < s.end && s.end <= n; }
static bool reference(unsigned t) { return t == OWN || t == VIEW; }
static bool local(const Function *f, unsigned r) {
  return r >= f->first && r < f->end;
}
/* A register of this function holding a value of this type. */
static bool reg(const IR *p, const Function *f, unsigned r, unsigned type) {
  return local(f, r) && p->ins[r].type == type;
}
/* Storage operands must also come earlier, so their origin and element type are
   known when a later instruction is classified. */
static bool storage(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && reference(p->ins[r].type);
}
static bool owned(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && p->ins[r].type == OWN;
}
static bool slot(const Function *f, unsigned s) {
  return s >= f->slot && s < f->slot_end;
}
static bool region(const IR *p, unsigned id) { return id && id <= p->nr; }
static bool memory(const IR *p, const Function *f, unsigned at, const Inst *i) {
  switch (i->op) {
  case REGION_ENTER:
  case REGION_EXIT:
    return !i->n && !i->type && !i->elem && region(p, i->target);
  case ALLOC:
    return i->n == 1 && i->type == OWN && is_primitive(i->elem) &&
           region(p, i->target) && reg(p, f, i->arg[0], U64);
  case ARRAY:
    return !i->n && i->type == OWN && is_primitive(i->elem) &&
           i->value <= ARRAY_CELLS;
  case COPY:
    return i->n == 1 && i->type == OWN && owned(p, f, i->arg[0], at) &&
           (p->ins[i->arg[0]].op == ARRAY || p->ins[i->arg[0]].op == COPY) &&
           p->ins[i->arg[0]].elem == i->elem;
  case LEN:
    return i->n == 1 && i->type == U64 && !i->elem &&
           storage(p, f, i->arg[0], at);
  case INDEX:
    return i->n == 2 && !i->elem && storage(p, f, i->arg[0], at) &&
           i->type == p->ins[i->arg[0]].elem && reg(p, f, i->arg[1], U64);
  case SET:
    return i->n == 3 && !i->type && owned(p, f, i->arg[0], at) &&
           i->elem == p->ins[i->arg[0]].elem && reg(p, f, i->arg[1], U64) &&
           reg(p, f, i->arg[2], i->elem);
  case SLICE:
    return i->n == 3 && i->type == VIEW && storage(p, f, i->arg[0], at) &&
           i->elem == p->ins[i->arg[0]].elem && reg(p, f, i->arg[1], U64) &&
           reg(p, f, i->arg[2], U64);
  default:
    return false;
  }
}
/* Whether a constant is a value of its type. */
static bool constant(const IR *p, unsigned type, uint64_t value) {
  if (is_primitive(type))
    return canonical(type, value);
  const Type *d = declared(p, type);
  if (!d || d->kind != ENUM)
    return false;
  for (unsigned j = 0; j < d->count; j++)
    if (p->variant_value[d->first + j] == value)
      return true;
  return false;
}
static bool conversion(const IR *p, unsigned from, unsigned to) {
  if (is_integer(from))
    return is_integer(to) ||
           (is_enum(p, to) && p->types[to - TYPE_FIRST].backing == from);
  return is_enum(p, from) && p->types[from - TYPE_FIRST].backing == to;
}
/* Struct construction, member reads and member replacement. `used` counts the
   operand pool, which MAKE instructions consume in order. */
static bool aggregate(const IR *p, const Function *f, const Inst *i,
                      unsigned *used) {
  if (i->elem)
    return false;
  unsigned type = i->type;
  if (i->op != MAKE) {
    if (!i->n || !local(f, i->arg[0]))
      return false;
    if (i->op == FIELD)
      type = p->ins[i->arg[0]].type;
  }
  if (!is_struct(p, type))
    return false;
  const Type *d = &p->types[type - TYPE_FIRST];
  if (i->op == MAKE) {
    if (i->n != d->count || i->arg[0] != *used || *used + i->n > p->noperands)
      return false;
    for (unsigned j = 0; j < i->n; j++)
      if (!reg(p, f, p->operands[*used + j], p->field_type[d->first + j]))
        return false;
    *used += i->n;
    return true;
  }
  if (i->target >= d->count)
    return false;
  unsigned field = p->field_type[d->first + i->target];
  if (i->op == FIELD)
    return i->n == 1 && i->type == field;
  return i->n == 2 && reg(p, f, i->arg[0], type) && reg(p, f, i->arg[1], field);
}
static bool instruction(const IR *p, const Function *f, unsigned k, unsigned at,
                        const Inst *i, unsigned *used) {
  unsigned in = i->type, out = i->type, count = 2;
  switch (i->op) {
  case PARAM:
    return !i->n && (i->type == VIEW ? is_primitive(i->elem)
                                     : !i->elem && is_value(p, i->type));
  case CONSTANT:
    return !i->n && !i->elem &&
           (i->type == U64 || constant(p, i->type, i->value));
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
    if (i->at.end - i->at.start != 1)
      return false;
    /* fallthrough */
  case WADD:
  case WSUB:
  case WMUL:
  case BAND:
  case BOR:
  case BXOR:
    if (i->elem || !is_integer(i->type))
      return false;
    break;
  case SHL:
  case SHR:
    return i->n == 2 && !i->elem && is_integer(i->type) &&
           i->at.end - i->at.start == 2 && reg(p, f, i->arg[0], i->type) &&
           reg(p, f, i->arg[1], U64);
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    if (!(is_integer(i->elem) ||
          ((i->op == EQ || i->op == NE) && is_enum(p, i->elem))))
      return false;
    in = i->elem;
    out = BOOL;
    break;
  case NOT:
    if (i->elem)
      return false;
    in = out = BOOL;
    count = 1;
    break;
  case BNOT:
  case NEG:
    if (i->elem || !(i->op == NEG ? is_signed(i->type) : is_integer(i->type)) ||
        (i->op == NEG && i->at.end - i->at.start != 1))
      return false;
    count = 1;
    break;
  case CAST:
    return i->n == 1 && conversion(p, i->elem, i->type) &&
           reg(p, f, i->arg[0], i->elem);
  case SIZE_OF:
  case ALIGN_OF:
    return !i->n && !i->elem && i->type == U64 && is_value(p, i->target);
  case MAKE:
  case FIELD:
  case INSERT:
    return aggregate(p, f, i, used);
  case LOAD:
    return !i->n && !i->elem && slot(f, i->target) &&
           i->type == p->slots[i->target];
  case STORE:
    return i->n == 1 && !i->type && slot(f, i->target) &&
           i->elem == p->slots[i->target] &&
           reg(p, f, i->arg[0], p->slots[i->target]);
  case CALL: {
    if (i->target >= k || i->elem)
      return false;
    const Function *g = &p->f[i->target];
    if (i->n != g->arity || i->type != g->returns)
      return false;
    for (unsigned j = 0; j < i->n; j++) {
      const Inst *param = &p->ins[g->first + j];
      if (!reg(p, f, i->arg[j], param->type) ||
          (param->type == VIEW && p->ins[i->arg[j]].elem != param->elem))
        return false;
    }
    return true;
  }
  default:
    return memory(p, f, at, i);
  }
  if (i->n != count || i->type != out)
    return false;
  for (unsigned j = 0; j < count; j++)
    if (!reg(p, f, i->arg[j], in))
      return false;
  return true;
}
static bool target(const Function *f, unsigned b) {
  return b > f->block && b < f->block_end;
}
static bool terminator(const IR *p, const Function *f, const Block *b) {
  switch (b->term) {
  case JUMP:
    return target(f, b->to);
  case BRANCH:
    return reg(p, f, b->value, BOOL) && target(f, b->to) && target(f, b->other);
  case RETURN:
    return reg(p, f, b->value, f->returns);
  default:
    return false;
  }
}
static bool has(const uint64_t *set, unsigned bit) {
  return (set[bit / 64] >> (bit % 64)) & 1;
}
static void add(uint64_t *set, unsigned bit) {
  set[bit / 64] |= UINT64_C(1) << (bit % 64);
}
static void drop(uint64_t *set, unsigned bit) {
  set[bit / 64] &= ~(UINT64_C(1) << (bit % 64));
}
enum { NONE = UINT16_MAX };
/* Validator workspace. The per-register arrays have one entry per instruction
   of the program and the per-block arrays one per block.

   A function's dataflow state is `facts` words (one bit per register, then one
   per slot, both counted from the function's first: defined and live on every
   path) followed by `stale` words (one bit per register: a view that may have
   seen a write since it was made). */
typedef struct {
  const IR *p;
  const Function *f;
  uint16_t *root;      /* the owner, or the parameter, a register reads */
  uint16_t *view_head; /* by owner: its views, linked by view_next */
  uint16_t *view_next;
  uint16_t *region_next; /* the storage a region releases */
  uint16_t *extent;      /* elements of an ARRAY or COPY */
  uint16_t *open;        /* by block: the innermost region on entry */
  uint16_t *order;       /* blocks in reverse postorder */
  uint16_t *stack;       /* depth-first search */
  unsigned char *mark;   /* by block: visited, then pending or reached */
  uint16_t region_head[REGIONS + 1];
  uint16_t parent[REGIONS + 1];
  unsigned slots; /* bit of the function's first slot */
  unsigned facts, stale;
} Flow;
/* Where each storage register comes from, fixed by the instruction order. */
static void origins(Flow *o) {
  const IR *p = o->p;
  const Function *f = o->f;
  bool views = false;
  for (unsigned r = 0; r <= REGIONS; r++)
    o->region_head[r] = NONE;
  for (unsigned j = f->first; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    o->view_head[j] = NONE;
    if (!reference(i->type))
      continue;
    unsigned root = i->op == SLICE ? o->root[i->arg[0]] : j;
    o->root[j] = (uint16_t)root;
    if (i->type == VIEW) {
      views = true;
      o->view_next[j] = o->view_head[root];
      o->view_head[root] = (uint16_t)j;
    }
    /* A root comes first, so its own home is already decided. */
    const Inst *from = &p->ins[root];
    if (from->op == ALLOC && region(p, from->target)) {
      o->region_next[j] = o->region_head[from->target];
      o->region_head[from->target] = (uint16_t)j;
    }
  }
  unsigned registers = f->end - f->first;
  o->slots = registers;
  o->facts = (registers + (f->slot_end - f->slot) + 63) / 64;
  o->stale = views ? (registers + 63) / 64 : 0;
}
/* A write to an owner makes every other view of it unusable until remade. */
static void written(const Flow *o, uint64_t *stale, unsigned owner) {
  for (unsigned r = o->view_head[owner]; r != NONE; r = o->view_next[r])
    add(stale, r - o->f->first);
}
/* Applies one instruction to the facts and the innermost open region. */
static inline bool step(Flow *o, uint64_t *set, uint16_t *open, unsigned j) {
  const Inst *i = &o->p->ins[j];
  unsigned first = o->f->first;
  switch (i->op) {
  case STORE:
    add(set, o->slots + (i->target - o->f->slot));
    return true;
  case REGION_ENTER:
    o->parent[i->target] = *open;
    *open = i->target;
    return true;
  case REGION_EXIT:
    if (*open != i->target)
      return false;
    *open = o->parent[i->target];
    for (unsigned r = o->region_head[i->target]; r != NONE;
         r = o->region_next[r])
      drop(set, r - first);
    return true;
  case ALLOC:
    if (*open != i->target)
      return false;
    written(o, set + o->facts, j);
    break;
  case ARRAY:
  case COPY:
    written(o, set + o->facts, j);
    break;
  case SET:
    written(o, set + o->facts, i->arg[0]);
    break;
  case SLICE:
    drop(set + o->facts, j - first);
    break;
  default:
    break;
  }
  add(set, j - first);
  return true;
}
static unsigned successors(const Function *f, const Block *b,
                           unsigned next[2]) {
  unsigned edges = b->term == BRANCH ? 2 : b->term == JUMP ? 1 : 0;
  next[0] = edges ? b->to - f->block : 0;
  next[1] = edges == 2 ? b->other - f->block : 0;
  return edges;
}
/* Orders the blocks in reverse postorder, so that forward edges are followed in
   one sweep. False unless every block is reachable from the entry. The stack
   holds each block at most once. */
static bool order(Flow *o) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block, top = 0, left = n;
  memset(o->mark, 0, n);
  o->mark[0] = 1;
  o->stack[top++] = 0;
  while (top) {
    unsigned x = o->stack[top - 1], next[2];
    unsigned edges = successors(f, &p->blocks[f->block + x], next), e = 0;
    while (e < edges && o->mark[next[e]])
      e++;
    if (e < edges) {
      o->mark[next[e]] = 1;
      o->stack[top++] = (uint16_t)next[e];
    } else {
      o->order[--left] = (uint16_t)x;
      top--;
    }
  }
  return !left;
}
/* Meet the facts leaving a predecessor into a block's entry facts. */
static bool meet(const Flow *o, uint64_t *in, const uint64_t *out) {
  uint64_t changed = 0;
  for (unsigned w = 0; w < o->facts; w++) {
    uint64_t next = in[w] & out[w];
    changed |= next ^ in[w];
    in[w] = next;
  }
  for (unsigned w = o->facts; w < o->facts + o->stale; w++) {
    uint64_t next = in[w] | out[w];
    changed |= next ^ in[w];
    in[w] = next;
  }
  return changed;
}
static bool usable(const Flow *o, const uint64_t *live, unsigned r) {
  unsigned bit = r - o->f->first;
  return has(live, bit) &&
         (o->p->ins[r].type != VIEW || !has(live + o->facts, bit));
}
enum { PENDING = 1, REACHED = 2 };
/* Every block is reachable, every use follows a definition on all paths into
   storage that is still live, and each block has one region state. Structure
   and target ranges must already be checked. The facts form a gen and kill
   problem with one greatest fixed point; only blocks whose entry facts changed
   are visited again. */
static bool flow(Flow *o, uint64_t *scratch) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block, width = o->facts + o->stale;
  if (!order(o))
    return false;
  memset(o->mark, 0, n);
  o->mark[0] = PENDING | REACHED;
  o->open[0] = 0;
  memset(scratch, 0, width * sizeof *scratch);
  uint64_t out[FLOW];
  for (bool again = true; again;) {
    again = false;
    for (unsigned k = 0; k < n; k++) {
      unsigned x = o->order[k];
      if (!(o->mark[x] & PENDING))
        continue;
      o->mark[x] = REACHED;
      const Block *b = &p->blocks[f->block + x];
      uint16_t state = o->open[x];
      memcpy(out, scratch + (size_t)x * width, width * sizeof *out);
      for (unsigned j = b->first; j < b->end; j++)
        if (!step(o, out, &state, j))
          return false;
      if (b->term == RETURN && state)
        return false;
      unsigned next[2], edges = successors(f, b, next);
      for (unsigned e = 0; e < edges; e++) {
        unsigned y = next[e];
        uint64_t *in = scratch + (size_t)y * width;
        if (!(o->mark[y] & REACHED)) {
          o->open[y] = state;
          memcpy(in, out, width * sizeof *in);
        } else if (o->open[y] != state)
          return false;
        else if (!meet(o, in, out))
          continue;
        o->mark[y] = PENDING | REACHED;
        again = true;
      }
    }
  }
  for (unsigned x = 0; x < n; x++) {
    const Block *b = &p->blocks[f->block + x];
    uint64_t *live = scratch + (size_t)x * width;
    uint16_t state = o->open[x];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == LOAD) {
        if (!has(live, o->slots + (i->target - f->slot)))
          return false;
      } else if (i->op != MAKE) {
        /* n is zero wherever the union holds a value instead. */
        for (unsigned a = 0; a < i->n; a++)
          if (!usable(o, live, i->arg[a]))
            return false;
      } else {
        /* A MAKE names its operands in the pool. */
        for (unsigned a = 0; a < i->n; a++)
          if (!usable(o, live, p->operands[i->arg[0] + a]))
            return false;
      }
      if (!step(o, live, &state, j))
        return false;
    }
    if (b->term != JUMP && !has(live, b->value - f->first))
      return false;
  }
  return true;
}
/* The type table: contiguous members, earlier field types, unique names and
   discriminants, and layouts within their limits. Recomputed here, so nothing
   is trusted from the frontend. */
static bool types(const IR *p, Layout *layout) {
  unsigned fields = 0, variants = 0;
  for (unsigned k = 0; k < p->nt; k++) {
    const Type *t = &p->types[k];
    if (!inside(t->name, p->bytes))
      return false;
    for (unsigned j = 0; j < k; j++)
      if (p->types[j].symbol == t->symbol)
        return false;
    if (resolve(p, t->symbol) >= 0 || !t->count)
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
static bool structure(const IR *p, Flow *o) {
  Layout layout;
  if (!types(p, &layout))
    return false;
  unsigned cost[FUNCS], next = 0, block = 0, cell = 0, used = 0;
  uint64_t elements = 0;
  bool entered[REGIONS + 1] = {false};
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!inside(f->name, p->bytes) || resolve(p, f->symbol) != (int)k ||
        !is_value(p, f->returns) || f->first != next || f->end < next ||
        f->end > p->count || f->block != block || f->block_end <= block ||
        f->block_end > p->nb || f->slot != cell || f->slot_end < cell ||
        f->slot_end > p->ns || f->arity > ARGS ||
        f->arity > p->blocks[block].end - next)
      return false;
    for (; cell < f->slot_end; cell++)
      if (!is_value(p, p->slots[cell]))
        return false;
    cost[k] = 1;
    for (; block < f->block_end; block++) {
      const Block *b = &p->blocks[block];
      if (!inside(b->at, p->bytes) || b->first != next || b->end < next ||
          b->end > f->end)
        return false;
      for (; next < b->end; next++) {
        const Inst *i = &p->ins[next];
        if ((i->n > ARGS && (i->op != MAKE || i->n > MEMBERS)) ||
            !inside(i->at, p->bytes) ||
            (i->op == PARAM) != (next - f->first < f->arity) ||
            !instruction(p, f, k, next, i, &used))
          return false;
        if (i->op == CALL)
          cost[k] += cost[i->target];
        if (i->op == ARRAY || i->op == COPY) {
          /* A COPY operand is an earlier ARRAY or COPY. */
          uint64_t size = i->op == ARRAY ? i->value : o->extent[i->arg[0]];
          elements += size;
          if (elements > ARRAY_CELLS)
            return false;
          o->extent[next] = (uint16_t)size;
        }
        if (i->op == REGION_ENTER) {
          if (entered[i->target])
            return false;
          entered[i->target] = true;
        }
        if (++cost[k] > WORK)
          return false;
      }
      if (!terminator(p, f, b))
        return false;
    }
    if (next != f->end)
      return false;
  }
  for (unsigned r = 1; r <= p->nr; r++)
    if (!entered[r])
      return false;
  return next == p->count && block == p->nb && cell == p->ns &&
         used == p->noperands && (!p->nt || members_fit(p, &layout));
}
/* The header bounds every later loop and both workspace sizes. */
static bool header(const IR *p) {
  return p->bytes <= BYTES && p->nf <= FUNCS && p->main_id < p->nf &&
         p->count <= OPS && p->nb <= BLOCKS && p->ns <= SLOTS &&
         p->nr <= REGIONS && p->terms && p->terms <= TERMS && p->nt <= TYPES &&
         p->nfields <= FIELDS && p->nvariants <= VARIANTS &&
         p->noperands <= OPERANDS && !p->f[p->main_id].arity &&
         p->f[p->main_id].returns == U64;
}
static Verdict check(const IR *p, Flow *o) {
  if (!structure(p, o))
    return IR_INVALID;
  /* The facts of the widest function times its blocks, in one allocation. */
  size_t words = 1;
  for (unsigned k = 0; k < p->nf; k++) {
    o->f = &p->f[k];
    origins(o);
    size_t need =
        (size_t)(o->f->block_end - o->f->block) * (o->facts + o->stale);
    if (need > words)
      words = need;
  }
  uint64_t *scratch = malloc(words * sizeof *scratch);
  if (!scratch)
    return IR_NO_MEMORY;
  Verdict verdict = IR_VALID;
  for (unsigned k = 0; k < p->nf && verdict == IR_VALID; k++) {
    o->f = &p->f[k];
    origins(o);
    if (!flow(o, scratch))
      verdict = IR_INVALID;
  }
  free(scratch);
  return verdict;
}
Verdict check_ir(const IR *p) {
  if (!header(p))
    return IR_INVALID;
  size_t ops = p->count, blocks = p->nb;
  Flow o = {.p = p};
  uint16_t *space =
      calloc(1, (5 * ops + 3 * blocks) * sizeof *space + blocks + 1);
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
  o.mark = (unsigned char *)(o.stack + blocks);
  Verdict verdict = check(p, &o);
  free(space);
  return verdict;
}
bool validate(const IR *p) { return check_ir(p) == IR_VALID; }
