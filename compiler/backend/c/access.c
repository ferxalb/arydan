/* The functions of a generated program that reach its arguments and files. The
   rules are those of include/erydan/ery.h, which the interpreter and the native
   runtime keep as well. */
#include "backend/c/emitter.h"
static void answer(FILE *out, const char *condition, AccessOutcome what,
                   const char *count) {
  fprintf(out, "if(%s)return UINT64_C(%" PRIu64 ")%s;\n", condition,
          (uint64_t)what << OUTCOME_SHIFT, count);
}
static void arguments(FILE *out) {
  fputs("static uint64_t ery_count;\n"
        "static char **ery_given;\n"
        "static uint64_t ery_argument(uint64_t k,uint8_t *p,uint64_t n){\n"
        "size_t m;\n",
        out);
  answer(out, "k>=ery_count", OUTCOME_MISSING, "");
  fputs("m=strlen(ery_given[k]);\n", out);
  char large[32];
  snprintf(large, sizeof large, "m>%d", ARGUMENT_BYTES);
  answer(out, large, OUTCOME_LARGE, "");
  answer(out, "m>n", OUTCOME_SMALL, "|m");
  fputs("if(m!=0)memcpy(p,ery_given[k],m);\n"
        "return m;\n"
        "}\n",
        out);
}
/* The name is copied while it is checked, then opened in the working directory
   without following a link, waiting for anything or taking a terminal. */
static void opening(FILE *out) {
  fprintf(out,
          "static int ery_open(const uint8_t *p,uint64_t n,int flags,"
          "unsigned *why){\n"
          "char name[%d];\n"
          "uint64_t k=0;\n"
          "int fd;\n"
          "*why=%d;\n"
          "if(n==0||n>%d)return -1;\n"
          "next:;\n"
          "if(p[k]==0||p[k]==47)return -1;\n"
          "name[k]=(char)p[k];\n"
          "if(++k<n)goto next;\n"
          "name[n]=0;\n"
          "if(!strcmp(name,\".\")||!strcmp(name,\"..\"))return -1;\n"
          "again:;\n"
          "fd=open(name,flags|O_NOFOLLOW|O_NONBLOCK|O_NOCTTY|O_CLOEXEC,0666);\n"
          "if(fd>=0)return fd;\n"
          "if(errno==EINTR)goto again;\n"
          "*why=errno==ENOENT?%d:errno==EEXIST?%d:errno==ELOOP||errno==ENXIO"
          "?%d:%d;\n"
          "return -1;\n"
          "}\n",
          FILE_NAME_BYTES + 1, OUTCOME_INVALID, FILE_NAME_BYTES,
          OUTCOME_MISSING, OUTCOME_EXISTS, OUTCOME_REFUSED, OUTCOME_FAILED);
  /* A close is never repeated, and the first failure is the one that counts. */
  fprintf(out,
          "static uint64_t ery_close(int fd,unsigned why,uint64_t done){\n"
          "if(close(fd)!=0&&why==0)why=%d;\n"
          "return (uint64_t)why<<%d|done;\n"
          "}\n",
          OUTCOME_UNCLOSED, OUTCOME_SHIFT);
}
/* With no room left one more byte tells whether that was all. */
static void reading(FILE *out) {
  fprintf(out,
          "static uint64_t ery_read_file(const uint8_t *path,uint64_t length,"
          "uint8_t *p,uint64_t n){\n"
          "unsigned why;\n"
          "uint64_t done=0;\n"
          "uint8_t past;\n"
          "struct stat st;\n"
          "ssize_t r;\n"
          "const int fd=ery_open(path,length,O_RDONLY,&why);\n"
          "if(fd<0)return (uint64_t)why<<%d;\n"
          "if(fstat(fd,&st)!=0)return ery_close(fd,%d,0);\n"
          "if(!S_ISREG(st.st_mode))return ery_close(fd,%d,0);\n"
          "again:;\n"
          "r=done<n?read(fd,p+done,(size_t)(n-done)):read(fd,&past,1);\n"
          "if(r<0&&errno==EINTR)goto again;\n"
          "if(r<0)return ery_close(fd,%d,done);\n"
          "if(r==0)return ery_close(fd,%d,done);\n"
          "if(done==n)return ery_close(fd,%d,done);\n"
          "done+=(uint64_t)r;\n"
          "goto again;\n"
          "}\n",
          OUTCOME_SHIFT, OUTCOME_FAILED, OUTCOME_REFUSED, OUTCOME_FAILED,
          OUTCOME_OK, OUTCOME_SMALL);
}
static void creating(FILE *out) {
  fprintf(out,
          "static uint64_t ery_create_file(const uint8_t *path,uint64_t length,"
          "const uint8_t *p,uint64_t n){\n"
          "unsigned why;\n"
          "uint64_t done=0;\n"
          "ssize_t r;\n"
          "const int fd=ery_open(path,length,O_WRONLY|O_CREAT|O_EXCL,&why);\n"
          "if(fd<0)return (uint64_t)why<<%d;\n"
          "again:;\n"
          "if(done==n)return ery_close(fd,%d,done);\n"
          "r=write(fd,p+done,(size_t)(n-done));\n"
          "if(r<0&&errno==EINTR)goto again;\n"
          "if(r<=0)return ery_close(fd,%d,done);\n"
          "done+=(uint64_t)r;\n"
          "goto again;\n"
          "}\n",
          OUTCOME_SHIFT, OUTCOME_OK, OUTCOME_FAILED);
}
void access_functions(FILE *out, Reach r) {
  if (r.arguments)
    arguments(out);
  if (r.reads || r.creates)
    opening(out);
  if (r.reads)
    reading(out);
  if (r.creates)
    creating(out);
}
void access_operation(const Unit *u, const Inst *i, unsigned j) {
  const unsigned a = i->arg[0], b = i->arg[1];
  if (i->op == ARG_COUNT)
    fprintf(u->out, "v%u=ery_count;\n", j);
  else if (i->op == ARG_GET)
    fprintf(u->out, "v%u=ery_argument(v%u,p%u,n%u);\n", j, a, b, b);
  else
    fprintf(u->out, "v%u=%s(p%u,n%u,p%u,n%u);\n", j,
            i->op == READ_FILE ? "ery_read_file" : "ery_create_file", a, a, b,
            b);
}
