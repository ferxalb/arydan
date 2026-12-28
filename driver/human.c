#include "human.h"
#include <stdio.h>
#include <string.h>
/* Why something is wrong and what to try, for each code that people meet. The
   message of the compiler says what is wrong. */
static const struct {
  unsigned code;
  const char *why, *try;
} notes[] = {
    {1, "A source file has at most 65536 bytes.", "Split it into modules."},
    {2, "The program needs more than the compiler allows for one part.",
     "Split the function or the module."},
    {10, "The file is missing, or is no ordinary file.", "Check the path."},
    {11, "A source is UTF-8.", "Save the file as UTF-8."},
    {12, "", "See `ery help`."},
    {14,
     "A module is the file with its name in the directory of the entry.",
     "Check the name after `use`, and that there is one such file."},
    {16, "Files are used only with permission.",
     "Set `files = true` under [permissions] in ery.toml, or pass "
     "--allow-files."},
    {17, "The network is used only with permission.",
     "Set `network = true` under [permissions] in ery.toml, or pass "
     "--allow-net."},
    {18, "ery.toml has name, version, edition, entry and target, then "
         "[permissions] and [editions].",
     "`ery new` writes a complete example."},
    {19, "Nothing that exists is overwritten.",
     "Choose another name, or move the file away."},
    {20, "The directory build was not made by ery, so it is left alone.",
     "Move it away."},
    {24,
     "Only a compiler that install.sh installed, and that was built with the "
     "key of its releases, can replace itself.",
     "See the section on updates in docs/installation.md."},
    {25, "Nothing was changed.",
     "Check the connection, or fetch the files by another way and pass "
     "--from."},
    {26,
     "A release counts only if a key in this compiler signed it. Nothing was "
     "changed.",
     "Try again later. If it stays, report it as SECURITY.md says."},
    {27, "Nothing was changed.",
     "`ery update --version` names another release, and --allow-downgrade "
     "permits an older one."},
    {28, "What had been replaced was put back.",
     "See `ery doctor`."},
    {102, "This cannot stand here.",
     "Check that every block has its `end` and every bracket its partner."},
    {103, "A name is needed here.", ""},
    {104, "A value is needed here.", ""},
    {105, "The line goes on where it should end.", ""},
    {201, "A program starts at main.", "Add `def main()`."},
    {202, "No type has this name here.",
     "The built-in ones are Int, UInt, Byte, Bool, Text, Bytes and the "
     "exact-width integers."},
    {203, "The number does not fit in the type that it gets.",
     "Give the value a wider type."},
    {204, "Nothing has this name yet.",
     "Give it a value first, and check the spelling."},
    {205, "Functions are defined before they are called.",
     "Move the definition up, or import its module."},
    {206, "The function takes another number of arguments.", ""},
    {207, "The name is taken here.", "Choose another one."},
    {208, "The types differ, and none is converted silently.",
     "Convert the value, as in `Int(x)`."},
    {209, "The name was bound for good.",
     "Leave out `const`, or use a new name."},
    {210, "Some path reaches this before the name has a value.",
     "Give it a value on every path."},
    {212, "Nothing can reach this line.", "Remove it."},
    {213, "An owned value has one owner, so using it does not copy it.",
     "Use `move(x)` to give it away or `copy(x)` for another one."},
    {214, "A slice only looks at a storage.", ""},
    {215, "This parameter only reads.", "Declare it with `mut`."},
    {216, "A slice still looks at this storage.",
     "Change it after the last use of the slice."},
    {219, "The type has no such field or method.", "Check the spelling."},
    {220, "Every field needs a value.", ""},
    {223, "What is lent to be changed cannot be used by another argument.",
     "Make the call in two steps."},
    {224, "Nothing says which type this has.", "Write the type."},
    {225, "What is lent to be changed has to be a storage that can change.",
     ""},
    {226, "The value was given away on a way to this point.",
     "Use it before that, or give away a `copy(x)`."},
    {227, "Only an owned buffer can be given away.", "Use `copy(x)`."},
    {228, "Something still looks at this buffer.", ""},
    {230, "Only the entry of a program has main.", ""},
    {231, "The item belongs to its module.", "Declare it with `pub`."},
    {233, "Another module could not name this type.",
     "Declare the type with `pub`."},
    {234, "No import has this name.", "Add `use` with its name on top."},
    {235, "Modules cannot import each other in a circle.",
     "Move what both need to a third one."},
    {239, "Known escapes are \\n \\t \\r \\0 \\\\ \\\" \\{ \\} \\x41 and "
          "\\u{e9}. Text ends on its line.",
     ""},
    {241, "A value that nothing uses is often a mistake.",
     "Write `_ = ...` if that is meant."},
    {242, "Text is always valid UTF-8 and never changes. Bytes can be "
          "anything.",
     "Use `Text(bytes)`, which checks, or `text.bytes()`."},
    {243, "Only numbers, Bool and Text can stand in the braces of a text.",
     "Name the field that is meant."},
    {244, "A result has a field ok, or a status that can be Ok. The function "
          "passes it on if it has the same result type.",
     "Use `try value else fallback`."},
    {245, "Routes are known when the program is compiled.",
     "Register them in one function, outside of every block and before "
     "`listen`."},
    {246, "A model has fields of numbers, Bool and Text, and ok: Bool, which "
          "says whether the source was one.",
     ""},
    {247, "Named arguments come last and have the names of the parameters.",
     ""},
    {401, "The result does not fit in its type.", ""},
    {501, "The C compiler or linker of this host did not finish.",
     "See `ery doctor`."},
    {502, "This host has no compiler that ery can use.", "See `ery doctor`."},
    {503, "This host cannot build for that target.", "See `ery targets`."},
    {504, "The native backend cannot make this program.", "Use --release."},
    {509, "WebAssembly modules have no owned buffers and no host functions.",
     "Keep those out of the module."}};
int exit_status(unsigned code) {
  return code == 12 || code == 13 || code == 18 ? 2 : 1;
}
static void quote(const char *s, size_t n) {
  putchar('"');
  for (size_t k = 0; k < n; k++) {
    const unsigned char c = (unsigned char)s[k];
    if (c == '"' || c == '\\')
      printf("\\%c", c);
    else if (c < 32)
      printf("\\u%04x", c);
    else
      putchar(c);
  }
  putchar('"');
}
/* The line of a text without what a terminal would obey. */
static void line_out(const unsigned char *s, size_t n) {
  for (size_t k = 0; k < n; k++)
    fputc(s[k] == '\t' ? ' ' : s[k] < 32 || s[k] == 127 ? '?' : s[k], stderr);
  fputc('\n', stderr);
}
void explain(Error e, const char *path, const unsigned char *text, size_t bytes,
             bool json) {
  const char *why = "", *try = "";
  for (size_t k = 0; k < sizeof notes / sizeof *notes; k++)
    if (notes[k].code == e.code) {
      why = notes[k].why;
      try = notes[k].try;
    }
  size_t start = e.at.start < bytes ? e.at.start : bytes, from = 0, line = 1;
  for (size_t k = 0; text && k < start; k++)
    if (text[k] == '\n') {
      line++;
      from = k + 1;
    }
  /* Columns count characters, from 1. */
  size_t column = 1, to = from;
  for (size_t k = from; text && k < start; k++)
    column += (text[k] & 192) != 128;
  while (text && to < bytes && text[to] != '\n')
    to++;
  size_t width = 0;
  for (size_t k = start; text && k < to && k < e.at.end; k++)
    width += (text[k] & 192) != 128;
  if (json) {
    printf("{\"code\":\"E%03u\",\"column\":%zu,\"end\":%u,\"explanation\":",
           e.code, text ? column : 0, e.at.end);
    quote(why, strlen(why));
    printf(",\"file\":");
    quote(path ? path : "", path ? strlen(path) : 0);
    printf(",\"kind\":\"diagnostic\",\"line\":%zu,\"message\":",
           text ? line : 0);
    quote(e.message, strlen(e.message));
    printf(",\"ok\":false,\"start\":%u,\"suggestion\":", e.at.start);
    quote(try, strlen(try));
    printf(",\"version\":4}\n");
    return;
  }
  fflush(stdout);
  fprintf(stderr, "error[E%03u]: %s\n", e.code, e.message);
  if (text && path) {
    int digits = snprintf(NULL, 0, "%zu", line);
    fprintf(stderr, "%*s--> %s:%zu:%zu\n%*s |\n%zu | ", digits, "", path, line,
            column, digits, "", line);
    line_out(text + from, to - from);
    fprintf(stderr, "%*s | %*s", digits, "", (int)(column - 1), "");
    for (size_t k = 0; k < (width ? width : 1); k++)
      fputc('^', stderr);
    fputc('\n', stderr);
  } else if (path)
    fprintf(stderr, "  --> %s\n", path);
  if (*why)
    fprintf(stderr, "  = %s\n", why);
  if (*try)
    fprintf(stderr, "  = try: %s\n", try);
}
