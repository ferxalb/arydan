/* How a generated program asks which of its sockets are ready. `poll` defines
   the answer, and on most systems it is all there is. On macOS its cost grows
   with every socket that is asked, so there a queue of the system can remember
   between two waits what was asked, and is told only what changed.
     - ERY_KQUEUE says whether it does, 1 or 0. It is 0 on every other system.
     - The queue answers one ready socket sooner than `poll`, and many in
       smaller parts, which was measured to make the slowest answers of a full
       server slower. So `poll` is asked while a quarter of the sockets or more
       had an answer the last time, where its cost is shared by them.
     - The queue answers as `poll` would, in the table made for `poll`. After
       any failure of the queue `poll` is asked and gives the outcome, and the
       queue is not used again.
     - A place forgets what was asked when its socket is closed, as the system
       does. So a descriptor that is used again starts with nothing.
     - The queue takes a descriptor and gives it back when those run out, so a
       program has as many sockets as without it. A call that found none for a
       new socket is made again.
   Two more things are different on macOS, whichever way it waits:
     - It drops a connection that accept has no descriptor for, so whether there
       is one is asked before. A queue is the cheapest thing that needs all that
       a socket does. Another process can still take the last one in between.
     - It says EISCONN to a second connect after a refusal too, so the socket is
       asked for its error once it is ready. Nothing else reads that.
   Nothing here allocates. */
#include "backend/c/emitter.h"
/* After the system's headers, before all other support. */
void queue_choice(FILE *out) {
  fprintf(out,
          "#ifdef __APPLE__\n"
          "#ifndef ERY_KQUEUE\n"
          "#define ERY_KQUEUE 1\n"
          "#endif\n"
          "#else\n"
          "#undef ERY_KQUEUE\n"
          "#define ERY_KQUEUE 0\n"
          "#endif\n"
          "#ifdef __APPLE__\n"
          "#include <sys/event.h>\n"
          "#endif\n"
          "#if ERY_KQUEUE\n"
          "static int ery_queue=-1;\n" /* -1 before its first use, -2 after */
          "static size_t ery_last;\n" /* how many answers the last wait had */
          "static short ery_asked[%d];\n"
          "#define ERY_FORGET(k) (ery_asked[k]=0)\n"
          "#else\n"
          "#define ERY_FORGET(k) ((void)(k))\n"
          "#endif\n",
          SOCKETS);
}
void queue_functions(FILE *out) {
  fputs("#if ERY_KQUEUE\n"
        "static void ery_quit(void){\n"
        "if(ery_queue>=0)(void)close(ery_queue);\n"
        "ery_queue=-2;\n"
        "}\n"
        "static int ery_spare(int e){\n"
        "if((e!=EMFILE&&e!=ENFILE)||ery_queue<0)return 0;\n"
        "ery_quit();\n"
        "return 1;\n"
        "}\n"
        "static struct kevent ery_change(size_t k,int filter,int add){\n"
        "struct kevent c;\n"
        "memset(&c,0,sizeof c);\n"
        "c.ident=(uintptr_t)ery_socket[k];\n"
        "c.filter=(int16_t)filter;\n"
        "c.flags=add!=0?EV_ADD:EV_DELETE;\n"
        "c.udata=(void*)&ery_asked[k];\n"
        "return c;\n"
        "}\n",
        out);
  /* The table has the places that ask in ascending order, so one walk over all
     places finds what changed. An interrupted call has made its changes. */
  fprintf(out,
          "static int ery_ready(struct pollfd *f,size_t n,int ms){\n"
          "struct kevent c[2*%d],e[2*%d];\n"
          "struct timespec t;\n"
          "size_t at[%d];\n"
          "size_t k=0,i=0;\n"
          "int m=0,r,got=0;\n"
          "short want,differs;\n"
          "if(ery_queue==-1){\n"
          "ery_queue=kqueue();\n"
          "if(ery_queue<0||fcntl(ery_queue,F_SETFD,FD_CLOEXEC)!=0)ery_quit();\n"
          "}\n"
          "if(ery_queue<0||ery_last*4>=n)goto otherwise;\n"
          "ask:;\n"
          "want=0;\n"
          "at[k]=i;\n"
          "if(i<n&&ery_cell[k]&&ery_socket[k]==f[i].fd)want=f[i++].events;\n"
          "differs=(short)(want^ery_asked[k]);\n"
          "if((differs&POLLIN)!=0)"
          "c[m++]=ery_change(k,EVFILT_READ,want&POLLIN);\n"
          "if((differs&POLLOUT)!=0)"
          "c[m++]=ery_change(k,EVFILT_WRITE,want&POLLOUT);\n"
          "ery_asked[k]=want;\n"
          "if(++k<%d)goto ask;\n"
          "t.tv_sec=ms/1000;\n"
          "t.tv_nsec=(long)(ms%%1000)*1000000;\n"
          "r=kevent(ery_queue,c,m,e,2*%d,&t);\n"
          "if(r<0&&errno==EINTR)return r;\n"
          "if(r<0)goto failed;\n"
          "tell:;\n"
          "if(r==0){ery_last=(size_t)got;return got;}\n"
          "--r;\n"
          "if((e[r].flags&EV_ERROR)!=0)goto failed;\n"
          "i=at[(size_t)((short*)e[r].udata-ery_asked)];\n"
          "got+=f[i].revents==0;\n"
          "f[i].revents=(short)(f[i].revents|"
          "(e[r].filter==EVFILT_READ?POLLIN:POLLOUT)|"
          "((e[r].flags&EV_EOF)!=0?POLLHUP:0));\n"
          "goto tell;\n"
          "failed:;\n"
          "ery_quit();\n"
          "otherwise:;\n"
          "r=poll(f,(nfds_t)n,ms);\n"
          "ery_last=r>0?(size_t)r:0;\n"
          "return r;\n"
          "}\n"
          "#else\n"
          "#define ery_spare(e) 0\n"
          "#define ery_ready(f,n,ms) poll(f,(nfds_t)(n),ms)\n"
          "#endif\n"
          "#ifdef __APPLE__\n"
          "static int ery_room(void){\n"
          "int fd;\n"
          "again:;\n"
          "fd=kqueue();\n"
          "if(fd>=0)return close(fd)==0;\n"
          "if(ery_spare(errno))goto again;\n"
          "return 0;\n"
          "}\n"
          "static int ery_progress(int fd){\n"
          "struct pollfd f;\n"
          "int e=0;\n"
          "socklen_t n=sizeof e;\n"
          "f.fd=fd;\n"
          "f.events=POLLOUT;\n"
          "f.revents=0;\n"
          "if(poll(&f,1,0)<1)return EINPROGRESS;\n"
          "return getsockopt(fd,SOL_SOCKET,SO_ERROR,&e,&n)!=0?errno:e;\n"
          "}\n"
          "#else\n"
          "#define ery_room() 1\n"
          "#endif\n",
          SOCKETS, SOCKETS, SOCKETS, SOCKETS, SOCKETS);
}
