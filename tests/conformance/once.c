#include "once.h"
#include "backend/native/native.h"
#include <stdio.h>
bool emit_once(const Program *p, const Target *t, Object *o, Error *e) {
  Observer watch = {0};
  bool ok = emit_observed(p, t, o, e, &watch);
  if (!watch.repeated)
    return ok;
  fprintf(stderr, "%u functions made again: %s\n", watch.repeated,
          watch.reason ? watch.reason : "");
  free_object(o);
  *e = (Error){505, {0, 0}, "the generator and the witness disagree", 0};
  return false;
}
