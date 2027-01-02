#ifndef NAMES_H
#define NAMES_H
/* What the modules of one program declare, and the identity of each name. A
   name has one identity in the whole program, so that a field or variant of
   one module can be asked for in another. A module sees its own items, each
   from where it is declared, and the public items of the modules it imports. */
#include "ir/internal.h"
/* Identities are 16 bits in EryIR. */
enum { NAMES = UINT16_MAX };
typedef struct {
  const unsigned char *text;
  unsigned length;
} Name;
/* Spellings that the compiler made up, which the table keeps itself. */
typedef struct Made Made;
typedef struct {
  Name *name;
  uint32_t *index; /* open addressing: identity plus one, 0 empty */
  unsigned count, cap, slots;
  Made *made;
} Names;
/* Identity of a spelling, which must outlive the table. False without memory or
   past NAMES, told apart by *full. */
bool intern(Names *, const unsigned char *, unsigned length, unsigned *id,
            bool *full);
/* The same for one that does not outlive it, of which the table has a copy. */
bool intern_copy(Names *, const char *, unsigned *id, bool *full);
void forget_names(Names *);

enum { ITEM_FUNCTION = 1, ITEM_GENERIC, ITEM_TYPE, ITEM_IMPORT };
typedef struct {
  Span at;        /* the name, in the source of the module */
  uint32_t index; /* function, generic, type id or module */
  uint16_t name;  /* identity */
  unsigned char kind;
  unsigned char ordinal; /* of a function, among those its module declares */
  bool shared;
} Item;
/* A module declares at most FUNCS functions, and a program at most TYPES types
   and MODULES modules. */
enum { ITEMS = FUNCS + TYPES + MODULES };
typedef struct {
  unsigned source; /* its place among the sources */
  unsigned count;
  Item item[ITEMS];
} Scope;
/* The item of one of these kinds (a bit per kind) with this name among the
   first `visible`, or NULL. */
const Item *find_item(const Scope *, unsigned visible, unsigned name,
                      unsigned kinds);
#endif
