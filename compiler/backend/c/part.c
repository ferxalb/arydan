/* The C of a part of another program. Where a program has its `main`, a part
   has one function for each public function of the root module, which hands on
   to the static one that emit.c wrote. Only what C and EryIR hold alike crosses
   over: unsigned integers and slices of them. */
#include "backend/c/emitter.h"
static bool plain(unsigned t) { return is_integer(t) && !is_signed(t); }
static bool exported(const IR *p, unsigned k) {
  const Function *f = &p->f[k];
  return f->shared && !f->specialized && k != p->main_id &&
         f->module == p->f[p->main_id].module;
}
bool part_allowed(const Program *program) {
  const IR *p = &program->ir;
  if (uses_streams(program) || uses_network(program) ||
      uses_effect(program, EFFECT_ARGUMENTS) ||
      uses_effect(program, EFFECT_READ_FILE) ||
      uses_effect(program, EFFECT_CREATE_FILE))
    return false;
  unsigned count = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!exported(p, k))
      continue;
    if (f->elem || (f->returns != UNIT && !plain(f->returns)))
      return false;
    for (unsigned x = 0; x < f->arity; x++) {
      const Inst *i = &p->ins[f->first + x];
      if (!plain(reference(i->type) ? i->elem : i->type))
        return false;
    }
    count++;
  }
  return count;
}
/* A call reaches only an earlier function, so one pass from the last finds all. */
void part_reach(const Program *program, bool used[PROGRAM_FUNCS]) {
  const IR *p = &program->ir;
  for (unsigned k = 0; k < p->nf; k++)
    used[k] = exported(p, k);
  for (unsigned k = p->nf; k-- > 0;)
    for (unsigned j = p->f[k].first; used[k] && j < p->f[k].end; j++)
      if (p->ins[j].op == CALL)
        used[p->ins[j].target] = true;
}
void part_functions(const Unit *u, const Source *root) {
  const IR *p = u->p;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!exported(p, k))
      continue;
    fprintf(u->out, "%s erydan_%.*s(",
            f->returns == UNIT ? "void" : narrow(u, f->returns),
            (int)(f->name.end - f->name.start),
            (const char *)root->text + f->name.start);
    if (!f->arity)
      fputs("void", u->out);
    for (unsigned x = 0; x < f->arity; x++) {
      const Inst *i = &p->ins[f->first + x];
      fputs(x ? "," : "", u->out);
      if (reference(i->type))
        fprintf(u->out, "%s%s *p%u,size_t n%u", i->type == VIEW ? "const " : "",
                narrow(u, i->elem), x, x);
      else
        fprintf(u->out, "%s v%u", narrow(u, i->type), x);
    }
    fputs("){\n", u->out);
    if (f->returns != UNIT)
      fprintf(u->out, "return (%s)", narrow(u, f->returns));
    fprintf(u->out, "f%u(", k);
    for (unsigned x = 0; x < f->arity; x++) {
      fputs(x ? "," : "", u->out);
      if (reference(p->ins[f->first + x].type))
        fprintf(u->out, "p%u,n%u", x, x);
      else
        fprintf(u->out, "v%u", x);
    }
    fputs(");\n}\n", u->out);
  }
}
