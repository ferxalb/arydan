/* The support functions of a generated program. Each is written only if the
   program uses it. */
#include "backend/c/emitter.h"
/* A buffer as a value: a result, or a member of a struct, where it has the same
   layout on every host. */
void handle_type(const Unit *u) {
  fputs(u->handles ? "typedef struct{_Alignas(8) void *p;_Alignas(8) uint64_t "
                     "n;}ery_own;\n"
                   : "typedef struct{void *p;uint64_t n;}ery_own;\n",
        u->out);
}
/* The buffer runtime. Regions have a bounded stack of live allocations. An
   owned buffer is known by the root of the register that owns it, so a trap can
   release it. ERY_ALLOC and ERY_FREE exist so that tests can inject failure and
   count releases. */
void runtime(const Unit *u) {
  FILE *out = u->out;
  fputs("#ifndef ERY_ALLOC\n"
        "#define ERY_ALLOC(n) calloc((n),sizeof(uint64_t))\n"
        "#define ERY_FREE(p) free(p)\n"
        "#endif\n"
        "static uint64_t ery_empty[1];\n",
        out);
  if (u->p->nr)
    fprintf(out,
            "static uint64_t *ery_held[%d];\n"
            "static uint64_t ery_size[%d];\n"
            "static size_t ery_top;\n",
            ALLOCS, ALLOCS);
  fputs("static uint64_t ery_live;\n", out);
  if (u->network)
    socket_places(out);
  if (u->owners) {
    handle_type(u);
    fprintf(out,
            "static size_t ery_owned;\n"
            "static void *ery_root[%u];\n",
            u->owners + u->transit);
    if (u->network)
      fprintf(out, "static uint64_t ery_extent[%u];\n", u->owners + u->transit);
  } else if (u->handles)
    handle_type(u);
  if (u->p->nr)
    fprintf(out,
            "static void ery_release(size_t mark){\n"
            "next:;\n"
            "if(ery_top>mark){\n"
            "--ery_top;\n"
            "ery_live-=ery_size[ery_top];\n"
            "%s"
            "if(ery_size[ery_top])ERY_FREE(ery_held[ery_top]);\n"
            "goto next;\n"
            "}\n"
            "}\n",
            u->network ? "if(ery_size[ery_top])ery_leave(ery_held[ery_top],ery_"
                         "size[ery_top]);\n"
                       : "");
  if (u->owners)
    fprintf(out,
            "static void ery_unwind(void){\n"
            "size_t k=0;\n"
            "%s"
            "next:;\n"
            "%s"
            "if(ery_root[k])ERY_FREE(ery_root[k]);\n"
            "ery_root[k]=0;\n"
            "if(++k<%u)goto next;\n"
            "}\n",
            u->p->nr ? "ery_release(0);\n" : "",
            u->network
                ? "if(ery_root[k])ery_leave(ery_root[k],ery_extent[k]);\n"
                : "",
            u->owners + u->transit);
  const bool raw = u->mode == MODE_APPLICATION;
  const char *print = raw ? "fprintf(stderr," : "printf(";
  const int status = raw ? STATUS_TRAP : 1;
  /* The root module goes without its number, as every trap of one file does. */
  char report[160];
  int plain = snprintf(report, sizeof report,
                       "%s\"E%%u %%u %%u\\n\",code,start,end);", print);
  if (u->modules > 1)
    snprintf(report + plain, sizeof report - (size_t)plain,
             "else %s\"E%%u %%u %%u m%%u\\n\",code,start,end,ery_file);",
             print);
  if (u->modules > 1) {
    char root[64];
    snprintf(root, sizeof root, "if(ery_file==%u)", u->modules - 1);
    fprintf(out, "static unsigned ery_file;\n");
    fprintf(out,
            "static void ery_fail(unsigned code,unsigned start,unsigned end){\n"
            "%s\n%s%s\nexit(%d);\n}\n",
            u->unwind, root, report, status);
  } else
    fprintf(out,
            "static void ery_fail(unsigned code,unsigned start,unsigned end){\n"
            "%s\n%s\nexit(%d);\n}\n",
            u->unwind, report, status);
}
/* Making and releasing owned buffers. The budget is the one regions use. The C
   compiler cannot see that ery_fail never returns, so the size is bounded again
   where it is used. */
void owned(const Unit *u) {
  fprintf(u->out,
          "static void *ery_new(uint64_t n,unsigned width,size_t root,"
          "unsigned start,unsigned end){\n"
          "uint64_t *p=ery_empty;\n"
          "if(n>UINT64_C(%d)-ery_live||%sery_owned==%d)"
          "ery_fail(405,start,end);\n"
          "if(n){\n"
          "p=n>UINT64_C(%d)?0:ERY_ALLOC((size_t)((n*width+7)/8));\n"
          "if(!p)ery_fail(406,start,end);\n"
          "ery_root[root]=p;\n"
          "%s"
          "}\n"
          "++ery_owned;\n"
          "ery_live+=n;\n"
          "return p;\n"
          "}\n"
          "static void ery_drop(size_t root,uint64_t n){\n"
          "--ery_owned;\n"
          "ery_live-=n;\n"
          "%s"
          "if(n)ERY_FREE(ery_root[root]);\n"
          "ery_root[root]=0;\n"
          "}\n",
          HEAP_CELLS, u->p->nr ? "ery_top+" : "", ALLOCS, HEAP_CELLS,
          u->network ? "ery_extent[root]=n;\n" : "",
          u->network ? "if(n)ery_leave(ery_root[root],n);\n" : "");
}
/* The budget counts elements. Storage is whole 64-bit words, so narrow
   elements pack and ERY_ALLOC keeps one unit. */
void allocators(const Unit *u, bool words, bool typed) {
  FILE *out = u->out;
  const char *records = u->owners ? "ery_top+ery_owned" : "ery_top";
  if (words)
    fprintf(
        out,
        "static uint64_t *ery_alloc(uint64_t n,unsigned start,unsigned end){\n"
        "uint64_t *p=ery_empty;\n"
        "if(n>UINT64_C(%d)-ery_live||%s==%d)ery_fail(405,start,end);\n"
        "if(n){\n"
        "p=n>SIZE_MAX/sizeof *p?0:ERY_ALLOC((size_t)n);\n"
        "if(!p)ery_fail(406,start,end);\n"
        "}\n"
        "ery_held[ery_top]=p;\n"
        "ery_size[ery_top]=n;\n"
        "++ery_top;\n"
        "ery_live+=n;\n"
        "return p;\n"
        "}\n",
        HEAP_CELLS, records, ALLOCS);
  if (typed)
    fprintf(out,
            "static void *ery_typed(uint64_t n,unsigned width,unsigned start,"
            "unsigned end){\n"
            "uint64_t *p=ery_empty;\n"
            "if(n>UINT64_C(%d)-ery_live||%s==%d)ery_fail(405,start,end);\n"
            "if(n){\n"
            "p=ERY_ALLOC((size_t)((n*width+7)/8));\n"
            "if(!p)ery_fail(406,start,end);\n"
            "}\n"
            "ery_held[ery_top]=p;\n"
            "ery_size[ery_top]=n;\n"
            "++ery_top;\n"
            "ery_live+=n;\n"
            "return p;\n"
            "}\n",
            HEAP_CELLS, records, ALLOCS);
}
/* Signed operations that need more than one expression, by magnitude, so that
   no signed C arithmetic is involved. */
void helpers(FILE *out) {
  fputs("static inline uint64_t ery_magnitude(uint64_t x){"
        "return (x>>63)!=0?0u-x:x;}\n"
        "static inline uint64_t ery_div(uint64_t a,uint64_t b){\n"
        "uint64_t q=ery_magnitude(a)/ery_magnitude(b);\n"
        "return ((a^b)>>63)!=0?0u-q:q;\n"
        "}\n"
        "static inline uint64_t ery_rem(uint64_t a,uint64_t b){\n"
        "uint64_t r=ery_magnitude(a)%ery_magnitude(b);\n"
        "return (a>>63)!=0?0u-r:r;\n"
        "}\n"
        "static inline int ery_mul_overflows(uint64_t a,uint64_t b){\n"
        "uint64_t x=ery_magnitude(a),y=ery_magnitude(b);\n"
        "uint64_t limit=((a^b)>>63)!=0?UINT64_C(9223372036854775808):"
        "UINT64_C(9223372036854775807);\n"
        "return y!=0&&x>limit/y;\n"
        "}\n",
        out);
}
/* All bytes or none. An address of no bytes never reaches memcpy. */
void bulk(FILE *out) {
  fputs("static uint64_t ery_put(void *to,uint64_t have,uint64_t at,const void "
        "*from,uint64_t n){\n"
        "if(at>have||n>have-at)return 0;\n"
        "if(n)memcpy((unsigned char *)to+at,from,(size_t)n);\n"
        "return 1;\n"
        "}\n",
        out);
}
/* Read-only bulk byte search, count, equality and prefix, each if its bit is
   set, counted from FIND_BYTE. */
void bulk_read_helpers(FILE *out, unsigned wanted) {
  if (wanted & 1)
    fputs("static uint64_t ery_find_byte(const void *p,uint64_t n,uint64_t "
        "t,uint64_t from){\n"
        "if(from>=n)return n;\n"
        "const unsigned char *b=(const unsigned char *)p+from;\n"
        "const unsigned char *hit=(const unsigned char *)memchr(b,(int)(t&255u),"
        "(size_t)(n-from));\n"
        "return hit?from+(uint64_t)(hit-b):n;\n"
        "}\n",
        out);
  if (wanted >> (COUNT_BYTE - FIND_BYTE) & 1)
    fputs("static uint64_t ery_count_byte(const void *p,uint64_t n,uint64_t "
        "t,uint64_t from){\n"
        "if(from>=n)return 0;\n"
        "const unsigned char *b=(const unsigned char *)p+from,c=(unsigned "
        "char)t;\n"
        "uint64_t rem=n-from,count=0,k=0;\n"
        "loop:if(k<rem){count+=(b[k]==c);k++;goto loop;}\n"
        "return count;\n"
        "}\n",
        out);
  if (wanted >> (EQUAL_BYTES - FIND_BYTE) & 1)
    fputs("static uint64_t ery_eq_bytes(const void *a,uint64_t an,const void "
        "*b,uint64_t bn){\n"
        "if(an!=bn)return 0;\n"
        "return !an||memcmp(a,b,(size_t)an)==0;\n"
        "}\n",
        out);
  if (wanted >> (PREFIX_BYTES - FIND_BYTE) & 1)
    fputs("static uint64_t ery_prefix_bytes(const void *a,uint64_t an,const void "
        "*b,uint64_t bn){\n"
        "if(bn>an)return 0;\n"
        "return !bn||memcmp(a,b,(size_t)bn)==0;\n"
        "}\n",
        out);
}
/* One transfer each, as compiler/ir/internal.h states it. An interrupted call
   is repeated, and no error number goes further than this. */
void streams(FILE *out, bool reads, bool writes) {
  if (reads)
    fputs("static uint64_t ery_read(void *p,uint64_t n){\n"
          "ssize_t r;\n"
          "if(!n)return 0;\n"
          "again:;\n"
          "r=read(0,p,(size_t)n);\n"
          "if(r<0&&errno==EINTR)goto again;\n"
          "return r<0?UINT64_MAX-1:(uint64_t)r;\n"
          "}\n",
          out);
  if (writes)
    fputs("static uint64_t ery_write(int to,const void *p,uint64_t n){\n"
          "ssize_t r;\n"
          "if(!n)return 0;\n"
          "again:;\n"
          "r=write(to,p,(size_t)n);\n"
          "if(r<0&&errno==EINTR)goto again;\n"
          "if(r>0)return (uint64_t)r;\n"
          "return r<0&&errno==EPIPE?UINT64_MAX:UINT64_MAX-1;\n"
          "}\n",
          out);
}
