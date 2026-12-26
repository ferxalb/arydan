/* Calls a library made by
     erydan build parts.ery --native --library --out parts.a --header parts.h */
#include "parts.h"
#include <stdio.h>
#include <string.h>
int main(void) {
  static const char text[] = "GET /health HTTP/1.1\r\nHost: a\r\n\r\n";
  const uint8_t *bytes = (const uint8_t *)text;
  uint32_t sum;
  uint64_t count, places[3];
  uint8_t status;
  int32_t values[] = {1, 2, INT32_MAX, 4};
  EryTrap t = ery_checksum((const uint8_t *)"Wikipedia", 9, &sum);
  if (t.code || sum != 0x11e60398)
    return 1;
  t = ery_primes(1000, &count);
  if (t.code || count != 168)
    return 2;
  t = ery_request(bytes, sizeof text - 1, places, 3, &status);
  if (t.code || status || places[1] - places[0] != 7 ||
      memcmp(text + places[0], "/health", 7))
    return 3;
  /* A trap is a value. What was done before it stays done. */
  t = ery_increase(values, 4, 1);
  if (t.code != 401 || values[0] != 2 || values[2] != INT32_MAX ||
      values[3] != 4)
    return 4;
  t = ery_request(bytes, sizeof text - 1, places, 2, &status);
  if (t.code != 403)
    return 5;
  t = ery_primes(2000000, &count); /* more than a call may hold */
  if (t.code != 405 || count != 168)
    return 6;
  puts("ok");
  return 0;
}
