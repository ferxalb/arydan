/* The limit on what a socket of std::netx may have queued. The runtime asks the
   system how much that is only when it could matter, so here the system is asked
   after every write to a peer that does not read: never more than the limit is
   queued, a write past it is Again until the peer has read, and what arrives is
   what was accepted, in order. */
#include "../../runtime/netx/netx_internal.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum { CLOSE = 0, PORT = 2, LIMIT = 8, PENDING = 16, IPV4 = 4, WRITABLE = 2 };
static uint64_t control(uint64_t command, uint64_t handle, uint64_t argument) {
  const NetAnswer a = nx_ctl(NULL, command, handle, argument);
  REQUIRE(a.outcome == NET_OK);
  return a.count;
}
static unsigned char pattern(uint64_t at) {
  return (unsigned char)(at * 31 + (at >> 8));
}
static unsigned writes;
/* Writes pieces of `piece` bytes until one is refused. */
static void fill(uint64_t to, uint64_t limit, size_t piece, uint64_t *sent) {
  static unsigned char bytes[100000];
  REQUIRE(piece <= sizeof bytes);
  for (unsigned k = 0;; k++) {
    REQUIRE(k < 100000);
    for (size_t i = 0; i < piece; i++)
      bytes[i] = pattern(*sent + i);
    const NetAnswer a = nx_send(NULL, to, bytes, piece);
    REQUIRE(control(PENDING, to, 0) <= limit);
    if (a.outcome == NET_AGAIN) {
      REQUIRE(a.count == WRITABLE);
      return;
    }
    REQUIRE(a.outcome == NET_OK && a.count > 0 && a.count <= piece);
    REQUIRE(a.count <= limit);
    *sent += a.count;
    writes++;
  }
}
/* Reads all that was sent. The system may take a moment to deliver it. */
static void drain(uint64_t from, uint64_t *got, uint64_t sent) {
  static unsigned char bytes[65536];
  for (unsigned idle = 0; *got < sent;) {
    const NetAnswer a = nx_recv(NULL, from, bytes, sizeof bytes);
    if (a.outcome == NET_AGAIN) {
      REQUIRE(++idle < 5000);
      poll(NULL, 0, 1);
      continue;
    }
    REQUIRE(a.outcome == NET_OK && a.count > 0 && a.count <= sent - *got);
    for (uint64_t i = 0; i < a.count; i++)
      REQUIRE(bytes[i] == pattern(*got + i));
    *got += a.count;
  }
}
/* A limit of 0 leaves the one that a new socket has. */
static void pair(uint64_t listener, uint64_t limit, size_t piece) {
  static const unsigned char host[] = "127.0.0.1";
  const NetAnswer c = nx_connect(NULL, host, sizeof host - 1,
                                 control(PORT, listener, 0), IPV4);
  REQUIRE(c.outcome == NET_OK);
  NetAnswer a = {NET_AGAIN, 0};
  for (unsigned k = 0; k < 5000 && a.outcome == NET_AGAIN; k++) {
    a = nx_accept(NULL, listener, 0);
    if (a.outcome == NET_AGAIN)
      poll(NULL, 0, 1);
  }
  REQUIRE(a.outcome == NET_OK);
  if (limit)
    control(LIMIT, a.count, limit);
  else
    limit = 65536;
  uint64_t sent = 0, got = 0;
  for (unsigned round = 0; round < 3; round++) {
    fill(a.count, limit, piece, &sent);
    drain(c.count, &got, sent);
    for (unsigned k = 0; k < 5000 && control(PENDING, a.count, 0); k++)
      poll(NULL, 0, 1);
    REQUIRE(!control(PENDING, a.count, 0));
  }
  control(CLOSE, a.count, 0);
  control(CLOSE, c.count, 0);
}
int main(void) {
  static const unsigned char host[] = "127.0.0.1";
  static const uint64_t limits[] = {0, 4096, 16384};
  static const size_t pieces[] = {113, 4095, 4096, 4097, 65535, 65536, 65537};
  const NetAnswer l = nx_bind(NULL, host, sizeof host - 1, 0, IPV4);
  REQUIRE(l.outcome == NET_OK);
  for (size_t k = 0; k < sizeof limits / sizeof *limits; k++)
    for (size_t p = 0; p < sizeof pieces / sizeof *pieces; p++)
      pair(l.count, limits[k], pieces[p]);
  control(CLOSE, l.count, 0);
  printf("netx: %u writes, never more queued than the limit\n", writes);
  return 0;
}
