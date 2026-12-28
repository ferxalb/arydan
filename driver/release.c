#include "release.h"
#include <string.h>
typedef struct {
  const char *at, *end;
} Text;
static bool word(Text *t, const char *w) {
  const size_t n = strlen(w);
  if ((size_t)(t->end - t->at) < n || memcmp(t->at, w, n) != 0)
    return false;
  t->at += n;
  return true;
}
/* A number of at most `digits` digits in its one spelling. */
static bool number(Text *t, unsigned digits, uint64_t *out) {
  const char *from = t->at;
  *out = 0;
  while (t->at < t->end && *t->at >= '0' && *t->at <= '9') {
    if ((size_t)(t->at - from) == digits)
      return false;
    *out = *out * 10 + (uint64_t)(*t->at++ - '0');
  }
  return t->at > from && (*from != '0' || t->at - from == 1);
}
static bool version(Text *t, uint64_t *out) {
  uint64_t a, b, c;
  if (!number(t, 5, &a) || !word(t, ".") || !number(t, 5, &b) ||
      !word(t, ".") || !number(t, 5, &c))
    return false;
  *out = a << 40 | b << 20 | c;
  return true;
}
bool read_version(const char *s, size_t n, uint64_t *out) {
  Text t = {s, s + n};
  return version(&t, out) && t.at == t.end;
}
static bool among(char c, const char *set) { return c && strchr(set, c); }
/* The characters of `set` up to the next other one, with a null after them. */
static bool taken(Text *t, const char *set, char *out, size_t room) {
  size_t n = 0;
  for (; t->at < t->end && among(*t->at, set); t->at++) {
    if (n + 1 == room)
      return false;
    out[n++] = *t->at;
  }
  out[n] = 0;
  return n > 0;
}
static bool date(Text *t, char out[11]) {
  static const char form[] = "0000-00-00";
  if (t->end - t->at < 10)
    return false;
  for (unsigned k = 0; k < 10; k++, t->at++) {
    if (form[k] == '-' ? *t->at != '-' : *t->at < '0' || *t->at > '9')
      return false;
    out[k] = *t->at;
  }
  out[10] = 0;
  return true;
}
bool read_release(const uint8_t *s, size_t n, Release *r) {
  Text t = {(const char *)s, (const char *)s + n};
  uint64_t v;
  *r = (Release){.count = 0};
  if (n > INDEX_MOST || !word(&t, "erydan-release 1\nversion "))
    return false;
  const char *from = t.at;
  if (!version(&t, &v))
    return false;
  memcpy(r->version, from, (size_t)(t.at - from));
  if (!word(&t, "\nreleased ") || !date(&t, r->date) || !word(&t, "\n"))
    return false;
  while (t.at < t.end) {
    if (r->count == ARCHIVES)
      return false;
    Archive *a = &r->archive[r->count];
    uint64_t bytes;
    if (!word(&t, "archive ") ||
        !taken(&t, "abcdefghijklmnopqrstuvwxyz0123456789_-", a->target,
               sizeof a->target) ||
        !word(&t, " ") || !number(&t, 9, &bytes) || !bytes ||
        bytes > ARCHIVE_MOST || !word(&t, " ") ||
        !taken(&t, "0123456789abcdef", a->sha256, sizeof a->sha256) ||
        strlen(a->sha256) != 64 || !word(&t, "\n") ||
        archive_for(r, a->target))
      return false;
    a->bytes = (size_t)bytes;
    r->count++;
  }
  return r->count > 0;
}
const Archive *archive_for(const Release *r, const char *target) {
  for (size_t k = 0; k < r->count; k++)
    if (!strcmp(r->archive[k].target, target))
      return &r->archive[k];
  return NULL;
}
