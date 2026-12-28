#include "frontend/parser.h"
static bool spelled(const Parser *p, unsigned id, const char *s) {
  Span a = p->names[id];
  size_t n = a.end - a.start;
  return strlen(s) == n && !memcmp(p->src + a.start, s, n);
}
/* The value of a field. In the 2026 edition a literal can be owned text, and an
   owner that is only named does not change hands. */
static bool member_given(Parser *p, unsigned type_, unsigned k, Value *v,
                         unsigned depth) {
  const bool literal_ =
      p->modern && p->kind == TK_TEXT && type_ == BUFFER + U8;
  if (!(literal_ ? text_value(p, v, depth + 1) : expression(p, v, depth + 1)))
    return false;
  return !(p->front->text_field[k / 64] >> (k % 64) & 1) || v->text ||
         fail(p, 242, v->at, "expected Text");
}
/* Name { field: value, ... }, or Name(field: value, ...) in the 2026 edition.
   Values are evaluated in written order. */
static bool construction(Parser *p, unsigned t, Span at, Value *out,
                         unsigned depth) {
  const Type *d = declared(p->ir, t);
  if (!d || d->kind != STRUCT)
    return fail(p, 208, at, "type mismatch");
  uint32_t value[MEMBERS];
  bool given[MEMBERS] = {false};
  const unsigned closer = p->modern ? ')' : '}';
  advance(p);
  while (p->kind != closer) {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    int k = member(p, d, id);
    if (k < 0)
      return fail(p, 219, where, "unknown field or variant");
    if (given[k])
      return fail(p, 207, where, "duplicate field");
    Value v;
    if (!need(p, ':') ||
        !member_given(p, p->ir->field_type[d->first + (unsigned)k],
                      d->first + (unsigned)k, &v, depth))
      return false;
    if (!receives(p, &v, p->ir->field_type[d->first + (unsigned)k]))
      return fail(p, 208, v.at, "type mismatch");
    value[k] = v.reg;
    given[k] = true;
    if (!take(p, ','))
      break;
  }
  if (!need(p, closer))
    return false;
  for (unsigned k = 0; k < d->count; k++)
    if (!given[k])
      return fail(p, 220, at, "missing field");
  return make_struct(p, t, at, value, out);
}
bool make_struct(Parser *p, unsigned t, Span at, const uint32_t *value,
                 Value *out) {
  const Type *d = declared(p->ir, t);
  if (p->ir->noperands - p->operands_base + d->count > OPERANDS)
    return fail(p, 2, at, "operand limit");
  Inst i = {.op = MAKE,
            .type = (unsigned char)t,
            .at = at,
            .n = (unsigned char)d->count};
  i.arg[0] = p->ir->noperands;
  IR *r = p->ir;
  if (r->noperands + d->count > PROGRAM_OPERANDS)
    return fail(p, 2, at, "operand limit");
  if (!ir_grow((void **)&r->operands, &r->cap.operands, r->noperands + d->count,
               sizeof *r->operands))
    return fail(p, 4, at, "allocation failed");
  memcpy(r->operands + r->noperands, value, d->count * sizeof *value);
  p->ir->noperands += d->count;
  return p->owning && owns(&p->types, (uint16_t)t)
             ? new_owner(p, i, (uint16_t)t, 0, out)
             : emit(p, i, out);
}
/* Name::Variant */
static bool variant(Parser *p, unsigned t, Span at, Value *out) {
  const Type *d = declared(p->ir, t);
  if (!d || d->kind != ENUM)
    return fail(p, 208, at, "type mismatch");
  advance(p);
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  int k = member(p, d, id);
  if (k < 0)
    return fail(p, 219, where, "unknown field or variant");
  Inst i = {.op = CONSTANT, .type = (unsigned char)t, .at = at};
  i.value = p->ir->variant_value[d->first + (unsigned)k];
  return emit(p, i, out);
}
/* The types that convert to this one, whether or not every value survives it.
   An enum converts only from its backing type, an integer from every integer
   and from the enums it backs. */
static unsigned convertible(const IR *ir, unsigned to) {
  if (is_integer(to))
    return INTEGER | backed_by(to);
  return is_enum(ir, to) ? 1u << ir->types[to - TYPE_FIRST].backing : 0;
}
bool convert(Parser *p, unsigned char t, Span at, Value *v, Value *out) {
  if (!within(p, v, convertible(p->ir, t)))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = CAST, .type = t, .at = at, .n = 1, .elem = fixed(p, v->type)};
  i.arg[0] = v->reg;
  return emit(p, i, out);
}
/* A transfer between a standard stream and a parameter that is a slice of u8.
   Reading writes to its elements, as any store does. */
static bool host_operation(Parser *p, unsigned op, Span at, Value *out,
                           unsigned depth) {
  Value bytes;
  if (!expression(p, &bytes, depth + 1) || !need(p, ')'))
    return false;
  if (!require(p, &bytes, VIEW, bytes.at) || !unify(&p->types, bytes.elem, U8))
    return fail(p, 208, bytes.at, "type mismatch");
  if (op == READ_IN)
    written(p, bytes.root);
  Inst i = {.op = (unsigned char)op, .type = U64, .at = at, .n = 1};
  i.arg[0] = bytes.reg;
  return emit(p, i, out);
}
/* The operations on arguments, files, sockets and the clock: nothing, one slice
   of bytes, or a number or bytes and then bytes that are read or written. */
static bool access_operation(Parser *p, unsigned op, Span at, Value *out,
                             unsigned depth) {
  const bool number = op == ARG_GET || (op >= NET_LISTEN && op <= NET_WRITABLE),
             writes = op != CREATE_FILE && op != NET_READABLE &&
                      op != NET_WRITABLE && op != NET_SEND;
  Inst i = {.op = (unsigned char)op, .type = U64, .at = at};
  if (op == ARG_COUNT || op == CLOCK)
    return need(p, ')') && emit(p, i, out);
  Value first, bytes;
  if (!expression(p, &first, depth + 1) ||
      !require(p, &first, number ? U64 : VIEW, first.at))
    return false;
  if (op == NET_CLOSE)
    bytes = first;
  else if (!need(p, ',') || !expression(p, &bytes, depth + 1) ||
           !require(p, &bytes, VIEW, bytes.at))
    return false;
  if (!need(p, ')'))
    return false;
  if ((!number && !unify(&p->types, first.elem, U8)) ||
      !unify(&p->types, bytes.elem, U8))
    return fail(p, 208, bytes.at, "type mismatch");
  if (writes)
    written(p, bytes.root);
  i.n = op == NET_CLOSE ? 1 : 2;
  i.arg[0] = first.reg;
  i.arg[1] = op == NET_CLOSE ? 0 : bytes.reg;
  return emit(p, i, out);
}
/* Scalable network/DNS/TLS primitives (std::netx, EryIR 13). */
static bool netx_operation(Parser *p, unsigned op, Span at, Value *out,
                           unsigned depth) {
  Inst i = {.op = (unsigned char)op, .type = U64, .at = at};
  Value a, b, c;
  switch (op) {
  case NETX_BIND:
  case NETX_CONNECT:
    if (!expression(p, &a, depth + 1) || !require(p, &a, VIEW, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, U64, b.at) || !need(p, ',') ||
        !expression(p, &c, depth + 1) || !require(p, &c, U64, c.at) ||
        !need(p, ')'))
      return false;
    if (!unify(&p->types, a.elem, U8))
      return fail(p, 208, a.at, "type mismatch");
    i.n = 3;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    i.arg[2] = c.reg;
    return emit(p, i, out);
  case NETX_ACCEPT:
    if (!expression(p, &a, depth + 1) || !require(p, &a, U64, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, U64, b.at) || !need(p, ')'))
      return false;
    i.n = 2;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    return emit(p, i, out);
  case NETX_RECV:
  case NETX_WAIT:
  case NETX_SEND:
    if (!expression(p, &a, depth + 1) || !require(p, &a, U64, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, VIEW, b.at) || !need(p, ')'))
      return false;
    if (!unify(&p->types, b.elem, U8))
      return fail(p, 208, b.at, "type mismatch");
    if (op != NETX_SEND)
      written(p, b.root);
    i.n = 2;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    return emit(p, i, out);
  case NETX_CTL:
    if (!expression(p, &a, depth + 1) || !require(p, &a, U64, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, U64, b.at) || !need(p, ',') ||
        !expression(p, &c, depth + 1) || !require(p, &c, U64, c.at) ||
        !need(p, ')'))
      return false;
    i.n = 3;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    i.arg[2] = c.reg;
    return emit(p, i, out);
  case NETX_TLS_CONFIG:
    if (!expression(p, &a, depth + 1) || !require(p, &a, U64, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, VIEW, b.at) || !need(p, ',') ||
        !expression(p, &c, depth + 1) || !require(p, &c, VIEW, c.at) ||
        !need(p, ')'))
      return false;
    if (!unify(&p->types, b.elem, U8) || !unify(&p->types, c.elem, U8))
      return fail(p, 208, at, "type mismatch");
    i.n = 3;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    i.arg[2] = c.reg;
    return emit(p, i, out);
  default: /* NETX_RESOLVE */
    if (!expression(p, &a, depth + 1) || !require(p, &a, VIEW, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, VIEW, b.at) || !need(p, ')'))
      return false;
    if (!unify(&p->types, a.elem, U8) || !unify(&p->types, b.elem, U8))
      return fail(p, 208, at, "type mismatch");
    written(p, b.root);
    i.n = 2;
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    return emit(p, i, out);
  }
}
/* A copy of all bytes of one parameter into another one, if they fit there. */
static bool bulk_operation(Parser *p, Span at, Value *out, unsigned depth) {
  Value to, place, from;
  if (!expression(p, &to, depth + 1) || !require(p, &to, VIEW, to.at) ||
      !need(p, ',') || !expression(p, &place, depth + 1) ||
      !require(p, &place, U64, place.at) || !need(p, ',') ||
      !expression(p, &from, depth + 1) || !require(p, &from, VIEW, from.at) ||
      !need(p, ')'))
    return false;
  if (!unify(&p->types, to.elem, U8) || !unify(&p->types, from.elem, U8))
    return fail(p, 208, at, "type mismatch");
  written(p, to.root);
  Inst i = {.op = PUT_BYTES, .type = BOOL, .at = at, .n = 3};
  i.arg[0] = to.reg;
  i.arg[1] = place.reg;
  i.arg[2] = from.reg;
  return emit(p, i, out);
}
/* Read-only bulk byte searches, counts and comparisons on byte parameters. */
static bool bulk_read_operation(Parser *p, unsigned op, Span at, Value *out,
                                unsigned depth) {
  Value a, b, c;
  if (op == FIND_BYTE || op == COUNT_BYTE) {
    if (!expression(p, &a, depth + 1) || !require(p, &a, VIEW, a.at) ||
        !need(p, ',') || !expression(p, &b, depth + 1) ||
        !require(p, &b, U8, b.at) || !need(p, ',') ||
        !expression(p, &c, depth + 1) || !require(p, &c, U64, c.at) ||
        !need(p, ')'))
      return false;
    if (!unify(&p->types, a.elem, U8))
      return fail(p, 208, at, "type mismatch");
    Inst i = {.op = (unsigned char)op, .type = U64, .at = at, .n = 3};
    i.arg[0] = a.reg;
    i.arg[1] = b.reg;
    i.arg[2] = c.reg;
    return emit(p, i, out);
  }
  if (!expression(p, &a, depth + 1) || !require(p, &a, VIEW, a.at) ||
      !need(p, ',') || !expression(p, &b, depth + 1) ||
      !require(p, &b, VIEW, b.at) || !need(p, ')'))
    return false;
  if (!unify(&p->types, a.elem, U8) || !unify(&p->types, b.elem, U8))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)op, .type = BOOL, .at = at, .n = 2};
  i.arg[0] = a.reg;
  i.arg[1] = b.reg;
  return emit(p, i, out);
}
/* The builtin a call names when no earlier function has that name. The '(' is
   consumed. Returns false through *known when it is no builtin. */
static bool builtin(Parser *p, unsigned id, Span at, Value *out, unsigned depth,
                    bool *known) {
  unsigned op = spelled(p, id, "cast")           ? CAST
                : spelled(p, id, "sizeof")       ? SIZE_OF
                : spelled(p, id, "alignof")      ? ALIGN_OF
                : spelled(p, id, "wrapping_add") ? WADD
                : spelled(p, id, "wrapping_sub") ? WSUB
                : spelled(p, id, "wrapping_mul") ? WMUL
                : spelled(p, id, "own")          ? NEW
                : spelled(p, id, "move")         ? MOVE
                                                 : 0;
  if (!op && p->library)
    op = spelled(p, id, "host_read")          ? READ_IN
         : spelled(p, id, "host_write")       ? WRITE_OUT
         : spelled(p, id, "host_error")       ? WRITE_ERR
         : spelled(p, id, "host_arguments")   ? ARG_COUNT
         : spelled(p, id, "host_argument")    ? ARG_GET
         : spelled(p, id, "host_read_file")   ? READ_FILE
         : spelled(p, id, "host_create_file") ? CREATE_FILE
         : spelled(p, id, "host_clock")       ? CLOCK
         : spelled(p, id, "host_listen")      ? NET_LISTEN
         : spelled(p, id, "host_connect")     ? NET_CONNECT
         : spelled(p, id, "host_wait")        ? NET_WAIT
         : spelled(p, id, "host_readable")    ? NET_READABLE
         : spelled(p, id, "host_writable")    ? NET_WRITABLE
         : spelled(p, id, "host_accept")      ? NET_ACCEPT
         : spelled(p, id, "host_receive")     ? NET_RECEIVE
         : spelled(p, id, "host_send")        ? NET_SEND
         : spelled(p, id, "host_close")       ? NET_CLOSE
         : spelled(p, id, "bulk_put")         ? PUT_BYTES
         : spelled(p, id, "bulk_find")        ? FIND_BYTE
         : spelled(p, id, "bulk_count")       ? COUNT_BYTE
         : spelled(p, id, "bulk_eq")          ? EQUAL_BYTES
         : spelled(p, id, "bulk_prefix")      ? PREFIX_BYTES
         : spelled(p, id, "netx_bind")        ? NETX_BIND
         : spelled(p, id, "netx_connect")     ? NETX_CONNECT
         : spelled(p, id, "netx_accept")      ? NETX_ACCEPT
         : spelled(p, id, "netx_recv")        ? NETX_RECV
         : spelled(p, id, "netx_send")        ? NETX_SEND
         : spelled(p, id, "netx_wait")        ? NETX_WAIT
         : spelled(p, id, "netx_ctl")         ? NETX_CTL
         : spelled(p, id, "netx_tls_config")  ? NETX_TLS_CONFIG
         : spelled(p, id, "netx_resolve")     ? NETX_RESOLVE
                                              : 0;
  *known = op != 0;
  if (!op)
    return false;
  if (is_host(op))
    return host_operation(p, op, at, out, depth);
  if (is_access(op) || is_net(op))
    return access_operation(p, op, at, out, depth);
  if (is_netx(op))
    return netx_operation(p, op, at, out, depth);
  if (op == PUT_BYTES)
    return bulk_operation(p, at, out, depth);
  if (is_bulk_read(op))
    return bulk_read_operation(p, op, at, out, depth);
  if (op == MOVE)
    return transfer(p, at, out);
  if (op == NEW) {
    uint16_t elem;
    Value n;
    if (!element_type(p, &elem) || !expression(p, &n, depth + 1) ||
        !require(p, &n, U64, n.at))
      return false;
    Inst i = {.op = NEW, .at = at, .n = 1};
    i.arg[0] = n.reg;
    return need(p, ')') && new_owner(p, i, HEAP, elem, out);
  }
  unsigned char t = 0;
  if (op == SIZE_OF || op == ALIGN_OF) {
    if (!type(p, &t) || !need(p, ')'))
      return false;
    Inst i = {.op = (unsigned char)op, .type = U64, .at = at, .target = t};
    return emit(p, i, out);
  }
  if (op == CAST) {
    Value v;
    if (!type(p, &t) || !need(p, ',') || !expression(p, &v, depth + 1) ||
        !need(p, ')'))
      return false;
    return convert(p, t, at, &v, out);
  }
  Value left, right;
  if (!expression(p, &left, depth + 1) || !need(p, ',') ||
      !expression(p, &right, depth + 1) || !need(p, ')'))
    return false;
  if (!within(p, &left, INTEGER) || !is(p, &right, left.type))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)op, .at = at, .n = 2};
  i.arg[0] = left.reg;
  i.arg[1] = right.reg;
  return emit_open(p, i, left.type, out);
}
/* module::name: a function, a construction or a variant of that module. */
static bool imported_value(Parser *p, const Item *import, Value *out,
                           unsigned depth) {
  unsigned module = import->index;
  Span at;
  if (p->modern) {
    bool known = false;
    const bool ok = web_call(p, module, out, depth, &known);
    if (known)
      return ok;
  }
  const Item *found = qualified(
      p, import, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC | 1u << ITEM_TYPE,
      205, &at);
  if (!found)
    return false;
  if (found->kind != ITEM_TYPE)
    return need(p, '(') && call_function(p, found, module, at, out, depth);
  unsigned t = found->index;
  if (p->modern && p->kind == '.')
    p->kind = TK_PATH;
  if (p->kind == (p->modern ? '(' : '{'))
    return construction(p, t, at, out, depth);
  return p->kind == TK_PATH ? variant(p, t, at, out)
                            : fail(p, 208, at, "type mismatch");
}
bool named(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  if (p->modern && !p->bind[id].type) {
    const Constant *c = constant_of(p, id);
    if (c)
      return constant_value(p, c, out);
    if (p->kind == '.' &&
        (p->bind[id].nominal || here(p, id, 1u << ITEM_IMPORT)))
      p->kind = TK_PATH;
    else if (p->kind == '(') {
      if (p->bind[id].nominal && is_struct(p->ir, p->bind[id].nominal))
        return construction(p, p->bind[id].nominal, at, out, depth);
      bool known = false;
      const bool ok = edition_call(p, id, at, out, depth, &known);
      if (known)
        return ok;
    }
  }
  if (take(p, '(')) {
    const Item *f = here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC);
    if (!f) {
      bool known = false;
      bool ok = builtin(p, id, at, out, depth, &known);
      if (known)
        return ok;
    }
    return call_function(p, f, p->module, at, out, depth);
  }
  if (p->kind == TK_PATH) {
    const Item *m = here(p, id, 1u << ITEM_IMPORT);
    if (m)
      return imported_value(p, m, out, depth);
  }
  Bind b = p->bind[id];
  if (p->kind == TK_PATH && !b.nominal)
    return fail(p, 234, at, "unknown module");
  if (b.nominal) {
    if (p->kind == '{')
      return construction(p, b.nominal, at, out, depth);
    if (p->kind == TK_PATH)
      return variant(p, b.nominal, at, out);
  }
  if (p->kind == '[') {
    Access a;
    return subscript(p, id, at, NULL, &a, depth) && element(p, &a, at, out);
  }
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (b.owner && b.type != HEAP && p->kind == '.' &&
      !(p->modern && method_follows(p))) {
    Path path_;
    if (!path(p, id, at, &path_))
      return false;
    p->ir->terms += path_.n;
    if (!terms_fit(p, 0))
      return fail(p, 2, at, "too many terms");
    return member_value(p, id, at, &path_, out, depth);
  }
  if (p->modern && (b.type == OWN || b.owner)) {
    if (moved_away(p, &b, at))
      return false;
    *out = (Value){.reg = b.index,
                   .type = b.type,
                   .elem = b.elem,
                   .root = b.index,
                   .text = b.text,
                   .implied = id + 1,
                   .at = at};
    return true;
  }
  if (b.type == OWN || b.owner)
    return p->whole && (b.type == OWN || b.type == HEAP)
               ? whole(p, id, at, NULL, out)
               : fail(p, 213, at, "owning storage cannot be copied or passed");
  if (!b.mut) {
    *out = (Value){.reg = b.index,
                   .type = b.type,
                   .elem = b.elem,
                   .root = b.root,
                   .lend = b.lend,
                   .text = b.text,
                   .at = out->at};
    return true;
  }
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  return load_slot(p, b.index, b.type, at, out);
}
/* A number whose type its uses decide. */
static bool contextual_number(Parser *p, Inst i, bool negated, Value *out) {
  uint16_t term;
  if (!numeral_variable(&p->types, p->ir->count, negated, &term))
    return fail(p, 2, i.at, "too many terms");
  return emit_open(p, i, term, out);
}
/* A literal token, negated when it follows a unary minus. */
static bool literal(Parser *p, Span at, bool negated, Value *out) {
  Span digits = p->tok;
  uint64_t value = 0;
  unsigned char suffix = 0;
  bool fits = number_value(p, digits, &value, &suffix);
  advance(p);
  p->plain |= !suffix;
  if (p->contextual && !suffix) {
    /* What is outside every type is known now, the rest once a type is. */
    if (!fits || (negated && value > type_sign(I64)))
      return fail(p, 203, (Span){at.start, digits.end},
                  negated ? "literal outside its type" : "literal outside u64");
    Inst i = {.op = CONSTANT, .at = {at.start, digits.end}};
    i.value = negated ? 0 - value : value;
    return contextual_number(p, i, negated, out);
  }
  /* The common form needs no range or sign rules. */
  if (!suffix && !negated && fits)
    return emit(
        p, (Inst){.op = CONSTANT, .type = U64, .at = at, .value = value}, out);
  unsigned t = suffix ? suffix : U64;
  if (negated && !is_signed(t))
    return fail(p, 208, at, "type mismatch");
  /* A signed type has one more negative value than positive ones. */
  uint64_t limit = !is_signed(t) ? type_mask(t)
                   : negated     ? type_sign(t)
                                 : type_sign(t) - 1;
  if (!fits || value > limit)
    return fail(p, 203, (Span){at.start, digits.end},
                suffix ? "literal outside its type" : "literal outside u64");
  Inst i = {.op = CONSTANT, .type = (unsigned char)t, .at = at};
  i.value = negated ? 0 - value : value;
  if (negated)
    i.at.end = digits.end;
  return emit(p, i, out);
}
static bool primary(Parser *p, Value *out, unsigned depth) {
  if (p->parsed) {
    p->parsed = false;
    *out = p->parsed_value;
    return true;
  }
  Span at = p->pending ? p->pending_at : p->tok;
  if (!p->pending && p->kind == '(') {
    advance(p);
    if (!expression(p, out, depth + 1) || !need(p, ')'))
      return false;
    out->at = at;
    return true;
  }
  out->at = at;
  if (!counted(p, at))
    return false;
  if (p->pending) {
    p->pending = false;
    return named(p, p->pending_id, at, out, depth);
  }
  if (p->kind == TK_NUM)
    return literal(p, at, false, out);
  if (p->kind == TK_CHAR) {
    unsigned char val = 0;
    literal_byte(p, at.start + 1, &val);
    Inst i = {.op = CONSTANT, .type = U8, .at = at, .value = val};
    advance(p);
    p->plain = true;
    if (p->contextual) {
      i.type = 0;
      return contextual_number(p, i, false, out);
    }
    return emit(p, i, out);
  }
  if (p->kind == TK_TRUE || p->kind == TK_FALSE) {
    Inst i = {.op = CONSTANT, .type = BOOL, .at = at};
    i.value = p->kind == TK_TRUE;
    advance(p);
    return emit(p, i, out);
  }
  if (p->kind == TK_LEN)
    return length_of(p, out, depth);
  if (p->kind == TK_TRY) /* owners that have no name yet could be lost */
    return fail(p, 244, at, "try stands before a whole value");
  if (p->modern && p->kind == TK_TEXT && has_holes(p, at))
    return text_value(p, out, depth);
  if (copies_bytes(p))
    return copy_bytes(p, out, depth);
  if (p->modern && (p->kind == '[' || p->kind == TK_BYTES ||
                    p->kind == TK_TEXT || starts_bytes(p)))
    return literal_value(p, out);
  if (p->kind == TK_ALLOC || p->kind == TK_ARRAY || p->kind == TK_COPY ||
      p->kind == '[' || p->kind == TK_BYTES)
    return fail(p, 213, at, "new storage must be bound by let");
  if (p->kind != TK_ID)
    return fail(p, 104, at, "expected expression");
  unsigned id;
  return name(p, &id) && named(p, id, at, out, depth);
}
/* A primary followed by any number of field reads. */
static inline bool postfix(Parser *p, Value *out, unsigned depth) {
  return primary(p, out, depth) &&
         (p->kind != '.' ||
          (p->modern ? chained(p, out, depth) : reads(p, out)));
}
/* A plain decimal that is certain to fit, the most common atom. Returns false,
   having done nothing, for any other number. */
static inline bool plain(const Parser *p, uint64_t *value) {
  unsigned i = p->tok.start, end = p->tok.end;
  if (end - i > 19)
    return false;
  uint64_t v = 0;
  for (; i < end; i++) {
    unsigned d = p->src[i] - (unsigned)'0';
    if (d > 9)
      return false;
    v = v * 10 + d;
  }
  *value = v;
  return true;
}
static bool unary(Parser *p, Value *out, unsigned depth) {
  if (p->kind == TK_NUM && !p->pending && !p->parsed) {
    Inst i = {.op = CONSTANT, .type = U64, .at = p->tok};
    uint64_t value;
    if (plain(p, &value)) {
      i.value = value;
      *out = (Value){.type = U64, .at = i.at};
      if (!counted(p, i.at))
        return false;
      advance(p);
      p->plain = true;
      if (p->contextual) {
        i.type = 0;
        return contextual_number(p, i, false, out) &&
               (p->kind != '.' || reads(p, out));
      }
      return push(p, i, &out->reg) && (p->kind != '.' || reads(p, out));
    }
  }
  if (p->pending || p->parsed ||
      (p->kind != '!' && p->kind != '~' && p->kind != '-'))
    return postfix(p, out, depth);
  unsigned kind = p->kind;
  Span at = p->tok;
  if (depth >= NEST)
    return fail(p, 2, at, "nesting limit");
  advance(p);
  /* The minimum of a signed type has no positive counterpart, so a minus before
     a literal is part of it. */
  if (kind == '-' && p->kind == TK_NUM) {
    out->at = at;
    return counted(p, at) && literal(p, at, true, out);
  }
  Value v;
  if (!unary(p, &v, depth + 1))
    return false;
  if (!within(p, &v, kind == '!' ? 1u << BOOL : kind == '~' ? INTEGER : SIGNED))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)(kind == '!'   ? NOT
                                  : kind == '~' ? BNOT
                                                : NEG),
            .at = at,
            .n = 1};
  i.arg[0] = v.reg;
  out->at = at;
  return emit_open(p, i, v.type, out);
}
/* Binary operators from loosest to tightest, below the comparisons. */
static unsigned level(unsigned kind, unsigned *op) {
  switch (kind) {
  case '|':
    *op = BOR;
    return 1;
  case '^':
    *op = BXOR;
    return 2;
  case '&':
    *op = BAND;
    return 3;
  case TK_SHL:
    *op = SHL;
    return 4;
  case TK_SHR:
    *op = SHR;
    return 4;
  case '+':
    *op = ADD;
    return 5;
  case '-':
    *op = SUB;
    return 5;
  case '*':
    *op = MUL;
    return 6;
  case '/':
    *op = DIV;
    return 6;
  case '%':
    *op = REM;
    return 6;
  default:
    return 0;
  }
}
static bool arithmetic(Parser *, Value *, unsigned min, unsigned depth);
bool combine(Parser *p, unsigned op, Span at, Value *left, Value *right) {
  bool compares = op >= EQ && op <= GE, shifts = op == SHL || op == SHR;
  /* An operation is where its operator is. One that a statement implies has the
     first bytes of what implies it. */
  at.end = at.start + (shifts || op == EQ || op == NE || op == LE || op == GE
                           ? 2
                           : 1);
  if (!within(p, left, op == EQ || op == NE ? INTEGER | ENUMS : INTEGER) ||
      !is(p, right, shifts ? U64 : left->type))
    return fail(p, 208, at, "type mismatch");
  unsigned char type = fixed(p, left->type);
  Inst i = {.op = (unsigned char)op,
            .type = compares ? BOOL : type,
            .elem = compares ? type : 0,
            .at = at,
            .n = 2,
            .arg = {left->reg, right->reg}};
  made(left, compares ? BOOL : left->type, 0);
  return push(p, i, &left->reg);
}
/* Whether two values are compared as sequences of bytes. */
static bool sequences(Parser *p, unsigned op, const Value *left) {
  const uint16_t t = settle(&p->types, left->type);
  return p->modern && (op == EQ || op == NE) &&
         (t == VIEW || t == OWN || t == HEAP);
}
/* The operator is the current token. Parses the right side and applies it. The
   right side binds tighter than `min`; comparisons pass 1. */
static bool binary(Parser *p, unsigned op, Value *left, unsigned min,
                   unsigned depth) {
  Span at = p->tok;
  if (!terms_fit(p, 1))
    return fail(p, 2, at, "too many terms");
  advance(p);
  Value right;
  if (sequences(p, op, left)) {
    const unsigned outer = p->nheld, temps = p->ntemps;
    if (!lend(p, left))
      return false;
    hold(p, left);
    if (!arithmetic(p, &right, min, depth) ||
        !same_bytes(p, op, at, left, &right))
      return false;
    p->nheld = outer;
    return drop_temps(p, temps, at);
  }
  return arithmetic(p, &right, min, depth) &&
         combine(p, op, at, left, &right);
}
/* Every operator of level `min` or tighter, associating to the left. */
static bool arithmetic(Parser *p, Value *out, unsigned min, unsigned depth) {
  if (!unary(p, out, depth))
    return false;
  for (;;) {
    unsigned op = 0, at = level(p->kind, &op);
    if (at < min)
      return true;
    if (!binary(p, op, out, at + 1, depth))
      return false;
  }
}
static unsigned comparison(unsigned kind) {
  switch (kind) {
  case TK_EQ:
    return EQ;
  case TK_NE:
    return NE;
  case '<':
    return LT;
  case TK_LE:
    return LE;
  case '>':
    return GT;
  case TK_GE:
    return GE;
  default:
    return 0;
  }
}
static bool compare(Parser *p, Value *out, unsigned depth) {
  if (!arithmetic(p, out, 1, depth))
    return false;
  unsigned op = comparison(p->kind);
  if (!op)
    return true;
  if (!binary(p, op, out, 1, depth))
    return false;
  return !comparison(p->kind) || fail(p, 102, p->tok, "unexpected token");
}
/* left && right and left || right: branch around the right side and join its
   value through a private slot. */
static bool logical(Parser *p, bool conjunction, Value *left,
                    bool (*side)(Parser *, Value *, unsigned), unsigned depth) {
  Span at = p->tok;
  uint32_t slot;
  if (!terms_fit(p, 1))
    return fail(p, 2, at, "too many terms");
  if (!require(p, left, BOOL, at) || !new_slot(p, BOOL, at, &slot))
    return false;
  advance(p);
  if (!store(p, slot, left->reg, at))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, left->reg, at);
  if (!open_block(p, at))
    return false;
  unsigned rest = p->block;
  Kept before;
  save_owners(p, &before);
  Value right;
  if (!side(p, &right, depth) || !require(p, &right, BOOL, at) ||
      !store(p, slot, right.reg, at))
    return false;
  unsigned tail = p->block, skip = 0;
  close_block(p, JUMP, 0, at);
  /* The path around the right side releases what the right side moved. */
  Kept after;
  save_owners(p, &after);
  restore_owners(p, &before);
  if (keeps_more(p, &after)) {
    if (!open_block(p, at) || !drop_except(p, &after, at))
      return false;
    skip = p->block;
    close_block(p, JUMP, 0, at);
  }
  if (!open_block(p, at))
    return false;
  Block *b = p->ir->blocks;
  /* Block 0 is the first entry, so it is never on such a path. */
  unsigned around = skip ? skip : p->block;
  b[head].to = (conjunction ? rest : around);
  b[head].other = (conjunction ? around : rest);
  b[tail].to = p->block;
  if (skip)
    b[skip].to = p->block;
  return load_slot(p, slot, BOOL, at, left);
}
/* `not`, which binds less tightly than a comparison. */
static bool negated(Parser *p, Value *out, unsigned depth) {
  if (p->kind != TK_NOT)
    return compare(p, out, depth);
  const Span at = p->tok;
  if (depth >= NEST)
    return fail(p, 2, at, "nesting limit");
  advance(p);
  Value v;
  if (!negated(p, &v, depth + 1) || !require(p, &v, BOOL, at))
    return false;
  Inst i = {.op = NOT, .type = BOOL, .at = at, .n = 1};
  i.arg[0] = v.reg;
  out->at = at;
  return emit(p, i, out);
}
static bool conjunct(Parser *p, Value *out, unsigned depth) {
  if (!negated(p, out, depth))
    return false;
  while (p->kind == TK_AND)
    if (!logical(p, true, out, negated, depth))
      return false;
  return true;
}
bool expression(Parser *p, Value *out, unsigned depth) {
  const bool lends = p->lends;
  p->lends = false;
  if (depth > NEST)
    return fail(p, 2, p->tok, "nesting limit");
  out->implied = 0;
  if (!conjunct(p, out, depth))
    return false;
  while (p->kind == TK_OR)
    if (!logical(p, false, out, conjunct, depth))
      return false;
  return !out->implied || lends ||
         fail(p, 213, out->at, "owning storage cannot be copied or passed");
}
