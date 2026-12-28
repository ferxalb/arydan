/* Conformance tests for typed JSON models: nested objects, bounded lists,
   optional/nullable fields, missing vs null, duplicate decoded keys, UTF-8
   and escape validation, depth/input bounds, diagnostics, and round-trips. */
#include "erydan/ery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "json_models failed line %d: %s\n", __LINE__, #x);       \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

static void run_program(const char *src, const char *label) {
  Error err;
  unsigned char ed = (unsigned char)EDITION_2026;
  Source s = {.name = "main",
              .text = (const unsigned char *)src,
              .bytes = strlen(src)};
  Dialect d = {.edition = &ed, .test = 0};
  Program *p = compile_as(&s, 1, &d, &err);
  if (!p) {
    fprintf(stderr, "%s compile failed E%03u (%u..%u): %s\n", label, err.code,
            err.at.start, err.at.end, err.message);
    exit(1);
  }
  uint64_t val = 0;
  bool ok = evaluate(p, &val, &err);
  release(p);
  if (!ok) {
    fprintf(stderr, "%s eval failed E%03u (%u..%u): %s\n", label, err.code,
            err.at.start, err.at.end, err.message);
    exit(1);
  }
  if (val != 0) {
    fprintf(stderr, "%s returned %llu\n", label, (unsigned long long)val);
    exit(1);
  }
}

int main(void) {
  /* 1. Missing vs null vs present on optional fields */
  run_program(
      "use json\n"
      "struct Profile\n"
      "    ok: Bool\n"
      "    name: Text\n"
      "    bio: Text?\n"
      "    nick: Text?\n"
      "    age: Int?\n"
      "end\n"
      "def main()\n"
      "    p = json.decode(Profile, \"\\{\\\"name\\\":\\\"Ada\\\",\\\"bio\\\":null,\\\"age\\\":36\\}\")\n"
      "    if not p.ok\n        return 1\n    end\n"
      "    if not p.bio.is_null or p.bio.missing or p.bio.present\n        return 2\n    end\n"
      "    if not p.nick.missing or p.nick.is_null or p.nick.present\n        return 3\n    end\n"
      "    if not p.age.present or p.age.is_null or p.age.value != 36\n        return 4\n    end\n"
      "    enc = json.encode(p)\n"
      "    q = json.decode(Profile, enc)\n"
      "    if not q.ok or not q.bio.is_null or not q.nick.missing or q.age.value != 36\n        return 5\n    end\n"
      "    0\n"
      "end\n",
      "missing_vs_null");

  /* 2. Duplicate decoded keys (literal and escaped) must be rejected */
  run_program(
      "use json\n"
      "struct Pair\n"
      "    ok: Bool\n"
      "    id: Int\n"
      "end\n"
      "def main()\n"
      "    a = json.decode(Pair, \"\\{\\\"id\\\":1,\\\"id\\\":2\\}\")\n"
      "    if a.ok\n        return 1\n    end\n"
      "    d1 = json.diagnose(Pair, \"\\{\\\"id\\\":1,\\\"id\\\":2\\}\")\n"
      "    if d1.ok or d1.code != Byte(4)\n        return 2\n    end\n"
      "    b = json.decode(Pair, \"\\{\\\"id\\\":1,\\\"\\\\u0069d\\\":2\\}\")\n"
      "    if b.ok\n        return 3\n    end\n"
      "    d2 = json.diagnose(Pair, \"\\{\\\"id\\\":1,\\\"\\\\u0069d\\\":2\\}\")\n"
      "    if d2.ok or d2.code != Byte(4)\n        return 4\n    end\n"
      "    0\n"
      "end\n",
      "duplicate_keys");

  /* 3. Nested objects, bounded lists, and array-index diagnostics */
  run_program(
      "use json\n"
      "struct Item\n"
      "    sku: Text\n"
      "    qty: Int\n"
      "end\n"
      "struct Bag\n"
      "    ok: Bool\n"
      "    tags: List[Text, 2]\n"
      "    nums: List[Int]\n"
      "    items: List[Item]\n"
      "end\n"
      "def main()\n"
      "    b = json.decode(Bag, \"\\{\\\"tags\\\":[\\\"a\\\",\\\"b\\\"],\\\"nums\\\":[1,-2,3],\\\"items\\\":[\\{\\\"sku\\\":\\\"x\\\",\\\"qty\\\":4\\}]\\}\")\n"
      "    if not b.ok or b.tags.len != 2 or b.nums.len != 3 or b.nums.get(1) != -2\n        return 1\n    end\n"
      "    it = b.items.get(0)\n"
      "    if b.items.len != 1 or it.qty != 4\n        return 2\n    end\n"
      "    over = json.decode(Bag, \"\\{\\\"tags\\\":[\\\"a\\\",\\\"b\\\",\\\"c\\\"],\\\"nums\\\":[],\\\"items\\\":[]\\}\")\n"
      "    if over.ok\n        return 3\n    end\n"
      "    d = json.diagnose(Bag, \"\\{\\\"tags\\\":[\\\"a\\\"],\\\"nums\\\":[1,\\\"bad\\\"],\\\"items\\\":[]\\}\")\n"
      "    if d.ok or d.index != 1 or d.path != \"nums\"\n        return 4\n    end\n"
      "    d2 = json.diagnose(Bag, \"\\{\\\"tags\\\":[],\\\"nums\\\":[],\\\"items\\\":[\\{\\\"sku\\\":\\\"ok\\\",\\\"qty\\\":1\\},\\{\\\"sku\\\":\\\"x\\\",\\\"qty\\\":\\\"no\\\"\\}]\\}\")\n"
      "    if d2.ok or d2.index != 1 or d2.path != \"items\"\n        return 5\n    end\n"
      "    0\n"
      "end\n",
      "lists_and_diagnostics");

  /* 4. Invalid UTF-8, bad escapes, and nesting depth bound */
  run_program(
      "use json\n"
      "struct Msg\n"
      "    ok: Bool\n"
      "    s: Text\n"
      "end\n"
      "def main()\n"
      "    m1 = json.decode(Msg, b\"{\\\"s\\\":\\\"\\xff\\\"}\")\n"
      "    if m1.ok\n        return 1\n    end\n"
      "    m2 = json.decode(Msg, b\"{\\\"s\\\":\\\"\\xc0\\xaf\\\"}\")\n"
      "    if m2.ok\n        return 2\n    end\n"
      "    m3 = json.decode(Msg, \"\\{\\\"s\\\":\\\"\\\\q\\\"\\}\")\n"
      "    if m3.ok\n        return 3\n    end\n"
      "    m4 = json.decode(Msg, \"\\{\\\"s\\\":\\\"a\\\",\\\"x\\\":[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]\\}\")\n"
      "    if m4.ok\n        return 4\n    end\n"
      "    0\n"
      "end\n",
      "utf8_and_bounds");

  return 0;
}
