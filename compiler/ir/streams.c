/* Which standard streams a program can reach. Asked of the instructions each
   time and recorded nowhere. */
#include "ir/internal.h"
bool uses_streams(const Program *program) {
  const IR *p = &program->ir;
  for (unsigned j = 0; j < p->count; j++)
    if (is_host(p->ins[j].op))
      return true;
  return false;
}
/* Every call names an earlier function, so one pass from main down finds all
   that main can reach. */
bool reaches_stream(const Program *program, Stream stream) {
  static const unsigned char op[] = {[STREAM_IN] = READ_IN,
                                     [STREAM_OUT] = WRITE_OUT,
                                     [STREAM_ERR] = WRITE_ERR};
  const IR *p = &program->ir;
  bool reached[PROGRAM_FUNCS] = {false};
  reached[p->main_id] = true;
  for (unsigned k = p->main_id + 1; k-- > 0;)
    for (unsigned j = p->f[k].first; reached[k] && j < p->f[k].end; j++) {
      if (p->ins[j].op == op[stream])
        return true;
      if (p->ins[j].op == CALL)
        reached[p->ins[j].target] = true;
    }
  return false;
}
