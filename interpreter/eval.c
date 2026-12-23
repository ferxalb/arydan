#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
typedef struct {
  uint64_t *cells;
  uint64_t n;
} Ref;
typedef struct {
  const IR *p;
  Error *e;
  Run *run;
  uint64_t fuel, live;
  /* One zeroed frame sized to the program, laid out after this struct. */
  uint64_t *v, *s, *array;
  Ref *r;
  uint16_t *offset; /* first element of each fixed array */
  Ref *held;        /* live allocations; only a program with a region has any */
  uint64_t empty[1]; /* storage for every zero-length buffer */
  unsigned top, mark[REGIONS + 1];
} Machine;
static bool stop(Machine *m, unsigned code, Span at, const char *message) {
  *m->e = (Error){code, at, message};
  return false;
}
static bool exhausted(Machine *m, Span at) {
  return stop(m, 3, at, "interpreter fuel budget exhausted");
}
static bool spend(Machine *m, uint64_t units, Span at) {
  if (m->fuel < units)
    return exhausted(m, at);
  m->fuel -= units;
  return true;
}
static void unwind(Machine *m, unsigned mark) {
  while (m->top > mark) {
    m->top--;
    m->live -= m->held[m->top].n;
    if (m->held[m->top].n) {
      free(m->held[m->top].cells);
      m->run->releases++;
    }
  }
}
/* The logical budget is part of the program's meaning and is checked first. A
   host that cannot supply the memory reports a different code. */
static bool allocate(Machine *m, uint64_t n, Span at, Ref *out) {
  if (n > HEAP_CELLS - m->live || m->top == ALLOCS)
    return stop(m, 405, at, "region memory budget exhausted");
  if (!spend(m, n, at))
    return false;
  uint64_t *cells = m->empty;
  if (n) {
    if (++m->run->allocations == m->run->fail_at ||
        n > SIZE_MAX / sizeof *cells)
      cells = NULL;
    else
      cells = calloc((size_t)n, sizeof *cells);
    if (!cells) {
      m->run->allocations--;
      return stop(m, 406, at, "host allocation failed");
    }
  }
  m->held[m->top] = (Ref){cells, n};
  m->top++;
  m->live += n;
  *out = (Ref){cells, n};
  return true;
}
/* Region and storage-creating instructions, which are not on the hot path. */
static bool storage(Machine *m, const Inst *i, unsigned j) {
  switch (i->op) {
  case REGION_ENTER:
    m->mark[i->target] = m->top;
    return true;
  case REGION_EXIT:
    unwind(m, m->mark[i->target]);
    return true;
  case ALLOC:
    return allocate(m, m->v[i->arg[0]], i->at, &m->r[j]);
  case ARRAY:
  case COPY: {
    uint64_t n = i->op == ARRAY ? i->value : m->r[i->arg[0]].n;
    if (!spend(m, n, i->at))
      return false;
    uint64_t *cells = m->array + m->offset[j];
    if (i->op == ARRAY)
      memset(cells, 0, (size_t)n * sizeof *cells);
    else
      memcpy(cells, m->r[i->arg[0]].cells, (size_t)n * sizeof *cells);
    m->r[j] = (Ref){cells, n};
    return true;
  }
  case SLICE:
  case BORROW: {
    Ref a = m->r[i->arg[0]];
    uint64_t low = m->v[i->arg[1]], high = m->v[i->arg[2]];
    if (low > high || high > a.n)
      return stop(m, 404, i->at, "slice range out of bounds");
    m->r[j] = (Ref){a.cells + low, high - low};
    return true;
  }
  default:
    return stop(m, 301, i->at, "invalid instruction");
  }
}
/* Calls target earlier functions, so a function never re-enters: each owns a
   disjoint register and slot interval and at most FUNCS - 1 calls are pending.
   Fuel stays in a local, which no store to the frame can alias, and is written
   back around everything else that spends. */
static bool call(Machine *m, unsigned k, uint64_t *result) {
  const IR *p = m->p;
  uint64_t *v = m->v, *s = m->s, fuel = m->fuel;
  Ref *r = m->r;
  struct {
    unsigned block, call; /* where the caller resumes, and its CALL */
  } pending[FUNCS];
  unsigned depth = 0, next = p->f[k].block;
  /* PARAMs lead the entry block, hold their values already and cost nothing. */
  unsigned j = p->blocks[next].first + p->f[k].arity;
  for (;;) {
    const Block *b = &p->blocks[next];
    for (; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (!fuel)
        return exhausted(m, i->at);
      fuel--;
      uint64_t x, y;
      switch (i->op) {
      case CONSTANT:
        v[j] = i->value;
        break;
      case ADD:
        x = v[i->arg[0]];
        y = v[i->arg[1]];
        if (x > UINT64_MAX - y)
          return stop(m, 401, i->at, "u64 addition overflow");
        v[j] = x + y;
        break;
      case SUB:
        x = v[i->arg[0]];
        y = v[i->arg[1]];
        if (x < y)
          return stop(m, 401, i->at, "u64 subtraction underflow");
        v[j] = x - y;
        break;
      case MUL:
        x = v[i->arg[0]];
        y = v[i->arg[1]];
        /* Two factors below 2^32 cannot overflow, so most skip the division. */
        if ((x | y) >> 32 && y && x > UINT64_MAX / y)
          return stop(m, 401, i->at, "u64 multiplication overflow");
        v[j] = x * y;
        break;
      case DIV:
        y = v[i->arg[1]];
        if (!y)
          return stop(m, 402, i->at, "u64 division by zero");
        v[j] = v[i->arg[0]] / y;
        break;
      case REM:
        y = v[i->arg[1]];
        if (!y)
          return stop(m, 402, i->at, "u64 remainder by zero");
        v[j] = v[i->arg[0]] % y;
        break;
      case EQ:
        v[j] = v[i->arg[0]] == v[i->arg[1]];
        break;
      case NE:
        v[j] = v[i->arg[0]] != v[i->arg[1]];
        break;
      case LT:
        v[j] = v[i->arg[0]] < v[i->arg[1]];
        break;
      case LE:
        v[j] = v[i->arg[0]] <= v[i->arg[1]];
        break;
      case GT:
        v[j] = v[i->arg[0]] > v[i->arg[1]];
        break;
      case GE:
        v[j] = v[i->arg[0]] >= v[i->arg[1]];
        break;
      case NOT:
        v[j] = !v[i->arg[0]];
        break;
      case LOAD:
        v[j] = s[i->target];
        break;
      case STORE:
        s[i->target] = v[i->arg[0]];
        break;
      case LEN:
        v[j] = r[i->arg[0]].n;
        break;
      case INDEX:
        x = v[i->arg[1]];
        if (x >= r[i->arg[0]].n)
          return stop(m, 403, i->at, "index out of bounds");
        v[j] = r[i->arg[0]].cells[x];
        break;
      case SET:
        x = v[i->arg[1]];
        if (x >= r[i->arg[0]].n)
          return stop(m, 403, i->at, "index out of bounds");
        r[i->arg[0]].cells[x] = v[i->arg[2]];
        break;
      case CALL: {
        const Function *g = &p->f[i->target];
        for (unsigned a = 0; a < i->n; a++)
          if (p->ins[g->first + a].type > BOOL)
            r[g->first + a] = r[i->arg[a]];
          else
            v[g->first + a] = v[i->arg[a]];
        pending[depth].block = next;
        pending[depth].call = j;
        depth++;
        next = g->block;
        j = p->blocks[next].first + g->arity;
        goto resume;
      }
      default:
        m->fuel = fuel;
        if (!storage(m, i, j))
          return false;
        fuel = m->fuel;
      }
    }
    if (!fuel)
      return exhausted(m, b->at);
    fuel--;
    switch (b->term) {
    case JUMP:
      next = b->to;
      j = p->blocks[next].first;
      break;
    case BRANCH:
      next = v[b->value] ? b->to : b->other;
      j = p->blocks[next].first;
      break;
    case RETURN:
      if (!depth) {
        m->fuel = fuel;
        *result = v[b->value];
        return true;
      }
      depth--;
      j = pending[depth].call;
      v[j] = v[b->value];
      next = pending[depth].block;
      j++;
      break;
    default:
      return stop(m, 301, b->at, "invalid terminator");
    }
  resume:;
  }
}
bool evaluate_run(const Program *program, Run *run, uint64_t *result,
                  Error *e) {
  const IR *p = &program->ir;
  /* Validation bounds the sum of all array extents. */
  unsigned used = 0;
  uint16_t extent[OPS], offset[OPS];
  for (unsigned j = 0; j < p->count; j++) {
    const Inst *i = &p->ins[j];
    offset[j] = (uint16_t)used;
    if (i->op != ARRAY && i->op != COPY)
      continue;
    extent[j] = i->op == ARRAY ? (uint16_t)i->value : extent[i->arg[0]];
    used += extent[j];
  }
  /* One allocation: the machine, its zeroed registers, slots and arrays, then
     parts that are written before they are read. Counts are validated, so none
     of these sizes can overflow. */
  size_t ops = p->count, cells = ops + p->ns + used,
         zeroed = ops * sizeof(Ref) + cells * sizeof(uint64_t),
         held = p->nr ? ALLOCS * sizeof(Ref) : 0;
  Machine *m = malloc(sizeof *m + zeroed + held + ops * sizeof(uint16_t));
  if (!m) {
    *e = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  *m = (Machine){.p = p, .e = e, .run = run, .fuel = run->fuel};
  m->r = (Ref *)(void *)(m + 1);
  memset(m->r, 0, zeroed);
  m->v = (uint64_t *)(void *)(m->r + ops);
  m->s = m->v + ops;
  m->array = m->s + p->ns;
  m->held = (Ref *)(void *)(m->array + used);
  m->offset = (uint16_t *)(void *)((unsigned char *)m->held + held);
  memcpy(m->offset, offset, ops * sizeof *offset);
  bool ok = call(m, p->main_id, result);
  unwind(m, 0);
  free(m);
  return ok;
}
bool evaluate_fuel(const Program *program, uint64_t fuel, uint64_t *result,
                   Error *e) {
  Run run = {.fuel = fuel};
  return evaluate_run(program, &run, result, e);
}
bool evaluate(const Program *p, uint64_t *result, Error *e) {
  return evaluate_fuel(p, FUEL, result, e);
}
