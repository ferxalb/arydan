/* Arguments and files for tests, next to the streams of stream.h: files that
   answer as a number decides and write down in the same record what they were
   asked and what they gave. Interpreted and native programs use the same ones,
   so the record has every effect in its order. */
#ifndef TEST_ACCESS_H
#define TEST_ACCESS_H
#include "stream.h"
/* What the files say to the `call`-th request, for n bytes. Always something
   that a host may say. */
static inline Moved access_answer(uint64_t seed, unsigned call, bool creates,
                                  uint64_t n) {
  const uint64_t x = stream_mixed(seed * 77 + call), part = (x >> 8) % (n + 1);
  switch (x % 8) {
  case 0:
    return (Moved){creates ? OUTCOME_EXISTS : OUTCOME_MISSING, 0};
  case 1:
    return (Moved){OUTCOME_REFUSED, 0};
  case 2:
    return (Moved){OUTCOME_FAILED, part};
  case 3:
    return (Moved){OUTCOME_UNCLOSED, creates ? n : part};
  case 4:
    return (Moved){creates ? OUTCOME_OK : OUTCOME_SMALL, n};
  default:
    return (Moved){OUTCOME_OK, creates ? n : part};
  }
}
static inline unsigned char access_byte(uint64_t seed, unsigned call,
                                        uint64_t at) {
  return (unsigned char)(stream_mixed(seed + call * 1000 + at) >> 3);
}
/* The heads of the record: 0 to 2 are the streams. */
enum { ACCESS_READ = 3, ACCESS_CREATE = 4 };
static inline Moved access_read(void *context, const char *name,
                                unsigned char *to, size_t n) {
  Script *s = context;
  const unsigned call = s->calls++;
  const Moved said = access_answer(s->seed, call, false, n);
  stream_head(s, ACCESS_READ, n);
  stream_note(s, name, strlen(name) + 1);
  for (uint64_t k = 0; k < n && k < said.count; k++)
    to[k] = access_byte(s->seed, call, k);
  return said;
}
static inline Moved access_create(void *context, const char *name,
                                  const unsigned char *from, size_t n) {
  Script *s = context;
  const Moved said = access_answer(s->seed, s->calls++, true, n);
  stream_head(s, ACCESS_CREATE, n);
  stream_note(s, name, strlen(name) + 1);
  stream_note(s, from, n);
  return said;
}
static inline Files access_files(Script *s) {
  return (Files){s, access_read, access_create};
}
#endif
