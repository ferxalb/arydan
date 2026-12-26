/* Hostile EryIR and mutated sources around structs that own buffers and loans
   of separate ranges. Nothing the validator accepts may lose, copy or forge a
   buffer, or lend an element twice. */
#include "../ir_tables.h"
#include "compose.h"
/* Hostile EryIR. */
static const char *const shape = Q
    "fn w(x,y){x[0]=y[0]}fn end(q:Q){}fn pass(q:Q)->Q{move(q)}" M
    "let mut q=Q{p:" NEWP ",t:" NEWT ",k:true} let mut n=q.p.n q.p.n=n+1 "
    "w(q.t.a[..],q.t.c[1..]) w(q.t.c[..n],q.t.c[n..]) q.t.a=own(5) "
    "q.p=P{n:2,b:own(u8,6)} q.t.c[0]=len(q.t.a) let o=pass(move(q)) let "
    "r=move(o) q=Q{p:" NEWP ",t:T{a:own(1),c:own(1)},k:false} let s=r.p.b[1..] "
    "let x=q.t.a[0]+len(s) if r.k{end(move(q))} x+r.t.c[0]*0}";
static const char *const plain = Q
    "fn w(x,y){x[0]=y[0]}fn end(q:Q){}fn pass(q:Q)->Q{move(q)}" M
    "let mut q=Q{p:" NEWP ",t:" NEWT ",k:true} let mut n=q.p.n-5 q.p.n=n+1 "
    "w(q.t.a[..],q.t.c[1..]) w(q.t.c[..n],q.t.c[n..]) q.t.a=own(5) "
    "q.p=P{n:2,b:own(u8,6)} q.t.c[0]=len(q.t.a) let o=pass(move(q)) let "
    "r=move(o) q=Q{p:" NEWP ",t:T{a:own(1),c:own(1)},k:false} let s=r.p.b[1..] "
    "let x=q.t.a[0]+len(s) if r.k{end(move(q))} x+r.t.c[0]}";
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
  exit(1);
}
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, good);                                                              \
    bad->field = (val);                                                        \
    if (validate(bad)) {                                                       \
      fprintf(stderr, "accepted mutation at line %d\n", __LINE__);             \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void malformed_ir(void) {
  Error e;
  uint64_t v;
  Program *p = build(plain, &e), *q = calloc(1, sizeof *q);
  REQUIRE(p && q && balanced(p, &(Run){.fuel = FUEL}, &v, &e) && v == 10);
  const IR *good = &p->ir;
  IR *bad = &q->ir;
  enum { TP = TYPE_FIRST, TT, TQ };
  /* The field table. */
  BAD(field_type[1], BUFFER);
  BAD(field_type[1], BUFFER + HEAP);
  BAD(field_type[1], BUFFER + TP);
  BAD(field_type[1], BUFFER + U16);
  BAD(field_type[1], HEAP);
  BAD(field_type[1], OWN);
  BAD(field_type[1], U64);
  BAD(field_type[0], BUFFER + U64);
  BAD(field_type[4], TQ);
  unsigned make = find(good, MAKE, 0), nested = find(good, MAKE, 2),
           read = find(good, EXTRACT, 0), number = find(good, REPLACE, 0),
           buffer = find(good, REPLACE, 1), record = find(good, REPLACE, 2);
  REQUIRE(good->ins[make].type == TP && good->ins[nested].type == TQ);
  REQUIRE(good->ins[number].elem == U64 && good->ins[record].elem == TP &&
          good->ins[buffer].elem == BUFFER + U64);
  /* Construction: every member from what it is made of, and each owner once. */
  const uint32_t *pool = good->operands;
  unsigned first = good->ins[make].arg[0], pair = first + 2;
  BAD(ins[make].type, TT);
  BAD(ins[make].n, 1);
  BAD(ins[make].elem, U8);
  BAD(operands[first + 1], pool[first]);
  BAD(operands[first], pool[first + 1]);
  BAD(operands[pair], pool[pair + 1]);
  BAD(operands[pair + 1], pool[pair]);
  BAD(operands[pair + 1], (uint16_t)find(good, NEW, 0));
  BAD(operands[pair], (uint16_t)find(good, NEW, 3));
  BAD(operands[pair], UINT16_MAX);
  BAD(operands[good->ins[nested].arg[0]], (uint16_t)nested);
  BAD(operands[good->ins[nested].arg[0]], (uint16_t)(nested + 40));
  /* Reading a member: its place, its type and that it owns nothing. */
  BAD(ins[read].target, 1);
  BAD(ins[read].target, 5);
  BAD(ins[read].target, UINT16_MAX);
  BAD(ins[read].type, U8);
  BAD(ins[read].type, HEAP);
  BAD(ins[read].type, TP);
  BAD(ins[read].type, BUFFER + U8);
  BAD(ins[read].type, 0);
  BAD(ins[read].elem, U64);
  BAD(ins[read].n, 0);
  BAD(ins[read].n, 2);
  BAD(ins[read].arg[0], (uint16_t)make);
  BAD(ins[read].arg[0], (uint16_t)read);
  BAD(ins[read].op, FIELD);
  BAD(ins[number].op, INSERT);
  /* Replacing one. */
  BAD(ins[number].target, 1);
  BAD(ins[number].elem, U32);
  BAD(ins[number].elem, BUFFER + U64);
  BAD(ins[number].type, U64);
  BAD(ins[number].n, 1);
  BAD(ins[number].arg[1], good->ins[number].arg[0]);
  BAD(ins[buffer].target, 1);
  BAD(ins[buffer].elem, BUFFER + U8);
  BAD(ins[buffer].elem, HEAP);
  BAD(ins[buffer].arg[1], good->ins[number].arg[1]);
  BAD(ins[buffer].arg[0], good->ins[buffer].arg[1]);
  BAD(ins[record].elem, TT);
  BAD(ins[record].target, 2);
  BAD(ins[record].arg[1], good->ins[record].arg[0]);
  /* Accesses name a buffer that is there, with its element type. */
  unsigned set = find(good, SET, 1), cut = find(good, SLICE, 0),
           lend = find(good, BORROW, 0), length = 0;
  for (unsigned j = 0; j < good->count && !length; j++)
    if (good->ins[j].op == LEN && good->ins[good->ins[j].arg[0]].type == TQ)
      length = j;
  REQUIRE(good->ins[good->ins[set].arg[0]].type == TQ && length);
  BAD(ins[set].target, 0);
  BAD(ins[set].target, 3);
  BAD(ins[set].target, HANDLES);
  BAD(ins[set].target, UINT16_MAX);
  BAD(ins[set].elem, U8);
  BAD(ins[cut].target, 0);
  BAD(ins[cut].target, 3);
  BAD(ins[lend].target, 0);
  BAD(ins[lend].target, 3);
  BAD(ins[length].target, 3);
  /* Two windows of one buffer, where there were windows of two. */
  BAD(ins[lend].target, 2);
  /* Storage that is one buffer has no others. */
  BAD(ins[find(good, SET, 0)].target, 1);
  /* Whole moves. */
  unsigned move_ = find(good, MOVE, 0), refill_ = find(good, REFILL, 0),
           drop_ = find(good, DROP, 0);
  REQUIRE(good->ins[refill_].n == 2);
  BAD(ins[refill_].elem, U64);
  BAD(ins[refill_].arg[1], good->ins[refill_].arg[0]);
  BAD(ins[refill_].arg[0], good->ins[refill_].arg[1]);
  BAD(ins[drop_].elem, U64);
  BAD(ins[move_].type, HEAP);
  /* Structs that own something never reach a slot, and a slot no struct. */
  REQUIRE(good->ns);
  BAD(slots[0], TQ);
  /* Every release, refill and replacement is needed where it is. */
  Inst idle = {.op = CONSTANT, .type = U64, .at = good->ins[make].at};
  for (unsigned j = 0; j < good->count; j++) {
    unsigned op = good->ins[j].op;
    if (op != DROP && op != REFILL &&
        !(op == REPLACE && good->ins[j].elem >= TYPE_FIRST))
      continue;
    BAD(ins[j], idle);
    if (j + 1 < good->count && good->ins[j + 1].op == CONSTANT)
      BAD(ins[j + 1], good->ins[j]);
  }
  /* A window of one member outlives the replacement of the other alone. */
  ir_discard(&q->ir);
  free(q);
  release(p);
  p = build(T M "let mut t=" NEWT " let s=t.c[..] let u=own(3) t.a=move(u) "
                "s[0]}",
            &e);
  q = calloc(1, sizeof *q);
  REQUIRE(p && q && validate(&p->ir));
  good = &p->ir;
  bad = &q->ir;
  BAD(ins[find(good, SLICE, 0)].target, 0);
  /* The member that takes a buffer has its element type, and nothing else in
     this program would tell. */
  BAD(ins[find(good, NEW, 0)].elem, U8);
  BAD(ins[find(good, NEW, 2)].elem, U8);
  release(p);
  /* The instructions of plain structs do not reach into an owner. */
  p = build(P M "let mut p=" NEWP " p.n=1 p.n}", &e);
  REQUIRE(p && validate(&p->ir));
  good = &p->ir;
  BAD(ins[find(good, EXTRACT, 0)].op, FIELD);
  ir_copy(bad, good);
  bad->ins[find(good, REPLACE, 0)] = (Inst){
      .op = INSERT, .type = TP, .at = good->ins[0].at, .n = 2, .arg = {0}};
  bad->ins[find(good, REPLACE, 0)].arg[0] =
      good->ins[find(good, REPLACE, 0)].arg[0];
  bad->ins[find(good, REPLACE, 0)].arg[1] =
      good->ins[find(good, REPLACE, 0)].arg[1];
  REQUIRE(!validate(bad));
  release(p);
  /* Reading an owning member would make a second owner, even one that is then
     released as it should be. */
  p = build(Q M "let q=Q{p:" NEWP ",t:" NEWT ",k:true} let n=q.p.n let z=1 0}",
            &e);
  REQUIRE(p && validate(&p->ir));
  good = &p->ir;
  unsigned twice = find(good, EXTRACT, 0);
  REQUIRE(good->ins[twice].target == 0 && good->ins[twice + 1].op == CONSTANT);
  ir_copy(bad, good);
  bad->ins[twice].type = TP;
  bad->ins[twice + 1] = (Inst){.op = DROP, .at = good->ins[0].at, .n = 1};
  bad->ins[twice + 1].arg[0] = (uint16_t)twice;
  REQUIRE(!validate(bad));
  release(p);
  /* A type that nothing uses is checked all the same. */
  p = build(P M "0}", &e);
  REQUIRE(p && validate(&p->ir));
  good = &p->ir;
  BAD(field_type[1], BUFFER);
  BAD(field_type[1], BUFFER + OWN);
  BAD(field_type[1], BUFFER + HEAP);
  BAD(field_type[1], BUFFER + TYPE_FIRST);
  BAD(field_type[1], UINT8_MAX);
  BAD(field_type[1], HEAP);
  BAD(field_type[1], TYPE_FIRST);
  ir_discard(&q->ir);
  free(q);
  release(p);
}
/* The proof that two ranges are apart is in the bounds and nowhere else. */
static void ranges_ir(void) {
  Error e;
  Program *p = build(plain, &e), *q = calloc(1, sizeof *q);
  REQUIRE(p && q);
  const IR *good = &p->ir;
  IR *bad = &q->ir;
  unsigned to = 0, from = 0;
  for (unsigned j = 0; j < good->count; j++) {
    const Inst *i = &good->ins[j];
    if (i->op == CALL && good->ins[i->arg[0]].op == BORROW &&
        good->ins[i->arg[0]].target == good->ins[i->arg[1]].target)
      to = i->arg[0], from = i->arg[1];
  }
  REQUIRE(to && from);
  BAD(ins[from].arg[1], good->ins[to].arg[1]);
  BAD(ins[to].arg[2], good->ins[from].arg[2]);
  BAD(ins[from].arg[1], (uint16_t)find(good, CONSTANT, 0));
  /* Either side may be moved further away, never closer. */
  ir_copy(bad, good);
  bad->ins[to].arg[2] = bad->ins[to].arg[1];
  REQUIRE(validate(bad));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
/* A bound read from a variable twice is one value only if nothing can have
   changed it in between, and a cycle of definitions is no proof. */
static void bounds_ir(void) {
  Error e;
  Program *p = build("fn w(a,b){a[0]=b[0]}" M
                     "let mut a=array(9) let mut n=2 let mut z=5 z=6 "
                     "w(a[..n],a[n+1..]) n}",
                     &e);
  Program *q = calloc(1, sizeof *q);
  REQUIRE(p && q && validate(&p->ir));
  const IR *good = &p->ir;
  IR *bad = &q->ir;
  unsigned call = find(good, CALL, 0), to = good->ins[call].arg[0],
           from = good->ins[call].arg[1], sum = good->ins[from].arg[1],
           one = good->ins[sum].arg[1], again = good->ins[sum].arg[0],
           stored = find(good, STORE, 2);
  REQUIRE(good->ins[sum].op == ADD && good->ins[again].op == LOAD);
  REQUIRE(good->ins[one].op == CONSTANT && good->ins[to].op == BORROW);
  BAD(ins[sum].op, SUB);
  BAD(ins[sum].op, WADD);
  BAD(ins[sum].op, MUL);
  BAD(ins[sum].arg[0], (uint16_t)one);
  BAD(ins[again].target, 1);
  BAD(ins[sum].arg[0], (uint16_t)sum);
  BAD(ins[sum].arg[1], (uint16_t)sum);
  /* Exact up to 32 bits, and not a number to reason with above that. */
  ir_copy(bad, good);
  bad->ins[one].value = UINT32_MAX;
  REQUIRE(validate(bad));
  bad->ins[one].value = UINT64_C(1) << 32;
  REQUIRE(validate(bad)); /* an unknown number, which is not negative */
  bad->ins[one].value = UINT64_MAX;
  REQUIRE(validate(bad));
  /* A store of the same variable between the two reads, in place of the
     constant that opens the second window. */
  ir_copy(bad, good);
  Inst store = good->ins[stored];
  store.target = good->ins[again].target;
  Inst swap = bad->ins[again];
  REQUIRE(good->ins[again + 1].op == CONSTANT);
  bad->ins[again] = store;
  bad->ins[again + 1] = swap;
  bad->ins[sum].arg[0] = (uint16_t)(again + 1);
  bad->ins[sum].arg[1] = (uint16_t)(again + 1);
  /* n (old) against n + n (new) is not shown. */
  REQUIRE(!validate(bad));
  bad->ins[again].target = 1;
  REQUIRE(validate(bad));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
/* Two proofs that no source needs, since the parser asks for less. main is
     b0: 1, 4, 9 and 0; an array of nine; s = 4; jump b1
     b1: x = load s; p = lend [0..x]; q = view [1..9]; jump b3
     b2: y = load s; r = window of the array or of q; w(p, r); return
     b3: store s; jump b2 */
static void crafted_ir(void) {
  Program *q = calloc(1, sizeof *q);
  REQUIRE(q);
  IR *r = &q->ir;
  enum {
    TO,
    FROM,
    ONE,
    FOUR,
    NINE,
    ZERO,
    CELLS,
    FILL,
    READ,
    LENT,
    VIEWED,
    AGAIN,
    OTHER,
    PASS,
    LATE
  };
  Span at = {0, 1};
  static const Inst code[] = {
      [TO] = {.op = PARAM, .type = LOAN, .elem = U64, .at = {0, 1}},
      [FROM] = {.op = PARAM, .type = VIEW, .elem = U64, .at = {0, 1}},
      [ONE] = {.op = CONSTANT, .type = U64, .at = {0, 1}, .value = 1},
      [FOUR] = {.op = CONSTANT, .type = U64, .at = {0, 1}, .value = 4},
      [NINE] = {.op = CONSTANT, .type = U64, .at = {0, 1}, .value = 9},
      [ZERO] = {.op = CONSTANT, .type = U64, .at = {0, 1}},
      [CELLS] =
          {.op = ARRAY, .type = OWN, .elem = U64, .at = {0, 1}, .value = 9},
      [FILL] = {.op = STORE, .elem = U64, .at = {0, 1}, .n = 1, .arg = {FOUR}},
      [READ] = {.op = LOAD, .type = U64, .at = {0, 1}},
      [LENT] = {.op = BORROW,
                .type = LOAN,
                .elem = U64,
                .at = {0, 1},
                .n = 3,
                .arg = {CELLS, ZERO, READ}},
      [VIEWED] = {.op = SLICE,
                  .type = VIEW,
                  .elem = U64,
                  .at = {0, 1},
                  .n = 3,
                  .arg = {CELLS, ONE, NINE}},
      [AGAIN] = {.op = LOAD, .type = U64, .at = {0, 1}},
      [OTHER] = {.op = SLICE,
                 .type = VIEW,
                 .elem = U64,
                 .at = {0, 1},
                 .n = 3,
                 .arg = {CELLS, READ, NINE}},
      [PASS] = {.op = CALL,
                .type = UNIT,
                .at = {0, 1},
                .n = 2,
                .arg = {LENT, OTHER}},
      [LATE] = {.op = STORE, .elem = U64, .at = {0, 1}, .n = 1, .arg = {ONE}}};
  *r = (IR){.bytes = 4, .terms = 1, .nf = 2, .nb = 5, .ns = 1, .main_id = 1};
  r->cap.ins = r->cap.operands = sizeof code / sizeof *code;
  r->cap.f = 2;
  r->cap.blocks = 5;
  r->cap.slots = 1;
  r->ins = ir_table(r->cap.ins, sizeof *r->ins);
  r->f = ir_table(r->cap.f, sizeof *r->f);
  r->blocks = ir_table(r->cap.blocks, sizeof *r->blocks);
  r->slots = ir_table(r->cap.slots, 1);
  r->operands = ir_table(r->cap.operands, sizeof *r->operands);
  r->count = sizeof code / sizeof *code;
  memcpy(r->ins, code, sizeof code);
  r->slots[0] = U64;
  r->blocks[0] = (Block){.at = at, .end = ONE, .term = RETURN};
  r->blocks[1] =
      (Block){.at = at, .first = ONE, .end = READ, .term = JUMP, .to = 2};
  r->blocks[2] =
      (Block){.at = at, .first = READ, .end = AGAIN, .term = JUMP, .to = 4};
  r->blocks[3] = (Block){
      .at = at, .first = AGAIN, .end = LATE, .term = RETURN, .value = ZERO};
  r->blocks[4] =
      (Block){.at = at, .first = LATE, .end = LATE + 1, .term = JUMP, .to = 3};
  r->f[0] = (Function){
      .name = at, .end = ONE, .block_end = 1, .arity = 2, .returns = UNIT};
  r->f[1] = (Function){.name = at,
                       .symbol = 1,
                       .first = ONE,
                       .end = LATE + 1,
                       .block = 1,
                       .block_end = 5,
                       .slot_end = 1,
                       .returns = U64};
  REQUIRE(validate(r));
  /* The second read comes after the store, although its number is lower: the
     loan is [0..4] and the view [1..9]. */
  r->ins[OTHER].arg[1] = AGAIN;
  REQUIRE(!validate(r));
  r->ins[OTHER].arg[1] = READ;
  /* CELLS window of a window counts from another place: [0..4] of the array and
     [4..5] of what begins at 1. That would be apart, and [0..4] and [3..] of
     it as well, but [4..9] and [0..4] of it are not. */
  r->ins[OTHER].arg[0] = VIEWED;
  REQUIRE(!validate(r));
  r->ins[LENT].arg[1] = FOUR;
  r->ins[LENT].arg[2] = NINE;
  r->ins[OTHER].arg[1] = ZERO;
  r->ins[OTHER].arg[2] = FOUR;
  REQUIRE(!validate(r));
  r->ins[OTHER].arg[0] = CELLS;
  REQUIRE(validate(r));
  ir_discard(&q->ir);
  free(q);
}
static uint64_t seed = 53;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static bool expected(unsigned code) {
  return code == 3 || (code >= 401 && code <= 405);
}
/* Whatever the validator accepts must run and emit without memory errors,
   which the sanitizer build observes. */
static void random_ir(void) {
  Error e;
  Program *p = build(plain, &e);
  Program *q = calloc(1, sizeof *q);
  FILE *sink = tmpfile();
  REQUIRE(p && q && sink);
  unsigned accepted = 0;
  for (unsigned n = 0; n < 60000; n++) {
    ir_copy(&q->ir, &p->ir);
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(r->count + 4) : pick(70000);
      switch (pick(12)) {
      case 0:
        i->op = (unsigned char)pick(OPCODES + 2);
        break;
      case 1:
        i->type = (unsigned char)pick(TYPE_FIRST + 4);
        break;
      case 2:
        i->n = (unsigned char)pick(5);
        break;
      case 3:
        i->target = (uint16_t)pick(8);
        break;
      case 4:
      case 5:
        i->arg[pick(3)] = (uint16_t)x;
        break;
      case 6:
        b->to = (uint16_t)pick(r->nb + 1);
        break;
      case 7:
        b->value = (uint16_t)x;
        break;
      case 8:
        i->elem = (unsigned char)(pick(2) ? pick(TYPE_FIRST + 4)
                                          : BUFFER + pick(PRIMITIVES));
        break;
      case 9:
        r->operands[pick(r->noperands)] = (uint16_t)pick(r->count);
        break;
      case 10:
        r->field_type[pick(r->nfields)] =
            (unsigned char)(pick(2) ? pick(TYPE_FIRST + 4)
                                    : BUFFER + pick(PRIMITIVES + 2));
        break;
      default: {
        unsigned j = pick(r->count), k = pick(r->count);
        Inst t = r->ins[j];
        r->ins[j] = r->ins[k];
        r->ins[k] = t;
      }
      }
    }
    if (validate(r)) {
      uint64_t v;
      accepted++;
      if (!balanced(q, &(Run){.fuel = 5000}, &v, &e))
        REQUIRE(expected(e.code) || lacks_arguments(q, &e));
      rewind(sink);
      REQUIRE(emit_c(q, sink));
    }
  }
  REQUIRE(accepted > 100 && accepted < 60000);
  REQUIRE(!fclose(sink));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
static void random_source(void) {
  static const char *const pieces[] = {
      " ",    "[",     "]",     "..",      ".",         ".p",       ".t",
      ".a",   ".c",    ".b",    ".n",      ".k",        "own",      "move",
      "q",    "r",     "s",     "n",       "x",         "move(q)",  "move(r)",
      "let ", "mut ",  "(",     ")",       "{",         "}",        "=",
      ",",    "0",     "1",     "if ",     "while ",    "return ",  ":",
      ":P",   ":Q",    ":T",    "own(3)",  "own(u8,2)", "own u8[]", "+",
      "-",    "[..n]", "[n..]", "[n+1..]", "len(",      "q.t",      "q.p"};
  static const char *const statements[] = {
      "end(move(q)) ",
      "end(move(r)) ",
      "q=pass(move(q)) ",
      "q=move(r) ",
      "q.t.a=own(2) ",
      "q.t=" NEWT " ",
      "q.p=" NEWP " ",
      "q.t.c=move(q.t.a) ",
      "let z=move(q) ",
      "let y=q.t.a[..] ",
      "let y=q.p ",
      "q.t.a[0]=n ",
      "q.k=!q.k ",
      "return n ",
      "w(q.t.a[..n],q.t.a[n..]) ",
      "w(q.t.a[..n+1],q.t.a[n..]) ",
      "w(q.t.a[..],q.t.c[..]) ",
      "w(q.t.a[..],q.t.a[..]) ",
      "if q.k{end(move(q))} ",
      "if q.k{return 7}else{q.t.c=own(1)} ",
      "while n<9{q.t.c=own(n) return 1} ",
      "region{let o=" NEWP " return len(o.b)} "};
  unsigned accepted = 0;
  for (unsigned n = 0; n < 60000; n++) {
    char s[2048];
    strcpy(s, n % 2 ? shape : plain);
    /* Without annotations in half of them, so that inference decides. */
    if (n % 4 > 1)
      for (char *c; (c = strstr(s, "(q:Q)"));)
        memcpy(c, "(q  )", 5);
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      size_t length = strlen(s), from = pick((unsigned)length + 1),
             gone = pick(2) ? 0 : pick(6),
             rest = from + gone < length ? from + gone : length;
      const char *add = pieces[pick(sizeof pieces / sizeof *pieces)];
      if (pick(2)) {
        while (from < length && s[from] != ' ')
          from++;
        from += from < length;
        rest = from;
        add = statements[pick(sizeof statements / sizeof *statements)];
      }
      size_t added = strlen(add);
      REQUIRE(length + added < sizeof s);
      memmove(s + from + added, s + rest, length - rest + 1);
      memcpy(s + from, add, added);
    }
    Error e;
    Program *p = build(s, &e);
    if (p) {
      uint64_t v;
      accepted++;
      if (!balanced(p, &(Run){.fuel = 5000}, &v, &e))
        REQUIRE(expected(e.code));
      release(p);
    } else if (!e.code || e.code == 301 || e.at.start > e.at.end ||
               e.at.end > strlen(s)) {
      /* E301 would mean the frontend produced EryIR the validator refuses. */
      fprintf(stderr, "E%03u %u %u\n%s\n", e.code, e.at.start, e.at.end, s);
      exit(1);
    }
  }
  REQUIRE(accepted > 500);
}
int main(void) {
  malformed_ir();
  ranges_ir();
  bounds_ir();
  crafted_ir();
  random_ir();
  random_source();
  return 0;
}
