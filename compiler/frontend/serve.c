/* `web` in the 2026 edition. Routes are known where they are registered, so a
   server is a loop that is made here: it asks for the next request, compares it
   with each route in the order written and calls the handler. Nothing is looked
   up while it runs. Everything about connections is std::serve, and requests and
   responses are std::site, which knows no socket. */
#include "frontend/parser.h"
static const struct {
  const char *name;
  unsigned char method; /* of std::http */
  bool stream;
} methods[] = {{"get", 1, false},        {"post", 3, false},
               {"put", 4, false},        {"delete", 5, false},
               {"patch", 7, false},      {"get_stream", 1, true},
               {"post_stream", 3, true}, {"put_stream", 4, true}};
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
static unsigned method_word(const Parser *p, bool *is_stream_out) {
  for (unsigned k = 0; k < METHODS; k++)
    if (word(p, methods[k].name)) {
      if (is_stream_out)
        *is_stream_out = methods[k].stream;
      return methods[k].method;
    }
  return 0;
}
static bool config_word(const Parser *p, const char **fn_out) {
  static const struct {
    const char *word, *fn;
  } cfg[] = {{"workers", "with_workers"},
             {"connections", "with_connections"},
             {"timeout", "with_timeout"},
             {"max_body", "with_max_body"}};
  for (unsigned k = 0; k < sizeof cfg / sizeof *cfg; k++)
    if (word(p, cfg[k].word)) {
      if (fn_out)
        *fn_out = cfg[k].fn;
      return true;
    }
  return false;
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
      bool stream = false;
      const bool route = method_word(p, &stream) != 0;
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
      p->handler[id] = route && stream            ? 3
                       : !route && hook == HOOK_AFTER ? 2
                                                      : 1;
    }
  }
  back_to(p, start);
  return true;
}
unsigned handler_type(Parser *p, unsigned position) {
  unsigned id;
  if (p->as || !add_name(p, p->fn->name, &id) || !p->handler[id])
    return 0;
  if (position == 1 && p->handler[id] == 3)
    return site_type(p, "Stream");
  if (position)
    return 0;
  return site_type(p, p->handler[id] == 2 ? "Response" : "Request");
}
bool is_server(Parser *p, const Value *v) {
  const unsigned t = p->front->implied[USE_SITE] ? site_type(p, "Server") : 0;
  return t && settle(&p->types, v->type) == t;
}
bool is_stream(Parser *p, const Value *v) {
  const unsigned t = p->front->implied[USE_SITE] ? site_type(p, "Stream") : 0;
  return t && settle(&p->types, v->type) == t;
}
static bool wrong(Parser *p, Span at, const char *why) {
  return fail(p, 245, at, why);
}
/* The function that a registration names. */
static bool handler(Parser *p, unsigned takes_, bool stream, Handler *out) {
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
  const bool sig_ok =
      stream ? (g->arity == 2 && p->ir->ins[g->first].type == takes_ &&
                p->ir->ins[g->first + 1].type == site_type(p, "Stream"))
             : (g->arity == 1 && p->ir->ins[g->first].type == takes_);
  if (!sig_ok ||
      !is(p,
          &(Value){.type = g->returns ? g->returns
                                      : term_of(i->ordinal, RESULT)},
          (uint16_t)site_type(p, "Response")))
    return wrong(p, at,
                 stream ? "a streaming handler takes (Request, Stream) and "
                          "returns Response"
                        : "a handler takes a request and returns a response");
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
typedef struct {
  Span at;
  uint32_t host;
  unsigned header;
} Loop;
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
static bool lent_ro(Parser *p, const Loop *l, unsigned n, Value *args) {
  for (unsigned k = 0; k < n; k++) {
    Access a = {.base = l->host,
                .part = (uint16_t)k,
                .elem = k ? U8 : U64,
                .root = origin_of(l->host, k),
                .lend = false,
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
                    const Value *pattern_, bool is_stream_, Value *response) {
  Value args[3], request;
  if (!lent(p, l, 2, args))
    return false;
  args[2] = *pattern_;
  if (!library_call(p, USE_SERVE, is_stream_ ? "stream_request" : "request",
                    args, 3, l->at, &request))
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
static bool check_buffered(Parser *p, const Loop *l) {
  Value state_arg[1], err_code, zero, none;
  if (!lent_ro(p, l, 1, state_arg) ||
      !library_call(p, USE_SERVE, "buffered_error", state_arg, 1, l->at,
                    &err_code) ||
      !constant(p, U64, 0, l->at, &zero) ||
      !combine(p, NE, l->at, &err_code, &zero))
    return false;
  const unsigned br = p->block;
  close_block(p, BRANCH, err_code.reg, l->at);
  if (!open_block(p, l->at))
    return false;
  p->ir->blocks[br].to = p->block;
  Value rargs[4], ro[1];
  if (!lent_ro(p, l, 1, ro) ||
      !library_call(p, USE_SERVE, "buffered_error", ro, 1, l->at, &rargs[3]) ||
      !lent(p, l, 3, rargs) ||
      !library_call(p, USE_SERVE, "refuse_buffered", rargs, 4, l->at, &none) ||
      !back(p, l, true))
    return false;
  p->ir->blocks[br].other = p->block;
  return true;
}
static bool guarded(Parser *p, const Loop *l, const Value *none) {
  Value response, code = {.at = l->at}, zero;
  if (!handled(p, l, &p->hook[HOOK_BEFORE], none, true, &response))
    return false;
  const Type *d = &p->ir->types[site_type(p, "Response") - TYPE_FIRST];
  Inst i = {.op = EXTRACT,
            .type = p->ir->field_type[d->first],
            .at = l->at,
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
  const uint32_t passed = response.reg;
  if (!answer(p, l, &response) || !back(p, l, true))
    return false;
  p->ir->blocks[head].other = p->block;
  p->temp[p->ntemps++] = passed;
  return drop_temps(p, p->ntemps - 1, l->at);
}
static bool routed(Parser *p, const Loop *l, const Route *r,
                   const Value *path_) {
  Value args[4], hit, response, none;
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
  if (r->stream) {
    Value sargs[3], req, strm, dargs[4];
    if (!lent_ro(p, l, 2, sargs))
      return false;
    sargs[2] = *path_;
    if (!library_call(p, USE_SERVE, "stream_request", sargs, 3, l->at, &req) ||
        !library_call(p, USE_SERVE, "stream_make", sargs, 2, l->at, &strm))
      return false;
    Inst ci = {.op = CALL, .at = l->at, .n = 2, .arg = {req.reg, strm.reg}};
    Value hargs[2] = {req, strm};
    response = (Value){.at = l->at};
    if (!finish_call(p, &r->handler.item, r->handler.module, &ci, hargs,
                     p->nheld, &response) ||
        !lent(p, l, 3, dargs))
      return false;
    dargs[3] = response;
    if (!library_call(p, USE_SERVE, "stream_done", dargs, 4, l->at, &none) ||
        !back(p, l, true))
      return false;
  } else {
    if (!check_buffered(p, l) ||
        !handled(p, l, &r->handler, path_, false, &response) ||
        !answer(p, l, &response) || !back(p, l, true))
      return false;
  }
  p->ir->blocks[head].other = p->block;
  return true;
}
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
    if (!check_buffered(p, &l) ||
        !handled(p, &l, &p->hook[HOOK_MISSING], &paths[p->nroutes], false,
                 &response))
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
  bool stream = false;
  const unsigned method = method_word(p, &stream);
  unsigned hook;
  const char *cfg_fn = NULL;
  const bool cfg = config_word(p, &cfg_fn);
  const bool hooks = hook_word(p, &hook);
  const bool tls = word(p, "listen_tls"), listens = tls || word(p, "listen");
  if (!method && !hooks && !listens && !cfg)
    return fail(p, 219, at, "unknown field or variant");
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
  if (cfg) {
    unsigned id;
    if (!add_name(p, name_, &id) || !p->bind[id].mut)
      return wrong(p, at, "server settings require a mutable server variable");
    Value val, updated;
    if (!expression(p, &val, depth + 1) || !require(p, &val, U64, val.at) ||
        !need(p, ')'))
      return false;
    Value cargs[2] = {app, val};
    if (!library_call(p, USE_SITE, cfg_fn, cargs, 2, at, &updated) ||
        !store(p, p->bind[id].index, updated.reg, at))
      return false;
    *out = (Value){.type = UNIT, .at = at};
    return true;
  }
  if (listens)
    return listen(p, &app, at, tls, out, depth);
  if (hooks) {
    if (p->hook[hook].item.kind)
      return wrong(p, at, "this is registered already");
    if (!handler(p, site_type(p, hook == HOOK_AFTER ? "Response" : "Request"),
                 false, &p->hook[hook]))
      return false;
  } else {
    Route r = {.method = (unsigned char)method, .stream = stream, .pattern = p->tok};
    if (p->kind != TK_TEXT || !pattern(p, p->tok))
      return wrong(p, p->tok, "a route is a path that begins with /");
    if (p->nroutes == ROUTES)
      return fail(p, 2, at, "route limit");
    for (unsigned k = 0; k < p->nroutes; k++)
      if (p->route[k].method == method &&
          same_text(p, p->route[k].pattern, r.pattern))
        return wrong(p, r.pattern, "this is registered already");
    advance(p);
    if (!need(p, ',') ||
        !handler(p, site_type(p, "Request"), stream, &r.handler))
      return false;
    p->route[p->nroutes++] = r;
  }
  *out = (Value){.type = UNIT, .at = at};
  return need(p, ')');
}
bool stream_method(Parser *p, Value *out, unsigned depth) {
  Value strm = *out;
  advance(p);
  const Span at = p->tok;
  const bool is_read = word(p, "read"), is_begin = word(p, "begin"),
             is_begin_sized = word(p, "begin_sized"),
             is_write = word(p, "write"), is_finish = word(p, "finish"),
             is_chunked = word(p, "is_chunked"),
             is_total = word(p, "total_bytes");
  if (!strm.implied)
    return fail(p, 213, at, "stream must be a named variable");
  Access da = {.base = strm.reg,
               .part = 0,
               .elem = U8,
               .root = origin_of(strm.reg, 0),
               .lend = true,
               .at = at};
  const unsigned outer = p->nheld, temps = p->ntemps;
  advance(p);
  if (!need(p, '('))
    return false;
  if (is_read) {
    Value dst, data;
    p->lends = true;
    if (!expression(p, &dst, depth + 1) || !need(p, ')') || !lend(p, &dst) ||
        !unify(&p->types, dst.elem, U8))
      return false;
    hold(p, &dst);
    if (!all_of(p, &da, at, &data))
      return false;
    Value args[2] = {data, dst};
    p->nheld = outer;
    return library_call(p, USE_SERVE, "stream_read", args, 2, at, out) &&
           drop_temps(p, temps, at);
  }
  if (is_begin) {
    Value code, ctype, data, chunked;
    if (!expression(p, &code, depth + 1) || !require(p, &code, U64, code.at) ||
        !need(p, ','))
      return false;
    p->lends = true;
    if (!expression(p, &ctype, depth + 1) || !need(p, ')') ||
        !lend(p, &ctype) || !unify(&p->types, ctype.elem, U8) ||
        !constant(p, U64, 0, at, &data) || !constant(p, BOOL, 1, at, &chunked))
      return false;
    Value sd;
    hold(p, &ctype);
    if (!all_of(p, &da, at, &sd))
      return false;
    Value args[5] = {sd, code, ctype, data, chunked};
    p->nheld = outer;
    return library_call(p, USE_SERVE, "stream_begin", args, 5, at, out) &&
           drop_temps(p, temps, at);
  }
  if (is_begin_sized) {
    Value code, ctype, length, sd, chunked;
    if (!expression(p, &code, depth + 1) || !require(p, &code, U64, code.at) ||
        !need(p, ','))
      return false;
    p->lends = true;
    if (!expression(p, &ctype, depth + 1) || !need(p, ',') ||
        !lend(p, &ctype) || !unify(&p->types, ctype.elem, U8) ||
        !expression(p, &length, depth + 1) ||
        !require(p, &length, U64, length.at) || !need(p, ')') ||
        !constant(p, BOOL, 0, at, &chunked))
      return false;
    hold(p, &ctype);
    if (!all_of(p, &da, at, &sd))
      return false;
    Value args[5] = {sd, code, ctype, length, chunked};
    p->nheld = outer;
    return library_call(p, USE_SERVE, "stream_begin", args, 5, at, out) &&
           drop_temps(p, temps, at);
  }
  if (is_write) {
    Value chunk, sd;
    p->lends = true;
    if (!expression(p, &chunk, depth + 1) || !need(p, ')') ||
        !lend(p, &chunk) || !unify(&p->types, chunk.elem, U8))
      return false;
    hold(p, &chunk);
    if (!all_of(p, &da, at, &sd))
      return false;
    Value args[2] = {sd, chunk};
    p->nheld = outer;
    return library_call(p, USE_SERVE, "stream_write", args, 2, at, out) &&
           drop_temps(p, temps, at);
  }
  if (is_finish) {
    Value sd;
    if (!need(p, ')') || !all_of(p, &da, at, &sd))
      return false;
    return library_call(p, USE_SERVE, "stream_finish", &sd, 1, at, out) &&
           drop_temps(p, temps, at);
  }
  if (is_chunked || is_total) {
    const char *fn = is_chunked ? "stream_is_chunked" : "stream_total";
    da.lend = false;
    Value sd;
    if (!need(p, ')') || !all_of(p, &da, at, &sd))
      return false;
    return library_call(p, USE_SERVE, fn, &sd, 1, at, out) &&
           drop_temps(p, temps, at);
  }
  return fail(p, 219, at, "unknown stream method");
}
static bool json_type_call(Parser *p, Span at, bool diag, Value *out,
                           unsigned depth) {
  advance(p);
  advance(p);
  advance(p);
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
  p->tok = type_.tok;
  p->kind = type_.kind;
  p->brackets = type_.brackets;
  unsigned char t;
  if (!type(p, &t))
    return false;
  p->tok = type_.tok;
  p->kind = type_.kind;
  const bool ok =
      diag ? diagnosed(p, at, &bytes, out) : decoded(p, at, &bytes, out);
  if (!ok)
    return false;
  back_to(p, end);
  p->nheld = outer;
  return need(p, ')') && drop_temps(p, temps, at);
}
bool web_call(Parser *p, unsigned module, Value *out, unsigned depth,
              bool *known) {
  const Frontend *f = p->front;
  const char *of = f->source[f->scope[module].source].name;
  const Span at = {p->tok.end, p->tok.end + 5};
  const unsigned char *s = p->src + p->tok.end;
  const unsigned left = p->length - p->tok.end;
  *known = false;
  if (f->implied[USE_MODEL] && of && !strcmp(of, "std::json")) {
    if (left > 7 && !memcmp(s, "decode(", 7)) {
      *known = true;
      return json_type_call(p, at, false, out, depth);
    }
    if (left > 9 && !memcmp(s, "diagnose(", 9)) {
      *known = true;
      return json_type_call(p, at, true, out, depth);
    }
    if (left > 7 && !memcmp(s, "encode(", 7)) {
      *known = true;
      advance(p);
      advance(p);
      advance(p);
      const unsigned temps = p->ntemps;
      Value val;
      p->lends = true;
      if (!expression(p, &val, depth + 1) || !need(p, ')'))
        return false;
      return encoded(p, at, &val, out) && drop_temps(p, temps, at);
    }
  }
  if (module + 1 != f->implied[USE_SITE])
    return false;
  if (left > 12 && !memcmp(s, "stream_from(", 12)) {
    *known = true;
    advance(p);
    advance(p);
    advance(p);
    const unsigned outer = p->nheld, temps = p->ntemps;
    Value args[2];
    p->lends = true;
    if (!expression(p, &args[0], depth + 1) || !lend(p, &args[0]) ||
        !unify(&p->types, args[0].elem, U8) || !need(p, ',') ||
        !expression(p, &args[1], depth + 1) ||
        !require(p, &args[1], U64, args[1].at) || !need(p, ')'))
      return false;
    hold(p, &args[0]);
    p->nheld = outer;
    return library_call(p, USE_SITE, "stream_from", args, 2, at, out) &&
           drop_temps(p, temps, at);
  }
  if (left < 5 || memcmp(s, "json(", 5))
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
