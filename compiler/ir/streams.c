/* Which standard streams, arguments and files a program can reach. Asked of the
   instructions each time and recorded nowhere. */
#include "ir/internal.h"
bool uses_streams(const Program *program) {
  const IR *p = &program->ir;
  for (unsigned j = 0; j < p->count; j++)
    if (is_host(p->ins[j].op))
      return true;
  return false;
}
static bool belongs(unsigned op, Effect effect) {
  return effect == EFFECT_ARGUMENTS   ? op == ARG_COUNT || op == ARG_GET
         : effect == EFFECT_READ_FILE ? op == READ_FILE
                                      : op == CREATE_FILE;
}
bool uses_effect(const Program *program, Effect effect) {
  const IR *p = &program->ir;
  for (unsigned j = 0; j < p->count; j++)
    if (belongs(p->ins[j].op, effect))
      return true;
  return false;
}
/* Whether main can reach an operation from `first` to `last`. Every call names
   an earlier function, so one pass from main down finds all. */
static bool reaches(const IR *p, unsigned first, unsigned last) {
  bool reached[PROGRAM_FUNCS] = {false};
  reached[p->main_id] = true;
  for (unsigned k = p->main_id + 1; k-- > 0;)
    for (unsigned j = p->f[k].first; reached[k] && j < p->f[k].end; j++) {
      if (p->ins[j].op >= first && p->ins[j].op <= last)
        return true;
      if (p->ins[j].op == CALL)
        reached[p->ins[j].target] = true;
    }
  return false;
}
bool reaches_stream(const Program *program, Stream stream) {
  static const unsigned char op[] = {[STREAM_IN] = READ_IN,
                                     [STREAM_OUT] = WRITE_OUT,
                                     [STREAM_ERR] = WRITE_ERR};
  return reaches(&program->ir, op[stream], op[stream]);
}
bool reaches_effect(const Program *program, Effect effect) {
  static const unsigned char range[][2] = {
      [EFFECT_ARGUMENTS] = {ARG_COUNT, ARG_GET},
      [EFFECT_READ_FILE] = {READ_FILE, READ_FILE},
      [EFFECT_CREATE_FILE] = {CREATE_FILE, CREATE_FILE}};
  return reaches(&program->ir, range[effect][0], range[effect][1]);
}
