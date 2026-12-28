/* The order of the modules of a program. A module imports only modules that are
   complete before it is read, so the imports form no cycle, and the root comes
   last. The order follows the sources and their import lines alone. */
#include "frontend/parser.h"
#include "std/library.h"
#include <stdlib.h>
enum { SOURCES = MODULES + LIBRARY, NOT_A_MODULE = SOURCES };
typedef struct {
  unsigned source;
  unsigned count;
  Span at[MODULES];
  unsigned char standard[MODULES]; /* of the library */
  bool implied[IMPLIED]; /* and those that the 2026 edition needs here */
  unsigned to[MODULES];
} Links;
static bool reject(Frontend *f, unsigned code, Span at, unsigned source,
                   const char *message) {
  *f->err = (Error){code, at, message, source};
  return false;
}
/* A module's name as an import can write it. */
static bool spelled(const char *s) {
  if (!s || !*s || (*s >= '0' && *s <= '9'))
    return false;
  for (; *s; s++)
    if (!(*s == '_' || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
          (*s >= '0' && *s <= '9')))
      return false;
  return true;
}
static bool named_by(const Source *s, const Source *from, Span at) {
  size_t n = at.end - at.start;
  return s->name && strlen(s->name) == n &&
         !memcmp(s->name, from->text + at.start, n);
}
/* The same for a module of the library, where the import has what comes after
   "std::". */
static bool standard_name(const Source *s, const Source *from, Span at,
                          unsigned how) {
  Source rest = {.name = s->name + sizeof "std::" - 1};
  /* `use web` is the module for whole applications. */
  if (how == EDITION_NAME && !strcmp(rest.name, "site"))
    rest.name = "web";
  else if (how == EDITION_NAME && !strcmp(rest.name, "web"))
    return false;
  return named_by(&rest, from, at);
}
static unsigned library_place(const char *name) {
  unsigned m = 0;
  while (strcmp(library[m].name, name) != 0)
    m++;
  return m;
}
static const char *const implied_name[IMPLIED] = {
    [USE_CORE] = "std::core",
    [USE_CONSOLE] = "std::console",
    [USE_MODEL] = "std::model",
    [USE_SITE] = "std::site",
    [USE_SERVE] = "std::serve"};
/* Two imports of one source under one name: a module and one of the library. */
static bool same_word(const unsigned char *s, Span a, Span b) {
  return a.end - a.start == b.end - b.start &&
         !memcmp(s + a.start, s + b.start, a.end - a.start);
}
/* Adds the library after the sources of the caller if one of these names asks
   for a module of it. All of it is there from then on, so that each has one
   place, but only what is asked for becomes a module and counts as one. */
static bool join_library(Frontend *f, const Links *l, unsigned *n,
                         bool wanted[LIBRARY]) {
  bool any = false;
  for (unsigned k = 0; k < l->count; k++)
    for (unsigned m = 0; l->standard[k] && m < LIBRARY; m++)
      if (standard_name(&library[m], &f->source[l->source], l->at[k],
                        l->standard[k]))
        any = wanted[m] = true;
  for (unsigned u = 0; u < IMPLIED; u++)
    if (l->implied[u])
      any = wanted[library_place(implied_name[u])] = true;
  /* A module of the library imports only those before it. */
  for (unsigned m = LIBRARY; m-- > 0;)
    for (unsigned low = 0; wanted[m] && low < m; low++)
      for (unsigned k = 0; !wanted[low] && k < MODULES; k++) {
        Span at[MODULES];
        unsigned char how[MODULES];
        unsigned count;
        Error e;
        if (!head_imports(library[m].text, library[m].bytes, at, how, &count,
                          &e) ||
            k >= count)
          break;
        wanted[low] = standard_name(&library[low], &library[m], at[k], how[k]);
      }
  unsigned all = f->given;
  for (unsigned m = 0; m < LIBRARY; m++)
    all += wanted[m];
  if (any && all > MODULES)
    return reject(f, 2, (Span){0, 0}, 0, "module limit");
  if (!any || *n > f->given)
    return true;
  f->joined = malloc((*n + LIBRARY) * sizeof *f->joined);
  if (!f->joined)
    return reject(f, 4, (Span){0, 0}, 0, "allocation failed");
  memcpy(f->joined, f->source, *n * sizeof *f->joined);
  memcpy(f->joined + *n, library, sizeof library);
  f->source = f->joined;
  *n += LIBRARY;
  return true;
}
/* The head of every source, then what each name in it means. The library joins
   on the way, so its own sources are read last. */
static bool read_links(Frontend *f, Links *links, unsigned *count,
                       bool wanted[LIBRARY]) {
  for (unsigned i = 0; i < *count; i++) {
    const Source *s = &f->source[i];
    if (s->bytes > BYTES)
      return reject(f, 1, (Span){0, 0}, i, "source too large");
    if (i && i < f->given && (!spelled(s->name) || !strcmp(s->name, "root")))
      return reject(f, 236, (Span){0, 0}, i, "ambiguous module name");
    for (unsigned j = 1; j < i && i < f->given; j++)
      if (!strcmp(f->source[j].name, s->name))
        return reject(f, 236, (Span){0, 0}, i, "ambiguous module name");
    Links *l = &links[i];
    l->source = i;
    memset(l->implied, 0, sizeof l->implied);
    const bool modern = modern_source(f, i);
    if (!(modern ? edition_imports
                 : head_imports)(s->text, s->bytes, l->at, l->standard,
                                 &l->count, f->err)) {
      f->err->source = i;
      return false;
    }
    for (unsigned u = 0; modern && u < IMPLIED; u++)
      l->implied[u] = edition_implies(s->text, s->bytes, u);
    if ((i < f->given || wanted[i - f->given]) &&
        !join_library(f, l, count, wanted))
      return false;
  }
  const unsigned n = *count;
  for (unsigned i = 0; i < n; i++)
    for (unsigned k = 0; k < links[i].count; k++) {
      Span at = links[i].at[k];
      unsigned end = links[i].standard[k] ? n : f->given,
               j = links[i].standard[k] ? f->given : 1;
      while (j < end &&
             !(j < f->given ? named_by(&f->source[j], &f->source[i], at)
                            : standard_name(&f->source[j], &f->source[i], at,
                                            links[i].standard[k])))
        j++;
      if (j == end)
        return reject(f, 234, at, i, "unknown module");
      for (unsigned other = 0; other < k; other++)
        if (links[i].to[other] == j ||
            same_word(f->source[i].text, links[i].at[other], at))
          return reject(f, 236, at, i, "duplicate import");
      links[i].to[k] = j;
    }
  return true;
}
/* Depth first from the root, imports in written order. A module gets its number
   when all that it imports have theirs. A module of the library that nothing
   imports gets none, and `modules` says how many did. */
static bool order(Frontend *f, const Links *links, unsigned n,
                  const bool wanted[LIBRARY], unsigned *number,
                  unsigned *modules) {
  unsigned stack[MODULES], next[MODULES], top = 0, done = 0;
  bool open[SOURCES] = {false}, seen[SOURCES] = {false};
  /* The library comes before all else, whatever imports it, so that no limit of
     a program is ever met inside it. Its modules import nothing. */
  for (unsigned i = f->given; i < n; i++) {
    number[i] = wanted[i - f->given] ? done++ : NOT_A_MODULE;
    seen[i] = true;
  }
  stack[top] = 0;
  next[top++] = 0;
  open[0] = seen[0] = true;
  while (top) {
    unsigned i = stack[top - 1], k = next[top - 1]++;
    if (k == links[i].count) {
      number[i] = done++;
      open[i] = false;
      top--;
      continue;
    }
    unsigned j = links[i].to[k];
    if (open[j])
      return reject(f, 235, links[i].at[k], i, "import cycle");
    if (!seen[j]) {
      seen[j] = open[j] = true;
      stack[top] = j;
      next[top++] = 0;
    }
  }
  for (unsigned i = 0; i < n; i++)
    if (!seen[i])
      return reject(f, 238, (Span){0, 0}, i, "source is not imported");
  *modules = done;
  return true;
}
/* The import lines become the first items of each scope. */
static bool scopes(Frontend *f, const Links *links, unsigned n,
                   const unsigned *number, unsigned modules) {
  IR *r = f->ir;
  r->nm = modules;
  r->bytes = (unsigned)f->source[0].bytes;
  for (unsigned i = 0; i < n; i++) {
    unsigned m = number[i];
    if (m == NOT_A_MODULE)
      continue;
    Scope *s = &f->scope[m];
    s->source = i;
    s->count = 0;
    r->mod[m] = (Module){.bytes = (unsigned)f->source[i].bytes, .source = i};
    for (unsigned k = 0; k < links[i].count; k++) {
      Span at = links[i].at[k];
      unsigned to = number[links[i].to[k]], id;
      bool full;
      if (!intern(&f->names, f->source[i].text + at.start, at.end - at.start,
                  &id, &full))
        return reject(f, full ? 2 : 4, at, i,
                      full ? "symbol limit" : "allocation failed");
      s->item[s->count++] = (Item){
          .at = at, .index = to, .name = (uint16_t)id, .kind = ITEM_IMPORT};
      r->mod[m].imports[to / 64] |= UINT64_C(1) << (to % 64);
    }
    for (unsigned u = 0; u < IMPLIED; u++)
      if (links[i].implied[u]) {
        const unsigned to =
            number[f->given + library_place(implied_name[u])];
        f->implied[u] = to + 1;
        r->mod[m].imports[to / 64] |= UINT64_C(1) << (to % 64);
      }
  }
  return true;
}
/* One source that imports nothing needs no order. */
static bool alone(Frontend *f) {
  const Source *s = &f->source[0];
  f->scope = malloc(sizeof *f->scope);
  if (!f->scope)
    return reject(f, 4, (Span){0, 0}, 0, "allocation failed");
  f->scope[0].source = 0;
  f->scope[0].count = 0;
  f->ir->nm = 1;
  f->ir->bytes = (unsigned)s->bytes;
  f->ir->mod[0] = (Module){.bytes = (unsigned)s->bytes, .source = 0};
  return true;
}
bool link_modules(Frontend *f, unsigned n) {
  if (!n || n > MODULES)
    return reject(f, 2, (Span){0, 0}, 0, "module limit");
  f->given = n;
  Links *links = malloc((n + LIBRARY) * sizeof *links);
  if (!links)
    return reject(f, 4, (Span){0, 0}, 0, "allocation failed");
  bool wanted[LIBRARY] = {false};
  bool ok = read_links(f, links, &n, wanted);
  if (ok && n == 1) /* so nothing is implied either */
    ok = alone(f);
  else if (ok) {
    unsigned number[SOURCES], modules = 0;
    f->scope = malloc(n * sizeof *f->scope);
    ok = (f->scope || reject(f, 4, (Span){0, 0}, 0, "allocation failed")) &&
         order(f, links, n, wanted, number, &modules) &&
         scopes(f, links, n, number, modules);
  }
  free(links);
  return ok;
}
const Source *standard_source(unsigned k) {
  return k < LIBRARY ? &library[k] : NULL;
}
