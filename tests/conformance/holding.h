/* Programs that hold storage and owners, for the tests that change native code.
   Between them they have every operation on storage and structs. In each one
   the function before main is go, which takes any number: some of them end in a
   trap, and the others in a value that depends on all that was stored. */
#ifndef HOLDING_H
#define HOLDING_H
#include "backend/check/check.h"
#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
/* How many values check.h counts in a function: one for a scalar, two for each
   storage, and for a struct one for each scalar and two for each buffer. */
static unsigned values_in(const IR *p, unsigned type) {
  if (reference(type) || type >= BUFFER)
    return 2;
  if (!is_struct(p, type))
    return 1;
  const Type *t = &p->types[type - TYPE_FIRST];
  unsigned n = 0;
  for (unsigned k = 0; k < t->count; k++)
    n += values_in(p, p->field_type[t->first + k]);
  return n;
}
static unsigned values_of(const IR *p, const Function *f) {
  unsigned n = 0;
  for (unsigned r = f->first; r < f->end; r++)
    n += p->ins[r].type <= BOOL ? 1 : values_in(p, p->ins[r].type);
  for (unsigned s = f->slot; s < f->slot_end; s++)
    n += values_in(p, p->slots[s]);
  return n;
}
/* What a claim leaves out and why, copied so that it can be changed and outlive
   the workspace of the generator. */
typedef struct {
  uint64_t *known;
  unsigned char *omit;
  Fact *facts;
  uint32_t *turn;
  Steady *steady;
  size_t rows, instructions; /* words of the first, bytes of the second */
} LeftOut;
static void *kept_copy(const void *from, size_t n) {
  void *to = from && n ? malloc(n) : NULL;
  if (to)
    memcpy(to, from, n);
  return to;
}
static LeftOut copy_left_out(const IR *p, unsigned k, const Claim *from,
                             Claim *to) {
  const Function *f = &p->f[k];
  LeftOut o = {.rows = (size_t)(f->block_end - f->block) * from->words,
               .instructions = f->end - f->first};
  to->known = o.known = kept_copy(from->known, o.rows * sizeof *o.known);
  to->omit = o.omit = kept_copy(from->omit, o.instructions);
  to->facts = o.facts = kept_copy(from->facts, from->nfacts * sizeof *o.facts);
  to->turn = o.turn = kept_copy(from->turn, from->blocks * sizeof *o.turn);
  to->steady = o.steady =
      kept_copy(from->steady, from->nsteady * sizeof *o.steady);
  return o;
}
static void free_left_out(LeftOut *o) {
  free(o->known);
  free(o->omit);
  free(o->facts);
  free(o->turn);
  free(o->steady);
}
static const char *const holding[] = {
    /* Arrays, copies, views and loans of a signed type. */
    "fn sum(d:i16[],n:u64)->i16{let mut t=0i16 let mut i=0 while i<n{"
    "t=wrapping_add(wrapping_mul(t,3i16),d[i]) i=i+1} t}"
    "fn put(d:mut i16[],i:u64,v:i16){d[i]=v}"
    "fn go(k:u64)->u64{let mut a=[1i16,-2i16,300i16,4i16,-5i16] "
    "let c=copy(a) let i=k%7 let j=k/7%7 put(a[i..],j,9i16) "
    "a[j]=cast(i16,k%100) let v=a[..j] "
    "cast(u64,sum(v,j)&255i16)+cast(u64,sum(c[i..],1)&255i16)*256}"
    "fn main()->u64{go(1)}",
    /* Owned buffers that are moved, filled again and returned, and regions. */
    "fn fill(d:mut u8[],v:u8)->u64{let mut i=0 while i<len(d){"
    "d[i]=v^cast(u8,i&7) i=i+1} i}"
    "fn grow(b:own u8[],n:u64)->own u8[]{let mut c=own(u8,n) let mut i=0 "
    "while i<len(b)&&i<n{c[i]=b[i] i=i+1} move(c)}"
    "fn go(k:u64)->u64{let mut a=own(u8,k%5) let mut t=fill(a[..],7u8) "
    "region{let mut r=alloc(u32,3) r[k%4]=5u32 let w=grow(move(a),k%9) "
    "t=t+len(w)*10+cast(u64,r[0]) a=own(u8,1+k%3) "
    "region{let q=alloc(9-k%11) t=t*7+len(q)}} "
    "if k%2==1{a=grow(move(a),3)} t*100+len(a)+cast(u64,a[k%4])}"
    "fn main()->u64{go(1)}",
    /* Structs with owners, whole and by member, and enums. */
    "enum E:u8{A=1,B=2,C=7}struct P{e:E,n:i32}"
    "struct O{p:P,l:own u16[],r:own u64[]}"
    "fn make(e:E,n:u64)->O{O{p:P{e:e,n:-4i32},l:own(u16,n),r:own(n+1)}}"
    "fn swap(x:O,v:P)->O{let mut y=move(x) y.p=v y.l=own(u16,5) "
    "y.l[4]=cast(u16,len(y.r)) move(y)}"
    "fn go(k:u64)->u64{let mut o=make(cast(E,cast(u8,k%9)),k%6) o.r[k%5]=k "
    "let mut q=o.p q.n=cast(i32,k) o=swap(move(o),q) let s=o.p let z=o.l[4] "
    "cast(u64,s.n)*100+cast(u64,z)*10+o.r[0]+cast(u64,cast(u8,s.e))}"
    "fn main()->u64{go(1)}",
    /* Arrays that are filled at once, and descriptors among arguments on the
       stack. */
    "fn mix(a:u64,b:u8[],c:i8,d:mut u32[],e:u64[],f:bool)->u64{"
    "if f{d[a]=cast(u32,b[a])+7u32} e[len(d)-1]*5+cast(u64,b[len(b)-1])+a}"
    "fn go(k:u64)->u64{let mut x=array(u8,100) x[k%101]=9u8 let y=copy(x) "
    "x[99]=3u8 let mut z=array(u32,20) z[19]=1u32 let w=[k,k^5,k|9] "
    "let r=mix(k%4,y[..100],-1i8,z[..3],w[..],k%2==0) "
    "r+cast(u64,x[99])+cast(u64,z[k%4])+cast(u64,z[19])}"
    "fn main()->u64{go(1)}"};
enum { HOLDING = sizeof holding / sizeof *holding };
/* Programs that move bytes, with the operations that stand for their lengths,
   as stream.h puts them into the function `into`: next to loads of the same
   bytes before and after, of a slice that stays as it is, and with owners. */
static const struct {
  const char *source;
  unsigned into;
  unsigned char op[4];
  unsigned count;
} moving[] = {
    {"fn keep(b:mut u8[],c:u8[],n:u64)->u64{let old=b[0] let same=c[1] "
     "let r=len(b) let now=b[0] let w=len(b) let e=len(c) let last=b[n] "
     "wrapping_add(wrapping_mul(wrapping_add(wrapping_mul(r,7),w),5),e)"
     "^cast(u64,old)<<8^cast(u64,now)<<16^cast(u64,last)<<24"
     "^cast(u64,same)<<32^cast(u64,c[1])<<40}"
     "fn go(k:u64)->u64{let mut a=array(u8,4) a[0]=cast(u8,k&63) "
     "let c=[1u8,2u8,3u8] let r=keep(a[..3],c,k%4) r^cast(u64,a[2])<<48}"
     "fn main()->u64{go(1)}",
     0,
     {READ_IN, WRITE_OUT, WRITE_ERR},
     3},
    {"fn fill(b:mut u8[])->u64{let mut i=0 let mut t=0 while i<3{let r=len(b) "
     "t=wrapping_add(wrapping_mul(t,9),r) i=i+1} t}"
     "fn tell(b:own u8[])->own u8[]{move(b)}"
     "fn go(k:u64)->u64{let mut a=own(u8,k%5) let t=fill(a) let "
     "b=tell(move(a)) "
     "t^cast(u64,b[k%3])<<56}"
     "fn main()->u64{go(1)}",
     0,
     {READ_IN},
     1}};
enum { MOVING = sizeof moving / sizeof *moving };
#endif
