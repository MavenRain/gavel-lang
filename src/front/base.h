/* Arena allocation and the diagnostic sink. SHARED by the tcc kits. */
#ifndef LANG_FRONT_BASE_H
#define LANG_FRONT_BASE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ArenaChunk ArenaChunk;

/* Every compiler object lives in one arena. The arena frees all at once. */
typedef struct {
  ArenaChunk *head;
  size_t used_bytes;
  size_t limit_bytes;
} Arena;

void arena_init(Arena *arena, size_t limit_bytes);
/* Returns zeroed memory, or NULL when the limit is reached. */
void *arena_alloc(Arena *arena, size_t size);
char *arena_strndup(Arena *arena, const char *text, size_t len);
void arena_release(Arena *arena);

/* A source range. LINE and COL are 1-based (COL counts bytes), END_COL is
   exclusive. LINE 0 means that no source position applies. */
typedef struct {
  int line;
  int col;
  int end_line;
  int end_col;
} Span;

Span span_make(int line, int col, int end_line, int end_col);

/* The first failure wins. Later failures do not overwrite it. EXPECTED and
   FOUND hold text only when HAS_EXPECTED and HAS_FOUND are 1. */
typedef struct {
  int set;
  const char *code;
  char def[64];
  char msg[512];
  Span span;
  int has_expected;
  char expected[256];
  int has_found;
  char found[256];
} Diag;

void diag_init(Diag *diag);
/* Records the failure and returns 0, so a caller can write
   `return diag_fail(...)`. DEF is NULL when no definition applies. The
   recorded span has LINE 0 and no EXPECTED or FOUND text. */
int diag_fail(Diag *diag, const char *code, const char *def, const char *fmt, ...);
/* As diag_fail, with a source span. */
int diag_fail_at(Diag *diag, Span span, const char *code, const char *def, const char *fmt, ...);
/* As diag_fail_at, with copies of the EXPECTED and FOUND text (each cut to
   255 bytes). The two texts must stay valid until the call returns. */
int diag_fail_expect(Diag *diag, Span span, const char *expected, const char *found,
                     const char *code, const char *def, const char *fmt, ...);
/* Removes the EXPECTED and FOUND text of a recorded failure. */
void diag_clear_expect(Diag *diag);
/* Prints `langc: CODE: DEF: message`. */
void diag_print(const Diag *diag, FILE *out);

#endif
