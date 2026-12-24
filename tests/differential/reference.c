/* Handwritten C counterparts of examples/types, written from what each program
   is meant to compute and sharing no code with the compiler. Prints
   "name value" for each, after checking the published CRC-32 test vector. */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Table-driven, so that it does not repeat the bit loop of the example. */
static uint32_t crc32(const uint8_t *data, size_t n) {
  static uint32_t table[256];
  if (!table[1])
    for (unsigned i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
        c = c & 1u ? UINT32_C(0xEDB88320) ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
  uint32_t c = UINT32_C(0xFFFFFFFF);
  for (size_t i = 0; i < n; i++)
    c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
  return c ^ UINT32_C(0xFFFFFFFF);
}

static uint64_t example_crc32(void) {
  static uint8_t data[4096];
  for (unsigned i = 0; i < sizeof data; i++)
    data[i] = (uint8_t)(i * 31u + 7u);
  uint32_t known = crc32((const uint8_t *)"123456789", 9);
  if (known != UINT32_C(0xCBF43926)) {
    fputs("reference: CRC-32 test vector failed\n", stderr);
    exit(1);
  }
  return (uint64_t)known << 32 | crc32(data, sizeof data);
}

static uint64_t example_header(void) {
  /* The packet's fields, read off by hand. */
  uint64_t version = 0x0102, flags = 0x81, kind = 7, length = 10000,
           sequence = UINT64_C(0x0000010203040506);
  return (version * 1000000u + flags * 1000u + kind) ^ (length << 32) ^
         sequence;
}

static uint64_t biased(int32_t x) {
  return (uint64_t)((int64_t)x + INT64_C(2147483648));
}
static uint64_t example_signed(void) {
  int64_t series = 0;
  for (int64_t n = 1; n <= 1000; n++)
    series += n % 2 ? n * n : -(n * n);
  /* C truncates toward zero and the remainder follows the dividend. */
  int32_t values[] = {-7 / 2, -7 % 2,    7 / -2,
                      7 % -2, INT32_MIN, -16 /* floor(-128 / 8) */,
                      0,      -32768 / 3};
  uint64_t h = biased(values[0]);
  for (unsigned i = 1; i < sizeof values / sizeof *values; i++)
    h = h * 31u + biased(values[i]);
  return h * 31u + (uint64_t)-series;
}

static uint64_t example_convert(void) {
  const uint64_t values[] = {255,
                             127,
                             65535,
                             32767,
                             UINT32_MAX,
                             INT32_MAX,
                             INT64_MAX,
                             0,
                             (250u + 10u) % 256u,
                             65535,
                             (uint32_t)(UINT64_C(100000) * 100000u),
                             0,
                             UINT32_MAX,
                             32767};
  uint64_t h = UINT64_C(1469598103934665603);
  for (unsigned i = 0; i < sizeof values / sizeof *values; i++)
    h = (h ^ values[i]) * UINT64_C(1099511628211);
  return h;
}

static uint64_t example_buffers(void) {
  uint64_t result = 0;
  for (int round = 0; round < 20; round++) {
    uint64_t sum = 0;
    int best = -32768;
    for (int i = 0; i < 500; i++) {
      int v = (i * 37 + round) % 201 - 100;
      sum += (uint64_t)(v * v);
      if (i >= 100 && i < 300 && v > best)
        best = v;
    }
    result = (result * 7u + sum + (uint64_t)best) % 1000000007u;
  }
  return result;
}

typedef struct {
  int32_t x, y, dx, dy;
} Body;
static uint64_t example_structs(void) {
  Body b = {0, 0, 7, -3};
  uint64_t path = 0;
  for (int i = 0; i < 1000; i++) {
    b.x += b.dx;
    b.y += b.dy;
    if (abs(b.x) > 100)
      b.dx = -b.dx;
    if (abs(b.y) > 50)
      b.dy = -b.dy;
    path =
        (path * 31u + (uint64_t)(b.x + 200) * 1000u + (uint64_t)(b.y + 200)) %
        1000000007u;
  }
  /* Two pairs of int32, a uint16 and a flag: 20 bytes at alignment 4. */
  return path * 100u + 12u + 20u * UINT64_C(1000000000000) +
         4u * UINT64_C(10000000000000000);
}

static uint64_t example_records(void) {
  static const uint8_t tags[] = {1, 2, 3, 250};
  int64_t balance = 0;
  uint32_t fees = 0, notes = 0;
  for (unsigned i = 0; i < 1000; i++) {
    uint8_t tag = tags[(i * 5 + i / 7) % 4];
    uint32_t amount = (i * 13 % 256) | ((i % 5) << 8);
    switch (tag) {
    case 1:
      balance += amount;
      break;
    case 2:
      balance -= amount;
      break;
    case 3:
      balance -= amount;
      fees += amount;
      break;
    default:
      notes++;
    }
  }
  return (uint64_t)(balance + 10000000) * UINT64_C(10000000000) +
         (uint64_t)fees * 1000u + notes;
}

static uint64_t example_bytes(void) {
  static uint8_t bytes[65536];
  uint32_t state = UINT32_C(2463534242), a = 1, b = 0;
  unsigned seen[256] = {0}, distinct = 0, most = 0;
  for (unsigned i = 0; i < sizeof bytes; i++) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    bytes[i] = (uint8_t)(state >> 24);
    seen[bytes[i]]++;
    a = (a + bytes[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  for (unsigned k = 0; k < 256; k++) {
    distinct += seen[k] != 0;
    if (seen[k] > most)
      most = seen[k];
  }
  return (uint64_t)(b << 16 | a) * 1000000u + distinct * 1000u + most;
}

static int by_value(const void *a, const void *b) {
  int16_t x = *(const int16_t *)a, y = *(const int16_t *)b;
  return (x > y) - (x < y);
}
static uint64_t example_loans(void) {
  int16_t samples[] = {5, -9, 36, 0, -27, 7};
  uint64_t inversions = 0;
  for (unsigned i = 0; i < 6; i++)
    for (unsigned j = i + 1; j < 6; j++)
      inversions += samples[i] > samples[j];
  qsort(samples, 6, sizeof *samples, by_value);
  unsigned span = (unsigned)(samples[5] - samples[0]);
  return (uint64_t)span * 1000000u + (4 * 100 + inversions) * 1000u + 3 * 2 +
         80 / 2 + 4;
}

static uint64_t example_literals(void) {
  static const uint8_t body[] = {69, 114, 121, 100, 97, 110, 0, 34, 92},
                       flags[] = {9, 10};
  uint64_t sum = 200;
  for (unsigned i = 0; i < sizeof body; i++)
    sum += body[i] ^ 32u;
  for (unsigned i = 0; i < sizeof flags; i++)
    sum += flags[i] ^ 32u;
  return UINT64_C(4096) * 10000 + sum;
}

int main(void) {
  printf("buffers %" PRIu64 "\n", example_buffers());
  printf("bytes %" PRIu64 "\n", example_bytes());
  printf("convert %" PRIu64 "\n", example_convert());
  printf("crc32 %" PRIu64 "\n", example_crc32());
  printf("header %" PRIu64 "\n", example_header());
  printf("literals %" PRIu64 "\n", example_literals());
  printf("loans %" PRIu64 "\n", example_loans());
  printf("records %" PRIu64 "\n", example_records());
  printf("signed %" PRIu64 "\n", example_signed());
  printf("structs %" PRIu64 "\n", example_structs());
  return 0;
}
