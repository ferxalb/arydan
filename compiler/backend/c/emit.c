#include "backend/c/emitter.h"
#include <stdlib.h>
/* Every scalar is a uint64_t in canonical form: zero-extended when unsigned or
   bool, sign-extended when signed. Storage is a pointer p and an element count
   n, with elements of their own width and always of an unsigned C type, so no
   signed C arithmetic or conversion happens anywhere. Structs are C structs
   whose layout is asserted to be Erydan's. Control flow uses goto only: C may
   assume some iteration statements terminate, and Erydan loops need not. */
void trap(const Unit *u, unsigned code, Span at) {
  const bool raw = u->mode == MODE_APPLICATION;
  fprintf(u->out, "{%s%s(\"E%u %u %u", u->unwind, raw ? "fputs" : "puts", code,
          at.start, at.end);
  if (foreign(u))
    fprintf(u->out, " m%u", u->module);
  if (raw)
    fprintf(u->out, "\\n\",stderr);exit(%d);}\n", STATUS_TRAP);
  else
    fputs("\");exit(1);}\n", u->out);
}
/* The C type that stores a primitive or enum. */
const char *narrow(const Unit *u, unsigned t) {
  const Type *d = declared(u->p, t);
  switch (type_bytes(d ? d->backing : t)) {
  case 1:
    return "uint8_t";
  case 2:
    return "uint16_t";
  case 4:
    return "uint32_t";
  default:
    return "uint64_t";
  }
}
/* v = the canonical form of a stored scalar, which follows. */
void load(const Unit *u, unsigned j, unsigned type) {
  uint64_t sign = type_sign(type);
  if (sign && type != I64)
    fprintf(u->out, "v%u=((uint64_t)", j);
  else
    fprintf(u->out, "v%u=", j);
}
void loaded(const Unit *u, unsigned type) {
  uint64_t sign = type_sign(type);
  if (sign && type != I64)
    fprintf(u->out, "^UINT64_C(%" PRIu64 "))-UINT64_C(%" PRIu64 ");\n", sign,
            sign);
  else
    fputs(";\n", u->out);
}
/* The conversion that narrows a canonical scalar for storage. */
void stored(const Unit *u, unsigned type, unsigned from) {
  const Type *d = declared(u->p, type);
  if (type_bytes(d ? d->backing : type) == 8)
    fprintf(u->out, "v%u;\n", from);
  else
    fprintf(u->out, "(%s)v%u;\n", narrow(u, type), from);
}
static bool instruction(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned a = 0, b = 0;
  if (i->op >= ADD && i->op <= GE) {
    a = i->arg[0];
    b = i->arg[1];
  }
  switch (i->op) {
  case CONSTANT:
    fprintf(out, "v%u=UINT64_C(%" PRIu64 ");\n", j, i->value);
    return true;
  case ADD:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(UINT64_MAX-v%u<v%u)", a, b);
    trap(u, 401, i->at);
    break;
  case SUB:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u<v%u)", a, b);
    trap(u, 401, i->at);
    break;
  case MUL:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u!=0&&v%u>UINT64_MAX/v%u)", b, a, b);
    trap(u, 401, i->at);
    break;
  case DIV:
  case REM:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u==0)", b);
    trap(u, 402, i->at);
    break;
  case EQ:
  case NE:
    break;
  case LT:
  case LE:
  case GT:
  case GE:
    if (is_signed(i->elem)) {
      const char *flip = "UINT64_C(9223372036854775808)";
      fprintf(out, "v%u=(v%u^%s)%s(v%u^%s);\n", j, a, flip, infix(i->op), b,
              flip);
      return true;
    }
    break;
  case BAND:
  case BOR:
  case BXOR:
    fprintf(out, "v%u=v%u%sv%u;\n", j, (unsigned)i->arg[0], infix(i->op),
            (unsigned)i->arg[1]);
    return true;
  case SHL:
  case SHR:
  case BNOT:
  case NEG:
  case WADD:
  case WSUB:
  case WMUL:
    integer(u, i, j);
    return true;
  case CAST:
    conversion(u, i, j);
    return true;
  case SIZE_OF:
  case ALIGN_OF: {
    Shape s = shape_of(u->p, u->layout, i->target);
    fprintf(out, "v%u=UINT64_C(%u);\n", j,
            (unsigned)(i->op == SIZE_OF ? s.size : s.align));
    return true;
  }
  case MAKE:
  case FIELD:
  case INSERT:
    aggregate(u, i, j);
    return true;
  case NOT:
    fprintf(out, "v%u=!v%u;\n", j, (unsigned)i->arg[0]);
    return true;
  case LOAD:
    fprintf(out, "v%u=s%u;\n", j, (unsigned)i->target);
    return true;
  case STORE:
    fprintf(out, "s%u=v%u;\n", (unsigned)i->target, (unsigned)i->arg[0]);
    return true;
  case CALL:
    call(u, i, j);
    return true;
  default:
    return memory(u, i, j);
  }
  fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
  return true;
}
void value_type(const Unit *u, unsigned t) {
  if (is_struct(u->p, t))
    fprintf(u->out, "t%u", t);
  else if (t == HEAP)
    fputs("ery_own", u->out);
  else if (t == UNIT)
    fputs("void", u->out);
  else
    fputs("uint64_t", u->out);
}
/* A register, prefix v, or a slot, prefix s. */
static void variable(const Unit *u, unsigned t, char prefix, unsigned n) {
  if (is_struct(u->p, t))
    fprintf(u->out, "t%u %c%u={0};\n", t, prefix, n);
  else
    fprintf(u->out, prefix == 'v' ? "uint64_t v%u=0;\n" : "uint64_t s%u=0;\n",
            n);
}
static void declarations(const Unit *u, const Function *f) {
  const IR *p = u->p;
  for (unsigned j = f->first; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    if (i->op == ARRAY || i->op == COPY) {
      const Inst *s = i;
      while (s->op == COPY)
        s = &p->ins[s->arg[0]];
      /* C has no zero-length array. */
      fprintf(u->out, "%s a%u[%" PRIu64 "];\n", narrow(u, i->elem), j,
              s->value ? s->value : 1);
    }
    if (i->op == REGION_ENTER)
      fprintf(u->out, "size_t m%u=0;\n", (unsigned)i->target);
    if (i->op == PARAM)
      continue;
    if (reference(i->type))
      fprintf(u->out, "%s%s *p%u=0;uint64_t n%u=0;\n",
              i->type == VIEW ? "const " : "", narrow(u, i->elem), j, j);
    else if (i->type && i->type != UNIT)
      variable(u, i->type, 'v', j);
  }
  for (unsigned s = f->slot; s < f->slot_end; s++)
    variable(u, p->slots[s], 's', s);
}
static bool function(const Unit *u, unsigned k) {
  FILE *out = u->out;
  const IR *p = u->p;
  const Function *f = &p->f[k];
  fputs("static ", out);
  value_type(u, f->returns);
  fprintf(out, " f%u(", k);
  if (!f->arity)
    fputs("void", out);
  for (unsigned x = 0; x < f->arity; x++) {
    unsigned r = f->first + x;
    fputs(x ? "," : "", out);
    if (reference(p->ins[r].type))
      fprintf(out, "%s%s *p%u,uint64_t n%u",
              p->ins[r].type == VIEW ? "const " : "", narrow(u, p->ins[r].elem),
              r, r);
    else {
      value_type(u, p->ins[r].type);
      fprintf(out, " v%u", r);
    }
  }
  fputs("){\n", out);
  declarations(u, f);
  for (unsigned n = f->block; n < f->block_end; n++) {
    const Block *b = &p->blocks[n];
    /* Every block but the entry is some terminator's target. */
    if (n != f->block)
      fprintf(out, "b%u:;\n", n);
    for (unsigned j = b->first; j < b->end; j++)
      if (p->ins[j].op != PARAM && !instruction(u, &p->ins[j], j))
        return false;
    switch (b->term) {
    case JUMP:
      fprintf(out, "goto b%u;\n", (unsigned)b->to);
      break;
    case BRANCH:
      fprintf(out, "if(v%u)goto b%u;\ngoto b%u;\n", (unsigned)b->value,
              (unsigned)b->to, (unsigned)b->other);
      break;
    case RETURN:
      give_back(u, f, b->value);
      break;
    default:
      return false;
    }
  }
  fputs("}\n", out);
  return true;
}
/* Structs in declaration order, each checked against the computed layout, and
   one membership test per enum. */
static void declared_types(const Unit *u) {
  const IR *p = u->p;
  FILE *out = u->out;
  for (unsigned k = 0; k < p->nt; k++) {
    const Type *d = &p->types[k];
    unsigned id = TYPE_FIRST + k;
    if (d->kind == ENUM) {
      fprintf(out, "static inline int ery_is_t%u(uint64_t x){\nswitch(x){\n",
              id);
      for (unsigned j = 0; j < d->count; j++)
        fprintf(out, "case UINT64_C(%" PRIu64 "):\n",
                p->variant_value[d->first + j]);
      fputs("return 1;\ndefault:\nreturn 0;\n}\n}\n", out);
      continue;
    }
    fputs("typedef struct{\n", out);
    for (unsigned j = 0; j < d->count; j++) {
      unsigned t = p->field_type[d->first + j];
      if (is_struct(p, t))
        fprintf(out, "t%u f%u;\n", t, j);
      else if (t >= BUFFER)
        fprintf(out, "ery_own f%u;\n", j);
      else
        fprintf(out, "%s%s f%u;\n",
                shape_of(p, u->layout, t).align == 8 ? "_Alignas(8) " : "",
                narrow(u, t), j);
    }
    const Shape *s = &u->layout->type[k];
    fprintf(out, "}t%u;\n_Static_assert(sizeof(t%u)==%u&&_Alignof(t%u)==%u", id,
            id, (unsigned)s->size, id, (unsigned)s->align);
    for (unsigned j = 0; j < d->count; j++)
      fprintf(out, "&&offsetof(t%u,f%u)==%u", id, j,
              (unsigned)u->layout->offset[d->first + j]);
    fputs(",\"layout\");\n", out);
  }
}
/* Runs main and ends as the mode says. A program that writes to a stream nobody
   reads is told so, and is not ended by a signal. One that uses arguments,
   files or sockets is told as much of a file that may not grow. */
static void entry_point(const Unit *u, Reach reach) {
  FILE *out = u->out;
  fputs(reach.arguments ? "int main(int argc,char **argv){\n"
                        : "int main(void){\n",
        out);
  fputs("#ifdef SIGPIPE\nsignal(SIGPIPE,SIG_IGN);\n#endif\n", out);
  if (reach.arguments || reach.reads || reach.creates || u->network)
    fputs("#ifdef SIGXFSZ\nsignal(SIGXFSZ,SIG_IGN);\n#endif\n", out);
  if (reach.arguments)
    fputs("ery_count=argc>1?(uint64_t)argc-1:0;\nery_given=argv+1;\n", out);
  if (u->mode == MODE_APPLICATION)
    fprintf(out, "const uint64_t r=f%u();\nreturn r>%d?%d:(int)r;\n}\n",
            u->p->main_id, STATUS_LAST, STATUS_RANGE);
  else
    fprintf(out,
            "return printf(\"%%\" PRIu64 \"\\n\",f%u())<0||fflush(stdout)"
            "?2:0;\n}\n",
            u->p->main_id);
}
/* Without `part` a whole program. With it, which is the source of the root
   module, the functions that it makes public. */
static bool emit(const Program *program, Mode mode, const Source *part,
                 FILE *out) {
  const IR *p = &program->ir;
  Layout layout;
  if (p->nt)
    layout_all(p, &layout);
  Unit u = {.out = out,
            .p = p,
            .layout = &layout,
            .root = NULL,
            .transit = 1,
            .network = uses_network(program),
            .netx = uses_netx(program),
            .modules = module_count(p),
            .mode = mode};
  bool reads = false, writes = false, puts = false;
  bool written = true, used[PROGRAM_FUNCS];
  unsigned bulk_reads = 0; /* a bit for each that is written */
  Reach reach = {false, false, false};
  bool structs = false, words = false, typed = false, signs = false;
  for (unsigned k = 0; k < p->nt; k++)
    structs |= p->types[k].kind == STRUCT;
  for (unsigned k = 0; k < p->nfields; k++)
    u.handles |= p->field_type[k] >= BUFFER;
  if (u.handles)
    for (unsigned k = 0; k < p->nf; k++) {
      unsigned back = owned_by(&u, p->f[k].returns);
      u.transit = back > u.transit ? back : u.transit;
    }
  for (unsigned j = 0; j < p->count; j++) {
    const Inst *i = &p->ins[j];
    if (i->type == HEAP || (u.handles && owned_by(&u, i->type)))
      u.owners += owned_by(&u, i->type);
    reads |= i->op == READ_IN;
    writes |= i->op == WRITE_OUT || i->op == WRITE_ERR;
    reach.arguments |= i->op == ARG_COUNT || i->op == ARG_GET;
    reach.reads |= i->op == READ_FILE;
    reach.creates |= i->op == CREATE_FILE;
    words |= i->op == ALLOC && i->elem == U64;
    typed |= i->op == ALLOC && i->elem != U64;
    signs |=
        is_signed(i->type) && (i->op == MUL || i->op == DIV || i->op == REM);
  }
  if (part)
    part_reach(program, used);
  for (unsigned k = 0; k < p->nf; k++)
    for (unsigned j = p->f[k].first; (!part || used[k]) && j < p->f[k].end; j++) {
      const unsigned op = p->ins[j].op;
      puts |= op == PUT_BYTES;
      bulk_reads |= is_bulk_read(op) ? 1u << (op - FIND_BYTE) : 0;
    }
  uint32_t *root = NULL;
  if (u.owners) {
    root = malloc((size_t)p->count * sizeof *root);
    if (!root)
      return false;
    unsigned place = 0;
    for (unsigned j = 0; j < p->count; j++) {
      const Inst *i = &p->ins[j];
      if (i->type == HEAP || (u.handles && owned_by(&u, i->type))) {
        root[j] = u.transit + place;
        place += owned_by(&u, i->type);
      }
    }
    u.root = root;
  }
  u.unwind = u.owners ? "ery_unwind();" : p->nr ? "ery_release(0);" : "";
  const bool host = reads || writes, files = reach.reads || reach.creates,
             access = files || reach.arguments || u.network;
  if (files || u.network) /* where some systems keep O_NOFOLLOW and queues */
    fputs("#ifdef __APPLE__\n#define _DARWIN_C_SOURCE\n#endif\n", out);
  if (host || access || mode == MODE_APPLICATION)
    fputs("#define _POSIX_C_SOURCE 200809L\n#include <signal.h>\n", out);
  if (host || files || u.network)
    fputs("#include <errno.h>\n#include <unistd.h>\n", out);
  if (files || u.network)
    fputs("#include <fcntl.h>\n", out);
  if (files)
    fputs("#include <sys/stat.h>\n", out);
  if (u.network)
    fputs("#include <netinet/in.h>\n#include <poll.h>\n"
          "#include <sys/socket.h>\n#include <time.h>\n",
          out);
  if (u.netx)
    netx_headers(out);
  fputs("#include <inttypes.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
        "#include <string.h>\n",
        out);
  if (u.network)
    queue_choice(out);
  if (structs)
    fputs("#include <stddef.h>\n", out);
  if (p->nr || u.owners)
    runtime(&u);
  else {
    if (u.handles)
      handle_type(&u);
    if (u.network)
      socket_places(out);
  }
  if (p->nr)
    allocators(&u, words || !typed, typed);
  if (u.owners)
    owned(&u);
  if (signs)
    helpers(out);
  if (puts)
    bulk(out);
  if (bulk_reads)
    bulk_read_helpers(out, bulk_reads);
  if (host)
    streams(out, reads, writes);
  access_functions(out, reach);
  if (u.network)
    network_functions(&u);
  if (u.netx)
    netx_functions(out);
  declared_types(&u);
  for (unsigned k = 0; written && k < p->nf; k++) {
    if (part && !used[k])
      continue;
    u.module = p->f[k].module;
    written = function(&u, k);
  }
  free(root);
  if (!written)
    return false;
  if (part)
    part_functions(&u, part);
  else if (host || access || mode == MODE_APPLICATION)
    entry_point(&u, reach);
  else
    fprintf(
        out,
        "int main(void){return printf(\"%%\" PRIu64 \"\\n\",f%u())<0?2:0;}\n",
        p->main_id);
  return !ferror(out);
}
bool emit_c_mode(const Program *program, Mode mode, FILE *out) {
  return emit(program, mode, NULL, out);
}
bool emit_c_part(const Program *program, const Source *root, FILE *out) {
  return part_allowed(program) && emit(program, MODE_APPLICATION, root, out);
}
bool emit_c(const Program *program, FILE *out) {
  return emit_c_mode(program, MODE_RESULT, out);
}
