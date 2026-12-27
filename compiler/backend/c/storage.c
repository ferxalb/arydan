/* Storage: buffers, windows, fixed arrays and structs, and the calls that hand
   them on. An owned buffer is known to the runtime by its root. The register
   that holds an owning struct has one root for each buffer in it, in order of
   declaration. */
#include "backend/c/emitter.h"
/* Hands the roots of one register's buffers to another. */
static void hand(const Unit *u, unsigned to, unsigned from, unsigned n) {
  for (unsigned k = 0; k < n; k++) {
    fprintf(u->out, "ery_root[%u]=ery_root[%u];ery_root[%u]=0;\n", to + k,
            from + k, from + k);
    if (u->network)
      fprintf(u->out, "ery_extent[%u]=ery_extent[%u];\n", to + k, from + k);
  }
}
/* A register that gave away what it owned has no elements left to reach. */
static void forget(const Unit *u, unsigned r) {
  unsigned type = u->p->ins[r].type;
  if (type == HEAP)
    fprintf(u->out, "n%u=0;\n", r);
  else
    fprintf(u->out, "v%u=(t%u){0};\n", r, type);
}
static void member(const Unit *u, unsigned r, const Place *at) {
  fprintf(u->out, "v%u", r);
  for (unsigned k = 0; k < at->n; k++)
    fprintf(u->out, ".f%u", (unsigned)at->member[k]);
}
/* An access to elements in a register that is storage itself: its address is p
   and its length n. */
static void access(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned a = i->arg[0], b = i->arg[1], c = i->arg[2];
  if (i->op == LEN)
    fprintf(out, "v%u=n%u;\n", j, a);
  else if (i->op == INDEX) {
    fprintf(out, "if(v%u>=n%u)", b, a);
    trap(u, 403, i->at);
    if (i->type == U64)
      fprintf(out, "v%u=p%u[v%u];\n", j, a, b);
    else {
      load(u, j, i->type);
      fprintf(out, "p%u[v%u]", a, b);
      loaded(u, i->type);
    }
  } else if (i->op == SET) {
    fprintf(out, "if(v%u>=n%u)", b, a);
    trap(u, 403, i->at);
    if (i->elem == U64)
      fprintf(out, "p%u[v%u]=v%u;\n", a, b, c);
    else {
      fprintf(out, "p%u[v%u]=", a, b);
      stored(u, i->elem, c);
    }
  } else {
    fprintf(out, "if(v%u>v%u||v%u>n%u)", b, c, c, a);
    trap(u, 404, i->at);
    fprintf(out, "p%u=p%u+v%u;n%u=v%u-v%u;\n", j, a, b, j, c, b);
  }
}
/* The same for one buffer of an owning struct. */
static void access_member(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned a = i->arg[0], b = i->arg[1], c = i->arg[2];
  Place at;
  if (!find_buffer(u->p, u->layout, u->p->ins[a].type, i->target, &at))
    return;
  if (i->op == LEN)
    fprintf(out, "v%u=", j);
  else if (i->op == INDEX || i->op == SET)
    fprintf(out, "if(v%u>=", b);
  else
    fprintf(out, "if(v%u>v%u||v%u>", b, c, c);
  member(u, a, &at);
  if (i->op == LEN) {
    fputs(".n;\n", out);
    return;
  }
  fputs(".n)", out);
  trap(u, i->op == INDEX || i->op == SET ? 403 : 404, i->at);
  if (i->op == INDEX)
    load(u, j, i->type);
  else if (i->op != SET)
    fprintf(out, "p%u=", j);
  fprintf(out, "((%s*)", narrow(u, at.type - BUFFER));
  member(u, a, &at);
  if (i->op == INDEX) {
    fprintf(out, ".p)[v%u]", b);
    loaded(u, i->type);
  } else if (i->op == SET) {
    fprintf(out, ".p)[v%u]=", b);
    stored(u, i->elem, c);
  } else
    fprintf(out, ".p)+v%u;n%u=v%u-v%u;\n", b, j, c, b);
}
/* Releases some of the buffers in a register, the last first. */
static void release_parts(const Unit *u, unsigned r, unsigned first,
                          unsigned n) {
  for (unsigned k = first + n; k > first; k--) {
    Place at;
    if (!find_buffer(u->p, u->layout, u->p->ins[r].type, k - 1, &at))
      continue;
    fprintf(u->out, "ery_drop(%u,", (unsigned)u->root[r] + k - 1);
    member(u, r, &at);
    fputs(".n);\n", u->out);
  }
}
/* What a register holds, as the value of a member, which comes before it. The
   roots of its buffers become those from `root` on. */
static void install(const Unit *u, unsigned type, unsigned from,
                    unsigned root) {
  if (type >= BUFFER)
    fprintf(u->out, "(ery_own){p%u,n%u};\n", from, from);
  else if (is_struct(u->p, type))
    fprintf(u->out, "v%u;\n", from);
  else
    stored(u, type, from);
  unsigned n = owned_by(u, u->p->ins[from].type);
  if (n) {
    hand(u, root, u->root[from], n);
    forget(u, from);
  }
}
/* Members of an owning struct, copied out or replaced. */
static void leaf(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned base = i->arg[0], type = u->p->ins[base].type,
           want = i->op == EXTRACT ? i->type : i->elem;
  Place at;
  if (!find_member(u->p, u->layout, type, i->target, want, &at))
    return;
  if (i->op == EXTRACT) {
    bool whole = is_struct(u->p, want);
    if (whole)
      fprintf(out, "v%u=", j);
    else
      load(u, j, want);
    member(u, base, &at);
    if (whole)
      fputs(";\n", out);
    else
      loaded(u, want);
    return;
  }
  release_parts(u, base, at.buffer, shape_of(u->p, u->layout, want).buffers);
  member(u, base, &at);
  fputs("=", out);
  install(u, want, i->arg[1], u->root[base] + at.buffer);
}
bool memory(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned a = i->n > 0 ? i->arg[0] : 0, b = i->n > 1 ? i->arg[1] : 0;
  /* The runtime reports these failures, so it is told which file asked. */
  if (u->modules > 1 && (i->op == ALLOC || i->op == NEW))
    fprintf(out, "ery_file=%u;\n", u->module);
  switch (i->op) {
  case REGION_ENTER:
    fprintf(out, "m%u=ery_top;\n", (unsigned)i->target);
    return true;
  case REGION_EXIT:
    fprintf(out, "ery_release(m%u);\n", (unsigned)i->target);
    return true;
  case ALLOC:
    if (i->elem == U64)
      fprintf(out, "p%u=ery_alloc(v%u,%u,%u);n%u=v%u;\n", j, a, i->at.start,
              i->at.end, j, a);
    else
      fprintf(out, "p%u=ery_typed(v%u,%u,%u,%u);n%u=v%u;\n", j, a,
              type_bytes(i->elem), i->at.start, i->at.end, j, a);
    return true;
  case ARRAY:
    fprintf(out, "memset(a%u,0,sizeof a%u);p%u=a%u;n%u=%" PRIu64 ";\n", j, j, j,
            j, j, i->value);
    return true;
  case COPY:
    fprintf(out, "memcpy(a%u,p%u,(size_t)n%u*sizeof *a%u);p%u=a%u;n%u=n%u;\n",
            j, a, a, j, j, j, j, a);
    return true;
  case LEN:
  case INDEX:
  case SET:
  case SLICE:
  case BORROW:
    if (u->p->ins[a].type < TYPE_FIRST)
      access(u, i, j);
    else
      access_member(u, i, j);
    return true;
  case NEW:
    fprintf(out, "p%u=ery_new(v%u,%u,%u,%u,%u);n%u=v%u;\n", j, a,
            type_bytes(i->elem), (unsigned)u->root[j], i->at.start, i->at.end,
            j, a);
    return true;
  case MOVE:
  case REFILL: {
    unsigned to = i->op == MOVE ? j : a, from = i->op == MOVE ? a : b,
             type = u->p->ins[from].type;
    if (type == HEAP)
      fprintf(out, "p%u=p%u;n%u=n%u;\n", to, from, to, from);
    else
      fprintf(out, "v%u=v%u;\n", to, from);
    hand(u, u->root[to], u->root[from], owned_by(u, type));
    forget(u, from);
    return true;
  }
  case DROP: {
    unsigned type = u->p->ins[a].type;
    if (type == HEAP)
      fprintf(out, "ery_drop(%u,n%u);\n", (unsigned)u->root[a], a);
    else
      release_parts(u, a, 0, owned_by(u, type));
    forget(u, a);
    return true;
  }
  case EXTRACT:
  case REPLACE:
    leaf(u, i, j);
    return true;
  case READ_IN:
    fprintf(out, "v%u=ery_read(p%u,n%u);\n", j, a, a);
    return true;
  case WRITE_OUT:
  case WRITE_ERR:
    fprintf(out, "v%u=ery_write(%d,p%u,n%u);\n", j, i->op == WRITE_OUT ? 1 : 2,
            a, a);
    return true;
  case ARG_COUNT:
  case ARG_GET:
  case READ_FILE:
  case CREATE_FILE:
    access_operation(u, i, j);
    return true;
  case CLOCK:
  case NET_LISTEN:
  case NET_CONNECT:
  case NET_WAIT:
  case NET_READABLE:
  case NET_WRITABLE:
  case NET_ACCEPT:
  case NET_RECEIVE:
  case NET_SEND:
  case NET_CLOSE:
    network_operation(u, i, j);
    return true;
  case PUT_BYTES:
    fprintf(out, "v%u=ery_put(p%u,n%u,v%u,p%u,n%u);\n", j, a, a, b,
            (unsigned)i->arg[2], (unsigned)i->arg[2]);
    return true;
  case FIND_BYTE:
    fprintf(out, "v%u=ery_find_byte(p%u,n%u,v%u,v%u);\n", j, a, a, b,
            (unsigned)i->arg[2]);
    return true;
  case COUNT_BYTE:
    fprintf(out, "v%u=ery_count_byte(p%u,n%u,v%u,v%u);\n", j, a, a, b,
            (unsigned)i->arg[2]);
    return true;
  case EQUAL_BYTES:
    fprintf(out, "v%u=ery_eq_bytes(p%u,n%u,p%u,n%u);\n", j, a, a, b, b);
    return true;
  case PREFIX_BYTES:
    fprintf(out, "v%u=ery_prefix_bytes(p%u,n%u,p%u,n%u);\n", j, a, a, b, b);
    return true;
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
    netx_operation(u, i, j);
    return true;
  default:
    return false;
  }
}
/* Struct construction, member reads, member replacement. */
void aggregate(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  const IR *p = u->p;
  if (i->op == FIELD) {
    unsigned base = i->arg[0];
    if (is_struct(p, i->type))
      fprintf(out, "v%u=v%u.f%u;\n", j, base, (unsigned)i->target);
    else {
      load(u, j, i->type);
      fprintf(out, "v%u.f%u", base, (unsigned)i->target);
      loaded(u, i->type);
    }
    return;
  }
  const Type *d = &p->types[i->type - TYPE_FIRST];
  unsigned first = 0, count_ = d->count;
  if (i->op == INSERT) {
    fprintf(out, "v%u=v%u;\n", j, (unsigned)i->arg[0]);
    first = i->target;
    count_ = first + 1;
  }
  for (unsigned k = first; k < count_; k++) {
    unsigned from = i->op == INSERT ? i->arg[1] : p->operands[i->arg[0] + k],
             field = d->first + k;
    fprintf(out, "v%u.f%u=", j, k);
    install(u, p->field_type[field], from,
            u->owners ? u->root[j] + u->layout->buffer[field] : 0);
  }
}
void call(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  const Function *g = &u->p->f[i->target];
  const Inst *parameter = &u->p->ins[g->first];
  unsigned back = owned_by(u, i->type);
  for (unsigned x = 0; x < i->n; x++) {
    unsigned n = owned_by(u, parameter[x].type);
    if (n)
      hand(u, u->root[g->first + x], u->root[i->arg[x]], n);
  }
  if (i->type == HEAP)
    fputs("{const ery_own o=", out);
  else if (i->type != UNIT)
    fprintf(out, "v%u=", j);
  fprintf(out, "f%u(", (unsigned)i->target);
  for (unsigned x = 0; x < i->n; x++) {
    unsigned r = i->arg[x];
    if (reference(parameter[x].type))
      fprintf(out, "%sp%u,n%u", x ? "," : "", r, r);
    else
      fprintf(out, "%sv%u", x ? "," : "", r);
  }
  fputs(");\n", out);
  if (i->type == HEAP)
    fprintf(out, "p%u=o.p;n%u=o.n;}\n", j, j);
  if (back)
    hand(u, u->root[j], 0, back);
  for (unsigned x = 0; x < i->n; x++)
    if (owned_by(u, parameter[x].type))
      forget(u, i->arg[x]);
}
/* A return. What it hands to the caller waits at the first roots. */
void give_back(const Unit *u, const Function *f, unsigned value) {
  unsigned n = owned_by(u, f->returns);
  if (n)
    hand(u, 0, u->root[value], n);
  if (f->returns == HEAP)
    fprintf(u->out, "return (ery_own){p%u,n%u};\n", value, value);
  else if (f->returns == UNIT)
    fputs("return;\n", u->out);
  else
    fprintf(u->out, "return v%u;\n", value);
}
