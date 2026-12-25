/* What a generated program gives: its value or trap, and the mappings that
   native code makes for it. The integer arithmetic is wide.h, which shares no
   method with the compiler. */
#include "typed.h"
typedef struct {
  uint64_t w[LEAVES];
} Value;
typedef struct {
  uint64_t *data;
  unsigned len;
} Array;
typedef struct {
  Value value[VARS];
  Array array[VARS];
  Value returned;
  bool done;
} Frame;
static uint64_t cells[1 << 16];
static unsigned ncells, steps;
Ending state;

static uint64_t *reserve(unsigned n) {
  if (ncells + n > sizeof cells / sizeof *cells)
    fatal("out of cells");
  uint64_t *p = cells + ncells;
  memset(p, 0, n * sizeof *p);
  ncells += n;
  return p;
}
static void trap(const Node *n, unsigned code) {
  if (!state.code) {
    state.code = code;
    state.at = n->at;
    state.end = n->end;
  }
}
static Value scalar(uint64_t v) {
  Value r = {{0}};
  r.w[0] = v;
  return r;
}
static void run(Frame *f, const Func *fn, const Node *s);
static Value invoke(const Func *fn, const Value *args);

static Value eval(Frame *f, const Func *fn, const Node *n) {
  Value r = {{0}};
  if (state.code)
    return r;
  if (++steps > 2000000)
    fatal("evaluation too long");
  switch (n->shape) {
  case E_LIT:
    return scalar(n->value);
  case E_VAR:
    return f->value[n->var];
  case E_BIN: {
    Value a = eval(f, fn, n->a), b = eval(f, fn, n->b);
    if (state.code)
      return r;
    if (n->from == ENUM_)
      return scalar((a.w[0] == b.w[0]) == (n->op == W_EQ));
    unsigned code = oracle_apply(n->op, &kinds[n->from], a.w[0], b.w[0], r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_UN: {
    Value a = eval(f, fn, n->a);
    if (state.code)
      return r;
    unsigned code = oracle_apply(n->op, &kinds[n->type], a.w[0], 0, r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_NOT:
    return scalar(!eval(f, fn, n->a).w[0]);
  case E_AND:
    r = eval(f, fn, n->a);
    return r.w[0] ? eval(f, fn, n->b) : r;
  case E_OR:
    r = eval(f, fn, n->a);
    return r.w[0] ? r : eval(f, fn, n->b);
  case E_CAST: {
    Value a = eval(f, fn, n->a);
    if (state.code)
      return r;
    const Kind *from = &kinds[n->from == ENUM_ ? backing : n->from];
    unsigned code = oracle_cast(from, &kinds[n->type], a.w[0], r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_TOENUM: {
    Value a = eval(f, fn, n->a);
    for (unsigned i = 0; i < nvariants; i++)
      if (a.w[0] == variants[i])
        return a;
    if (!state.code)
      trap(n, 409);
    return r;
  }
  case E_FIELD: {
    Value a = eval(f, fn, n->a);
    unsigned type = n->a->type, offset = leaf_offset(type, (unsigned)n->member);
    if (n->inner >= 0)
      offset += leaf_offset(S0, (unsigned)n->inner);
    for (unsigned i = 0; i < leaves(n->type); i++)
      r.w[i] = a.w[offset + i];
    return r;
  }
  case E_ELEM: {
    Value i = eval(f, fn, n->a);
    if (state.code)
      return r;
    if (i.w[0] >= f->array[n->var].len) {
      state.empty = !f->array[n->var].len;
      trap(n, 403);
      return r;
    }
    return scalar(f->array[n->var].data[i.w[0]]);
  }
  case E_LEN:
    return scalar(f->array[n->var].len);
  case E_SUM: {
    uint64_t total = 0;
    for (uint64_t i = n->value; i < n->high; i++)
      (void)oracle_apply(W_WADD, &kinds[n->type], total,
                         f->array[n->var].data[i], &total);
    return scalar(total);
  }
  case E_CALL: {
    Value args[MAXF];
    const Func *g = &funcs[n->var];
    for (unsigned i = 0; i < g->nparams; i++)
      args[i] = eval(f, fn, n->arg[i]);
    return state.code ? r : invoke(g, args);
  }
  case E_MAKE:
    for (unsigned i = 0; i < n->n; i++) {
      unsigned m = (unsigned)n->arg[i]->member;
      Value v = eval(f, fn, n->arg[i]->a);
      unsigned offset = leaf_offset(n->type, m);
      for (unsigned k = 0; k < leaves(records[n->type - S0].type[m]); k++)
        r.w[offset + k] = v.w[k];
    }
    return r;
  default:
    fatal("not an expression");
  }
  return r;
}
static void run(Frame *f, const Func *fn, const Node *s) {
  for (; s && !state.code && !f->done; s = s->next) {
    if (++steps > 2000000)
      fatal("evaluation too long");
    switch (s->shape) {
    case S_LET:
      f->value[s->var] = eval(f, fn, s->a);
      break;
    case S_STORE_FIELD: {
      Value v = eval(f, fn, s->a);
      unsigned offset = leaf_offset(s->type, (unsigned)s->member);
      unsigned type = records[s->type - S0].type[s->member];
      if (s->inner >= 0) {
        offset += leaf_offset(S0, (unsigned)s->inner);
        type = records[0].type[s->inner];
      }
      if (!state.code)
        for (unsigned i = 0; i < leaves(type); i++)
          f->value[s->var].w[offset + i] = v.w[i];
      break;
    }
    case S_STORE_ELEM: {
      Value i = eval(f, fn, s->a), v = eval(f, fn, s->b);
      if (state.code)
        break;
      if (i.w[0] >= f->array[s->var].len)
        trap(s, 403);
      else
        f->array[s->var].data[i.w[0]] = v.w[0];
      break;
    }
    case S_IF:
      if (eval(f, fn, s->a).w[0]) {
        if (!state.code)
          run(f, fn, s->body);
      } else if (!state.code)
        run(f, fn, s->other);
      break;
    case S_WHILE:
      for (uint64_t i = 0; i < s->value && !state.code && !f->done; i++)
        run(f, fn, s->body);
      break;
    case S_ARRAY: {
      uint64_t *data = reserve(s->n);
      unsigned i = 0;
      for (const Node *e = s->body; e; e = e->next, i++) {
        /* The element list is linked through next, so evaluate one. */
        data[i] = eval(f, fn, e).w[0];
      }
      f->array[s->var] = (Array){data, s->n};
      break;
    }
    case S_ALLOC:
      if (s->end) /* in a region, and not an array of the function */
        map_expected(&state.maps, s->n, s->at, s->end);
      f->array[s->var] = (Array){reserve(s->n), s->n};
      break;
    case S_COPY: {
      Array a = f->array[s->other_var];
      uint64_t *data = reserve(a.len);
      memcpy(data, a.data, a.len * sizeof *data);
      f->array[s->var] = (Array){data, a.len};
      break;
    }
    case S_SLICE: {
      Array a = f->array[s->other_var];
      if (s->value > s->high || s->high > a.len)
        trap(s, 404);
      else
        f->array[s->var] =
            (Array){a.data + s->value, (unsigned)(s->high - s->value)};
      break;
    }
    case S_LEND: {
      Value v = eval(f, fn, s->a);
      if (state.code)
        break;
      Array x = f->array[s->var], y = f->array[s->other_var];
      const Kind *k = &kinds[s->type];
      uint64_t total = 0;
      for (uint64_t i = s->value; i < s->high; i++) {
        uint64_t *w = &x.data[i], at = i - s->value;
        (void)oracle_apply(W_WADD, k, *w, v.w[0], w);
        if (at < y.len)
          (void)oracle_apply(W_WMUL, k, *w, y.data[at], w);
        (void)oracle_apply(W_WADD, k, total, *w, &total);
      }
      f->value[s->inner] = scalar(total);
      break;
    }
    case S_RETURN:
      f->returned = eval(f, fn, s->a);
      f->done = true;
      break;
    case S_REGION:
      run(f, fn, s->body);
      break;
    default:
      fatal("not a statement");
    }
  }
}
static Value invoke(const Func *fn, const Value *args) {
  Frame f;
  memset(&f, 0, sizeof f);
  for (unsigned i = 0; i < fn->nparams; i++)
    f.value[i] = args[i];
  run(&f, fn, fn->body);
  if (f.done)
    return f.returned;
  if (state.code || !fn->tail)
    return scalar(0);
  return eval(&f, fn, fn->tail);
}
static uint64_t fold(uint64_t h, unsigned type, const uint64_t *w) {
  if (type < S0)
    return h * 31 + w[0];
  for (unsigned i = 0; i < records[type - S0].count; i++)
    h = fold(h, records[type - S0].type[i], w + leaf_offset(type, i));
  return h;
}
void expect(char *out, size_t cap) {
  const Func *m = &funcs[nfuncs];
  static Frame f;
  memset(&f, 0, sizeof f);
  memset(&state, 0, sizeof state);
  ncells = steps = 0;
  run(&f, m, m->body);
  uint64_t h = f.returned.w[0];
  if (!f.done && !state.code) {
    h = 0;
    for (unsigned i = 0; i < nfolds; i++) {
      unsigned var = (unsigned)folds[i]->var, type = folds[i]->type;
      if (type < ARRAY_)
        h = fold(h, type, f.value[var].w);
      else
        for (unsigned k = 0; k < m->vars[var].len; k++)
          h = h * 31 + f.array[var].data[k];
    }
  }
  if (state.code)
    snprintf(out, cap, "E%03u %u %u\n", state.code, state.at, state.end);
  else
    snprintf(out, cap, "%" PRIu64 "\n", h);
}
