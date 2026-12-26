/* The functions of a generated program that reach sockets and the clock. The
   rules are those of include/erydan/ery.h, which the interpreter and the native
   runtime keep as well. A socket has a place here, with the address of the
   byte that it belongs to, and every release of a buffer asks for its own. */
#include "backend/c/emitter.h"
/* What the buffer runtime calls, so it comes first. */
void socket_places(FILE *out) {
  fprintf(out,
          "static const void *ery_cell[%d];\n"
          "static int ery_socket[%d];\n"
          "static unsigned char ery_begun[%d];\n"
          "static size_t ery_place(const void *p){\n"
          "size_t k=0;\n"
          "next:;\n"
          "if(k<%d&&ery_cell[k]!=p){++k;goto next;}\n"
          "return k;\n"
          "}\n"
          "static uint64_t ery_shut(size_t k){\n"
          "ery_cell[k]=0;\n"
          "ERY_FORGET(k);\n"
          "return close(ery_socket[k])!=0?UINT64_C(%d)<<%d:0;\n"
          "}\n"
          "static uint64_t ery_within(const void *p,const void *in){\n"
          "return (uint64_t)((uintptr_t)p-(uintptr_t)in);\n"
          "}\n"
          "static void ery_leave(const void *p,uint64_t n){\n"
          "size_t k=0;\n"
          "next:;\n"
          "if(ery_cell[k]&&ery_within(ery_cell[k],p)<n)(void)ery_shut(k);\n"
          "if(++k<%d)goto next;\n"
          "}\n",
          SOCKETS, SOCKETS, SOCKETS, SOCKETS, NET_FAILED, OUTCOME_SHIFT,
          SOCKETS);
}
/* The outcome of an error, which goes no further than this, and that of an
   attempt that leaves no socket behind, for which there is nothing to wait. */
static void failures(FILE *out) {
  fprintf(out,
          "#define ERY_NET(x) ((uint64_t)(x)<<%d)\n"
          "static uint64_t ery_error(int e){\n"
          "if(e==EAGAIN||e==EWOULDBLOCK||e==EINPROGRESS||e==EALREADY"
          "||e==ECONNABORTED)return ERY_NET(%d);\n"
          "if(e==EPIPE||e==ECONNRESET)return ERY_NET(%d);\n"
          "if(e==ETIMEDOUT)return ERY_NET(%d);\n"
          "if(e==ECONNREFUSED)return ERY_NET(%d);\n"
          "if(e==EADDRINUSE)return ERY_NET(%d);\n"
          "if(e==EMFILE||e==ENFILE||e==ENOBUFS||e==ENOMEM)return ERY_NET(%d);\n"
          "return ERY_NET(%d);\n"
          "}\n"
          "static uint64_t ery_lost(int fd,int e){\n"
          "const uint64_t said=ery_error(e);\n"
          "if(fd>=0)(void)close(fd);\n"
          "return said==ERY_NET(%d)?ERY_NET(%d):said;\n"
          "}\n",
          OUTCOME_SHIFT, NET_AGAIN, NET_CLOSED, NET_EXPIRED, NET_REFUSED,
          NET_IN_USE, NET_EXHAUSTED, NET_FAILED, NET_AGAIN, NET_FAILED);
}
/* Whether a slice begins in a buffer that can hold sockets. */
static void cells(const Unit *u) {
  FILE *out = u->out;
  fputs("static int ery_holds(const void *p,uint64_t n){\n", out);
  if (u->owners || u->p->nr)
    fputs("size_t k=0;\n", out);
  fputs("if(n==0)return 0;\n", out);
  if (u->p->nr)
    fprintf(out,
            "held:;\n"
            "if(k<ery_top){\n"
            "if(ery_within(p,ery_held[k])<ery_size[k])"
            "return ery_size[k]<=%d;\n"
            "++k;goto held;\n"
            "}\n"
            "k=0;\n",
            SOCKET_BYTES);
  if (u->owners)
    fprintf(out,
            "owned:;\n"
            "if(k<%u){\n"
            "if(ery_root[k]&&ery_within(p,ery_root[k])<ery_extent[k])"
            "return ery_extent[k]<=%d;\n"
            "++k;goto owned;\n"
            "}\n",
            u->owners + u->transit, SOCKET_BYTES);
  fputs("(void)p;\nreturn 0;\n}\n", out);
}
static void opening(FILE *out) {
  fputs("static uint64_t ery_clock(void){\n"
        "struct timespec t;\n"
        "if(clock_gettime(CLOCK_MONOTONIC,&t)!=0)return 0;\n"
        "return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;\n"
        "}\n"
        "static int ery_prepared(int fd){\n"
        "return fcntl(fd,F_SETFD,FD_CLOEXEC)==0&&"
        "fcntl(fd,F_SETFL,O_NONBLOCK)==0;\n"
        "}\n"

        "static struct sockaddr_in ery_named(uint64_t at){\n"
        "struct sockaddr_in a;\n"
        "memset(&a,0,sizeof a);\n"
        "a.sin_family=AF_INET;\n"
        "a.sin_port=htons((uint16_t)at);\n"
        "a.sin_addr.s_addr=htonl((uint32_t)(at>>16));\n"
        "return a;\n"
        "}\n",
        out);
  fprintf(out,
          "static uint64_t ery_listen(uint64_t at,const void *p,uint64_t n){\n"
          "struct sockaddr_in a;\n"
          "socklen_t m=sizeof a;\n"
          "size_t k;\n"
          "int fd;\n"
          "const int yes=1;\n"
          "if(!ery_holds(p,n)||(at>>48)!=0)return ERY_NET(%d);\n"
          "if(ery_place(p)<%d)return ERY_NET(%d);\n"
          "k=ery_place(0);\n"
          "if(k==%d)return ERY_NET(%d);\n"
          "open:;\n"
          "fd=socket(AF_INET,SOCK_STREAM,0);\n"
          "if(fd<0&&ery_spare(errno))goto open;\n"
          "if(fd<0)return ery_lost(fd,errno);\n"
          "a=ery_named(at);\n"
          "if(!ery_prepared(fd)||"
          "setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes)!=0||"
          "bind(fd,(const struct sockaddr*)&a,sizeof a)!=0||"
          "listen(fd,128)!=0||"
          "getsockname(fd,(struct sockaddr*)&a,&m)!=0)"
          "return ery_lost(fd,errno);\n"
          "ery_socket[k]=fd;\n"
          "ery_begun[k]=0;\n"
          "ery_cell[k]=p;\n"
          "return ntohs(a.sin_port);\n"
          "}\n",
          NET_INVALID, SOCKETS, NET_BUSY, SOCKETS, NET_EXHAUSTED);
  /* The same call begins a connection and asks after it. */
  fprintf(out,
          "static uint64_t ery_connect(uint64_t at,const void *p,uint64_t n){\n"
          "struct sockaddr_in a;\n"
          "size_t k;\n"
          "int fd,r;\n"
          "if(!ery_holds(p,n)||(at>>48)!=0)return ERY_NET(%d);\n"
          "k=ery_place(p);\n"
          "if(k<%d){\n"
          "if(ery_begun[k]==0)return ERY_NET(%d);\n"
          "fd=ery_socket[k];\n"
          "}else{\n"
          "k=ery_place(0);\n"
          "if(k==%d)return ERY_NET(%d);\n"
          "open:;\n"
          "fd=socket(AF_INET,SOCK_STREAM,0);\n"
          "if(fd<0&&ery_spare(errno))goto open;\n"
          "if(fd<0)return ery_lost(fd,errno);\n"
          "if(!ery_prepared(fd))return ery_lost(fd,errno);\n"
          "}\n"
          "a=ery_named(at);\n"
          "#ifdef __APPLE__\n"
          "if(ery_place(p)<%d)r=ery_progress(fd);else\n"
          "#endif\n"
          "r=connect(fd,(const struct sockaddr*)&a,sizeof a)==0?0:errno;\n"
          "if(r!=0&&r!=EISCONN&&r!=EINPROGRESS&&r!=EALREADY&&r!=EINTR){\n"
          "ery_cell[k]=0;\n"
          "ERY_FORGET(k);\n"
          "return ery_lost(fd,r);\n"
          "}\n"
          "ery_socket[k]=fd;\n"
          "ery_begun[k]=r!=0&&r!=EISCONN;\n"
          "ery_cell[k]=p;\n"
          "return ery_begun[k]!=0?ERY_NET(%d):0;\n"
          "}\n",
          NET_INVALID, SOCKETS, NET_BUSY, SOCKETS, NET_EXHAUSTED, SOCKETS,
          NET_AGAIN);
  fprintf(out,
          "static uint64_t ery_accept(const void *l,uint64_t m,const void *p,"
          "uint64_t n){\n"
          "size_t from,k;\n"
          "int fd;\n"
          "if(!ery_holds(l,m))return ERY_NET(%d);\n"
          "from=ery_place(l);\n"
          "if(from==%d)return ERY_NET(%d);\n"
          "if(!ery_holds(p,n))return ERY_NET(%d);\n"
          "if(ery_place(p)<%d)return ERY_NET(%d);\n"
          "k=ery_place(0);\n"
          "if(k==%d)return ERY_NET(%d);\n"
          "if(!ery_room())return ery_error(errno);\n"
          "again:;\n"
          "fd=accept(ery_socket[from],0,0);\n"
          "if(fd<0&&errno==EINTR)goto again;\n"
          "if(fd<0)return ery_error(errno);\n"
          "if(!ery_prepared(fd))return ery_lost(fd,errno);\n"
          "ery_socket[k]=fd;\n"
          "ery_begun[k]=0;\n"
          "ery_cell[k]=p;\n"
          "return 0;\n"
          "}\n",
          NET_INVALID, SOCKETS, NET_MISSING, NET_INVALID, SOCKETS, NET_BUSY,
          SOCKETS, NET_EXHAUSTED);
}
static void moving(FILE *out, bool sends) {
  fprintf(out,
          "static uint64_t ery_%s(const void *s,uint64_t m,%suint8_t *p,"
          "uint64_t n){\n"
          "size_t k;\n"
          "ssize_t r;\n"
          "if(!ery_holds(s,m))return ERY_NET(%d);\n"
          "k=ery_place(s);\n"
          "if(k==%d)return ERY_NET(%d);\n"
          "if(n==0)return 0;\n"
          "again:;\n"
          "r=%s(ery_socket[k],p,(size_t)n);\n"
          "if(r<0&&errno==EINTR)goto again;\n"
          "return r<0?ery_error(errno):(uint64_t)r;\n"
          "}\n",
          sends ? "send" : "receive", sends ? "const " : "", NET_INVALID,
          SOCKETS, NET_MISSING, sends ? "write" : "read");
}
/* A wait goes in steps that `poll` can state, each rounded up so that it does
   not end before the deadline. One socket is always asked by `poll`: the queue
   gains nothing there, and keeps what the others asked. */
static void waiting(FILE *out) {
  fprintf(
      out,
      "static uint64_t ery_poll(uint64_t until,struct pollfd *f,size_t n){\n"
      "uint64_t at,left;\n"
      "int r,ms;\n"
      "again:;\n"
      "at=ery_clock();\n"
      "left=until>at?until-at:0;\n"
      "left=left/1000000+(left%%1000000!=0);\n"
      "ms=(int)(left<1000000?left:1000000);\n"
      "r=n>1?ery_ready(f,n,ms):poll(f,(nfds_t)n,ms);\n"
      "if(r>0)return (uint64_t)r;\n"
      "if(r<0&&errno!=EINTR)return ery_error(errno);\n"
      "if(r==0&&left<1000000)return ERY_NET(%d);\n"
      "goto again;\n"
      "}\n"
      "static uint64_t ery_wait(uint64_t until,const void *s,uint64_t m,"
      "int out){\n"
      "struct pollfd f;\n"
      "size_t k;\n"
      "if(!ery_holds(s,m))return ERY_NET(%d);\n"
      "k=ery_place(s);\n"
      "if(k==%d)return ERY_NET(%d);\n"
      "f.fd=ery_socket[k];\n"
      "f.events=out!=0?POLLOUT:POLLIN;\n"
      "f.revents=0;\n"
      "return ery_poll(until,&f,1)>>%d<<%d;\n"
      "}\n"
      "static uint64_t ery_end(const void *s,uint64_t m){\n"
      "size_t k;\n"
      "if(!ery_holds(s,m))return ERY_NET(%d);\n"
      "k=ery_place(s);\n"
      "return k==%d?ERY_NET(%d):ery_shut(k);\n"
      "}\n",
      NET_EXPIRED, NET_INVALID, SOCKETS, NET_MISSING, OUTCOME_SHIFT,
      OUTCOME_SHIFT, NET_INVALID, SOCKETS, NET_MISSING);
  /* The same for every socket whose byte is in the slice and asks. */
  fprintf(out,
          "static uint64_t ery_any(uint64_t until,uint8_t *p,uint64_t m){\n"
          "struct pollfd f[%d];\n"
          "uint8_t *b[%d];\n"
          "uint64_t r;\n"
          "size_t k=0,n=0;\n"
          "if(!ery_holds(p,m))return ERY_NET(%d);\n"
          "ask:;\n"
          "if(ery_cell[k]&&ery_within(ery_cell[k],p)<m){\n"
          "b[n]=p+ery_within(ery_cell[k],p);\n"
          "f[n].fd=ery_socket[k];\n"
          "f[n].events=(short)(((*b[n]&%d)!=0?POLLIN:0)|"
          "((*b[n]&%d)!=0?POLLOUT:0));\n"
          "f[n].revents=0;\n"
          "if(f[n].events!=0)++n;\n"
          "}\n"
          "if(++k<%d)goto ask;\n"
          "if(n==0)return ERY_NET(%d);\n"
          "r=ery_poll(until,f,n);\n"
          "if(r>>%d!=0&&r!=ERY_NET(%d))return r;\n"
          "tell:;\n"
          "--n;\n"
          "if((f[n].revents&(POLLERR|POLLHUP|POLLNVAL))!=0)*b[n]&=%d;\n"
          "else *b[n]=(uint8_t)(((f[n].revents&POLLIN)!=0?%d:0)|"
          "((f[n].revents&POLLOUT)!=0?%d:0));\n"
          "if(n!=0)goto tell;\n"
          "return r;\n"
          "}\n",
          SOCKETS, SOCKETS, NET_INVALID, NET_TO_RECEIVE, NET_TO_SEND, SOCKETS,
          NET_MISSING, OUTCOME_SHIFT, NET_EXPIRED, NET_TO_RECEIVE | NET_TO_SEND,
          NET_TO_RECEIVE, NET_TO_SEND);
}
void network_functions(const Unit *u) {
  queue_functions(u->out);
  failures(u->out);
  cells(u);
  opening(u->out);
  moving(u->out, false);
  moving(u->out, true);
  waiting(u->out);
}
void network_operation(const Unit *u, const Inst *i, unsigned j) {
  const unsigned a = i->arg[0], b = i->arg[1];
  fprintf(u->out, "v%u=", j);
  switch (i->op) {
  case CLOCK:
    fputs("ery_clock();\n", u->out);
    break;
  case NET_LISTEN:
  case NET_CONNECT:
    fprintf(u->out, "ery_%s(v%u,p%u,n%u);\n",
            i->op == NET_LISTEN ? "listen" : "connect", a, b, b);
    break;
  case NET_WAIT:
    fprintf(u->out, "ery_any(v%u,p%u,n%u);\n", a, b, b);
    break;
  case NET_READABLE:
  case NET_WRITABLE:
    fprintf(u->out, "ery_wait(v%u,p%u,n%u,%d);\n", a, b, b,
            i->op == NET_WRITABLE);
    break;
  case NET_CLOSE:
    fprintf(u->out, "ery_end(p%u,n%u);\n", a, a);
    break;
  default:
    fprintf(u->out, "ery_%s(p%u,n%u,p%u,n%u);\n",
            i->op == NET_ACCEPT    ? "accept"
            : i->op == NET_RECEIVE ? "receive"
                                   : "send",
            a, a, b, b);
  }
}
