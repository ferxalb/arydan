#include "frontend/parser.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
static bool statement(Parser *, unsigned);
static bool condition(Parser *p, Value *v) {
  if (!expression(p, v, 0))
    return false;
  return is(p, v, BOOL) || fail(p, 208, v->at, "type mismatch");
}
static void declare(Parser *p, unsigned id, Bind b) {
  p->bind[id] = b;
  p->naming = 0;
  p->scope[p->nscope++] = (uint16_t)id;
}
static bool block(Parser *p, unsigned depth) {
  if (depth > NEST)
    return fail(p, 2, p->tok, "nesting limit");
  if (!need(p, '{'))
    return false;
  unsigned mark = p->nscope, owners = p->nowners;
  while (p->kind != '}')
    if (!statement(p, depth))
      return false;
  if (p->nowners > owners) {
    if (p->live && !drop_owners(p, owners, p->tok))
      return false;
    forget_owners(p, owners);
  }
  while (p->nscope > mark)
    p->bind[p->scope[--p->nscope]].type = 0;
  advance(p);
  return true;
}
/* p->cells is the extent of every ARRAY and COPY made so far. */
static bool cells(Parser *p, uint64_t n, Span at) {
  return p->cells + n <= ARRAY_CELLS || fail(p, 2, at, "array element limit");
}
static bool constant(Parser *p, uint64_t value, Span at, uint16_t *out) {
  Inst i = {.op = CONSTANT, .type = U64, .at = at};
  i.value = value;
  return push(p, i, out);
}
/* [a, b, c]: the array is made first, then each element is stored in order. The
   first element names the element type. */
static bool literal(Parser *p, uint16_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  *elem = U64;
  if (!cells(p, 0, at) ||
      !push(p, (Inst){.op = ARRAY, .type = OWN, .elem = U64, .at = at}, out))
    return false;
  uint64_t n = 0;
  if (take(p, ']'))
    return true;
  do {
    Value v;
    Inst i = {.op = SET, .at = at, .n = 3};
    i.arg[0] = *out;
    if (!cells(p, 1, at) || !constant(p, n, at, &i.arg[1]))
      return false;
    if (!expression(p, &v, 0))
      return false;
    if (!n) {
      if (declared(p->ir, settle(&p->types, v.type)))
        return fail(p, 221, v.at, "unsupported element type");
      if (!within(p, &v, PRIMITIVE))
        return fail(p, 208, v.at, "type mismatch");
      *elem = v.type;
      p->ir->ins[*out].elem = fixed(p, v.type);
    } else if (!is(p, &v, *elem))
      return fail(p, 208, v.at, "type mismatch");
    i.elem = fixed(p, *elem);
    i.arg[2] = v.reg;
    if (!push(p, i, NULL))
      return false;
    p->ir->ins[*out].value = ++n;
    p->cells++;
  } while (take(p, ','));
  return need(p, ']');
}
/* The optional `T,` of array(T, n) and alloc(T, n). A name that spells a type
   is an element type only when a comma follows, so alloc(n) keeps its meaning.
 */
bool element_type(Parser *p, uint16_t *out) {
  unsigned t = type_here(p);
  *out = U64;
  if (!t)
    return true;
  Span at = p->tok;
  unsigned kind = p->kind;
  advance(p);
  if (p->kind != ',') {
    p->tok = at;
    p->kind = kind;
    return true;
  }
  advance(p);
  if (!is_primitive(t))
    return fail(p, 221, at, "unsupported element type");
  *out = (uint16_t)t;
  return true;
}
static bool zeroed(Parser *p, uint16_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '(') || !element_type(p, elem))
    return false;
  Span size = p->tok;
  if (p->kind != TK_NUM)
    return fail(p, 104, size, "expected expression");
  uint64_t n = 0;
  unsigned char suffix = 0;
  bool fits = number_value(p, size, &n, &suffix);
  advance(p);
  if (suffix && suffix != U64)
    return fail(p, 208, size, "type mismatch");
  if (!fits || n > ARRAY_CELLS)
    return fail(p, 2, size, "array element limit");
  Inst i = {.op = ARRAY, .type = OWN, .elem = (unsigned char)*elem, .at = at};
  i.value = n;
  if (!need(p, ')') || !cells(p, n, size) || !push(p, i, out))
    return false;
  p->cells += n;
  return true;
}
static bool copied(Parser *p, uint16_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '('))
    return false;
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, where, "unknown local");
  const Inst *s = &p->ir->ins[b.index];
  if (b.type != OWN || s->op == ALLOC)
    return fail(p, 208, where, "type mismatch");
  while (s->op == COPY)
    s = &p->ir->ins[s->arg[0]];
  *elem = b.elem;
  Inst i = {
      .op = COPY, .type = OWN, .elem = fixed(p, b.elem), .at = at, .n = 1};
  i.arg[0] = b.index;
  if (!need(p, ')') || !cells(p, s->value, where) || !push(p, i, out))
    return false;
  p->cells += s->value;
  return true;
}
static bool allocation(Parser *p, uint16_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  if (!p->nopen)
    return fail(p, 217, at, "allocation outside a region");
  if (!need(p, '(') || !element_type(p, elem))
    return false;
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (!is(p, &v, U64))
    return fail(p, 208, v.at, "type mismatch");
  Inst i = {
      .op = ALLOC, .type = OWN, .elem = (unsigned char)*elem, .at = at, .n = 1};
  i.target = p->open[p->nopen - 1];
  i.arg[0] = v.reg;
  return need(p, ')') && push(p, i, out);
}
/* Binds new owning storage. The binding is the only name it ever has. */
static bool owner(Parser *p, unsigned id, bool mut, unsigned char declared_) {
  Bind b = {.type = OWN, .mut = mut};
  if (declared_)
    return fail(p, 208, p->tok, "type mismatch");
  if (++p->ir->terms > TERMS)
    return fail(p, 2, p->tok, "too many terms");
  bool ok = p->kind == TK_ALLOC   ? allocation(p, &b.index, &b.elem)
            : p->kind == TK_ARRAY ? zeroed(p, &b.index, &b.elem)
            : p->kind == TK_COPY  ? copied(p, &b.index, &b.elem)
                                  : literal(p, &b.index, &b.elem);
  if (ok)
    declare(p, id, b);
  return ok;
}
/* Binds a buffer that the value owns. */
static bool adopt(Parser *p, unsigned id, bool mut, const Value *v) {
  Bind b = {.type = HEAP, .elem = v->elem, .mut = mut};
  if (!take_owner(p, v, &b.index))
    return false;
  b.root = enroll(p, b.index);
  declare(p, id, b);
  return true;
}
/* A value type annotation is never followed by a bracket. */
static bool annotation(Parser *p, unsigned char *out) {
  return type(p, out) &&
         (p->kind != '[' || fail(p, 202, p->tok, "expected a type name"));
}
static bool let(Parser *p) {
  advance(p);
  Bind b = {.mut = take(p, TK_MUT)};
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
  Value v = {0};
  bool value = take(p, '=');
  if (value && (p->kind == TK_ALLOC || p->kind == TK_ARRAY ||
                p->kind == TK_COPY || p->kind == '['))
    return owner(p, id, b.mut, declared_);
  if (!value && (!b.mut || !declared_))
    return need(p, '=');
  if (value) {
    if (!expression(p, &v, 0))
      return false;
    if (declared_ && !is(p, &v, declared_))
      return fail(p, 208, v.at, "type mismatch");
  }
  if (v.type == UNIT)
    return fail(p, 208, v.at, "type mismatch");
  if (v.type == HEAP)
    return adopt(p, id, b.mut, &v);
  b.type = declared_ ? declared_ : v.type;
  b.elem = v.elem;
  b.index = v.reg;
  b.root = v.root;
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
static bool assignment(Parser *p, unsigned id, Span at) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (b.type == OWN)
    return fail(p, 213, at, "owning storage cannot be reassigned");
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  advance(p);
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (!is(p, &v, b.type))
    return fail(p, 208, v.at, "type mismatch");
  if (b.type == HEAP) {
    if (!unify(&p->types, v.elem, b.elem))
      return fail(p, 208, v.at, "type mismatch");
    return refill(p, &b, at, &v);
  }
  if (!store(p, b.index, v.reg, at))
    return false;
  initialize(p, b.index);
  return true;
}
/* name.a.b = value: the value, then the struct is read, rebuilt from the inside
   out and stored whole. */
static bool field_store(Parser *p, unsigned id, Span at, const Path *path_) {
  Bind b = p->bind[id];
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  advance(p);
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (!is(p, &v, path_->type[path_->n]))
    return fail(p, 208, v.at, "type mismatch");
  uint16_t holder[TYPE_NEST], value = v.reg;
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
/* name[index] = value, with '=' the current token. A view in scope freezes the
   storage it reads until the end of its block. */
static bool element_store(Parser *p, unsigned id, Span at, const Access *a) {
  Bind b = p->bind[id];
  /* A parameter that owns its buffer may be written like one that borrows. */
  bool owner_ = b.type == OWN || (b.type == HEAP && !b.lend);
  if (!owner_ && !b.lend)
    return fail(p, 215, at, "cannot write through a read-only view");
  if (owner_ && !b.mut)
    return fail(p, 209, at, "binding is not mutable");
  if (a->slice)
    return fail(p, 102, p->tok, "unexpected token");
  if (viewed(p, b.index))
    return fail(p, 216, at, "storage is read by a view in scope");
  written(p, b.index);
  advance(p);
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (!is(p, &v, b.elem))
    return fail(p, 208, v.at, "type mismatch");
  if (moved_away(p, &b, at))
    return false;
  Inst i = {.op = SET, .at = a->at, .elem = fixed(p, b.elem), .n = 3};
  i.arg[0] = b.index;
  i.arg[1] = a->index;
  i.arg[2] = v.reg;
  return push(p, i, NULL);
}
static bool region_mark(Parser *p, unsigned op, unsigned id, Span at) {
  Inst i = {.op = (unsigned char)op, .at = at, .target = (uint16_t)id};
  return push(p, i, NULL);
}
static bool region(Parser *p, unsigned depth) {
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
static bool conditional(Parser *p, unsigned depth) {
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
  p->ir->blocks[head].to = (uint16_t)p->block;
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
    p->ir->blocks[head].other = (uint16_t)p->block;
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
    p->ir->blocks[head].other = (uint16_t)p->block;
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
      p->ir->blocks[yes].to = (uint16_t)p->block;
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
    p->ir->blocks[head].other = (uint16_t)p->block;
  if (yes)
    p->ir->blocks[yes].to = (uint16_t)p->block;
  if (no)
    p->ir->blocks[no].to = (uint16_t)p->block;
  /* Join: intersect the branches that fall through. */
  if (yes_live && no_live)
    /* No slot past the last one made can be set in either branch. */
    for (unsigned w = 0; w < (p->ir->ns + 63) / 64; w++)
      p->init.bits[w] &= after.bits[w];
  else if (yes_live)
    p->init = after;
  return true;
}
static bool loop(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  unsigned before_loop = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  unsigned header = p->block;
  p->ir->blocks[before_loop].to = (uint16_t)header;
  Kept entry, exit;
  save_owners(p, &entry);
  Value c;
  if (!condition(p, &c))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, c.reg, at);
  Init before = p->init;
  save_owners(p, &exit);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = (uint16_t)p->block;
  if (!block(p, depth + 1))
    return false;
  if (p->live) {
    /* The next iteration must find what the first one did. */
    for (unsigned k = 0; k < p->nowners; k++)
      if (entry.bits[k / 64] >> (k % 64) & 1 && !keeps(p, k))
        return fail(p, 226, (Span){p->moved[k], p->moved[k] + 4u},
                    "moved again by the next iteration");
    if (p->nowners && !drop_except(p, &entry, at))
      return false;
  }
  unsigned back = leave(p, at);
  if (back)
    p->ir->blocks[back].to = (uint16_t)header;
  p->init = before;
  restore_owners(p, &exit);
  p->live = true;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].other = (uint16_t)p->block;
  return true;
}
/* Leaves the function: the owners that are left, then the open regions. */
static bool finish(Parser *p, unsigned value, Span at) {
  if (p->nowners && !drop_owners(p, 0, at))
    return false;
  for (unsigned r = p->nopen; r > 0; r--)
    if (!region_mark(p, REGION_EXIT, p->open[r - 1], at))
      return false;
  close_block(p, RETURN, value, at);
  p->live = false;
  return true;
}
/* The first owned buffer returned by a function without a result type settles
   that it returns one. Later results must agree. */
static bool owned_result(Parser *p, const Value *v) {
  Function *f = p->fn;
  if (p->result == NOTHING_YET) {
    p->returns = f->returns = HEAP;
    p->returns_elem = v->elem;
    f->elem = fixed(p, v->elem);
    if (!f->elem) {
      p->returns_elem =
          variable(&p->types, p->ir->nf, RESULT_ELEMENT, PRIMITIVE);
      return unify(&p->types, v->elem, p->returns_elem);
    }
    return true;
  }
  return p->returns == HEAP && unify(&p->types, v->elem, p->returns_elem);
}
static bool result(Parser *p, const Value *v, Span at) {
  if (p->result == NO_VALUE ||
      !(v->type == HEAP ? owned_result(p, v) : is(p, v, p->returns)))
    return fail(p, 208, v->at, "type mismatch");
  p->result = A_VALUE;
  return finish(p, v->reg, at);
}
/* The end of a path that computes nothing: a return without a value, or the
   closing brace. Only a function that has no result type and returns no value
   elsewhere may have one, and it then has no result. */
static bool nothing(Parser *p, Span at) {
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
static bool statement(Parser *p, unsigned depth) {
  if (!reachable(p))
    return false;
  switch (p->kind) {
  case TK_LET:
    return let(p);
  case TK_IF:
    return conditional(p, depth);
  case TK_WHILE:
    return loop(p, depth);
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
      if (!subscript(p, id, at, &a, 0))
        return false;
      if (p->kind != '=')
        return fail(p, 102, at, "unexpected token");
      return element_store(p, id, at, &a);
    }
    if (p->kind == '.') {
      Path path_;
      if (!path(p, id, at, &path_))
        return false;
      if (p->kind != '=')
        return fail(p, 102, at, "unexpected token");
      return field_store(p, id, at, &path_);
    }
    if (p->kind == '(')
      return unit_call(p, id, at);
    if (p->kind != '=')
      return fail(p, 102, at, "unexpected token");
    return assignment(p, id, at);
  }
  default:
    return fail(p, 102, p->tok, "unexpected token");
  }
}
/* A function body may end in a tail expression, unlike a nested block. */
static bool body(Parser *p) {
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
        if (!assignment(p, id, at))
          return false;
        continue;
      }
      if (p->kind == '[') {
        Access a;
        if (!subscript(p, id, at, &a, 0))
          return false;
        if (p->kind == '=') {
          if (!element_store(p, id, at, &a))
            return false;
          continue;
        }
        if (++p->ir->terms > TERMS)
          return fail(p, 2, at, "too many terms");
        if (!element(p, &a, at, &p->parsed_value))
          return false;
        p->parsed = true;
      } else if (p->kind == '.') {
        Path path_;
        if (!path(p, id, at, &path_))
          return false;
        if (p->kind == '=') {
          if (!field_store(p, id, at, &path_))
            return false;
          continue;
        }
        p->ir->terms += 1 + path_.n;
        if (p->ir->terms > TERMS)
          return fail(p, 2, at, "too many terms");
        if (!path_value(p, id, at, &path_, path_.n, &p->parsed_value))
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
/* The word `own` before a type. It is an ordinary name anywhere else, also
   where a declared type has it. */
static bool own_word(Parser *p) {
  if (p->kind != TK_ID || !word(p, "own"))
    return false;
  Span at = p->tok;
  advance(p);
  if (p->kind == TK_ID)
    return true;
  p->tok = at;
  p->kind = TK_ID;
  return false;
}
/* T[] after `mut` or `own`. */
static bool elements(Parser *p, unsigned char *elem) {
  Span where = p->tok;
  if (!type(p, elem) || !need(p, '[') || !need(p, ']'))
    return false;
  return is_primitive(*elem) || fail(p, 221, where, "unsupported element type");
}
/* name, name: type, name: T[], name: mut T[] or name: own T[]. Without a type
   the uses of the parameter and its callers decide both type and access. */
static bool parameter(Parser *p) {
  Span at = p->tok;
  unsigned id, position = p->fn->arity;
  Inst i = {.op = PARAM, .at = at};
  Bind b = {0};
  if (!name(p, &id))
    return false;
  if (p->bind[id].type || p->bind[id].nominal)
    return fail(p, 207, at, "duplicate binding");
  if (p->kind == ',' || p->kind == ')') {
    if (p->owned >> position & 1)
      b.type = i.type = HEAP;
    else
      b.type = variable(&p->types, p->ir->nf, position, ANY);
    b.elem = variable(&p->types, p->ir->nf, ELEMENT + position, PRIMITIVE);
    b.lend = true;
    p->fn->inferred |= (uint16_t)(1u << position);
  } else {
    if (!need(p, ':'))
      return false;
    bool own = own_word(p);
    b.lend = !own && take(p, TK_MUT);
    Span where = p->tok;
    if (own) {
      if (!elements(p, &i.elem))
        return false;
      b.elem = i.elem;
      i.type = HEAP;
      b.lend = true;
    } else if (!type(p, &i.type))
      return false;
    else if (b.lend && p->kind != '[')
      return need(p, '[');
    else if (take(p, '[')) {
      if (!need(p, ']'))
        return false;
      if (!is_primitive(i.type))
        return fail(p, 221, where, "unsupported element type");
      b.elem = i.elem = i.type;
      i.type = b.lend ? LOAN : VIEW;
    }
    b.type = i.type == LOAN ? VIEW : i.type;
  }
  if (!push(p, i, &b.index))
    return false;
  b.root = b.type == HEAP ? enroll(p, b.index) : b.index;
  declare(p, id, b);
  return true;
}
/* The body has shown which parameters are written or lent on. */
static void access_modes(Parser *p) {
  for (unsigned x = 0; x < p->fn->arity; x++)
    if (p->exclusive >> x & 1 && p->ir->ins[p->fn->first + x].type != HEAP)
      p->ir->ins[p->fn->first + x].type = LOAN;
}
/* Struct values whose type was open when they were made could not be counted
   then, so a program with open types is counted again as a whole. */
static bool members_fit(Parser *p) {
  const IR *r = p->ir;
  if (!p->types.used || !r->nt)
    return true;
  unsigned members = 0;
  for (unsigned s = 0; s < r->ns; s++)
    if (is_struct(r, r->slots[s]))
      members += p->layout.type[r->slots[s] - TYPE_FIRST].leaves;
  if (members > AGG_CELLS)
    return fail(p, 2, r->f[r->nf - 1].name, "aggregate storage limit");
  for (unsigned j = 0; j < r->count; j++) {
    const Inst *i = &r->ins[j];
    if (is_struct(r, i->type))
      members += p->layout.type[i->type - TYPE_FIRST].leaves;
    if (members > AGG_CELLS)
      return fail(p, 2, i->at, "aggregate storage limit");
  }
  return true;
}
static bool same_text(const Parser *p, Span a, Span b) {
  return a.end - a.start == b.end - b.start &&
         !memcmp(p->src + a.start, p->src + b.start, a.end - a.start);
}
/* name: type, ... } of a struct. */
static bool fields(Parser *p, Type *t) {
  IR *r = p->ir;
  t->first = (uint16_t)r->nfields;
  while (p->kind != '}') {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    for (unsigned j = t->first; j < r->nfields; j++)
      if (r->field_name[j] == id)
        return fail(p, 207, where, "duplicate field");
    if (!need(p, ':'))
      return false;
    if (p->kind == TK_ID && same_text(p, p->tok, t->name))
      return fail(p, 221, p->tok, "recursive type");
    unsigned char ft;
    if (!type(p, &ft))
      return false;
    if (p->kind == '[')
      return fail(p, 221, p->tok, "unsupported field type");
    if (t->count == MEMBERS || r->nfields == FIELDS)
      return fail(p, 2, where, "field limit");
    r->field_type[r->nfields] = ft;
    r->field_name[r->nfields++] = (uint16_t)id;
    t->count++;
    if (!take(p, ','))
      break;
  }
  return need(p, '}');
}
/* Variant = discriminant, ... } of an enum. */
static bool variants(Parser *p, Type *t) {
  IR *r = p->ir;
  t->first = (uint16_t)r->nvariants;
  while (p->kind != '}') {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    for (unsigned j = t->first; j < r->nvariants; j++)
      if (r->variant_name[j] == id)
        return fail(p, 207, where, "duplicate variant");
    if (!need(p, '='))
      return false;
    Span digits = p->tok;
    if (p->kind != TK_NUM)
      return fail(p, 104, digits, "expected expression");
    uint64_t value = 0;
    unsigned char suffix = 0;
    bool fits = number_value(p, digits, &value, &suffix);
    advance(p);
    if (suffix && suffix != t->backing)
      return fail(p, 208, digits, "type mismatch");
    if (!fits || value > type_mask(t->backing))
      return fail(p, 203, digits, "literal outside its type");
    for (unsigned j = t->first; j < r->nvariants; j++)
      if (r->variant_value[j] == value)
        return fail(p, 222, digits, "duplicate discriminant");
    if (r->nvariants == VARIANTS)
      return fail(p, 2, where, "variant limit");
    r->variant_name[r->nvariants] = (uint16_t)id;
    r->variant_value[r->nvariants++] = value;
    t->count++;
    if (!take(p, ','))
      break;
  }
  return need(p, '}');
}
/* struct Name { ... } or enum Name: backing { ... } */
static bool declaration(Parser *p) {
  IR *r = p->ir;
  bool record = word(p, "struct");
  advance(p);
  Span where = p->tok;
  unsigned spelled = type_here(p), id;
  if (!name(p, &id))
    return false;
  if (spelled || p->bind[id].nominal || resolve(r, id) >= 0)
    return fail(p, 207, where, "duplicate type name");
  if (r->nt == TYPES)
    return fail(p, 2, where, "type limit");
  unsigned k = r->nt;
  Type *t = &r->types[k];
  *t = (Type){
      .name = where, .symbol = (uint16_t)id, .kind = record ? STRUCT : ENUM};
  if (!record) {
    if (!need(p, ':'))
      return false;
    Span at = p->tok;
    if (!type(p, &t->backing))
      return false;
    if (!is_integer(t->backing) || is_signed(t->backing))
      return fail(p, 221, at, "enum backing type must be unsigned");
  }
  if (!need(p, '{') || !(record ? fields(p, t) : variants(p, t)))
    return false;
  if (!t->count)
    return fail(p, 221, where, "empty type");
  r->nt = k + 1;
  switch (layout_type(r, k, &p->layout)) {
  case LAYOUT_OK:
    break;
  case LAYOUT_SIZE:
    return fail(p, 2, where, "aggregate size limit");
  case LAYOUT_DEPTH:
    return fail(p, 2, where, "type nesting limit");
  default:
    return fail(p, 221, where, "unsupported field type");
  }
  p->bind[id].nominal = (unsigned char)(TYPE_FIRST + k);
  return true;
}
/* The parameters, the result type and the body, from just after the name. */
static bool definition(Parser *p, bool main_name) {
  IR *r = p->ir;
  Function *f = p->fn;
  if (!need(p, '('))
    return false;
  while (p->nscope)
    p->bind[p->scope[--p->nscope]].type = 0;
  memset(&p->init, 0, sizeof p->init);
  forget_owners(p, 0);
  p->nopen = 0;
  p->live = true;
  if (!open_block(p, f->name))
    return false;
  if (!take(p, ')')) {
    do {
      if (f->arity == ARGS)
        return fail(p, 206, p->tok, "parameter limit");
      if (!parameter(p))
        return false;
      f->arity++;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (main_name && f->arity)
    return fail(p, 206, f->name, "main takes no arguments");
  p->result = A_VALUE;
  if (take(p, TK_ARROW)) {
    Span returns = p->tok;
    bool own = own_word(p);
    if (own ? !elements(p, &f->elem) : !annotation(p, &f->returns))
      return false;
    if (own)
      f->returns = HEAP;
    if (main_name && f->returns != U64)
      return fail(p, 202, returns, "expected u64");
    p->returns = f->returns;
    p->returns_elem = f->elem;
  } else {
    f->inferred |= 1u << RESULT;
    if (main_name)
      p->returns = f->returns = U64;
    else {
      p->returns = variable(&p->types, r->nf, RESULT, VALUES);
      p->result = NOTHING_YET;
    }
  }
  p->exclusive = 0;
  return body(p);
}
/* Reads a definition again each time it turns out to move a parameter that has
   no type, now as an owner. Every reading finds another one, so there are at
   most ARGS + 1. What a reading left in the IR is undone. What it settled about
   earlier functions stays, because the next reading adds the same constraints
   again, and an earlier function's variable never names a later one's. */
static bool settled(Parser *p, bool main_name) {
  IR *r = p->ir;
  const Function f = *p->fn;
  const Span tok = p->tok;
  const unsigned kind = p->kind, terms = r->terms, regions = r->nr,
                 operands = r->noperands, members = p->members;
  const uint64_t cells_ = p->cells;
  p->owned = 0;
  while (!definition(p, main_name)) {
    if (!p->again)
      return false;
    p->again = false;
    *p->fn = f;
    p->tok = tok;
    p->kind = kind;
    r->count = f.first;
    r->nb = f.block;
    r->ns = f.slot;
    r->terms = terms;
    r->nr = regions;
    r->noperands = operands;
    p->members = members;
    p->cells = cells_;
    p->nheld = 0;
    p->naming = 0;
    p->pending = p->parsed = false;
  }
  return true;
}
static bool function(Parser *p, bool *main_seen) {
  IR *r = p->ir;
  if (r->nf == FUNCS)
    return fail(p, 2, p->tok, "function limit");
  Span start = p->tok;
  if (!need(p, TK_FN))
    return false;
  if (r->nf && !p->kind)
    return fail(p, 102, start, "incomplete declaration");
  Function *f = &r->f[r->nf];
  *f = (Function){0};
  f->name = p->tok;
  f->first = r->count;
  f->block = r->nb;
  f->slot = r->ns;
  p->fn = f;
  bool main_name = word(p, "main");
  if (!name(p, &f->symbol))
    return false;
  if (resolve(r, f->symbol) >= 0 || p->bind[f->symbol].nominal)
    return fail(p, 207, f->name, "duplicate function");
  if (main_name) {
    *main_seen = true;
    r->main_id = r->nf;
  }
  if (!settled(p, main_name))
    return false;
  access_modes(p);
  f->end = r->count;
  f->block_end = r->nb;
  f->slot_end = r->ns;
  r->nf++;
  return true;
}
static bool file(Parser *p) {
  IR *r = p->ir;
  bool main_seen = false;
  if (!utf8(p))
    return false;
  advance(p);
  do {
    /* struct and enum are words only here, so they remain ordinary names. */
    bool types = p->kind == TK_ID && (word(p, "struct") || word(p, "enum"));
    if (!(types ? declaration(p) : function(p, &main_seen)))
      return false;
  } while (p->kind);
  if (!main_seen)
    return fail(p, 201, r->nf ? r->f[0].name : r->types[0].name,
                "missing main");
  Span open;
  if (!elaborate(&p->types, r, &open))
    return fail(p, 224, open, "type cannot be inferred");
  return members_fit(p);
}
bool parse(IR *ir, const unsigned char *src, Error *err) {
  ir->nf = ir->count = ir->nb = ir->ns = ir->nr = ir->main_id = ir->terms = 0;
  ir->nt = ir->nfields = ir->nvariants = ir->noperands = 0;
  Parser *p = malloc(sizeof *p);
  if (!p) {
    *err = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  memset(p, 0, offsetof(Parser, names));
  memset(p->index, 0, sizeof p->index);
  p->types.used = false;
  p->types.ir = p->ir = ir;
  p->src = src;
  p->err = err;
  bool ok = file(p) && !err->code;
  free(p);
  return ok;
}
