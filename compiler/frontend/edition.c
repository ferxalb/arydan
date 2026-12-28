/* The 2026 edition: its items and statements. A line ends a statement and `end`
   a block. What they mean is in the same functions as for Classic, so there is
   one set of rules for types, owners and loans, and nothing of a second
   language reaches EryIR. */
#include "frontend/parser.h"
Spot here_now(const Parser *p) {
  return (Spot){p->tok, p->kind, p->brackets, p->err->code != 0};
}
/* What reading ahead reported does not count: it is read again. */
void back_to(Parser *p, Spot at) {
  p->tok = at.tok;
  p->kind = at.kind;
  p->brackets = at.brackets;
  if (!at.failed) {
    *p->err = (Error){0};
    p->mismatch = false;
  }
}
bool ended(Parser *p) {
  return take(p, TK_LINE) || closes(p) ||
         fail(p, 102, p->tok, "expected the end of the line");
}
unsigned byte_type(const Parser *p) {
  if (p->kind != TK_ID || !(p->modern || p->library))
    return 0;
  return word(p, "Text") ? 1 : word(p, "Bytes") ? 2 : 0;
}
/* Constants of the module. */
const Constant *constant_of(const Parser *p, unsigned id) {
  const Frontend *f = p->front;
  for (unsigned k = 0; k < f->nconstant; k++)
    if (f->constant[k].module == p->module &&
        f->constant[k].name == p->global[id])
      return &f->constant[k];
  return NULL;
}
bool constant_value(Parser *p, const Constant *c, Value *out) {
  const Spot at = here_now(p);
  p->tok = (Span){c->literal.start, c->literal.start};
  p->kind = p->brackets = 0;
  advance(p);
  const bool ok = expression(p, out, 0);
  if (ok)
    back_to(p, at);
  return ok;
}
/* const NAME = literal, on a line of its own. Anything else that begins like
   this is a statement. */
static bool constant_item(Parser *p, bool *found) {
  const Spot start = here_now(p);
  advance(p);
  const Span at = p->tok;
  Constant c = {.module = p->module};
  bool simple = take(p, TK_ID) && take(p, '=');
  c.literal = p->tok;
  if (simple) {
    const bool minus = take(p, '-');
    simple = p->kind == TK_NUM ||
             (!minus && (p->kind == TK_CHAR || p->kind == TK_TRUE ||
                         p->kind == TK_FALSE ||
                         (p->kind == TK_TEXT && !has_holes(p, p->tok))));
    c.literal.end = p->tok.end;
    advance(p);
  }
  *found = simple && (!p->kind || p->kind == TK_LINE);
  if (!*found || p->err->code) {
    back_to(p, start);
    return true;
  }
  Frontend *f = p->front;
  unsigned id;
  if (!add_name(p, at, &id))
    return false;
  if (constant_of(p, id) || p->bind[id].nominal ||
      here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC | 1u << ITEM_IMPORT))
    return fail(p, 207, at, "duplicate binding");
  if (f->nconstant == FIELDS * MODULES ||
      !ir_grow((void **)&f->constant, &f->cconstant, f->nconstant + 1,
               sizeof *f->constant))
    return fail(p, 2, at, "constant limit");
  c.name = p->global[id];
  f->constant[f->nconstant++] = c;
  return true;
}
/* A word that begins an item where a name follows it. */
static bool item_word(const Parser *p, const char *s) {
  const unsigned a = p->tok.end;
  if (p->kind != TK_ID || !word(p, s) || a + 1 >= p->length || p->src[a] != ' ')
    return false;
  const unsigned c = p->src[a + 1];
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static bool test_word(const Parser *p) {
  return p->kind == TK_ID && word(p, "test") && p->tok.end + 1 < p->length &&
         p->src[p->tok.end] == ' ' && p->src[p->tok.end + 1] == '"';
}
static bool edition_item(Parser *p, bool *found) {
  *found = true;
  if (p->kind == TK_CONST)
    return constant_item(p, found);
  if (test_word(p)) {
    advance(p);
    const Span name_ = p->tok;
    if (has_holes(p, name_))
      return fail(p, 102, name_, "unexpected token");
    advance(p);
    return nameless(p, name_, true);
  }
  const bool shared = item_word(p, "pub");
  if (shared)
    advance(p);
  if (item_word(p, "generic")) {
    advance(p);
    return generic_declaration(p, shared);
  }
  if (item_word(p, "struct") || item_word(p, "enum"))
    return declaration(p, shared);
  if (p->kind == TK_DEF || shared)
    return function(p, shared);
  *found = false;
  return true;
}
bool edition_body(Parser *p) {
  /* The imports were read when the modules were ordered. */
  while (p->kind == TK_LINE || p->kind == TK_USE) {
    if (p->kind == TK_USE)
      while (p->kind && p->kind != TK_LINE) {
        unsigned id; /* so that a module is known before its first use */
        if (p->kind == TK_ID && !add_name(p, p->tok, &id))
          return false;
        advance(p);
      }
    advance(p);
  }
  if (!find_handlers(p))
    return false;
  while (p->kind) {
    if (take(p, TK_LINE))
      continue;
    if (p->kind == TK_USE)
      return fail(p, 102, p->tok, "use comes before everything else");
    bool found;
    if (!edition_item(p, &found))
      return false;
    if (!found) {
      if (p->front->test)
        return fail(p, 102, p->tok, "a file of tests has only definitions");
      if (p->module + 1 != module_count(p->ir))
        return fail(p, 230, p->tok, "main belongs to the root module");
      return nameless(p, p->tok, false);
    }
    if (p->kind && p->kind != TK_LINE)
      return fail(p, 102, p->tok, "expected the end of the line");
  }
  return !p->err->code;
}
/* The lines of a function, up to its `end`. */
bool suite(Parser *p) {
  take(p, TK_LINE);
  p->tail = true;
  while (!closes(p))
    if (!statement(p, 0))
      return false;
  p->tail = false;
  if (p->script ? p->kind != 0 : p->kind != TK_END)
    return fail(p, 102, p->tok, p->kind ? "unexpected token" : "missing end");
  if (p->live && !nothing(p, p->tok))
    return false;
  if (!p->script)
    advance(p);
  return true;
}
/* Whether the statement here stores something: an assignment sign stands in it
   outside of brackets. */
static bool stores(Parser *p) {
  const Spot at = here_now(p);
  const unsigned outside = p->brackets;
  bool found = false;
  while (!closes(p) && p->kind != TK_LINE && p->kind != TK_BAD && !found) {
    advance(p);
    found = p->brackets == outside &&
            (p->kind == '=' || p->kind == ':' || p->kind >= TK_SET);
  }
  back_to(p, at);
  return found;
}
/* Whether the function ends where the `if` here does. */
static bool ends_function(Parser *p) {
  const Spot at = here_now(p);
  unsigned depth = 0, before = 0;
  do {
    depth += (p->kind == TK_IF && before != TK_ELSE) || p->kind == TK_WHILE ||
             p->kind == TK_FOR || p->kind == TK_REGION;
    depth -= p->kind == TK_END;
    before = p->kind;
    advance(p);
  } while (depth && p->kind);
  take(p, TK_LINE);
  const bool last = closes(p) && p->kind != TK_ELSE;
  back_to(p, at);
  return last;
}
static unsigned operator_of(unsigned kind) {
  switch (kind) {
  case TK_SET + '+':
    return ADD;
  case TK_SET + '-':
    return SUB;
  case TK_SET + '*':
    return MUL;
  case TK_SET + '/':
    return DIV;
  case TK_SET + '%':
    return REM;
  case TK_SET + '&':
    return BAND;
  case TK_SET + '|':
    return BOR;
  case TK_SET + '^':
    return BXOR;
  case TK_SET + '<':
    return SHL;
  case TK_SET + '>':
    return SHR;
  default:
    return 0;
  }
}
static bool new_name(Parser *p, unsigned id, Span at) {
  return !(p->bind[id].type || p->bind[id].nominal || constant_of(p, id) ||
           here(p, id, 1u << ITEM_IMPORT)) ||
         fail(p, 207, at, "duplicate binding");
}
/* _ = value: what a call gives is not wanted. */
static bool discard(Parser *p) {
  const Span at = p->tok;
  Value v;
  advance(p);
  if (!need(p, '=') || !expression(p, &v, 0))
    return false;
  if (v.type == UNIT)
    return fail(p, 208, v.at, "type mismatch");
  if (v.owner)
    p->temp[p->ntemps++] = v.reg;
  return drop_temps(p, 0, at);
}
static bool store_statement(Parser *p) {
  const Span at = p->tok;
  unsigned id;
  if (word(p, "_"))
    return discard(p);
  if (!name(p, &id))
    return false;
  if (p->kind == '[' && p->bind[id].text)
    return fail(p, 242, at, "bytes of Text cannot be changed");
  if (p->kind == '[' || p->kind == '.') {
    Path path_;
    Access a;
    const bool member_ = p->kind == '.';
    if (member_ && !path(p, id, at, &path_))
      return false;
    const bool opens = !member_ || path_opens(p, &path_);
    if (opens && !subscript(p, id, at, member_ ? &path_ : NULL, &a, 0))
      return false;
    const unsigned op = operator_of(p->kind);
    if (p->kind != '=' && !op)
      return fail(p, 102, p->tok, "unexpected token");
    return opens ? element_store(p, id, at, &a, op)
                 : field_store(p, id, at, &path_, op);
  }
  const unsigned op = operator_of(p->kind);
  if (op || (p->kind == '=' && p->bind[id].type))
    return assignment(p, id, at, op);
  if (!new_name(p, id, at))
    return false;
  p->naming = id + 1;
  unsigned char declared_ = 0;
  if (take(p, ':') && !annotation(p, &declared_))
    return false;
  if (p->kind != '=' && !declared_)
    return fail(p, 102, p->tok, "unexpected token");
  return initial(p, id, at, true, declared_);
}
static bool constant_statement(Parser *p) {
  advance(p);
  const Span at = p->tok;
  unsigned id;
  unsigned char declared_ = 0;
  if (!name(p, &id) || !new_name(p, id, at))
    return false;
  p->naming = id + 1;
  if (take(p, ':') && !annotation(p, &declared_))
    return false;
  if (p->kind != '=')
    return need(p, '=');
  return initial(p, id, at, false, declared_);
}
/* for name in low..high, or in a storage. The bounds and the length are read
   once, before the first turn. */
static bool counting(Parser *p, unsigned depth) {
  Each e = {.at = p->tok};
  advance(p);
  const Span at = p->tok;
  Value v, high;
  const unsigned owners = p->nowners, held = p->nheld, iterated = p->iterated;
  if (!name(p, &e.id) || !new_name(p, e.id, at) || !need(p, TK_IN))
    return false;
  p->lends = true;
  if (!expression(p, &v, 0))
    return false;
  if (take(p, TK_DOTS)) {
    if (v.implied || !within(p, &v, INTEGER))
      return fail(p, 208, v.at, "type mismatch");
    if (!expression(p, &high, 0))
      return false;
    if (!is(p, &high, v.type))
      return fail(p, 208, high.at, "type mismatch");
    /* A first reading has no numbers of an open type. */
    if (!p->contextual && settle(&p->types, v.type) >= OPEN)
      constrain(&p->types, v.type, 1u << U64);
    e.type = v.type;
    e.high = high.reg;
  } else {
    if (v.text)
      return fail(p, 208, v.at, "Text is read by its bytes()");
    if (v.owner) {
      if (!constrain(&p->types, v.type, BUFFERED))
        return fail(p, 208, v.at, "type mismatch");
      if (!take_owner(p, &v, &v.reg))
        return false;
      enroll(p, v.reg);
    } else if (v.implied ? settle(&p->types, v.type) >= TYPE_FIRST &&
                               settle(&p->types, v.type) < OPEN
                         : !constrain(&p->types, v.type, WINDOW))
      return fail(p, 208, v.at, "type mismatch");
    else if (!v.implied) {
      hold(p, &v);
      p->iterated = p->nheld;
    }
    e.items = true;
    e.base = v.reg;
    e.elem = v.elem;
    e.type = U64;
    Inst length = {.op = LEN, .type = U64, .at = v.at, .n = 1};
    length.arg[0] = v.reg;
    if (!push(p, length, &e.high) ||
        !push(p, (Inst){.op = CONSTANT, .type = U64, .at = e.at}, &v.reg))
      return false;
  }
  if (!new_slot(p, fixed(p, e.type), e.at, &e.slot) ||
      !store(p, e.slot, v.reg, e.at))
    return false;
  initialize(p, e.slot);
  if (!loop(p, depth, &e))
    return false;
  p->nheld = held;
  p->iterated = iterated;
  if (p->nowners > owners) {
    if (!drop_owners(p, owners, e.at))
      return false;
    forget_owners(p, owners);
  }
  return true;
}
/* A path that leaves the function or goes around it: `yes` runs on. The block
   for the other path is open afterwards, and joined() goes on behind it. */
typedef struct {
  unsigned head;
  Init init;
  Kept kept;
} Fork;
static bool fork_off(Parser *p, uint32_t condition_, Span at, Fork *f) {
  f->head = p->block;
  close_block(p, BRANCH, condition_, at);
  f->init = p->init;
  save_owners(p, &f->kept);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[f->head].other = p->block;
  return true;
}
static bool fork_back(Parser *p, Span at, const Fork *f) {
  p->init = f->init;
  restore_owners(p, &f->kept);
  p->live = true;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[f->head].to = p->block;
  return true;
}
/* assert condition: a test that fails has the number of the assertion as its
   result. */
static bool assertion(Parser *p) {
  const Span at = p->tok;
  Value c;
  Fork f;
  if (p->asserts == ASSERTIONS)
    return fail(p, 2, at, "assertion limit");
  Inst number = {.op = CONSTANT, .type = U64, .at = at, .value = ++p->asserts};
  uint32_t reg;
  advance(p);
  return expression(p, &c, 0) && require(p, &c, BOOL, c.at) &&
         fork_off(p, c.reg, at, &f) && push(p, number, &reg) &&
         finish(p, reg, at) && fork_back(p, at, &f);
}
/* The member of a result type that says whether it holds: `ok`, a bool, or
   `status`, an enum with a variant Ok. Both results always have a value, and
   mean something if it returns true. */
static bool holds(Parser *p, const Value *v, unsigned t, unsigned *verdict,
                  uint32_t *reg, Span at) {
  const IR *r = p->ir;
  const Type *d = &r->types[t - TYPE_FIRST];
  unsigned ok, status, good;
  *verdict = 0;
  *reg = 0;
  if (!known_name(p, "ok", &ok) || !known_name(p, "status", &status) ||
      !known_name(p, "Ok", &good))
    return false;
  for (unsigned k = 0; k < d->count; k++) {
    const unsigned type_ = r->field_type[d->first + k],
                   name_ = r->field_name[d->first + k];
    if (name_ != (type_ == BOOL ? ok : status) ||
        (type_ != BOOL && !is_enum(r, type_)))
      continue;
    Inst i = {.op = FIELD, .type = (unsigned char)type_, .at = at, .n = 1};
    i.target = k;
    i.arg[0] = v->reg;
    *verdict = k;
    if (!push(p, i, reg))
      return false;
    if (type_ == BOOL)
      return true;
    const Type *e = &r->types[type_ - TYPE_FIRST];
    for (unsigned x = 0; x < e->count; x++)
      if (r->variant_name[e->first + x] == good) {
        Inst want = {.op = CONSTANT, .type = (unsigned char)type_, .at = at};
        want.value = r->variant_value[e->first + x];
        Inst same = {.op = EQ,
                     .type = BOOL,
                     .elem = (unsigned char)type_,
                     .at = at,
                     .n = 2};
        same.arg[0] = *reg;
        return push(p, want, &same.arg[1]) && push(p, same, reg);
      }
  }
  return fail(p, 244, at, "try needs a result with ok or status");
}
bool attempt(Parser *p, Value *out) {
  const Span at = p->tok;
  advance(p);
  Value v, other;
  if (!expression(p, &v, 0))
    return false;
  const unsigned t = decided(&p->types, v.type);
  if (!t || v.owner || !is_struct(p->ir, t))
    return fail(p, 244, at, "try needs a result with ok or status");
  unsigned verdict;
  uint32_t good;
  if (!holds(p, &v, t, &verdict, &good, at))
    return false;
  /* What is left if it holds: the one other member, or all of it. */
  const Type *d = &p->ir->types[t - TYPE_FIRST];
  const unsigned rest = d->count == 2 ? !verdict : MEMBERS;
  const unsigned type_ =
      rest < MEMBERS ? p->ir->field_type[d->first + rest] : t;
  const bool fallback = p->kind == TK_ELSE;
  uint32_t slot = 0;
  Fork f;
  if (fallback && !new_slot(p, (unsigned char)type_, at, &slot))
    return false;
  if (!fork_off(p, good, at, &f))
    return false;
  unsigned bad = 0;
  if (fallback) {
    advance(p);
    if (!expression(p, &other, 0) || !require(p, &other, type_, other.at) ||
        !store(p, slot, other.reg, at))
      return false;
    Kept now;
    save_owners(p, &now);
    if (keeps_more(p, &f.kept) || memcmp(now.bits, f.kept.bits, kept_bytes(p)))
      return fail(p, 226, other.at, "a fallback cannot move an owner");
    bad = p->block;
    close_block(p, JUMP, 0, at);
  } else {
    if (p->result != A_VALUE && p->result != NOTHING_YET)
      return fail(p, 244, at, "the function cannot return this result");
    Value whole_ = v;
    if (p->main || !is(p, &whole_, p->returns))
      return fail(p, 244, at, "the function cannot return this result");
    if (!result(p, &whole_, at))
      return false;
  }
  if (!fork_back(p, at, &f))
    return false;
  *out = (Value){.reg = v.reg, .type = (uint16_t)type_, .at = at};
  if (rest < MEMBERS) {
    Inst i = {.op = FIELD, .type = (unsigned char)type_, .at = at, .n = 1};
    i.target = rest;
    i.arg[0] = v.reg;
    if (!push(p, i, &out->reg))
      return false;
  }
  if (!fallback)
    return true;
  if (!store(p, slot, out->reg, at))
    return false;
  const unsigned yes = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[yes].to = p->ir->blocks[bad].to = p->block;
  return load_slot(p, slot, (uint16_t)type_, at, out);
}
/* A value that can leave the function. A literal alone becomes owned text. */
static bool outcome(Parser *p, Value *v) {
  if (p->kind == TK_TRY)
    return attempt(p, v);
  if (p->kind == TK_TEXT) {
    const Spot at = here_now(p);
    advance(p);
    const bool alone = closes(p) || p->kind == TK_LINE;
    back_to(p, at);
    if (alone)
      return text_value(p, v, 0);
  }
  p->lends = true;
  return expression(p, v, 0);
}
static bool value_statement(Parser *p) {
  Value v = {0};
  const Span at = p->tok;
  if (!outcome(p, &v))
    return false;
  if (v.type == UNIT)
    return ended(p);
  if (!ended(p))
    return false;
  if (!p->tail || !closes(p))
    return fail(p, 241, at, "value is not used");
  return result(p, &v, v.at);
}
bool edition_statement(Parser *p, unsigned depth) {
  const Span at = p->tok;
  const bool tail = p->tail;
  switch (p->kind) {
  case TK_LINE:
    advance(p);
    return true;
  case TK_IF:
    p->tail = tail && ends_function(p);
    if (!conditional(p, depth))
      return false;
    p->tail = tail;
    break;
  case TK_WHILE:
    if (!loop(p, depth, NULL))
      return false;
    break;
  case TK_FOR:
    if (!counting(p, depth))
      return false;
    break;
  case TK_REGION:
    p->tail = false;
    if (!region(p, depth))
      return false;
    p->tail = tail;
    break;
  case TK_CONST:
    return constant_statement(p) && ended(p);
  case TK_RETURN: {
    advance(p);
    if (p->kind == TK_LINE || closes(p))
      return nothing(p, at) && ended(p);
    Value v = {0};
    return outcome(p, &v) && result(p, &v, at) && ended(p);
  }
  case TK_ID:
    if (stores(p))
      return store_statement(p) && ended(p);
    if (p->testing && word(p, "assert"))
      return assertion(p) && ended(p);
    return value_statement(p);
  default:
    return value_statement(p);
  }
  if (p->kind != TK_END)
    return fail(p, 102, p->tok, p->kind ? "unexpected token" : "missing end");
  advance(p);
  return ended(p);
}
