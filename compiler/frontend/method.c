/* What the 2026 edition calls behind a dot, and the calls that only it has.
   Every one is resolved here, to an operation of EryIR or a function, so none
   is looked up when the program runs. */
#include "frontend/parser.h"
static bool letter(unsigned c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static unsigned blanks(const Parser *p, unsigned a) {
  while (a < p->length && (p->src[a] == ' ' || p->src[a] == '\t'))
    a++;
  return a;
}
static unsigned word_end(const Parser *p, unsigned a) {
  while (a < p->length &&
         (letter(p->src[a]) || (p->src[a] >= '0' && p->src[a] <= '9')))
    a++;
  return a;
}
/* '.' is the current token. Lexes nothing. */
static Span member_word(const Parser *p) {
  const unsigned a = blanks(p, p->tok.end);
  return (Span){a, word_end(p, a)};
}
bool method_follows(const Parser *p) {
  const Span w = member_word(p);
  return p->kind == '.' && w.end > w.start && w.end < p->length &&
         p->src[w.end] == '(';
}
static bool says(const Parser *p, Span w, const char *s) {
  return strlen(s) == w.end - w.start &&
         !memcmp(p->src + w.start, s, w.end - w.start);
}
int parameter_named(const Parser *p, const Item *callee, unsigned module) {
  if (p->kind != TK_ID)
    return -1;
  const unsigned a = blanks(p, p->tok.end);
  if (a >= p->length || p->src[a] != ':')
    return -1;
  if (callee->kind != ITEM_FUNCTION)
    return ARGS;
  const Function *g = &p->ir->f[callee->index];
  const unsigned char *text =
      p->front->source[p->front->scope[module].source].text;
  for (unsigned x = 0; x < g->arity; x++) {
    const Span at = p->ir->ins[g->first + x].at;
    if (at.end - at.start == p->tok.end - p->tok.start &&
        !memcmp(text + at.start, p->src + p->tok.start, at.end - at.start))
      return (int)x;
  }
  return ARGS;
}
bool library_call(Parser *p, unsigned use, const char *name_, Value *args,
                  unsigned n, Span at, Value *out) {
  const Frontend *f = p->front;
  unsigned id;
  if (!f->implied[use])
    return fail(p, 205, at, "expected earlier function");
  const unsigned module = f->implied[use] - 1;
  if (!known_name(p, name_, &id))
    return false;
  const Scope *s = &f->scope[module];
  const Item *item = find_item(s, s->count, id, 1u << ITEM_FUNCTION);
  if (!item)
    return fail(p, 205, at, "expected earlier function");
  Inst i = {.op = CALL, .at = at, .n = (unsigned char)n};
  for (unsigned x = 0; x < n; x++)
    i.arg[x] = args[x].reg;
  out->at = at;
  return finish_call(p, item, module, &i, args, p->nheld, out);
}
bool same_bytes(Parser *p, unsigned op, Span at, Value *left, Value *right) {
  if (!lend(p, right))
    return false;
  Value args[2] = {*left, *right};
  if (!library_call(p, USE_CORE, "equal", args, 2, at, left))
    return false;
  if (op == EQ)
    return true;
  Inst i = {.op = NOT, .type = BOOL, .at = at, .n = 1};
  i.arg[0] = left->reg;
  return emit(p, i, left);
}
/* The number of elements. A storage that is only named is measured itself. */
static bool measure(Parser *p, Value *v) {
  if (!(v->implied && settle(&p->types, v->type) < TYPE_FIRST) && !lend(p, v))
    return false;
  Inst i = {.op = LEN, .type = U64, .at = v->at, .n = 1};
  i.arg[0] = v->reg;
  return emit(p, i, v);
}
/* Whether a value is bytes or elements, by its type or, if that is open, by
   what is asked of it. */
static bool sequence(Parser *p, const Value *v, Span w) {
  static const char *const own[] = {"len",         "count",     "contains",
                                    "starts_with", "ends_with", "find",
                                    "is_empty",    "bytes"};
  const uint16_t t = settle(&p->types, v->type);
  if (t < OPEN)
    return t == VIEW || t == HEAP || t == OWN;
  if (!possible(&p->types, t, WINDOW | BUFFERED))
    return false;
  for (unsigned k = 0; k < sizeof own / sizeof *own; k++)
    if (says(p, w, own[k]))
      return true;
  return false;
}
/* One argument of a method that looks for bytes: a byte or a sequence. */
static bool sought(Parser *p, Value *v, bool *byte, unsigned depth) {
  p->lends = true;
  if (!expression(p, v, depth + 1))
    return false;
  const uint16_t t = settle(&p->types, v->type);
  *byte = !v->implied && !v->owner && t != VIEW;
  if (*byte)
    return require(p, v, U8, v->at);
  return lend(p, v);
}
static bool sequence_method(Parser *p, Value *out, unsigned depth) {
  advance(p);
  const Span at = p->tok;
  const unsigned outer = p->nheld, temps = p->ntemps;
  advance(p);
  const bool called = take(p, '(');
  if (says(p, at, "len"))
    return measure(p, out) && (!called || need(p, ')')) &&
           drop_temps(p, temps, at);
  if (!called)
    return fail(p, 219, at, "unknown field or variant");
  if (says(p, at, "is_empty")) {
    Value zero = {.type = U64, .at = at};
    return need(p, ')') && measure(p, out) &&
           push(p, (Inst){.op = CONSTANT, .type = U64, .at = at}, &zero.reg) &&
           combine(p, EQ, at, out, &zero) && drop_temps(p, temps, at);
  }
  if (says(p, at, "bytes")) {
    out->text = false;
    return need(p, ')');
  }
  if (!lend(p, out) || !unify(&p->types, out->elem, U8))
    return fail(p, 208, at, "type mismatch");
  Value args[2] = {*out};
  hold(p, out);
  if (says(p, at, "count") && p->kind == ')') {
    if (!out->text)
      return fail(p, 206, at, "wrong argument count");
    advance(p);
    p->nheld = outer;
    return library_call(p, USE_CORE, "characters", args, 1, at, out) &&
           drop_temps(p, temps, at);
  }
  static const struct {
    const char *name, *byte, *bytes;
  } known[] = {{"count", "count_byte", NULL},
               {"contains", "has_byte", "contains"},
               {"starts_with", NULL, "starts"},
               {"ends_with", NULL, "ends"},
               {"find", "find_byte", "find"}};
  for (unsigned k = 0; k < sizeof known / sizeof *known; k++) {
    if (!says(p, at, known[k].name))
      continue;
    bool byte;
    if (!sought(p, &args[1], &byte, depth) || !need(p, ')'))
      return false;
    const char *name_ = byte ? known[k].byte : known[k].bytes;
    if (!name_)
      return fail(p, 208, args[1].at, "type mismatch");
    p->nheld = outer;
    return library_call(p, USE_CORE, name_, args, 2, at, out) &&
           drop_temps(p, temps, at);
  }
  return fail(p, 219, at, "unknown field or variant");
}
/* x.name(...) of a struct is a function of the module that declares the type:
   type_name if there is one, otherwise name. */
static const Item *method_of(Parser *p, unsigned t, Span w, unsigned *module) {
  const Frontend *f = p->front;
  const Type *d = &p->ir->types[t - TYPE_FIRST];
  *module = d->module;
  const Scope *s = &f->scope[*module];
  const unsigned visible =
      *module == p->module && p->limit < s->count ? p->limit : s->count;
  const Name *type_ = &f->names.name[d->symbol];
  const unsigned n = w.end - w.start;
  const Item *found = NULL;
  for (unsigned k = 0; k < visible; k++) {
    const Item *i = &s->item[k];
    if (i->kind != ITEM_FUNCTION && i->kind != ITEM_GENERIC)
      continue;
    const Name *name_ = &f->names.name[i->name];
    if (name_->length < n ||
        memcmp(name_->text + name_->length - n, p->src + w.start, n))
      continue;
    if (name_->length == n && !found)
      found = i;
    if (name_->length != type_->length + 1 + n ||
        name_->text[type_->length] != '_')
      continue;
    bool same = true;
    for (unsigned c = 0; c < type_->length; c++)
      same &= (type_->text[c] | 32) == name_->text[c];
    if (same)
      return i;
  }
  return found;
}
/* The members of an owner, each as the function takes it: a copy, or a loan of
   a buffer. */
static bool members_lent(Parser *p, Value *owner, unsigned t, Inst *i,
                         Value *args) {
  const Type d = p->ir->types[t - TYPE_FIRST];
  if (!owner->implied || d.count > ARGS)
    return fail(p, 213, owner->at, "owning storage cannot be copied or passed");
  for (unsigned k = 0; k < d.count; k++) {
    Path path_ = {.n = 1, .member = {(uint16_t)k}};
    path_.type[0] = (unsigned char)t;
    path_.type[1] = p->ir->field_type[d.first + k];
    if (moved_away(p, &p->bind[owner->implied - 1], owner->at) ||
        !path_value(p, owner->implied - 1, owner->at, &path_, &args[k]))
      return false;
    if (args[k].type == VIEW)
      hold(p, &args[k]);
    i->arg[i->n++] = args[k].reg;
  }
  return true;
}
static bool struct_method(Parser *p, Value *out, unsigned depth) {
  const unsigned t = decided(&p->types, out->type);
  if (!t)
    return fail(p, 224, p->tok, "type cannot be inferred");
  if (!is_struct(p->ir, t))
    return fail(p, 208, p->tok, "type mismatch");
  const Span w = member_word(p);
  unsigned module;
  if ((says(p, w, "json") || says(p, w, "json_diagnose")) &&
      t == site_type(p, "Request") && out->implied) {
    const bool diag = says(p, w, "json_diagnose");
    /* The body as a struct, or its diagnostic record. */
    Value args[ARGS] = {0}, body_;
    Inst i = {.op = CALL, .at = w};
    advance(p);
    advance(p);
    const unsigned outer = p->nheld;
    if (!need(p, '(') || !members_lent(p, out, t, &i, args) ||
        !library_call(p, USE_SITE, "body_start", args, 1, w, &body_))
      return false;
    Access a = {.base = args[1].reg,
                .index = body_.reg,
                .slice = true,
                .elem = U8,
                .root = args[1].root,
                .at = w};
    if (!library_call(p, USE_SITE, "body_end", args, 1, w, &body_))
      return false;
    a.high = body_.reg;
    if (!element(p, &a, w, &body_) ||
        !(diag ? diagnosed(p, w, &body_, out) : decoded(p, w, &body_, out)))
      return false;
    p->nheld = outer;
    return true;
  }
  const Item *found = method_of(p, t, w, &module);
  if (!found)
    return fail(p, 219, w, "unknown field or variant");
  if (!found->shared && module != p->module)
    return fail(p, 231, w, "private to its module");
  const Item item = *found;
  Value args[ARGS] = {0};
  Inst i = {.op = CALL, .at = w};
  const unsigned outer = p->nheld, temps = p->ntemps;
  if (out->implied || out->owner) {
    const Function *g =
        item.kind == ITEM_FUNCTION ? &p->ir->f[item.index] : NULL;
    if (g && g->arity && p->ir->ins[g->first].type == t) {
      /* It takes the struct, so its owner is given to it. */
      if (out->implied && !hand_over(p, out))
        return false;
      args[0] = *out;
      i.arg[i.n++] = out->reg;
    } else if (!members_lent(p, out, t, &i, args))
      return false;
  } else {
    args[0] = *out;
    i.arg[i.n++] = out->reg;
  }
  advance(p);
  advance(p);
  return need(p, '(') && counted(p, w) &&
         arguments(p, &item, module, w, &i, args, depth) &&
         finish_call(p, &item, module, &i, args, outer, out) &&
         drop_temps(p, temps, w);
}
bool chained(Parser *p, Value *out, unsigned depth) {
  const Span at = out->at;
  while (p->kind == '.') {
    const Span w = member_word(p);
    bool ok, list_done = false;
    if (is_server(p, out) && method_follows(p))
      ok = server_method(p, out, depth);
    else if (is_stream(p, out) && method_follows(p))
      ok = stream_method(p, out, depth);
    else if (!list_method(p, out, depth, &list_done))
      return false;
    else if (list_done)
      ok = true;
    else if (!list_field_method(p, out, depth, &list_done))
      return false;
    else if (list_done)
      ok = true;
    else if (sequence(p, out, w))
      ok = counted(p, w) && sequence_method(p, out, depth);
    else if (method_follows(p))
      ok = struct_method(p, out, depth);
    else
      ok = reads(p, out);
    if (!ok)
      return false;
    out->at = at;
  }
  return true;
}
bool copies_bytes(Parser *p) {
  if (!p->modern || p->kind != TK_COPY)
    return false;
  const Spot at = here_now(p);
  advance(p);
  bool array = false;
  if (take(p, '(') && p->kind == TK_ID) {
    unsigned id;
    array = add_name(p, p->tok, &id) && p->bind[id].type == OWN &&
            !p->bind[id].owner && !p->bind[id].text;
    advance(p);
    array &= p->kind == ')';
  }
  back_to(p, at);
  return !array;
}
bool copy_bytes(Parser *p, Value *out, unsigned depth) {
  const Span at = p->tok;
  const unsigned temps = p->ntemps, outer = p->nheld;
  advance(p);
  if (!need(p, '('))
    return false;
  p->lends = true;
  if (!expression(p, out, depth + 1) || !need(p, ')') || !lend(p, out))
    return false;
  if (!unify(&p->types, out->elem, U8))
    return fail(p, 208, at, "type mismatch");
  const bool text = out->text;
  Value from = *out;
  p->nheld = outer;
  if (!library_call(p, USE_CORE, "copied", &from, 1, at, out))
    return false;
  out->text = text;
  return drop_temps(p, temps, at);
}
/* Text(bytes): the same bytes, once they are known to be UTF-8. Otherwise the
   conversion traps like any other that does not fit. */
static bool checked_text(Parser *p, Span at, Value *out, unsigned depth) {
  p->lends = true;
  if (!expression(p, out, depth + 1) || !need(p, ')'))
    return false;
  const bool owner = out->owner;
  Value seen = *out, verdict, byte;
  if (owner) {
    /* Looked at first, and then the same owner. */
    Access a = {.base = out->reg, .at = at, .elem = out->elem, .root = out->reg};
    if (!constrain(&p->types, out->type, BUFFERED))
      return fail(p, 208, at, "type mismatch");
    if (!all_of(p, &a, at, &seen))
      return false;
  } else {
    if (!lend(p, out))
      return false;
    seen = *out;
  }
  if (!unify(&p->types, seen.elem, U8))
    return fail(p, 208, at, "type mismatch");
  if (!library_call(p, USE_CORE, "not_text", &seen, 1, at, &verdict) ||
      !convert(p, U8, at, &verdict, &byte))
    return false;
  out->text = true;
  return true;
}
bool edition_call(Parser *p, unsigned id, Span at, Value *out, unsigned depth,
                  bool *known) {
  const Span w = p->names[id];
  *known = !here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC);
  if (!*known)
    return false;
  if (says(p, w, "print") || says(p, w, "print_error"))
    return printed(p, at, says(p, w, "print_error"), out, depth);
  const unsigned temps = p->ntemps;
  if (says(p, w, "len")) {
    advance(p);
    p->lends = true;
    return expression(p, out, depth + 1) && need(p, ')') && measure(p, out) &&
           drop_temps(p, temps, at);
  }
  if (says(p, w, "Text")) {
    advance(p);
    return checked_text(p, at, out, depth);
  }
  /* A type in the place of a function converts to it. */
  const Spot now = here_now(p);
  p->tok = at;
  p->kind = TK_ID;
  const unsigned t = type_here(p);
  back_to(p, now);
  if (t && (is_integer(t) || is_enum(p->ir, t))) {
    Value v, number_;
    advance(p);
    if (!expression(p, &v, depth + 1) || !need(p, ')'))
      return false;
    const unsigned from = decided(&p->types, v.type);
    if (from && is_integer(t) && is_enum(p->ir, from) &&
        p->ir->types[from - TYPE_FIRST].backing != t) {
      /* By way of the number that a variant is. */
      if (!convert(p, p->ir->types[from - TYPE_FIRST].backing, at, &v,
                   &number_))
        return false;
      v = number_;
    }
    return convert(p, (unsigned char)t, at, &v, out);
  }
  *known = false;
  return false;
}
