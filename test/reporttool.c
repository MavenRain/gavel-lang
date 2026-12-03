/* Checks that langc report observes a buffered write error (a port of
 * ratify-lang 08cfe5d test/reporttool.c, S11 u3). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

/* Runs COMMAND with OUT as stdout and requires a normal exit with WANT. */
static int run(char *compiler, char *command, char *program, int out, int want) {
  char *args[] = {compiler, command, program, NULL};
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

static int run_file(char *compiler, char *command, char *program, int mode, int want) {
  int out = open("/dev/null", mode);
  int ok;
  if (out < 0)
    return 0;
  ok = run(compiler, command, program, out, want);
  close(out);
  return ok;
}

static int run_closed_pipe(char *compiler, char *command, char *program) {
  int ends[2];
  int ok;
  if (signal(SIGPIPE, SIG_DFL) == SIG_ERR || pipe(ends) != 0)
    return 0;
  close(ends[0]);
  ok = run(compiler, command, program, ends[1], 1);
  close(ends[1]);
  return ok;
}

/* Runs the 3 checks of COMMAND and writes its count line. Returns 1, or 0
 * after a FAIL line. */
static int check(char *compiler, char *command, char *program) {
  if (!run_file(compiler, command, program, O_WRONLY, 0) ||
      !run_file(compiler, command, program, O_RDONLY, 1) ||
      !run_closed_pipe(compiler, command, program)) {
    fprintf(stderr, "FAIL %s write error: wrong exit status\n", command);
    return 0;
  }
  printf("%s write errors: 3 checked\n", command);
  return 1;
}

int main(int argc, char **argv) {
  if (argc != 3) {
    fputs("usage: reporttool LANGC PROG\n", stderr);
    return 2;
  }
  return check(argv[1], "report", argv[2]) ? 0 : 1;
}
