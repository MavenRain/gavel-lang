/* Checks the langc mcp rows of test/mcp and the langc mcp write errors
 * (S17 u3). The spawn shape is that of test/reporttool.c. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define ROW_LANGC "build/langc"
#define PING_LINE "{\"id\":1,\"jsonrpc\":\"2.0\",\"method\":\"ping\"}\n"

typedef struct {
  char *bytes;
  size_t len;
} Text;

/* Runs ARGS with IN, OUT and ERR as the 3 standard streams. Returns the
 * exit status, or -1 when the spawn failed or the exit was not normal. */
static int run_args(char **args, int in, int out, int err) {
  posix_spawn_file_actions_t actions;
  pid_t pid, waited;
  int status, ok;
  if (posix_spawn_file_actions_init(&actions) != 0)
    return -1;
  ok = posix_spawn_file_actions_adddup2(&actions, in, STDIN_FILENO) == 0 &&
       posix_spawn_file_actions_adddup2(&actions, out, STDOUT_FILENO) == 0 &&
       posix_spawn_file_actions_adddup2(&actions, err, STDERR_FILENO) == 0 &&
       posix_spawn(&pid, args[0], &actions, NULL, args, environ) == 0;
  posix_spawn_file_actions_destroy(&actions);
  if (!ok)
    return -1;
  do {
    waited = waitpid(pid, &status, 0);
  } while (waited < 0 && errno == EINTR);
  return waited == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Reads all of F from its start. The bytes are NULL after a failure. */
static Text read_all(FILE *f) {
  Text text = {NULL, 0};
  long size;
  if (f == NULL || fseek(f, 0, SEEK_END) != 0)
    return text;
  size = ftell(f);
  if (size < 0 || fseek(f, 0, SEEK_SET) != 0)
    return text;
  text.bytes = malloc((size_t)size + 1);
  if (text.bytes == NULL)
    return text;
  text.len = fread(text.bytes, 1, (size_t)size, f);
  if (text.len != (size_t)size) {
    free(text.bytes);
    text.bytes = NULL;
  }
  return text;
}

/* Returns the NAME.out path of the row NAME.in (malloc), or NULL. */
static char *out_path(const char *row) {
  size_t n = strlen(row);
  char *path;
  if (n < 4 || strcmp(row + n - 3, ".in") != 0)
    return NULL;
  path = malloc(n + 2);
  if (path == NULL)
    return NULL;
  memcpy(path, row, n - 2);
  memcpy(path + n - 2, "out", 4);
  return path;
}

/* A row is a kit row when its base name starts with kit-. */
static int is_kit(const char *row) {
  const char *slash = strrchr(row, '/');
  const char *base = slash != NULL ? slash + 1 : row;
  return strncmp(base, "kit-", 4) == 0;
}

/* Returns the fault of one served row, or NULL when the row passes. */
static const char *served_fault(int status, Text want, Text got, Text noise) {
  if (want.bytes == NULL || got.bytes == NULL || noise.bytes == NULL)
    return "cannot read the row streams";
  if (status != 0)
    return "the exit status is not 0";
  if (got.len != want.len || memcmp(got.bytes, want.bytes, got.len) != 0)
    return "stdout is not equal to the .out file";
  if (noise.len != 0)
    return "stderr is not empty";
  return NULL;
}

/* Serves ROW with langc mcp and returns its fault, or NULL. */
static const char *row_fault(const char *row, FILE *want_file, FILE *out, FILE *err, int in) {
  char *guest_args[] = {ROW_LANGC, "mcp", NULL};
  char *kit_args[] = {ROW_LANGC, "--kit", "mcp", NULL};
  Text want, got, noise;
  const char *fault;
  int status;
  if (want_file == NULL)
    return "no .out file";
  if (out == NULL || err == NULL || in < 0)
    return "cannot open the row streams";
  status = run_args(is_kit(row) ? kit_args : guest_args, in, fileno(out), fileno(err));
  want = read_all(want_file);
  got = read_all(out);
  noise = read_all(err);
  fault = served_fault(status, want, got, noise);
  free(want.bytes);
  free(got.bytes);
  free(noise.bytes);
  return fault;
}

static void close_file(FILE *f) {
  if (f != NULL)
    fclose(f);
}

/* Checks one row. Returns 1, or 0 after a FAIL line. */
static int check_row(const char *row) {
  char *want_path = out_path(row);
  FILE *want_file = want_path != NULL ? fopen(want_path, "rb") : NULL;
  FILE *out = tmpfile();
  FILE *err = tmpfile();
  int in = open(row, O_RDONLY);
  const char *fault = row_fault(row, want_file, out, err, in);
  if (in >= 0)
    close(in);
  close_file(err);
  close_file(out);
  close_file(want_file);
  free(want_path);
  if (fault != NULL)
    fprintf(stderr, "FAIL mcp row %s: %s\n", row, fault);
  return fault == NULL;
}

/* Runs COMPILER mcp with one ping line on stdin and OUT as stdout, and
 * requires a normal exit with WANT. */
static int run_ping(char *compiler, int out, int want) {
  char *args[] = {compiler, "mcp", NULL};
  FILE *in = tmpfile();
  int null = open("/dev/null", O_WRONLY);
  int ok = in != NULL && null >= 0 && fputs(PING_LINE, in) != EOF && fflush(in) == 0 &&
           lseek(fileno(in), 0, SEEK_SET) == 0 &&
           run_args(args, fileno(in), out, null) == want;
  if (null >= 0)
    close(null);
  close_file(in);
  return ok;
}

static int run_file(char *compiler, int mode, int want) {
  int out = open("/dev/null", mode);
  int ok = out >= 0 && run_ping(compiler, out, want);
  if (out >= 0)
    close(out);
  return ok;
}

static int run_closed_pipe(char *compiler, int want) {
  int ends[2];
  int ok;
  if (pipe(ends) != 0)
    return 0;
  close(ends[0]);
  ok = run_ping(compiler, ends[1], want);
  close(ends[1]);
  return ok;
}

static int check_authoring_closed_pipe(char *compiler) {
  char *args[][4] = {
    {compiler, "explain", "USAGE", NULL},
    {compiler, "list-base", NULL, NULL},
    {compiler, "show-law", NULL, NULL}
  };
  int ends[2];
  int null;
  int ok = 1;
  size_t i;
  if (pipe(ends) != 0)
    return 0;
  close(ends[0]);
  null = open("/dev/null", O_RDWR);
  if (null < 0) {
    close(ends[1]);
    return 0;
  }
  for (i = 0; i < sizeof args / sizeof args[0]; i++) {
    if (run_args(args[i], null, ends[1], null) != 2) {
      fprintf(stderr, "FAIL %s did not exit 2 with a closed stdout pipe\n", args[i][1]);
      ok = 0;
    }
  }
  close(null);
  close(ends[1]);
  return ok;
}

/* Writes the MCP count after checking both MCP and standalone commands. */
static int check_write_errors(char *compiler) {
  if (signal(SIGPIPE, SIG_DFL) == SIG_ERR ||
      !run_file(compiler, O_WRONLY, 0) ||
      !run_file(compiler, O_RDONLY, 2) ||
      !run_closed_pipe(compiler, 2)) {
    fputs("FAIL mcp write error: wrong exit status\n", stderr);
    return 0;
  }
  if (!check_authoring_closed_pipe(compiler))
    return 0;
  puts("mcp write errors: 3 checked");
  return 1;
}

int main(int argc, char **argv) {
  int i, bad = 0;
  if (argc == 3 && strcmp(argv[1], "--write-errors") == 0)
    return check_write_errors(argv[2]) ? 0 : 1;
  if (argc < 2 || argv[1][0] == '-') {
    fputs("FAIL mcp rows: no rows\n"
          "usage: mcptool ROW.in... | mcptool --write-errors LANGC\n", stderr);
    return 2;
  }
  for (i = 1; i < argc; i++)
    bad += !check_row(argv[i]);
  if (bad != 0)
    return 1;
  printf("mcp rows: %d checked\n", argc - 1);
  return 0;
}
