/* The interpreter's way to the arguments and files that a caller permits. Names
   are checked here, before any host sees them, and what a host answers is
   checked like other input. */
#include "machine.h"
static uint64_t outcome(AccessOutcome what, uint64_t count) {
  return (uint64_t)what << OUTCOME_SHIFT | count;
}
/* What is offered is paid for before the host is asked. */
static bool pay(Machine *m, uint64_t n, Span at) {
  return spend(m, n / 8 + (n % 8 != 0), at);
}
static uint64_t argument(const Grants *a, uint64_t index, const Ref *to) {
  if (index >= a->count)
    return outcome(OUTCOME_MISSING, 0);
  const Argument *from = &a->arguments[index];
  if (from->n > ARGUMENT_BYTES)
    return outcome(OUTCOME_LARGE, 0);
  if (from->n > to->n)
    return outcome(OUTCOME_SMALL, from->n);
  if (from->n)
    memcpy(to->cells, from->bytes, from->n);
  return outcome(OUTCOME_OK, from->n);
}
/* One component of a path that names something in the working directory. */
static bool component(const Ref *path, char name[FILE_NAME_BYTES + 1]) {
  if (!path->n || path->n > FILE_NAME_BYTES)
    return false;
  const unsigned char *s = path->cells;
  for (uint64_t k = 0; k < path->n; k++)
    if (!s[k] || s[k] == '/')
      return false;
  memcpy(name, s, (size_t)path->n);
  name[path->n] = 0;
  return strcmp(name, ".") && strcmp(name, "..");
}
/* Whether a host may say this of a file and n bytes. */
static bool sound(const Moved *said, bool creates, uint64_t n) {
  switch (said->outcome) {
  case OUTCOME_OK:
  case OUTCOME_UNCLOSED:
    return creates ? said->count == n : said->count <= n;
  case OUTCOME_SMALL:
    return !creates && said->count == n;
  case OUTCOME_FAILED:
    return said->count <= n;
  case OUTCOME_EXISTS:
    return creates && !said->count;
  case OUTCOME_MISSING:
  case OUTCOME_REFUSED:
    return !said->count;
  default:
    return false;
  }
}
static uint64_t file(const Files *files, bool creates, const Ref *path,
                     const Ref *bytes) {
  char name[FILE_NAME_BYTES + 1];
  if (!component(path, name))
    return outcome(OUTCOME_INVALID, 0);
  const size_t n = (size_t)bytes->n;
  const Moved said = creates
                         ? files->create(files->context, name, bytes->cells, n)
                         : files->read(files->context, name, bytes->cells, n);
  return sound(&said, creates, n) ? outcome(said.outcome, said.count)
                                  : outcome(OUTCOME_FAILED, 0);
}
bool host_access(Machine *m, const Inst *i, unsigned at) {
  const Grants *a = m->run->grants;
  if (i->op == ARG_COUNT) {
    m->v[at] = a->count;
    return true;
  }
  const Ref *bytes = &m->r[i->arg[1]];
  if (i->op == ARG_GET) {
    if (!pay(m, bytes->n, i->at))
      return false;
    m->v[at] = argument(a, m->v[i->arg[0]], bytes);
    return true;
  }
  const Ref *path = &m->r[i->arg[0]];
  if (!pay(m, path->n, i->at) || !pay(m, bytes->n, i->at))
    return false;
  m->v[at] = file(a->files, i->op == CREATE_FILE, path, bytes);
  return true;
}
bool evaluate_granted(const Program *p, const Grants *grants, uint64_t *result,
                      Error *e) {
  Run run = {
      .fuel = FUEL, .host = grants ? grants->streams : NULL, .grants = grants};
  return evaluate_run(p, &run, result, e);
}
