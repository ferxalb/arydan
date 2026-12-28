/* Statements and the control flow they make. A path ends in one place, finish,
   which releases what the function still owns and closes its regions. */
#include "frontend/parser.h"
static bool condition(Parser *p, Value *v) {
  if (!expression(p, v, 0))
    return false;
  return is(p, v, BOOL) || fail(p, 208, v->at, "type mismatch");
}
void declare(Parser *p, unsigned id, Bind b) {
  p->bind[id] = b;
  p->naming = 0;
  p->scope[p->nscope++] = (uint16_t)id;
}

/* From the '{' over the '}', or in the 2026 edition the lines up to the word
   that ends them, which stays the current token. */
bool block(Parser *p, unsigned depth) {
  if (depth > NEST)
    return fail(p, 2, p->tok, "nesting limit");
  if (!p->modern && !need(p, '{'))
    return false;
  unsigned mark = p->nscope, owners = p->nowners;
  if (p->modern && !ended(p))
    return false;
  p->within++;
  while (!closes(p))
    if (!statement(p, depth))
      return false;
  p->within--;
  if (p->nowners > owners) {
    if (p->live && !drop_owners(p, owners, p->tok))
      return false;
    forget_owners(p, owners);
  }
  while (p->nscope > mark)
    p->bind[p->scope[--p->nscope]].type = 0;
  if (!p->modern)
    advance(p);
  return true;
}
/* Binds what the value owns. */
bool adopt(Parser *p, unsigned id, bool mut, const Value *v) {
  Bind b = {.type = v->type,
            .elem = v->elem,
            .text = v->text,
            .mut = mut,
            .owner = true};
  if (!take_owner(p, v, &b.index))
    return false;
  b.root = enroll(p, b.index);
  declare(p, id, b);
  return true;
}
static bool let(Parser *p) {
  advance(p);
  bool mut = take(p, TK_MUT);
  Span at = p->tok;
  unsigned id;
  unsigned char declared_ = 0;
  if (!name(p, &id))
    return false;
  if (p->bind[id].type || p->bind[id].nominal)
    return fail(p, 207, at, "duplicate binding");
  p->naming = id + 1;
  if (take(p, ':') && !annotation(p, &declared_))
    return false;
  return initial(p, id, at, mut, declared_);
}
bool initial(Parser *p, unsigned id, Span at, bool mut,
             unsigned char declared_) {
  Bind b = {.mut = mut};
  Value v = {0};
  bool value = take(p, '=');
  if (value && b.mut && p->kind == TK_BYTES)
    return fail(p, 240, at, "a byte literal cannot be mutable");
  const bool made = value && p->modern && p->kind == TK_TEXT &&
                    (has_holes(p, p->tok) || (mut && set_again(p, id)));
  if (value && !made &&
      (p->kind == TK_ALLOC || p->kind == TK_ARRAY ||
       (p->kind == TK_COPY && !copies_bytes(p)) ||
       ((p->kind == '[' || p->kind == TK_BYTES || p->kind == TK_TEXT ||
         starts_bytes(p)) &&
        literal_alone(p))))
    return new_storage(p, id, b.mut, declared_);
  if (!value && (!b.mut || !declared_))
    return need(p, '=');
  if (!value && owns(&p->types, declared_))
    return fail(p, 221, at, "an owner needs an initial value");
  if (value) {
    p->lends = p->modern;
    if (!(p->modern && p->kind == TK_TRY ? attempt(p, &v)
          : made && text_alone(p)        ? text_value(p, &v, 0)
                                         : expression(p, &v, 0)))
      return false;
    if (v.implied)
      return fail(p, 213, v.at, "owning storage cannot be copied or passed");
    if (declared_ && !is(p, &v, declared_))
      return fail(p, 208, v.at, "type mismatch");
  }
  if (v.type == UNIT)
    return fail(p, 208, v.at, "type mismatch");
  if (v.owner)
    return adopt(p, id, b.mut, &v);
  b.type = declared_ ? declared_ : v.type;
  b.elem = v.elem;
  b.index = v.reg;
  b.root = v.root;
  b.text = v.text;
  /* A window is never replaced, so a name for one is one for good. */
  if (p->modern && settle(&p->types, b.type) == VIEW)
    b.mut = false;
  if (b.mut && !constrain(&p->types, b.type, VALUES))
    return fail(p, 214, at, "a view binding cannot be mutable");
  if (b.mut) {
    if (!new_slot(p, fixed(p, b.type), at, &b.index))
      return false;
    if (value) {
      if (!store(p, b.index, v.reg, at))
        return false;
      initialize(p, b.index);
    }
  }
  declare(p, id, b);
  return true;
}
/* The name is consumed and '=' is the current token. */
bool assignment(Parser *p, unsigned id, Span at, unsigned op) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (b.type == OWN)
    return fail(p, 213, at, "owning storage cannot be reassigned");
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  Span operator_ = p->tok;
  Value v, old = {.at = at};
  if (op && b.owner)
    return fail(p, 208, operator_, "type mismatch");
  if (op && !initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  if (op && !load_slot(p, b.index, b.type, at, &old))
    return false;
  advance(p);
  if (!(p->modern && p->kind == TK_TRY ? attempt(p, &v)
        : p->modern && b.owner && p->kind == TK_TEXT && text_alone(p)
            ? text_value(p, &v, 0)
            : expression(p, &v, 0)))
    return false;
  if (op) {
    if (!combine(p, op, operator_, &old, &v))
      return false;
    v = old;
  }
  if (!is(p, &v, b.type))
    return fail(p, 208, v.at, "type mismatch");
  if (b.text && !v.text)
    return fail(p, 242, v.at, "expected Text");
  if (b.owner) {
    if (!same_elements(p, b.type, v.elem, b.elem))
      return fail(p, 208, v.at, "type mismatch");
    return refill(p, &b, at, &v);
  }
  if (!store(p, b.index, v.reg, at))
    return false;
  initialize(p, b.index);
  return true;
}
/* name.a.b = value: the value, then the struct is read, rebuilt from the inside
   out and stored whole. An owner is changed in place instead. */
bool field_store(Parser *p, unsigned id, Span at, const Path *path_,
                 unsigned op) {
  Bind b = p->bind[id];
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  if (!b.owner && !initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  Span operator_ = p->tok;
  Value v, old = {.at = at};
  if (op && path_->type[path_->n] >= BUFFER)
    return fail(p, 208, operator_, "type mismatch");
  if (op && !path_value(p, id, at, path_, &old))
    return false;
  advance(p);
  if (!(p->modern && p->kind == TK_TEXT ? text_value(p, &v, 0)
                                        : expression(p, &v, 0)))
    return false;
  if (op) {
    if (!combine(p, op, operator_, &old, &v))
      return false;
    v = old;
  }
  if (!receives(p, &v, path_->type[path_->n]))
    return fail(p, 208, v.at, "type mismatch");
  if (path_text(p, path_) && !v.text)
    return fail(p, 242, v.at, "expected Text");
  if (b.owner)
    return !moved_away(p, &b, at) && replace(p, &b, at, path_, &v);
  uint32_t holder[TYPE_NEST], value = v.reg;
  Inst load = {.op = LOAD, .type = path_->type[0], .at = at, .target = b.index};
  if (!push(p, load, &holder[0]))
    return false;
  for (unsigned k = 1; k < path_->n; k++) {
    Inst i = {.op = FIELD,
              .type = path_->type[k],
              .at = at,
              .n = 1,
              .target = path_->member[k - 1]};
    i.arg[0] = holder[k - 1];
    if (!push(p, i, &holder[k]))
      return false;
  }
  for (unsigned k = path_->n; k > 0; k--) {
    Inst i = {.op = INSERT,
              .type = path_->type[k - 1],
              .at = at,
              .n = 2,
              .target = path_->member[k - 1]};
    i.arg[0] = holder[k - 1];
    i.arg[1] = value;
    if (!push(p, i, &value))
      return false;
  }
  return store(p, b.index, value, at);
}
/* name[index] = value or name.a.b[index] = value, with '=' the current token. A
   view in scope freezes the storage it reads until the end of its block. */
bool element_store(Parser *p, unsigned id, Span at, const Access *a,
                   unsigned op) {
  Bind b = p->bind[id];
  /* A parameter that owns its buffer may be written like one that borrows. */
  bool owner_ = b.type == OWN || (b.owner && !b.lend);
  if (!owner_ && !b.lend)
    return fail(p, 215, at, "cannot write through a read-only view");
  if (owner_ && !b.mut)
    return fail(p, 209, at, "binding is not mutable");
  if (a->text)
    return fail(p, 242, at, "bytes of Text cannot be changed");
  if (a->slice)
    return fail(p, 102, p->tok, "unexpected token");
  if (viewed(p, a->root))
    return fail(p, 216, at, "storage is read by a view in scope");
  written(p, a->root);
  Span operator_ = p->tok;
  Value v, old = {.at = at};
  if (op && !element(p, a, at, &old))
    return false;
  advance(p);
  if (!expression(p, &v, 0))
    return false;
  if (op) {
    if (!combine(p, op, operator_, &old, &v))
      return false;
    v = old;
  }
  if (!is(p, &v, a->elem))
    return fail(p, 208, v.at, "type mismatch");
  if (moved_away(p, &b, at))
    return false;
  Inst i = {.op = SET,
            .at = a->at,
            .elem = fixed(p, a->elem),
            .n = 3,
            .target = a->part};
  i.arg[0] = b.index;
  i.arg[1] = a->index;
  i.arg[2] = v.reg;
  return push(p, i, NULL);
}
static bool region_mark(Parser *p, unsigned op, unsigned id, Span at) {
  Inst i = {.op = (unsigned char)op, .at = at, .target = (uint16_t)id};
  return push(p, i, NULL);
}
bool region(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  if (p->ir->nr == REGIONS || p->nopen > NEST)
    return fail(p, 2, at, "region limit");
  unsigned id = ++p->ir->nr;
  if (!region_mark(p, REGION_ENTER, id, at))
    return false;
  p->open[p->nopen++] = (uint16_t)id;
  if (!block(p, depth + 1))
    return false;
  p->nopen--;
  /* A return inside the block has already left the region. */
  return !p->live || region_mark(p, REGION_EXIT, id, at);
}
/* Ends a branch that can fall through. Returns the block to patch, or 0. */
static unsigned leave(Parser *p, Span at) {
  if (!p->live)
    return 0;
  close_block(p, JUMP, 0, at);
  return p->block;
}
bool conditional(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  Value c;
  if (!condition(p, &c))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, c.reg, at);
  Init before = p->init;
  Kept owned, kept;
  save_owners(p, &owned);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = p->block;
  if (!block(p, depth + 1))
    return false;
  /* Without an else the other path owns what it did before. */
  if (p->nowners && p->live && p->kind != TK_ELSE &&
      !drop_except(p, &owned, at))
    return false;
  /* Block 0 is the first entry, so it can never end a branch. */
  unsigned yes = leave(p, at), no = 0;
  Init after = p->init;
  save_owners(p, &kept);
  bool yes_live = p->live, no_live = true, other = false;
  p->init = before;
  restore_owners(p, &owned);
  p->live = true;
  if (take(p, TK_ELSE)) {
    other = true;
    if (!open_block(p, at))
      return false;
    p->ir->blocks[head].other = p->block;
    if (p->kind == TK_IF) {
      if (depth >= NEST)
        return fail(p, 2, p->tok, "nesting limit");
      if (!conditional(p, depth + 1))
        return false;
    } else if (!block(p, depth + 1))
      return false;
    no_live = p->live;
    if (p->nowners && no_live && yes_live && !drop_except(p, &kept, at))
      return false;
    no = leave(p, at);
  }
  if (!other && yes_live && keeps_more(p, &kept)) {
    /* The path around the block releases what the block moved. */
    if (!open_block(p, at))
      return false;
    p->ir->blocks[head].other = p->block;
    if (!drop_except(p, &kept, at))
      return false;
    other = true;
    no = leave(p, at);
  }
  /* The first branch has ended, so a block of its own releases the rest. */
  if (other && yes_live && no_live) {
    Kept both;
    save_owners(p, &both);
    restore_owners(p, &kept);
    if (keeps_more(p, &both)) {
      if (!open_block(p, at))
        return false;
      p->ir->blocks[yes].to = p->block;
      if (!drop_except(p, &both, at))
        return false;
      p->live = true;
      yes = leave(p, at);
    }
  }
  if (yes_live && !no_live)
    restore_owners(p, &kept);
  p->live = yes_live || no_live;
  if (!p->live)
    return true;
  if (!open_block(p, at))
    return false;
  if (!other)
    p->ir->blocks[head].other = p->block;
  if (yes)
    p->ir->blocks[yes].to = p->block;
  if (no)
    p->ir->blocks[no].to = p->block;
  /* Join: intersect the branches that fall through. */
  if (yes_live && no_live)
    /* No slot past the last one made can be set in either branch. */
    for (unsigned w = 0; w < (p->ir->ns - p->fn->slot + 63) / 64; w++)
      p->init.bits[w] &= after.bits[w];
  else if (yes_live)
    p->init = after;
  return true;
}
/* Whether `for` goes on, and what its name is in the block that follows. */
static bool each_goes_on(Parser *p, const Each *e, Value *c) {
  Value high = {.reg = e->high, .type = e->type, .at = e->at};
  *c = (Value){.at = e->at};
  return load_slot(p, e->slot, e->type, e->at, c) &&
         combine(p, LT, e->at, c, &high);
}
static bool each_named(Parser *p, const Each *e) {
  Value v = {.at = e->at};
  if (!load_slot(p, e->slot, e->type, e->at, &v))
    return false;
  if (e->items) {
    Access a = {.base = e->base,
                .index = v.reg,
                .elem = e->elem,
                .part = e->part,
                .at = e->at};
    if (!element(p, &a, e->at, &v))
      return false;
  }
  declare(p, e->id, (Bind){.type = v.type, .index = v.reg});
  return true;
}
static bool each_next(Parser *p, const Each *e) {
  Value v = {.at = e->at}, one = {.type = U64, .at = e->at};
  Inst i = {.op = CONSTANT, .type = U64, .at = e->at, .value = 1};
  uint16_t t = settle(&p->types, e->type);
  if (!load_slot(p, e->slot, e->type, e->at, &v))
    return false;
  if (t < OPEN) {
    one.type = t;
    i.type = (unsigned char)t;
  } else {
    if (!numeral_variable(&p->types, p->ir->count, false, &one.type))
      return fail(p, 2, e->at, "too many terms");
    i.type = 0;
  }
  return push(p, i, &one.reg) && combine(p, ADD, e->at, &v, &one) &&
         store(p, e->slot, v.reg, e->at);
}
bool loop(Parser *p, unsigned depth, const Each *each) {
  Span at = each ? each->at : p->tok;
  const bool tail = p->tail;
  if (!each)
    advance(p);
  unsigned before_loop = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  unsigned header = p->block;
  p->ir->blocks[before_loop].to = header;
  Kept entry, exit;
  save_owners(p, &entry);
  Value c;
  if (!(each ? each_goes_on(p, each, &c) : condition(p, &c)))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, c.reg, at);
  Init before = p->init;
  save_owners(p, &exit);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = p->block;
  p->tail = false;
  if ((each && !each_named(p, each)) || !block(p, depth + 1))
    return false;
  p->tail = tail;
  if (each)
    p->bind[p->scope[--p->nscope]].type = 0;
  if (p->live) {
    /* The next iteration must find what the first one did. */
    for (unsigned k = 0; k < p->nowners; k++)
      if (entry.bits[k / 64] >> (k % 64) & 1 && !keeps(p, k))
        return fail(p, 226, (Span){p->moved[k], p->moved[k] + 4u},
                    "moved again by the next iteration");
    if (p->nowners && !drop_except(p, &entry, at))
      return false;
    if (each && !each_next(p, each))
      return false;
  }
  unsigned back = leave(p, at);
  if (back)
    p->ir->blocks[back].to = header;
  p->init = before;
  restore_owners(p, &exit);
  p->live = true;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].other = p->block;
  return true;
}
/* Leaves the function: the owners that are left, then the open regions. */
bool finish(Parser *p, unsigned value, Span at) {
  if (p->nowners && !drop_owners(p, 0, at))
    return false;
  for (unsigned r = p->nopen; r > 0; r--)
    if (!region_mark(p, REGION_EXIT, p->open[r - 1], at))
      return false;
  close_block(p, RETURN, value, at);
  p->live = false;
  return true;
}
/* The first owner returned by a function without a result type settles that it
   returns one. Later results must agree. */
static bool owned_result(Parser *p, const Value *v) {
  Function *f = p->fn;
  if (p->result != NOTHING_YET)
    return is(p, v, p->returns) &&
           same_elements(p, p->returns, v->elem, p->returns_elem);
  p->returns = f->returns = fixed(p, v->type);
  if (!f->returns) {
    p->returns = variable(&p->types, p->ordinal, RESULT, OWNED);
    if (!is(p, v, p->returns))
      return false;
  } else if (f->returns != HEAP)
    return true;
  p->returns_elem = v->elem;
  f->elem = f->returns ? fixed(p, v->elem) : 0;
  if (f->elem)
    return true;
  p->returns_elem = variable(&p->types, p->ordinal, RESULT_ELEMENT, PRIMITIVE);
  return unify(&p->types, v->elem, p->returns_elem);
}
bool result(Parser *p, Value *v, Span at) {
  if (v->implied && !hand_over(p, v))
    return false;
  /* What a function returns is Text only if all that it returns is. */
  if (p->fn->text >> RESULT & 1 && !v->text && !p->library) {
    if (!(p->fn->inferred >> RESULT & 1))
      return fail(p, 242, v->at, "expected Text");
    p->fn->text &= (uint16_t) ~(1u << RESULT);
  } else if (v->text && p->result == NOTHING_YET)
    p->fn->text |= 1u << RESULT;
  if (p->result == NO_VALUE ||
      !(v->owner ? owned_result(p, v) : is(p, v, p->returns)))
    return fail(p, 208, v->at, "type mismatch");
  p->result = A_VALUE;
  return finish(p, v->reg, at);
}
/* The end of a path that computes nothing: a return without a value, or the
   closing brace. Only a function that has no result type and returns no value
   elsewhere may have one, and it then has no result. */
bool nothing(Parser *p, Span at) {
  /* main and a test of the 2026 edition have ended well then. */
  if (p->modern && p->main) {
    if (at.end <= at.start) /* the end of the source has no width */
      at = p->fn->name;
    if (!counted(p, at))
      return false;
    Inst i = {.op = CONSTANT, .type = U64, .at = at};
    uint32_t zero;
    return push(p, i, &zero) && finish(p, zero, at);
  }
  if (p->result == A_VALUE)
    return fail(p, 104, p->tok, "expected expression");
  p->result = NO_VALUE;
  p->returns = p->fn->returns = UNIT;
  return finish(p, 0, at);
}
static bool reachable(Parser *p) {
  if (p->live)
    return true;
  if (!p->kind)
    return fail(p, 102, p->tok, "unexpected token");
  return fail(p, 212, p->tok, "unreachable code");
}
bool statement(Parser *p, unsigned depth) {
  if (!reachable(p))
    return false;
  if (p->modern)
    return edition_statement(p, depth);
  switch (p->kind) {
  case TK_LET:
    return let(p);
  case TK_IF:
    return conditional(p, depth);
  case TK_WHILE:
    return loop(p, depth, NULL);
  case TK_REGION:
    return region(p, depth);
  case TK_RETURN: {
    Span at = p->tok;
    advance(p);
    if (p->kind == '}' && p->result != A_VALUE)
      return nothing(p, at);
    Value v;
    return expression(p, &v, 0) && result(p, &v, at);
  }
  case TK_ID: {
    Span at = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    if (p->kind == '[') {
      Access a;
      if (!subscript(p, id, at, NULL, &a, 0))
        return false;
      if (p->kind != '=')
        return fail(p, 102, at, "unexpected token");
      return element_store(p, id, at, &a, 0);
    }
    if (p->kind == '.') {
      Path path_;
      Access a;
      if (!path(p, id, at, &path_))
        return false;
      bool opens = path_opens(p, &path_);
      if (opens && !subscript(p, id, at, &path_, &a, 0))
        return false;
      if (p->kind != '=')
        return fail(p, 102, at, "unexpected token");
      return opens ? element_store(p, id, at, &a, 0)
                   : field_store(p, id, at, &path_, 0);
    }
    if (p->kind == '(' || p->kind == TK_PATH)
      return unit_call(p, id, at);
    if (p->kind != '=')
      return fail(p, 102, at, "unexpected token");
    return assignment(p, id, at, 0);
  }
  default:
    return fail(p, 102, p->tok, "unexpected token");
  }
}
/* A function body may end in a tail expression, unlike a nested block. */
bool body(Parser *p) {
  if (p->modern)
    return suite(p);
  if (!need(p, '{'))
    return false;
  while (p->kind != '}') {
    unsigned k = p->kind;
    if (k == TK_LET || k == TK_IF || k == TK_WHILE || k == TK_REGION ||
        k == TK_RETURN) {
      if (!statement(p, 0))
        return false;
      continue;
    }
    if (!reachable(p))
      return false;
    if (k == TK_ID) {
      Span at = p->tok;
      unsigned id;
      if (!name(p, &id))
        return false;
      if (p->kind == '=') {
        if (!assignment(p, id, at, 0))
          return false;
        continue;
      }
      if (p->kind == '[') {
        Access a;
        if (!subscript(p, id, at, NULL, &a, 0))
          return false;
        if (p->kind == '=') {
          if (!element_store(p, id, at, &a, 0))
            return false;
          continue;
        }
        p->ir->terms++;
        if (!terms_fit(p, 0))
          return fail(p, 2, at, "too many terms");
        if (!element(p, &a, at, &p->parsed_value))
          return false;
        p->parsed = true;
      } else if (p->kind == '.') {
        Path path_;
        Access a;
        if (!path(p, id, at, &path_))
          return false;
        bool opens = path_opens(p, &path_);
        if (opens && !subscript(p, id, at, &path_, &a, 0))
          return false;
        if (p->kind == '=') {
          if (!(opens ? element_store(p, id, at, &a, 0)
                      : field_store(p, id, at, &path_, 0)))
            return false;
          continue;
        }
        p->ir->terms += 1 + path_.n;
        if (!terms_fit(p, 0))
          return fail(p, 2, at, "too many terms");
        if (!(opens ? element(p, &a, at, &p->parsed_value)
                    : path_value(p, id, at, &path_, &p->parsed_value)))
          return false;
        p->parsed = true;
      } else {
        p->pending = true;
        p->pending_id = id;
        p->pending_at = at;
      }
    }
    Value v;
    if (!expression(p, &v, 0))
      return false;
    /* A call without a result is a statement. */
    if (v.type == UNIT)
      continue;
    if (!result(p, &v, v.at))
      return false;
    if (!take(p, '}'))
      return fail(p, 105, p->tok, "expected operator or }");
    return true;
  }
  if (p->live && !nothing(p, p->tok))
    return false;
  advance(p);
  return true;
}
