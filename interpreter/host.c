/* The interpreter's only way to the host: transfers between the bytes of one
   slice and a standard stream, through functions that the caller gave. What
   they answer is checked like any other input. */
#include "machine.h"
/* A transfer of nothing never reaches the host. Fuel is charged for what is
   offered, before the host is asked, so it does not depend on the answer. */
bool host_transfer(Machine *m, const Inst *i, unsigned at) {
  const Ref *bytes = &m->r[i->arg[0]];
  const uint64_t n = bytes->n;
  const Host *host = m->run->host;
  if (!spend(m, n / 8 + (n % 8 != 0), i->at))
    return false;
  uint64_t moved = 0;
  if (n) {
    moved = i->op == READ_IN
                ? host->read(host->context, bytes->cells, (size_t)n)
                : host->write(host->context,
                              i->op == WRITE_OUT ? STREAM_OUT : STREAM_ERR,
                              bytes->cells, (size_t)n);
    /* More than was offered, or no progress in writing, is a host at fault. */
    if (moved != HOST_CLOSED && (moved > n || (!moved && i->op != READ_IN)))
      moved = HOST_FAILED;
  }
  m->v[at] = moved;
  return true;
}
bool evaluate_with(const Program *p, const Host *host, uint64_t *result,
                   Error *e) {
  Run run = {.fuel = FUEL, .host = host};
  return evaluate_run(p, &run, result, e);
}
