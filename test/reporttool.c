/* Checks that langc report observes a buffered write error (a port of
 * ratify-lang 08cfe5d test/reporttool.c, S11 u3), and tests check --json. */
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

/* Runs ARGS with OUT as stdout and requires a normal exit with WANT. */
static int run_args(char *compiler, char **args, int out, int want) {
  posix_spawn_file_actions_t actions;
  pid_t pid, waited;
  int status, ok;
  if (posix_spawn_file_actions_init(&actions) != 0)
    return 0;
  ok = posix_spawn_file_actions_adddup2(&actions, out, STDOUT_FILENO) == 0 &&
       posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0) == 0 &&
       posix_spawn(&pid, compiler, &actions, NULL, args, environ) == 0;
  posix_spawn_file_actions_destroy(&actions);
  if (!ok)
    return 0;
  do {
    waited = waitpid(pid, &status, 0);
  } while (waited < 0 && errno == EINTR);
  return waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == want;
}

static int run_file(char *compiler, char **args, int mode, int want) {
  int out = open("/dev/null", mode);
  int ok;
  if (out < 0)
    return 0;
  ok = run_args(compiler, args, out, want);
  close(out);
  return ok;
}

static int run_closed_pipe(char *compiler, char **args, int want) {
  int ends[2];
  int ok;
  if (signal(SIGPIPE, SIG_DFL) == SIG_ERR || pipe(ends) != 0)
    return 0;
  close(ends[0]);
  ok = run_args(compiler, args, ends[1], want);
  close(ends[1]);
  return ok;
}

/* Runs the 3 checks of ARGS (with LABEL in messages and FAIL_EXIT on write
 * errors) and writes its count line. Returns 1, or 0 after a FAIL line. */
static int check(char *compiler, char **args, const char *label, int fail_exit) {
  if (!run_file(compiler, args, O_WRONLY, 0) ||
      !run_file(compiler, args, O_RDONLY, fail_exit) ||
      !run_closed_pipe(compiler, args, fail_exit)) {
    fprintf(stderr, "FAIL %s write error: wrong exit status\n", label);
    return 0;
  }
  printf("%s write errors: 3 checked\n", label);
  return 1;
}

static int check_dash_path(char *compiler) {
  const char source[] = "def dashPath : Size := sz0\n";
  char path[] = "-gavel-check.XXXXXX";
  char *text_args[] = {compiler, "check", path, NULL};
  char *prefix_args[] = {compiler, "check", "--json", path, NULL};
  char *suffix_args[] = {compiler, "check", path, "--json", NULL};
  int fd = mkstemp(path);
  int ok = 0;
  if (fd >= 0) {
    ssize_t written = write(fd, source, sizeof source - 1);
    ok = close(fd) == 0 && written == (ssize_t)(sizeof source - 1) &&
         run_file(compiler, text_args, O_WRONLY, 0) &&
         run_file(compiler, prefix_args, O_WRONLY, 2) &&
         run_file(compiler, suffix_args, O_WRONLY, 2);
    if (unlink(path) != 0) ok = 0;
  }
  if (!ok) fputs("FAIL check path starting with a dash\n", stderr);
  return ok;
}

int main(int argc, char **argv) {
  if (argc == 4 && strcmp(argv[1], "--check-json") == 0) {
    char *args[] = {argv[2], "check", "--json", argv[3], NULL};
    return check_dash_path(argv[2]) && check(argv[2], args, "check json", 2) ? 0 : 1;
  }
  if (argc != 3) {
    fputs("usage: reporttool [--check-json] LANGC PROG\n", stderr);
    return 2;
  }
  {
    char *args[] = {argv[1], "report", argv[2], NULL};
    return check(argv[1], args, "report", 1) ? 0 : 1;
  }
}
