#ifndef NATIVE_HOST_H
#define NATIVE_HOST_H
/* Whether this host can run the code that the native backend makes for x86-64,
   and what assembly in a test is called there. The code of a function is the
   same for each system, and tests put routines of their own in place of all
   that calls one. */
#if (defined(__linux__) || defined(__APPLE__)) && defined(__x86_64__)
#define RUNS_NATIVE 1
#else
#define RUNS_NATIVE 0
#endif
#define ASM_NAME(name) __asm__(#name) /* the same in C and in assembly */
#ifdef __APPLE__
#define ASM_NEXT(name) ".globl " #name "\n" #name ":\n"
#define ASM_FUNCTION(name) ".text\n" ASM_NEXT(name)
#define ASM_END(name) ""
#else
/* What the compiler writes next has to go where it did before: one that does
   not name the section again would put variables among the instructions. */
#define ASM_NEXT(name)                                                         \
  ".globl " #name "\n.type " #name ",@function\n" #name ":\n"
#define ASM_FUNCTION(name) ".pushsection .text\n" ASM_NEXT(name)
#define ASM_END(name) ".size " #name ",.-" #name "\n.popsection\n"
#endif
#endif
