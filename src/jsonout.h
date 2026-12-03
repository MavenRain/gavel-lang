/* gavel-lang S11 (Q-S11-2 (a)): a port of ratify-lang 08cfe5d src/jsonout.h
   (a copy of permit-lang). The JSON text writer of `langc report`: the
   text is not canonical, and out_line reads it with json_parse and writes
   the RFC 8785 (JCS) form. */
#ifndef GAVEL_JSONOUT_H
#define GAVEL_JSONOUT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "front/base.h"

/* The JSON text of a line, on the arena: the JsonOut layout of
   evolve-lang 550e73b src/json.c. The buffer starts at 4096 bytes and
   doubles when the text does not fit. Each put returns 1, or 0 after a
   diagnostic, so the calls chain with &&. DEF is the def of the
   diagnostics of the puts. */
typedef struct {
  Arena *arena;
  Diag *diag;
  const char *def;
  char *data; /* NUL-terminated; NULL before the first put */
  size_t len;
  size_t cap;
} JsonOut;

/* Adds the N bytes at TEXT. */
int out_put(JsonOut *out, const char *text, size_t n);
/* Adds TEXT. */
int out_text(JsonOut *out, const char *text);
/* Adds the N bytes at TEXT inside a JSON string: '"', '\\' and each byte
   below 0x20 as a \u escape, each byte that does not start a UTF-8 scalar
   as U+FFFD (json_parse refuses invalid UTF-8), each other byte as it
   is. */
int out_bytes(JsonOut *out, const char *text, size_t n);
/* Adds TEXT as a JSON string, or null when TEXT is NULL. */
int out_string(JsonOut *out, const char *text);
/* Adds the 64-bit word W as a JSON string of decimal digits:
   JCS refuses a number above 2^53 - 1. */
int out_word(JsonOut *out, uint64_t w);
/* Adds ",", except before item 0. */
int out_comma(JsonOut *out, size_t i);
/* Reads the text of OUT with json_parse, then writes its RFC 8785 (JCS)
   form and '\n' to FILE. */
int out_line(JsonOut *out, FILE *file);

/* Writes the LEN bytes of TEXT to FILE as a JSON string, the escape set
   of accrue-lang 02964ec src/json.c json_string_n: '"', '\\', newline and
   tab get a short escape, each other byte below 0x20 a \u escape, each
   byte that does not start a UTF-8 scalar U+FFFD, each other byte as it
   is. The buffer writers above do not change. */
void json_string_n(const char *text, size_t len, FILE *file);

#endif
