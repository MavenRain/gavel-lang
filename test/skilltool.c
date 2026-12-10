/* skilltool: checks the quoted programs and command outputs of
 * skills/gavel-lang/SKILL.md (S20, Q-S20-1 (a)).
 *
 * `build/skilltool [PATH N]` checks the N examples `### G1` to `### GN`
 * in PATH (default: `skills/gavel-lang/SKILL.md` and `5`). For each
 * example it checks that the `lang` block matches the `File:` path byte
 * for byte, runs each `` `build/langc ...` gives: `` command with pipe,
 * fork and execv (with GAVEL_* server env vars removed), compares stdout
 * and stderr with the `text` block, and checks `The exit code is N.`.
 *
 * It uses no shell and no temporary file. Run it from the repo root.
 * Exit 0: all checks pass. Exit 1: at least one check fails. Exit 2: bad
 * command line arguments.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define DEFAULT_PATH "skills/gavel-lang/SKILL.md"
#define EXAMPLE_COUNT 5UL
#define HEADING "### G"
#define FILE_PREFIX "File: "
#define PROGRAM_FENCE "```lang"
#define TEXT_FENCE "```text"
#define END_FENCE "```"
#define COMMAND_PREFIX "`build/langc "
#define COMMAND_SUFFIX "` gives:"
#define EXIT_PREFIX "The exit code is "
#define COMMAND_CHARS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._- "
#define MAX_CMD_BYTES 1024
#define MAX_ARGS 32
#define POLL_WAIT_MS 120000

/* A byte buffer that grows. */
typedef struct {
  char *data;
  size_t len;
  size_t cap;
} Buf;

/* A list of heap-allocated NUL-terminated lines. */
typedef struct {
  char **lines;
  size_t count;
  size_t cap;
} Lines;

/* buf_add appends n bytes of p to b. It returns 0 when memory is full. */
static int buf_add(Buf *b, const char *p, size_t n) {
  size_t need = b->len + n;
  size_t cap = need >= b->cap ? need * 2 + 64 : b->cap;
  char *d = cap != b->cap ? realloc(b->data, cap) : b->data;
  if (d == NULL) {
    return 0;
  }
  b->data = d;
  b->cap = cap;
  if (n > 0) {
    memcpy(d + b->len, p, n);
  }
  b->len = need;
  return 1;
}

/* lines_add appends a copy of the n bytes at p as one line of ls. */
static int lines_add(Lines *ls, const char *p, size_t n) {
  size_t cap = ls->count >= ls->cap ? ls->cap * 2 + 16 : ls->cap;
  char **arr = cap != ls->cap ? realloc(ls->lines, cap * sizeof *arr) : ls->lines;
  char *copy;
  if (arr == NULL) {
    return 0;
  }
  ls->lines = arr;
  ls->cap = cap;
  copy = malloc(n + 1);
  if (copy == NULL) {
    return 0;
  }
  if (n > 0) {
    memcpy(copy, p, n);
  }
  copy[n] = '\0';
  ls->lines[ls->count] = copy;
  ls->count += 1;
  return 1;
}

/* free_lines frees all lines held by ls. */
static void free_lines(Lines *ls) {
  size_t i;
  for (i = 0; i < ls->count; i++) {
    free(ls->lines[i]);
  }
  free(ls->lines);
  ls->lines = NULL;
  ls->count = 0;
  ls->cap = 0;
}

/* read_file_buf appends the bytes of the file at path to b. */
static int read_file_buf(const char *path, Buf *b) {
  char chunk[4096];
  size_t n = 0;
  int ok = 1;
  FILE *f = fopen(path, "rb");
  if (f == NULL) {
    return 0;
  }
  while (ok && (n = fread(chunk, 1, sizeof chunk, f)) > 0) {
    ok = buf_add(b, chunk, n);
  }
  ok = ok && !ferror(f);
  fclose(f);
  return ok;
}

/* buf_to_lines splits b into LF-delimited lines. It returns 0 on an embedded
 * NUL byte or when memory is full. A 0-byte buffer yields ls->count == 0. */
static int buf_to_lines(const Buf *b, Lines *ls) {
  size_t off = 0;
  int ok = b->len == 0 || memchr(b->data, '\0', b->len) == NULL;
  while (ok && off < b->len) {
    const char *nl = memchr(b->data + off, '\n', b->len - off);
    size_t end = nl == NULL ? b->len : (size_t)(nl - b->data);
    ok = lines_add(ls, b->data + off, end - off);
    off = nl == NULL ? b->len : end + 1;
  }
  return ok;
}

/* read_lines_file reads path into ls. */
static int read_lines_file(const char *path, Lines *ls) {
  Buf raw = {0};
  int ok = read_file_buf(path, &raw) && buf_to_lines(&raw, ls);
  free(raw.data);
  return ok;
}

/* has_prefix returns 1 when line starts with prefix. */
static int has_prefix(const char *line, const char *prefix) {
  return strncmp(line, prefix, strlen(prefix)) == 0;
}

/* find_line returns the first index in [from, to) whose line starts with
 * prefix, or to when no line matches. */
static size_t find_line(const Lines *ls, size_t from, size_t to, const char *prefix) {
  size_t i = from;
  while (i < to && !has_prefix(ls->lines[i], prefix)) {
    i += 1;
  }
  return i;
}

/* section_end returns the first line at or after from that starts a section
 * heading (`## ` or `### `), or ls->count. */
static size_t section_end(const Lines *ls, size_t from) {
  size_t a = find_line(ls, from, ls->count, "## ");
  size_t b = find_line(ls, from, ls->count, "### ");
  return a < b ? a : b;
}

/* is_heading returns 1 when line is the exact heading `### Gn`. */
static int is_heading(const char *line, size_t n) {
  char want[32];
  return snprintf(want, sizeof want, HEADING "%zu", n) < (int)sizeof want && strcmp(line, want) == 0;
}

/* same_as_block returns 1 when the bytes of path equal lines [from, to) of
 * ls, each terminated by a single LF byte. */
static int same_as_block(const char *path, const Lines *ls, size_t from, size_t to) {
  Buf want = {0};
  size_t off = 0;
  size_t i;
  int ok = read_file_buf(path, &want);
  for (i = from; ok && i < to; i++) {
    size_t len = strlen(ls->lines[i]);
    ok = off + len + 1 <= want.len
         && (len == 0 || memcmp(want.data + off, ls->lines[i], len) == 0)
         && want.data[off + len] == '\n';
    off += len + 1;
  }
  ok = ok && off == want.len;
  free(want.data);
  return ok;
}

/* split_space replaces the first space in p with NUL and returns the pointer
 * after it, or NULL when p has no space. */
static char *split_space(char *p) {
  char *sp = strchr(p, ' ');
  if (sp == NULL) {
    return NULL;
  }
  *sp = '\0';
  return sp + 1;
}

/* split_argv splits buf on single spaces into argv (at most MAX_ARGS tokens).
 * It rejects empty, leading, repeated or trailing spaces and requires
 * argv[0] to be `build/langc` with at least one argument. */
static int split_argv(char *buf, char **argv) {
  size_t argc = 0;
  char *p = buf;
  int ok = *p != '\0' && *p != ' ';
  while (ok && p != NULL) {
    char *next = split_space(p);
    ok = argc < MAX_ARGS && *p != '\0' && *p != ' ';
    argv[ok ? argc : MAX_ARGS] = p;
    argc += ok ? 1 : 0;
    ok = ok && (next == NULL || (*next != '\0' && *next != ' '));
    p = next;
  }
  argv[argc <= MAX_ARGS ? argc : MAX_ARGS] = NULL;
  return ok && argc >= 2 && strcmp(argv[0], "build/langc") == 0;
}

/* drain_step reads available bytes from p->fd into b, closing p->fd at EOF. */
static int drain_step(struct pollfd *p, Buf *b) {
  char chunk[65536];
  ssize_t n;
  if (p->fd < 0 || p->revents == 0) {
    return 1;
  }
  n = read(p->fd, chunk, sizeof chunk);
  if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
    return 1;
  }
  if (n <= 0) {
    close(p->fd);
    p->fd = -1;
    return n == 0;
  }
  return buf_add(b, chunk, (size_t)n);
}

/* drain_fd collects all bytes from fd into b with poll and closes fd. */
static int drain_fd(int fd, Buf *b) {
  struct pollfd p;
  int ok = fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
  p.fd = fd;
  p.events = POLLIN;
  p.revents = 0;
  while (ok && p.fd >= 0) {
    int n = poll(&p, 1, POLL_WAIT_MS);
    int again = n < 0 && errno == EINTR;
    ok = (n > 0 || again) && (n <= 0 || drain_step(&p, b));
  }
  if (p.fd >= 0) {
    close(p.fd);
  }
  return ok;
}

/* child_exec connects stdin to pin[0] (EOF) and stdout/stderr to pout[1],
 * removes GAVEL_* server env vars, and runs argv[0]. It does not return. */
static void child_exec(char **argv, int *pin, int *pout) {
  int ok = dup2(pin[0], 0) == 0 && dup2(pout[1], 1) == 1 && dup2(pout[1], 2) == 2;
  close(pin[0]);
  close(pin[1]);
  close(pout[0]);
  close(pout[1]);
  signal(SIGPIPE, SIG_DFL);
  unsetenv("GAVEL_PAY_TO");
  unsetenv("GAVEL_FACILITATOR_URL");
  unsetenv("GAVEL_NETWORK");
  unsetenv("GAVEL_X402_PAYMENT");
  if (ok) {
    execv(argv[0], argv);
  }
  _exit(127);
}

/* run_langc runs argv via pipe, fork and execv, collects combined stdout and
 * stderr into out, and returns the child exit status or -1 on error. */
static int run_langc(char **argv, Lines *out) {
  int pin[2];
  int pout[2];
  Buf raw = {0};
  pid_t pid;
  pid_t r;
  int status = 0;
  int ok;
  if (pipe(pin) != 0) {
    return -1;
  }
  if (pipe(pout) != 0) {
    close(pin[0]);
    close(pin[1]);
    return -1;
  }
  fflush(NULL);
  pid = fork();
  if (pid < 0) {
    close(pin[0]);
    close(pin[1]);
    close(pout[0]);
    close(pout[1]);
    return -1;
  }
  if (pid == 0) {
    child_exec(argv, pin, pout);
  }
  close(pin[0]);
  close(pin[1]);
  close(pout[1]);
  ok = drain_fd(pout[0], &raw);
  if (!ok) {
    kill(pid, SIGKILL);
  }
  do {
    r = waitpid(pid, &status, 0);
  } while (r < 0 && errno == EINTR);
  ok = ok && r == pid && buf_to_lines(&raw, out);
  free(raw.data);
  return ok && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* run_cmd_text copies the cmd_len bytes of cmd, splits argv, and runs it. */
static int run_cmd_text(const char *cmd, size_t cmd_len, Lines *out) {
  char buf[MAX_CMD_BYTES];
  char *argv[MAX_ARGS + 1];
  if (cmd_len >= sizeof buf) {
    return -1;
  }
  memcpy(buf, cmd, cmd_len);
  buf[cmd_len] = '\0';
  if (!split_argv(buf, argv)) {
    return -1;
  }
  return run_langc(argv, out);
}

/* same_lines returns 1 when got matches skill->lines[from..to-1].
 * For 0-byte output, got->count == 0 matches an empty fence (from == to). */
static int same_lines(const Lines *got, const Lines *skill, size_t from, size_t to) {
  size_t i;
  int same = got->count == to - from;
  for (i = 0; same && i < got->count; i++) {
    same = strcmp(got->lines[i], skill->lines[from + i]) == 0;
  }
  return same;
}

/* exit_sentence_ok returns 1 when text_code is `N.` with N == code. */
static int exit_sentence_ok(const char *text_code, int code) {
  char *end = NULL;
  long want = strtol(text_code, &end, 10);
  return end != text_code && strcmp(end, ".") == 0 && code == want;
}

/* check_row checks one command row at line row of example n (ending before
 * line to). It sets *match to 1 when output and exit code both match and
 * returns the number of FAIL lines printed. */
static int check_row(const Lines *skill, size_t row, size_t to, size_t n, int *match) {
  const char *line = skill->lines[row];
  size_t len = strlen(line);
  size_t suffix = strlen(COMMAND_SUFFIX);
  int shaped = len > strlen(COMMAND_PREFIX) + suffix && strcmp(line + len - suffix, COMMAND_SUFFIX) == 0;
  size_t cmd_len = shaped ? len - suffix - 1 : 0;
  size_t text = find_line(skill, row + 1, to, TEXT_FENCE);
  size_t text_to = find_line(skill, text + 1, to, END_FENCE);
  size_t exit_at = find_line(skill, text_to + 1, to, EXIT_PREFIX);
  Lines out = {0};
  int code;
  int fails = 0;
  const char *text_code;
  *match = 0;
  if (!shaped || strspn(line + 1, COMMAND_CHARS) != cmd_len || exit_at >= to) {
    printf("FAIL: skill: G%zu: the row at line %zu has no command, text block or exit sentence\n", n, row + 1);
    return 1;
  }
  code = run_cmd_text(line + 1, cmd_len, &out);
  if (!same_lines(&out, skill, text + 1, text_to)) {
    printf("FAIL: skill: G%zu: the output of `%.*s` is not the text block\n", n, (int)cmd_len, line + 1);
    fails += 1;
  }
  text_code = skill->lines[exit_at] + strlen(EXIT_PREFIX);
  if (!exit_sentence_ok(text_code, code)) {
    printf("FAIL: skill: G%zu: `%.*s` exits %d, the sentence gives '%s'\n", n, (int)cmd_len, line + 1, code, text_code);
    fails += 1;
  }
  *match = fails == 0;
  free_lines(&out);
  return fails;
}

/* check_example checks example n whose heading is at line at (ending before
 * line to). It sets *quoted, adds row counts, and returns the FAIL count. */
static int check_example(const Lines *skill, size_t at, size_t to, size_t n, int *quoted, size_t *rows, size_t *matches) {
  size_t file_at = find_line(skill, at + 1, to, FILE_PREFIX);
  size_t fence = find_line(skill, file_at + 1, to, PROGRAM_FENCE);
  size_t fence_to = find_line(skill, fence + 1, to, END_FENCE);
  const char *path;
  size_t row;
  int fails = 0;
  *quoted = 0;
  if (fence_to >= to || !is_heading(skill->lines[at], n)) {
    printf("FAIL: skill: example %zu (%s) has no heading G%zu, File line or program block\n", n, skill->lines[at], n);
    return 1;
  }
  path = skill->lines[file_at] + strlen(FILE_PREFIX);
  *quoted = strcmp(skill->lines[fence], PROGRAM_FENCE) == 0 && same_as_block(path, skill, fence + 1, fence_to);
  if (!*quoted) {
    printf("FAIL: skill: G%zu: the program block is not %s\n", n, path);
    fails += 1;
  }
  row = find_line(skill, fence_to + 1, to, COMMAND_PREFIX);
  while (row < to) {
    size_t next = find_line(skill, row + 1, to, COMMAND_PREFIX);
    int match = 0;
    fails += check_row(skill, row, next, n, &match);
    *rows += 1;
    *matches += (size_t)match;
    row = next;
  }
  return fails;
}

/* parse_count parses a non-negative base-10 integer into *out. */
static int parse_count(const char *s, unsigned long *out) {
  char *end = NULL;
  if (s[0] < '0' || s[0] > '9') {
    return 0;
  }
  *out = strtoul(s, &end, 10);
  return end != s && *end == '\0';
}

int main(int argc, char **argv) {
  const char *skill_path = argc == 3 ? argv[1] : DEFAULT_PATH;
  unsigned long want = EXAMPLE_COUNT;
  Lines skill = {0};
  size_t at;
  size_t examples = 0;
  size_t quotes = 0;
  size_t rows = 0;
  size_t matches = 0;
  int fails = 0;
  signal(SIGPIPE, SIG_IGN);
  if (argc != 1 && (argc != 3 || !parse_count(argv[2], &want))) {
    printf("FAIL: skill: usage: build/skilltool [PATH N]\n");
    return 2;
  }
  if (!read_lines_file(skill_path, &skill)) {
    printf("FAIL: skill: cannot read %s\n", skill_path);
    return 1;
  }
  at = find_line(&skill, 0, skill.count, HEADING);
  while (at < skill.count) {
    size_t to = section_end(&skill, at + 1);
    int quoted = 0;
    examples += 1;
    fails += check_example(&skill, at, to, examples, &quoted, &rows, &matches);
    quotes += (size_t)quoted;
    at = find_line(&skill, to, skill.count, HEADING);
  }
  if (examples != want) {
    printf("FAIL: skill: %s has %zu examples, not %lu\n", skill_path, examples, want);
    fails += 1;
  }
  printf("skill quotes: %zu of %lu\n", quotes, want);
  printf("skill outputs: %zu of %zu\n", matches, rows);
  free_lines(&skill);
  return fails == 0 ? 0 : 1;
}
