/* `web` in the 2026 edition. Routes are known where they are registered, so a
   server is a loop that is made here: it asks for the next request, compares it
   with each route in the order written and calls the handler. Nothing is looked
   up while it runs. Everything about connections is std::serve, and requests and
   responses are std::site, which knows no socket. */
#include "frontend/parser.h"
static const struct {
  const char *name;
  unsigned char method; /* of std::http */
} methods[] = {{"get", 1}, {"post", 3}, {"put", 4}, {"delete", 5}, {"patch", 7}};
enum { METHODS = sizeof methods / sizeof *methods };
unsigned site_type(Parser *p, const char *name_) {
  const Frontend *f = p->front;
  unsigned id;
  if (!f->implied[USE_SITE] || !known_name(p, name_, &id))
    return 0;
  const Scope *s = &f->scope[f->implied[USE_SITE] - 1];
  const Item *i = find_item(s, s->count, id, 1u << ITEM_TYPE);
  return i ? i->index : 0;
}
static unsigned method_word(const Parser *p) {
  for (unsigned k = 0; k < METHODS; k++)
    if (word(p, methods[k].name))
      return methods[k].method;
  return 0;
}
static bool hook_word(const Parser *p, unsigned *hook) {
  static const char *const names[HOOKS] = {[HOOK_BEFORE] = "before",
                                           [HOOK_AFTER] = "after",
                                           [HOOK_MISSING] = "missing"};
  for (*hook = 0; *hook < HOOKS; ++*hook)
    if (word(p, names[*hook]))
      return true;
  return false;
}
/* A handler is read before it is registered, so what it takes is found first:
   by the text of each registration in this source. */
bool find_handlers(Parser *p) {
  if (!p->front->implied[USE_SITE] || !site_type(p, "Request"))
    return true;
  const Spot start = here_now(p);
  while (p->kind && p->kind != TK_BAD) {
    if (!take(p, '.'))
      advance(p);
    else if (p->kind == TK_ID) {
      unsigned hook = 0;
      const bool route = method_word(p) != 0;
      if (!route && !hook_word(p, &hook))
        continue;
      advance(p);
      if (!take(p, '(') || (route && !(take(p, TK_TEXT) && take(p, ','))) ||
          p->kind != TK_ID)
        continue;
      unsigned id;
      const Span at = p->tok;
      if (!add_name(p, at, &id))
        return false;
      p->handler[id] = !route && hook == HOOK_AFTER ? 2 : 1;
    }
  }
  back_to(p, start);
  return true;
}
unsigned handler_type(Parser *p, unsigned position) {
  unsigned id;
  if (position || p->as || !add_name(p, p->fn->name, &id) || !p->handler[id])
    return 0;
  return site_type(p, p->handler[id] == 1 ? "Request" : "Response");
}
bool is_server(Parser *p, const Value *v) {
  const unsigned t = p->front->implied[USE_SITE] ? site_type(p, "Server") : 0;
  return t && settle(&p->types, v->type) == t;
}
static bool wrong(Parser *p, Span at, const char *why) {
  return fail(p, 245, at, why);
}
/* The function that a registration names. */
static bool handler(Parser *p, unsigned takes_, Handler *out) {
  Span at = p->tok;
  unsigned id;
  const bool imported_ = names_module(p);
  if (!name(p, &id))
    return false;
  const Item *i;
  out->module = p->module;
  if (imported_) {
    out->module = here(p, id, 1u << ITEM_IMPORT)->index;
    advance(p);
    at = p->tok;
    unsigned global;
    if (!name(p, &id))
      return false;
    global = p->global[id];
    const Scope *s = &p->front->scope[out->module];
    i = find_item(s, s->count, global, 1u << ITEM_FUNCTION);
    if (i && !i->shared)
      return fail(p, 231, at, "private to its module");
  } else
    i = here(p, id, 1u << ITEM_FUNCTION);
  if (!i)
    return fail(p, 205, at, "expected earlier function");
  const Function *g = &p->ir->f[i->index];
  if (g->arity != 1 || p->ir->ins[g->first].type != takes_ ||
      !is(p,
          &(Value){.type = g->returns ? g->returns
                                      : term_of(i->ordinal, RESULT)},
          (uint16_t)site_type(p, "Response")))
    return wrong(p, at, "a handler takes a request and returns a response");
  out->item = *i;
  return true;
}
/* A pattern is a path, in which :name stands for one part of it. */
static bool pattern(Parser *p, Span at) {
  const unsigned char *s = p->src;
  bool good = !has_holes(p, at) && at.end - at.start > 2 &&
              at.end - at.start < 200 && s[at.start + 1] == '/';
  for (unsigned i = at.start + 1; good && i < at.end - 1; i++) {
    good = s[i] > ' ' && s[i] < 127 && s[i] != '?' && s[i] != '#' &&
           s[i] != '\\';
    if (s[i] == ':')
      good = good && s[i - 1] == '/' && s[i + 1] != '/' && s[i + 1] != '"';
  }
  return good || wrong(p, at, "a route is a path that begins with /");
}
static bool same_text(const Parser *p, Span a, Span b) {
  return a.end - a.start == b.end - b.start &&
         !memcmp(p->src + a.start, p->src + b.start, a.end - a.start);
}
/* What the loop of a server works with. */
typedef struct {
  Span at;
  uint32_t host; /* the owner of all buffers */
  unsigned header;
} Loop;
/* The buffers of the host, from the first on. */
static bool lent(Parser *p, const Loop *l, unsigned n, Value *args) {
  for (unsigned k = 0; k < n; k++) {
    Access a = {.base = l->host,
                .part = (uint16_t)k,
                .elem = k ? U8 : U64,
                .root = origin_of(l->host, k),
                .lend = true,
                .at = l->at};
    if (!all_of(p, &a, l->at, &args[k]))
      return false;
  }
  return true;
}
static bool back(Parser *p, const Loop *l, bool opens) {
  p->ir->blocks[p->block].to = l->header;
  const unsigned b = p->block;
  close_block(p, JUMP, 0, l->at);
  p->ir->blocks[b].to = l->header;
  return !opens || open_block(p, l->at);
}
static bool answer(Parser *p, const Loop *l, Value *response) {
  Value args[4], none;
  if (p->hook[HOOK_AFTER].item.kind) {
    Inst i = {.op = CALL, .at = l->at, .n = 1};
    i.arg[0] = response->reg;
    Value stamped = {.at = l->at};
    if (!finish_call(p, &p->hook[HOOK_AFTER].item, p->hook[HOOK_AFTER].module,
                     &i, response, p->nheld, &stamped))
      return false;
    *response = stamped;
  }
  if (!lent(p, l, 3, args))
    return false;
  args[3] = *response;
  return library_call(p, USE_SERVE, "reply", args, 4, l->at, &none);
}
static bool handled(Parser *p, const Loop *l, const Handler *by,
                    const Value *pattern_, Value *response) {
  Value args[3], request;
  if (!lent(p, l, 2, args))
    return false;
  args[2] = *pattern_;
  if (!library_call(p, USE_SERVE, "request", args, 3, l->at, &request))
    return false;
  Inst i = {.op = CALL, .at = l->at, .n = 1};
  i.arg[0] = request.reg;
  *response = (Value){.at = l->at};
  return finish_call(p, &by->item, by->module, &i, &request, p->nheld,
                     response);
}
static bool constant(Parser *p, unsigned char t, uint64_t n, Span at,
                     Value *out) {
  *out = (Value){.type = t, .at = at};
  return push(p, (Inst){.op = CONSTANT, .type = t, .at = at, .value = n},
              &out->reg);
}
/* The hook that sees every request first. A response without a code lets it
   pass. */
static bool guarded(Parser *p, const Loop *l, const Value *none) {
  Value response, code = {.at = l->at}, zero;
  if (!handled(p, l, &p->hook[HOOK_BEFORE], none, &response))
    return false;
  const Type *d = &p->ir->types[site_type(p, "Response") - TYPE_FIRST];
  Inst i = {.op = EXTRACT, .type = p->ir->field_type[d->first], .at = l->at,
            .n = 1};
  i.arg[0] = response.reg;
  if (!emit(p, i, &code) ||
      !constant(p, (unsigned char)code.type, 0, l->at, &zero) ||
      !combine(p, NE, l->at, &code, &zero))
    return false;
  const unsigned head = p->block;
  close_block(p, BRANCH, code.reg, l->at);
  if (!open_block(p, l->at))
    return false;
  p->ir->blocks[head].to = p->block;
  const uint32_t passed = response.reg; /* the other path has it still */
  if (!answer(p, l, &response) || !back(p, l, true))
    return false;
  p->ir->blocks[head].other = p->block;
  p->temp[p->ntemps++] = passed;
  return drop_temps(p, p->ntemps - 1, l->at);
}
static bool routed(Parser *p, const Loop *l, const Route *r, const Value *path_) {
  Value args[4], hit, response;
  if (!lent(p, l, 2, args) ||
      !constant(p, U64, r->method, l->at, &args[2]))
    return false;
  args[3] = *path_;
  if (!library_call(p, USE_SERVE, "matches", args, 4, l->at, &hit))
    return false;
  const unsigned head = p->block;
  close_block(p, BRANCH, hit.reg, l->at);
  if (!open_block(p, l->at))
    return false;
  p->ir->blocks[head].to = p->block;
  if (!handled(p, l, &r->handler, path_, &response) ||
      !answer(p, l, &response) || !back(p, l, true))
    return false;
  p->ir->blocks[head].other = p->block;
  return true;
}
/* app.listen(port) and app.listen_tls(port, identity, password). */
static bool listen(Parser *p, Value *app, Span at, bool tls, Value *out,
                   unsigned depth) {
  Value args[4] = {*app}, paths[ROUTES + 1], go, response;
  const unsigned temps = p->ntemps, outer = p->nheld;
  const unsigned n = tls ? 4 : 2;
  for (unsigned k = 1; k < n; k++) {
    p->lends = k > 1;
    if ((k > 1 && !need(p, ',')) || !expression(p, &args[k], depth + 1) ||
        (k == 1 && !require(p, &args[1], U64, args[1].at)) ||
        (k > 1 && !lend(p, &args[k])))
      return false;
    if (k > 1)
      hold(p, &args[k]);
  }
  p->nheld = outer;
  Loop l = {.at = at};
  Value host;
  if (!need(p, ')') ||
      !library_call(p, USE_SERVE, tls ? "open_tls" : "open", args, n, at,
                    &host) ||
      !drop_temps(p, temps, at))
    return false;
  l.host = host.reg;
  for (unsigned k = 0; k <= p->nroutes; k++) {
    Access a = {.elem = U8, .at = at};
    if (!(k < p->nroutes ? text_array(p, p->route[k].pattern, &a.base)
                         : named_array(p, p->src, 0, at, &a.base)))
      return false;
    a.root = a.base;
    if (!all_of(p, &a, at, &paths[k]))
      return false;
  }
  const unsigned before = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  l.header = p->ir->blocks[before].to = p->block;
  Value all[4];
  if (!lent(p, &l, 4, all) ||
      !library_call(p, USE_SERVE, "next", all, 4, at, &go))
    return false;
  const unsigned head = p->block;
  close_block(p, BRANCH, go.reg, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = p->block;
  if (p->hook[HOOK_BEFORE].item.kind && !guarded(p, &l, &paths[p->nroutes]))
    return false;
  for (unsigned k = 0; k < p->nroutes; k++)
    if (!routed(p, &l, &p->route[k], &paths[k]))
      return false;
  if (p->hook[HOOK_MISSING].item.kind) {
    if (!handled(p, &l, &p->hook[HOOK_MISSING], &paths[p->nroutes], &response))
      return false;
  } else if (!lent(p, &l, 1, all) ||
             !library_call(p, USE_SERVE, "missing", all, 1, at, &response))
    return false;
  if (!answer(p, &l, &response) || !back(p, &l, true))
    return false;
  p->ir->blocks[head].other = p->block;
  if (!lent(p, &l, 1, all) ||
      !library_call(p, USE_SERVE, "close", all, 1, at, out))
    return false;
  p->temp[p->ntemps++] = l.host;
  p->nroutes = 0;
  memset(p->hook, 0, sizeof p->hook);
  return drop_temps(p, temps, at);
}
bool server_method(Parser *p, Value *out, unsigned depth) {
  Value app = *out;
  advance(p);
  const Span at = p->tok;
  const unsigned method = method_word(p);
  unsigned hook;
  const bool hooks = hook_word(p, &hook);
  const bool tls = word(p, "listen_tls"), listens = tls || word(p, "listen");
  if (!method && !hooks && !listens)
    return fail(p, 219, at, "unknown field or variant");
  /* Two servers of one function would have to share what is registered. */
  Span name_ = app.at;
  while (name_.end < at.start && p->src[name_.end] != '.')
    name_.end++;
  if ((p->nroutes || p->hook[0].item.kind || p->hook[1].item.kind ||
       p->hook[2].item.kind) &&
      !same_text(p, p->app, name_))
    return wrong(p, at, "a function has the routes of one server");
  p->app = name_;
  if (p->within && !listens)
    return wrong(p, at, "a route is registered outside of every block");
  advance(p);
  if (!need(p, '('))
    return false;
  if (listens)
    return listen(p, &app, at, tls, out, depth);
  if (hooks) {
    if (p->hook[hook].item.kind)
      return wrong(p, at, "this is registered already");
    if (!handler(p, site_type(p, hook == HOOK_AFTER ? "Response" : "Request"),
                 &p->hook[hook]))
      return false;
  } else {
    Route r = {.method = (unsigned char)method, .pattern = p->tok};
    if (p->kind != TK_TEXT || !pattern(p, p->tok))
      return wrong(p, p->tok, "a route is a path that begins with /");
    if (p->nroutes == ROUTES)
      return fail(p, 2, at, "route limit");
    for (unsigned k = 0; k < p->nroutes; k++)
      if (p->route[k].method == method &&
          same_text(p, p->route[k].pattern, r.pattern))
        return wrong(p, r.pattern, "this is registered already");
    advance(p);
    if (!need(p, ',') || !handler(p, site_type(p, "Request"), &r.handler))
      return false;
    p->route[p->nroutes++] = r;
  }
  *out = (Value){.type = UNIT, .at = at};
  return need(p, ')');
}
/* The largest and the smallest value of a type, in 64 bits. */
static uint64_t top(unsigned t) {
  return is_signed(t) ? type_sign(t) - 1 : type_mask(t);
}
/* A struct from an object with just its members. Its `ok` says whether the
   source was one. */
static bool model(Parser *p, unsigned char t, Span where, Span at, Value *bytes,
                  Value *out) {
  if (!is_struct(p->ir, t))
    return fail(p, 246, where, "a model is a struct with ok: Bool");
  const Type d = p->ir->types[t - TYPE_FIRST];
  uint32_t value[MEMBERS];
  Value good, sum;
  unsigned ok, verdict = MEMBERS;
  if (!known_name(p, "ok", &ok) || !constant(p, U64, 0, at, &sum))
    return false;
  for (unsigned k = 0; k < d.count; k++) {
    const unsigned type_ = p->ir->field_type[d.first + k];
    const Name *name_ =
        &p->front->names.name[p->ir->field_name[d.first + k]];
    if (type_ == BOOL && p->ir->field_name[d.first + k] == ok) {
      verdict = k;
      continue;
    }
    Access key = {.elem = U8, .at = at};
    Value args[4] = {*bytes}, got, text;
    if (!named_array(p, name_->text, name_->length, at, &key.base))
      return false;
    key.root = key.base;
    if (!all_of(p, &key, at, &args[1]))
      return false;
    const bool words = type_ == BUFFER + U8 &&
                       p->front->text_field[(d.first + k) / 64] >>
                               ((d.first + k) % 64) &
                           1;
    if (words) {
      if (!library_call(p, USE_MODEL, "text", args, 2, at, &text) ||
          !library_call(p, USE_MODEL, "has_text", args, 2, at, &got))
        return false;
      value[k] = text.reg;
    } else if (type_ == BOOL || is_integer(type_)) {
      const bool minus = is_signed(type_);
      if (type_ != BOOL &&
          (!constant(p, minus ? I64 : U64, top(type_), at, &args[2]) ||
           (minus && !constant(p, I64, ~top(type_), at, &args[3]))))
        return false;
      if (!library_call(p, USE_MODEL,
                        type_ == BOOL ? "truth"
                        : minus       ? "signed"
                                      : "number",
                        args, type_ == BOOL ? 2 : minus ? 4 : 3, at, &got))
        return false;
      Inst i = {.op = FIELD, .at = at, .n = 1};
      i.type = type_ == BOOL ? BOOL : minus ? I64 : U64;
      i.arg[0] = got.reg;
      Value part = {.at = at}, narrow;
      if (!emit(p, i, &part))
        return false;
      if (type_ != BOOL && type_ != i.type) {
        if (!convert(p, (unsigned char)type_, at, &part, &narrow))
          return false;
        part = narrow;
      }
      value[k] = part.reg;
      i.type = U64;
      i.target = 1;
      if (!emit(p, i, &got))
        return false;
    } else
      return fail(p, 246, where, "a model has numbers, Bool and Text");
    if (!combine(p, ADD, at, &sum, &got))
      return false;
  }
  if (verdict == MEMBERS)
    return fail(p, 246, where, "a model is a struct with ok: Bool");
  /* Every member was found, and there is no other: members gives more than any
     struct has for what is no object. */
  Value all;
  if (!library_call(p, USE_MODEL, "members", bytes, 1, at, &good) ||
      !constant(p, U64, d.count - 1, at, &all) ||
      !combine(p, EQ, at, &good, &all) || !combine(p, EQ, at, &sum, &all))
    return false;
  uint32_t slot;
  const unsigned head = p->block;
  if (!new_slot(p, BOOL, at, &slot) || !store(p, slot, good.reg, at))
    return false;
  close_block(p, BRANCH, sum.reg, at);
  if (!open_block(p, at))
    return false;
  const unsigned bad = p->block;
  Value no;
  if (!constant(p, BOOL, 0, at, &no) || !store(p, slot, no.reg, at))
    return false;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = p->ir->blocks[bad].to = p->block;
  p->ir->blocks[head].other = bad;
  if (!load_slot(p, slot, BOOL, at, &good))
    return false;
  value[verdict] = good.reg;
  return make_struct(p, t, at, value, out);
}
bool decoded(Parser *p, Span at, Value *bytes, Value *out) {
  unsigned char t;
  const Span where = p->tok;
  return type(p, &t) && need(p, ')') && model(p, t, where, at, bytes, out);
}
bool web_call(Parser *p, unsigned module, Value *out, unsigned depth,
              bool *known) {
  const Frontend *f = p->front;
  const char *of = f->source[f->scope[module].source].name;
  const Span at = {p->tok.end, p->tok.end + 5};
  const unsigned char *s = p->src + p->tok.end;
  const unsigned left = p->length - p->tok.end;
  *known = false;
  if (f->implied[USE_MODEL] && of && !strcmp(of, "std::json") && left > 7 &&
      !memcmp(s, "decode(", 7)) {
    *known = true;
    advance(p);
    advance(p);
    advance(p);
    /* decode(Type, bytes), whose bytes come first when it runs. */
    const Spot type_ = here_now(p);
    unsigned char unused;
    const unsigned outer = p->nheld, temps = p->ntemps;
    Value bytes;
    if (!type(p, &unused) || !need(p, ','))
      return false;
    p->lends = true;
    if (!expression(p, &bytes, depth + 1) || !lend(p, &bytes))
      return false;
    if (!unify(&p->types, bytes.elem, U8) || p->kind != ')')
      return fail(p, 208, bytes.at, "type mismatch");
    const Spot end = here_now(p);
    /* Only the name of the type is read again. */
    p->tok = type_.tok;
    p->kind = type_.kind;
    p->brackets = type_.brackets;
    unsigned char t;
    if (!type(p, &t))
      return false;
    p->tok = type_.tok;
    p->kind = type_.kind;
    if (!model(p, t, type_.tok, at, &bytes, out))
      return false;
    back_to(p, end);
    p->nheld = outer;
    return need(p, ')') && drop_temps(p, temps, at);
  }
  if (module + 1 != f->implied[USE_SITE] || left < 5 || memcmp(s, "json(", 5))
    return false;
  *known = true;
  advance(p);
  advance(p);
  advance(p);
  Value args[2];
  const unsigned a = p->tok.end;
  const bool member_ = p->kind == TK_ID && a < p->length && p->src[a] == ':';
  if (p->kind == ')' || member_) {
    if (!constant(p, U64, 200, at, &args[0]))
      return false;
  } else if (!expression(p, &args[0], depth + 1) ||
             !require(p, &args[0], U64, args[0].at) ||
             (p->kind != ')' && !need(p, ',')))
    return false;
  return json_object(p, at, &args[1], depth) &&
         library_call(p, USE_SITE, "json_body", args, 2, at, out);
}
