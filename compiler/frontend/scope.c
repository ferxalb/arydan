/* Names as one point of a module sees them: its own items declared so far and
   the public items of the modules it imports. */
#include "frontend/parser.h"
const Item *here(const Parser *p, unsigned id, unsigned kinds) {
  return find_item(&p->front->scope[p->module], p->limit, p->global[id], kinds);
}
bool declare_item(Parser *p, Item item, unsigned id) {
  Scope *s = &p->front->scope[p->module];
  if (s->count == ITEMS)
    return fail(p, 2, item.at, "module item limit");
  item.name = p->global[id];
  s->item[s->count++] = item;
  return true;
}
const Item *qualified(Parser *p, const Item *import, unsigned kinds,
                      unsigned missing, Span *at) {
  advance(p);
  Span where = *at = p->tok;
  unsigned id;
  if (!name(p, &id))
    return NULL;
  const Scope *s = &p->front->scope[import->index];
  const Item *found = find_item(s, s->count, p->global[id], kinds);
  if (!found)
    fail(p, missing, where,
         missing == 202 ? "expected a type name" : "unknown name in module");
  else if (!found->shared) {
    fail(p, 231, where, "private to its module");
    return NULL;
  }
  return found;
}
bool known_name(Parser *p, const char *text, unsigned *global) {
  bool full;
  return intern(&p->front->names, (const unsigned char *)text,
                (unsigned)strlen(text), global, &full) ||
         fail(p, full ? 2 : 4, p->tok,
              full ? "symbol limit" : "allocation failed");
}
bool made_name(Parser *p, const char *text, unsigned *global) {
  bool full;
  return intern_copy(&p->front->names, text, global, &full) ||
         fail(p, full ? 2 : 4, p->tok,
              full ? "symbol limit" : "allocation failed");
}
bool sees_type(const Parser *p, unsigned k) {
  unsigned module = p->ir->types[k].module;
  const Scope *s = &p->front->scope[module];
  bool own = module == p->module;
  if (!own && !imported(p->ir, p->module, module))
    return false;
  unsigned visible = own && p->limit < s->count ? p->limit : s->count;
  for (unsigned j = 0; j < visible; j++)
    if (s->item[j].kind == ITEM_TYPE && s->item[j].index == TYPE_FIRST + k)
      return own || s->item[j].shared;
  return false;
}
bool hidden(const Frontend *f, unsigned type, unsigned module) {
  const Scope *s = &f->scope[module];
  for (unsigned j = 0; j < s->count; j++)
    if (s->item[j].kind == ITEM_TYPE && s->item[j].index == type)
      return !s->item[j].shared;
  return false;
}
