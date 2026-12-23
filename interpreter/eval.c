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
  uint64_t v[OPS], s[SLOTS];
  Ref r[OPS];
  uint64_t array[ARRAY_CELLS];
  uint16_t offset[OPS]; /* first element of each fixed array */
  uint64_t empty[1];    /* storage for every zero-length buffer */
  struct {
    uint64_t *cells;
    uint64_t n;
  } held[ALLOCS];
  unsigned top, mark[REGIONS + 1];
} Machine;
static bool stop(Machine *m, unsigned code, Span at, const char *message) {
  *m->e = (Error){code, at, message};
  return false;
}
static bool spend(Machine *m, uint64_t units, Span at) {
  if (m->fuel < units)
    return stop(m, 3, at, "interpreter fuel budget exhausted");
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
  m->held[m->top].cells = cells;
  m->held[m->top].n = n;
  m->top++;
  m->live += n;
  *out = (Ref){cells, n};
  return true;
}
static bool memory(Machine *m, const Inst *i, unsigned j) {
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
  case LEN:
    m->v[j] = m->r[i->arg[0]].n;
    return true;
  case INDEX:
  case SET: {
    Ref a = m->r[i->arg[0]];
    uint64_t x = m->v[i->arg[1]];
    if (x >= a.n)
      return stop(m, 403, i->at, "index out of bounds");
    if (i->op == INDEX)
      m->v[j] = a.cells[x];
    else
      a.cells[x] = m->v[i->arg[2]];
    return true;
  }
  case SLICE: {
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
/* Calls form a DAG, so a function never re-enters and each owns a disjoint
   register and slot interval. */
static bool call(Machine *m, unsigned k, uint64_t *result) {
  const IR *p = m->p;
  uint64_t *v = m->v;
  unsigned next = p->f[k].block;
  for (;;) {
    const Block *b = &p->blocks[next];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == PARAM)
        continue;
      if (!spend(m, 1, i->at))
        return false;
      uint64_t x = 0, y = 0;
      if (i->op >= ADD && i->op <= GE) {
        x = v[i->arg[0]];
        y = v[i->arg[1]];
      }
      switch (i->op) {
      case CONSTANT:
        v[j] = i->value;
        break;
      case ADD:
        if (x > UINT64_MAX - y)
          return stop(m, 401, i->at, "u64 addition overflow");
        v[j] = x + y;
        break;
      case SUB:
        if (x < y)
          return stop(m, 401, i->at, "u64 subtraction underflow");
        v[j] = x - y;
        break;
      case MUL:
        if (y && x > UINT64_MAX / y)
          return stop(m, 401, i->at, "u64 multiplication overflow");
        v[j] = x * y;
        break;
      case DIV:
        if (!y)
          return stop(m, 402, i->at, "u64 division by zero");
        v[j] = x / y;
        break;
      case REM:
        if (!y)
          return stop(m, 402, i->at, "u64 remainder by zero");
        v[j] = x % y;
        break;
      case EQ:
        v[j] = x == y;
        break;
      case NE:
        v[j] = x != y;
        break;
      case LT:
        v[j] = x < y;
        break;
      case LE:
        v[j] = x <= y;
        break;
      case GT:
        v[j] = x > y;
        break;
      case GE:
        v[j] = x >= y;
        break;
      case NOT:
        v[j] = !v[i->arg[0]];
        break;
      case LOAD:
        v[j] = m->s[i->target];
        break;
      case STORE:
        m->s[i->target] = v[i->arg[0]];
        break;
      case CALL: {
        const Function *g = &p->f[i->target];
        for (unsigned a = 0; a < i->n; a++)
          if (p->ins[g->first + a].type == VIEW)
            m->r[g->first + a] = m->r[i->arg[a]];
          else
            v[g->first + a] = v[i->arg[a]];
        if (!call(m, i->target, &v[j]))
          return false;
        break;
      }
      default:
        if (!memory(m, i, j))
          return false;
      }
    }
    if (!spend(m, 1, b->at))
      return false;
    switch (b->term) {
    case JUMP:
      next = b->to;
      break;
    case BRANCH:
      next = v[b->value] ? b->to : b->other;
      break;
    case RETURN:
      *result = v[b->value];
      return true;
    default:
      return stop(m, 301, b->at, "invalid terminator");
    }
  }
}
bool evaluate_run(const Program *program, Run *run, uint64_t *result,
                  Error *e) {
  Machine *m = calloc(1, sizeof *m);
  if (!m) {
    *e = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  m->p = &program->ir;
  m->e = e;
  m->run = run;
  m->fuel = run->fuel;
  /* Validation bounds the sum of all array extents. */
  unsigned used = 0;
  uint16_t extent[OPS];
  for (unsigned j = 0; j < m->p->count; j++) {
    const Inst *i = &m->p->ins[j];
    if (i->op != ARRAY && i->op != COPY)
      continue;
    extent[j] = i->op == ARRAY ? (uint16_t)i->value : extent[i->arg[0]];
    m->offset[j] = (uint16_t)used;
    used += extent[j];
  }
  bool ok = call(m, m->p->main_id, result);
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
