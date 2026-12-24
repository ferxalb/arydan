#include "ir/internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
/* The dispatch loop keeps its few values in registers only while the larger
   paths stay out of it. Only speed depends on the hint. */
#if defined(__GNUC__)
#define OUTLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define OUTLINE __declspec(noinline)
#else
#define OUTLINE
#endif
/* Elements are stored at their own width. */
typedef struct {
  void *cells;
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
  /* First word of each fixed array, and first member of each struct register.
   */
  uint16_t *offset;
  /* What the dispatch loop does with each instruction: its opcode where the
     loop handles it, otherwise RARE. Deciding once keeps type tests out of the
     loop. */
  unsigned char *code;
  /* Struct registers and slots, as 64-bit scalar members. */
  uint64_t *members;
  uint16_t *slot_offset;
  const Layout *layout;
  Ref *held; /* live allocations; only a program with a region has any */
  uint64_t empty[1]; /* storage for every zero-length buffer */
  unsigned top, mark[REGIONS + 1];
  unsigned owned; /* buffers that registers own */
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
/* 64-bit words that hold n elements. n is bounded, so nothing overflows. */
static uint64_t words(uint64_t n, unsigned type) {
  return (n * type_bytes(type) + 7) / 8;
}
/* The logical budget is part of the program's meaning and is checked first. A
   host that cannot supply the memory reports a different code. The caller
   records the buffer. */
static bool claim(Machine *m, uint64_t n, unsigned type, Span at,
                  const char *exceeded, Ref *out) {
  if (n > HEAP_CELLS - m->live || m->top + m->owned == ALLOCS)
    return stop(m, 405, at, exceeded);
  if (!spend(m, n, at))
    return false;
  void *cells = m->empty;
  if (n) {
    uint64_t need = words(n, type);
    if (++m->run->allocations == m->run->fail_at ||
        need > SIZE_MAX / sizeof(uint64_t))
      cells = NULL;
    else
      cells = calloc((size_t)need, sizeof(uint64_t));
    if (!cells) {
      m->run->allocations--;
      return stop(m, 406, at, "host allocation failed");
    }
  }
  m->live += n;
  *out = (Ref){cells, n};
  return true;
}
static bool allocate(Machine *m, uint64_t n, unsigned type, Span at, Ref *out) {
  if (!claim(m, n, type, at, "region memory budget exhausted", out))
    return false;
  m->held[m->top++] = *out;
  return true;
}
/* A register that owns a buffer holds its cells. One that has given it up holds
   none, so the registers are the only record there is. */
static Ref give(Ref *from) {
  Ref taken = *from;
  *from = (Ref){0};
  return taken;
}
static void discard(Machine *m, Ref *from) {
  Ref gone = give(from);
  m->owned--;
  m->live -= gone.n;
  if (gone.n) {
    free(gone.cells);
    m->run->releases++;
  }
}
/* After a trap, whatever any pending function still owns. */
static void reclaim(Machine *m) {
  for (unsigned j = 0; m->owned && j < m->p->count; j++)
    if (m->p->ins[j].type == HEAP && m->r[j].cells)
      discard(m, &m->r[j]);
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
    return allocate(m, m->v[i->arg[0]], i->elem, i->at, &m->r[j]);
  case ARRAY:
  case COPY: {
    uint64_t n = i->op == ARRAY ? i->value : m->r[i->arg[0]].n;
    if (!spend(m, n, i->at))
      return false;
    uint64_t *cells = m->array + m->offset[j];
    size_t bytes = (size_t)n * type_bytes(i->elem);
    if (i->op == ARRAY)
      memset(cells, 0, bytes);
    else
      memcpy(cells, m->r[i->arg[0]].cells, bytes);
    m->r[j] = (Ref){cells, n};
    return true;
  }
  case SLICE:
  case BORROW: {
    Ref a = m->r[i->arg[0]];
    uint64_t low = m->v[i->arg[1]], high = m->v[i->arg[2]];
    if (low > high || high > a.n)
      return stop(m, 404, i->at, "slice range out of bounds");
    m->r[j] =
        (Ref){(unsigned char *)a.cells + low * type_bytes(i->elem), high - low};
    return true;
  }
  case NEW:
    if (!claim(m, m->v[i->arg[0]], i->elem, i->at,
               "buffer memory budget exhausted", &m->r[j]))
      return false;
    m->owned++;
    return true;
  case MOVE:
    m->r[j] = give(&m->r[i->arg[0]]);
    return true;
  case REFILL:
    m->r[i->arg[0]] = give(&m->r[i->arg[1]]);
    return true;
  case DROP:
    discard(m, &m->r[i->arg[0]]);
    return true;
  default:
    return stop(m, 301, i->at, "invalid instruction");
  }
}
/* One element, widened to its canonical 64-bit form. */
static uint64_t read_element(const void *cells, uint64_t x, unsigned type) {
  uint64_t sign = type_sign(type), v;
  switch (type_bytes(type)) {
  case 1:
    v = ((const uint8_t *)cells)[x];
    break;
  case 2:
    v = ((const uint16_t *)cells)[x];
    break;
  case 4:
    v = ((const uint32_t *)cells)[x];
    break;
  default:
    return ((const uint64_t *)cells)[x];
  }
  return (v ^ sign) - sign;
}
static void write_element(void *cells, uint64_t x, unsigned type, uint64_t v) {
  switch (type_bytes(type)) {
  case 1:
    ((uint8_t *)cells)[x] = (uint8_t)v;
    break;
  case 2:
    ((uint16_t *)cells)[x] = (uint16_t)v;
    break;
  case 4:
    ((uint32_t *)cells)[x] = (uint32_t)v;
    break;
  default:
    ((uint64_t *)cells)[x] = v;
    break;
  }
}
/* Magnitude of a canonical signed value, as an unsigned number. */
static uint64_t magnitude(uint64_t x) { return x >> 63 ? 0 - x : x; }
/* Checked arithmetic of every integer type but u64 addition, subtraction,
   multiplication, division and remainder, which the dispatch loop does itself.
   Only unsigned operations are used, so nothing depends on how the host treats
   signed values. */
static bool integer(Machine *m, const Inst *i, uint64_t x, uint64_t y,
                    uint64_t *out) {
  unsigned t = i->type;
  uint64_t mask = type_mask(t), sign = type_sign(t), r;
  unsigned bits = 8 * type_bytes(t);
  const char *const message = "integer arithmetic overflow";
  switch (i->op) {
  case ADD:
  case SUB:
    r = i->op == ADD ? x + y : x - y;
    /* Narrower than 64 bits, the exact result is offset into one range. */
    if (bits < 64
            ? r + sign > mask
            : (i->op == ADD ? (x ^ r) & (y ^ r) : (x ^ y) & (x ^ r)) >> 63)
      return stop(m, 401, i->at, message);
    break;
  case MUL:
    r = x * y;
    if (bits < 64) {
      if (r + sign > mask)
        return stop(m, 401, i->at, message);
    } else {
      uint64_t a = magnitude(x), b = magnitude(y),
               limit = (x ^ y) >> 63 ? sign : sign - 1;
      if (b && a > limit / b)
        return stop(m, 401, i->at, message);
    }
    break;
  case DIV:
  case REM:
    if (!y)
      return stop(m, 402, i->at,
                  i->op == DIV ? "integer division by zero"
                               : "integer remainder by zero");
    if (!sign) {
      r = i->op == DIV ? x / y : x % y;
      break;
    }
    /* The one quotient that does not fit, and its remainder. */
    if (x == 0 - sign && y == UINT64_MAX)
      return stop(m, 401, i->at, message);
    if (i->op == DIV) {
      uint64_t q = magnitude(x) / magnitude(y);
      r = (x ^ y) >> 63 ? 0 - q : q;
    } else {
      uint64_t q = magnitude(x) % magnitude(y);
      r = x >> 63 ? 0 - q : q;
    }
    break;
  case NEG:
    if (x == 0 - sign)
      return stop(m, 401, i->at, message);
    r = 0 - x;
    break;
  case BNOT:
    r = sign ? ~x : ~x & mask;
    break;
  case BAND:
    r = x & y;
    break;
  case BOR:
    r = x | y;
    break;
  case BXOR:
    r = x ^ y;
    break;
  case WADD:
  case WSUB:
  case WMUL:
    r = i->op == WADD ? x + y : i->op == WSUB ? x - y : x * y;
    r = ((r & mask) ^ sign) - sign;
    break;
  case SHL: {
    if (y >= bits)
      return stop(m, 408, i->at, "shift count out of range");
    /* x * 2^y fits exactly when x, or its complement, survives y halvings. */
    uint64_t size = sign && x >> 63 ? ~x : x;
    if (size > (sign ? sign - 1 : mask) >> y)
      return stop(m, 401, i->at, message);
    r = x << y;
    break;
  }
  case SHR:
    if (y >= bits)
      return stop(m, 408, i->at, "shift count out of range");
    r = sign && x >> 63 ? ~(~x >> y) : x >> y;
    break;
  default:
    return stop(m, 301, i->at, "invalid instruction");
  }
  *out = r;
  return true;
}
static unsigned members_of(const Machine *m, unsigned type) {
  return is_struct(m->p, type) ? m->layout->type[type - TYPE_FIRST].leaves : 0;
}
/* Copies a struct, charging one unit per scalar member. */
static bool move(Machine *m, uint64_t *to, const uint64_t *from, unsigned n,
                 Span at) {
  if (!spend(m, n, at))
    return false;
  memcpy(to, from, n * sizeof *to);
  return true;
}
/* Everything the dispatch loop does not do itself: regions, storage, typed
   elements and arithmetic, conversions and structs. */
static OUTLINE bool rare(Machine *m, const Inst *i, unsigned j) {
  const IR *p = m->p;
  uint64_t *v = m->v;
  switch (i->op) {
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
  case BAND:
  case BOR:
  case BXOR:
  case SHL:
  case SHR:
  case WADD:
  case WSUB:
  case WMUL:
    return integer(m, i, v[i->arg[0]], v[i->arg[1]], &v[j]);
  case BNOT:
  case NEG:
    return integer(m, i, v[i->arg[0]], 0, &v[j]);
  case LT:
  case LE:
  case GT:
  case GE: {
    /* Flipping the top bit orders signed values as unsigned ones. */
    uint64_t flip = is_signed(i->elem) ? UINT64_C(1) << 63 : 0;
    uint64_t x = v[i->arg[0]] ^ flip, y = v[i->arg[1]] ^ flip;
    v[j] = i->op == LT   ? x < y
           : i->op == LE ? x <= y
           : i->op == GT ? x > y
                         : x >= y;
    return true;
  }
  case CAST: {
    uint64_t x = v[i->arg[0]];
    const Type *to = declared(p, i->type);
    if (to) {
      unsigned k = 0;
      while (k < to->count && p->variant_value[to->first + k] != x)
        k++;
      if (k == to->count)
        return stop(m, 409, i->at, "invalid enum discriminant");
    } else if (!is_enum(p, i->elem)) {
      uint64_t sign = type_sign(i->type);
      bool negative = is_signed(i->elem) && x >> 63;
      if (negative ? !sign || x + sign > type_mask(i->type)
                   : x > (sign ? sign - 1 : type_mask(i->type)))
        return stop(m, 407, i->at, "value not representable in the type");
    }
    v[j] = x;
    return true;
  }
  case SIZE_OF:
  case ALIGN_OF: {
    Shape s = shape_of(p, m->layout, i->target);
    v[j] = i->op == SIZE_OF ? s.size : s.align;
    return true;
  }
  case MAKE: {
    const Type *d = &p->types[i->type - TYPE_FIRST];
    if (!spend(m, m->layout->type[i->type - TYPE_FIRST].leaves, i->at))
      return false;
    uint64_t *to = m->members + m->offset[j];
    for (unsigned k = 0; k < d->count; k++) {
      unsigned r = p->operands[i->arg[0] + k], field = d->first + k;
      unsigned n = members_of(m, p->field_type[field]);
      if (n)
        memcpy(to + m->layout->leaf[field], m->members + m->offset[r],
               n * sizeof *to);
      else
        to[m->layout->leaf[field]] = v[r];
    }
    return true;
  }
  case FIELD: {
    unsigned r = i->arg[0];
    unsigned field =
        p->types[p->ins[r].type - TYPE_FIRST].first + (unsigned)i->target;
    const uint64_t *from = m->members + m->offset[r] + m->layout->leaf[field];
    unsigned n = members_of(m, i->type);
    if (n)
      return move(m, m->members + m->offset[j], from, n, i->at);
    v[j] = *from;
    return true;
  }
  case INSERT: {
    unsigned field = p->types[i->type - TYPE_FIRST].first + (unsigned)i->target;
    uint64_t *to = m->members + m->offset[j];
    if (!move(m, to, m->members + m->offset[i->arg[0]], members_of(m, i->type),
              i->at))
      return false;
    unsigned n = members_of(m, p->field_type[field]);
    if (n)
      memcpy(to + m->layout->leaf[field], m->members + m->offset[i->arg[1]],
             n * sizeof *to);
    else
      to[m->layout->leaf[field]] = v[i->arg[1]];
    return true;
  }
  case LOAD: {
    unsigned n = members_of(m, i->type);
    if (n)
      return move(m, m->members + m->offset[j],
                  m->members + m->slot_offset[i->target], n, i->at);
    v[j] = m->s[i->target];
    return true;
  }
  case STORE: {
    unsigned n = members_of(m, i->elem);
    if (n)
      return move(m, m->members + m->slot_offset[i->target],
                  m->members + m->offset[i->arg[0]], n, i->at);
    m->s[i->target] = v[i->arg[0]];
    return true;
  }
  case INDEX: {
    uint64_t x = v[i->arg[1]];
    if (x >= m->r[i->arg[0]].n)
      return stop(m, 403, i->at, "index out of bounds");
    v[j] = read_element(m->r[i->arg[0]].cells, x, i->type);
    return true;
  }
  case SET: {
    uint64_t x = v[i->arg[1]];
    if (x >= m->r[i->arg[0]].n)
      return stop(m, 403, i->at, "index out of bounds");
    write_element(m->r[i->arg[0]].cells, x, i->elem, v[i->arg[2]]);
    return true;
  }
  default:
    return storage(m, i, j);
  }
}
/* Past every opcode, so the dispatch loop takes its default. */
enum { RARE = UCHAR_MAX };
/* An argument or result that the dispatch loop does not copy itself: a struct
   is copied, a buffer changes hands and nothing stays nothing. */
static OUTLINE bool pass(Machine *m, unsigned to, unsigned from, unsigned type,
                         Span at) {
  if (type == UNIT)
    return true;
  if (type == HEAP) {
    m->r[to] = give(&m->r[from]);
    return true;
  }
  unsigned n = members_of(m, type);
  if (n)
    return move(m, m->members + m->offset[to], m->members + m->offset[from], n,
                at);
  m->v[to] = m->v[from];
  return true;
}
/* Calls target earlier functions, so a function never re-enters: each owns a
   disjoint register and slot interval and at most FUNCS - 1 calls are pending.
   Fuel stays in a local, which no store to the frame can alias, and is written
   back around everything else that spends. */
static bool call(Machine *m, unsigned k, uint64_t *result) {
  const IR *p = m->p;
  uint64_t *v = m->v, *s = m->s, fuel = m->fuel;
  Ref *r = m->r;
  const unsigned char *code = m->code;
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
      switch (code[j]) {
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
        v[j] = ((const uint64_t *)r[i->arg[0]].cells)[x];
        break;
      case SET:
        x = v[i->arg[1]];
        if (x >= r[i->arg[0]].n)
          return stop(m, 403, i->at, "index out of bounds");
        ((uint64_t *)r[i->arg[0]].cells)[x] = v[i->arg[2]];
        break;
      case CALL: {
        const Function *g = &p->f[i->target];
        for (unsigned a = 0; a < i->n; a++) {
          unsigned type = p->ins[g->first + a].type;
          if (type == VIEW || type == LOAN)
            r[g->first + a] = r[i->arg[a]];
          else if (type < HEAP)
            v[g->first + a] = v[i->arg[a]];
          else {
            m->fuel = fuel;
            if (!pass(m, g->first + a, i->arg[a], type, i->at))
              return false;
            fuel = m->fuel;
          }
        }
        pending[depth].block = next;
        pending[depth].call = j;
        depth++;
        next = g->block;
        j = p->blocks[next].first + g->arity;
        goto resume;
      }
      default:
        m->fuel = fuel;
        if (!rare(m, i, j))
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
      if (p->ins[j].type < HEAP)
        v[j] = v[b->value];
      else {
        m->fuel = fuel;
        if (!pass(m, j, b->value, p->ins[j].type, b->at))
          return false;
        fuel = m->fuel;
      }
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
  Layout layout;
  if (p->nt)
    layout_all(p, &layout);
  /* Validation bounds the sum of all array extents and struct members. */
  unsigned used = 0, members = 0;
  uint16_t extent[OPS], offset[OPS], slot_offset[SLOTS];
  /* The loop's own cases are the u64 and bool forms; every other type, and
     every struct value, goes to rare(). */
  unsigned char code[OPS];
  /* A store to code may alias anything, so the loop's bounds are copied. */
  const unsigned count = p->count, types = p->nt;
  for (unsigned j = 0; j < count; j++) {
    const Inst *i = &p->ins[j];
    offset[j] = 0;
    code[j] = i->op;
    /* Nothing below applies to an instruction of u64 or no type at all. */
    if ((i->type | i->elem) <= U64)
      continue;
    switch (i->op) {
    case ADD:
    case SUB:
    case MUL:
    case DIV:
    case REM:
    case INDEX:
      if (i->type != U64)
        code[j] = RARE;
      break;
    case LT:
    case LE:
    case GT:
    case GE:
    case SET:
      if (i->elem != U64)
        code[j] = RARE;
      break;
    case LOAD:
      if (i->type >= TYPE_FIRST)
        code[j] = RARE;
      break;
    case STORE:
      if (i->elem >= TYPE_FIRST)
        code[j] = RARE;
      break;
    case ARRAY:
    case COPY:
      extent[j] = i->op == ARRAY ? (uint16_t)i->value : extent[i->arg[0]];
      offset[j] = (uint16_t)used;
      used += (unsigned)words(extent[j], i->elem);
      continue;
    default:
      break;
    }
    if (types && is_struct(p, i->type)) {
      offset[j] = (uint16_t)members;
      members += layout.type[i->type - TYPE_FIRST].leaves;
    }
  }
  for (unsigned k = 0; p->nt && k < p->ns; k++) {
    slot_offset[k] = 0;
    if (is_struct(p, p->slots[k])) {
      slot_offset[k] = (uint16_t)members;
      members += layout.type[p->slots[k] - TYPE_FIRST].leaves;
    }
  }
  /* One allocation: the machine, its zeroed registers, slots and arrays, then
     parts that are written before they are read. Counts are validated, so none
     of these sizes can overflow. */
  size_t ops = p->count, cells = ops + p->ns + used + members,
         zeroed = ops * sizeof(Ref) + cells * sizeof(uint64_t),
         held = p->nr ? ALLOCS * sizeof(Ref) : 0, slots = p->nt ? p->ns : 0;
  Machine *m = malloc(sizeof *m + zeroed + held +
                      (ops + slots) * sizeof(uint16_t) + ops);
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
  m->members = m->array + used;
  m->held = (Ref *)(void *)(m->members + members);
  m->offset = (uint16_t *)(void *)((unsigned char *)m->held + held);
  memcpy(m->offset, offset, ops * sizeof *offset);
  m->slot_offset = m->offset + ops;
  m->code = (unsigned char *)(void *)(m->slot_offset + slots);
  memcpy(m->code, code, ops);
  if (slots)
    memcpy(m->slot_offset, slot_offset, slots * sizeof *slot_offset);
  m->layout = &layout;
  bool ok = call(m, p->main_id, result);
  if (ok)
    run->abandoned = m->owned;
  reclaim(m);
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
