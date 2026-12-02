/* enginetool: the gavel S10 U1 engine driver.
 * Usage: enginetool FILE -   (one test/run-wasm.mjs line on stdin per call)
 * It prints what test/run-wasm.mjs prints for the same line: the status,
 * the out:N words at status 0, then the mem:B:N words at status 0, or
 * `trap` (an ENGINE_HOST result; the message goes to stderr). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

enum { LINE_BYTES = 1 << 20, TOKEN_MAX = 256 };

typedef enum { TOK_ARG, TOK_AT, TOK_MEM, TOK_OUT } TokKind;

static char line[LINE_BYTES];

static unsigned char *read_file(const char *path, size_t *size) {
  FILE *f = fopen(path, "rb");
  unsigned char *buf = NULL;
  long n = -1;
  *size = 0;
  if (!f)
    return NULL;
  n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  buf = (n > 0 && fseek(f, 0, SEEK_SET) == 0) ? malloc((size_t)n) : NULL;
  *size = (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) ? (size_t)n : 0;
  fclose(f);
  return buf;
}

static TokKind kind(const char *t) {
  TokKind k = TOK_ARG;
  k = strncmp(t, "out:", 4) == 0 ? TOK_OUT : k;
  k = strncmp(t, "at:", 3) == 0 ? TOK_AT : k;
  k = strncmp(t, "mem:", 4) == 0 ? TOK_MEM : k;
  return k;
}

/* A word argument: decimal or 0x hex, with an optional last w. */
static int word(const char *s, uint64_t *v) {
  char *end = NULL;
  int hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
  *v = strtoull(s, &end, hex ? 16 : 10);
  return end != s && (*end == '\0' || (*end == 'w' && end[1] == '\0'));
}

/* at:B:W,W,...: the u64 words W at the byte B. */
static int put_list(Engine *e, const char *t) {
  char *end = NULL;
  uint64_t at = strtoull(t + 3, &end, 10);
  const char *p = end;
  int ok = *p == ':';
  while (ok && *p != '\0') {
    uint64_t w = strtoull(p + 1, &end, 10);
    ok = end != p + 1 && (*end == ',' || *end == '\0') && engine_put_word(e, at, w);
    at += 8;
    p = end;
  }
  return ok;
}

/* B and N of mem:B:N or N of out:N (B = 0). */
static int span(const char *t, uint64_t *b, uint64_t *n) {
  char *end = NULL;
  const char *p = strchr(t, ':') + 1;
  int two = kind(t) == TOK_MEM;
  *b = two ? strtoull(p, &end, 10) : 0;
  p = two ? end + 1 : p;
  *n = strtoull(p, &end, 10);
  return *end == '\0';
}

static void print_words(const Engine *e, uint64_t b, uint64_t n) {
  uint64_t k, w = 0;
  for (k = 0; k < n; k++) {
    int ok = engine_word(e, b + 8 * k, &w);
    printf(" %llu", ok ? (unsigned long long)w : 0ull);
  }
}

static void run_line(Engine *e, char *text) {
  char *tok[TOKEN_MAX];
  uint64_t args[ENGINE_PARAM_MAX];
  uint64_t status = 0, b = 0, outs = 0;
  unsigned n = 0, i, argc = 0, func = 0, last = 0;
  int ok = 1, slot = 0, host = 0;
  EngineResult r;
  char *t;
  for (t = strtok(text, " \r\n"); t && n < TOKEN_MAX; t = strtok(NULL, " \r\n"))
    tok[n++] = t;
  if (n == 0)
    return;
  for (i = 1; i < n; i++)
    last = kind(tok[i]) == TOK_MEM ? last : i;
  host = last > 0 && kind(tok[last]) == TOK_OUT;
  ok = !host || span(tok[last], &b, &outs);
  for (i = 1; i < n; i++)
    slot = slot || (kind(tok[i]) == TOK_AT && !(host && i == last));
  if (slot)
    memset(e->memory, 0, (size_t)e->memory_size);
  for (i = 1; i < n; i++) {
    TokKind k = kind(tok[i]);
    int skip = k == TOK_MEM || (host && i == last);
    ok = ok && (skip || (k == TOK_AT ? put_list(e, tok[i]) : (argc < ENGINE_PARAM_MAX && word(tok[i], &args[argc++]))));
  }
  ok = ok && engine_find(e, tok[0], &func);
  r = ok ? engine_call(e, func, args, argc, &status) : ENGINE_REFUSE;
  if (r != ENGINE_OK) {
    fprintf(stderr, "enginetool: %s: %s\n", tok[0], ok ? engine_message(e) : "bad line or no entry");
    puts(r == ENGINE_HOST ? "trap" : "refuse");
    return;
  }
  printf("%llu", (unsigned long long)status);
  print_words(e, 0, (host && status == 0) ? outs : 0);
  for (i = 1; i < n; i++) {
    uint64_t mb = 0, mn = 0;
    int mem = status == 0 && kind(tok[i]) == TOK_MEM && span(tok[i], &mb, &mn);
    print_words(e, mb, mem ? mn : 0);
  }
  putchar('\n');
}

int main(int argc, char **argv) {
  static Engine e;
  size_t size = 0;
  unsigned char *bytes = NULL;
  EngineResult r = ENGINE_REFUSE;
  if (argc != 3 || strcmp(argv[2], "-") != 0) {
    fprintf(stderr, "usage: enginetool FILE -\n");
    return 2;
  }
  bytes = read_file(argv[1], &size);
  r = size ? engine_load(&e, bytes, size, NULL) : ENGINE_REFUSE;
  if (r != ENGINE_OK) {
    fprintf(stderr, "enginetool: load: %s\n", size ? engine_message(&e) : "cannot read");
    return 1;
  }
  while (fgets(line, sizeof line, stdin))
    run_line(&e, line);
  fflush(stdout);
  engine_free(&e);
  free(bytes);
  return 0;
}
