#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif

/* membertool.c: S14c TCP loopback honest + OI-18 fault driver for gaveld member
 * mode (Q-S14c-8). Spawns gaveld member processes on 127.0.0.1:0 with
 * --ready-file, runs a poll() GVWK frame relay for fault injection, verifies
 * P_0 outputs against clear Bristol evaluation, and cleans up all children.
 *
 * Usage:
 *   membertool WRK_WASM [--dir REPO_DIR] [--full]
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "wrk_common.h"
#include "wrk_net.h"

enum {
  MT_MAX_ARGS = 48,
  MT_PATH_CAP = 512,
  MT_BUF_CAP = 2048
};

typedef struct {
  char sid[WRK_N_MAX + 1][33];
  char seed[WRK_N_MAX + 1][WRK_N_MAX][65];
  int has_n[WRK_N_MAX + 1];
} FixtureSeeds;

typedef struct {
  const char *repo_dir;
  const char *wasm_path;
  char gaveld_bin[MT_PATH_CAP];
  char tmp_dir[MT_PATH_CAP];
  FixtureSeeds fx;
  int full_mode;
} Runner;

typedef struct {
  pid_t pid;
  char out_path[MT_PATH_CAP];
  char err_path[MT_PATH_CAP];
  char ready_path[MT_PATH_CAP];
  char addr[128];
  int exit_code;
  int exited;
} ChildProc;

typedef enum {
  FAULT_NONE = 0,
  FAULT_BASEOT_INF = 1,
  FAULT_BASEOT_OFFCURVE = 2,
  FAULT_BASEOT_EQ_A = 3,
  FAULT_BASEOT_LOST = 4,
  FAULT_BASEOT_LATE = 5,
  FAULT_BAD_MAGIC = 6,
  FAULT_WRONG_SID = 7,
  FAULT_BAD_HELLO = 8,
  FAULT_PREMATURE_CHI = 9,
  FAULT_PREMATURE_LA_OPEN = 10,
  FAULT_PREMATURE_COIN_OPEN = 11,
  FAULT_BAD_KOS_THAT = 12,
  FAULT_BAD_LA_PHI = 13,
  FAULT_BAD_OUT_MAC = 14
} FaultKind;

static uint64_t mt_now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0u;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void mt_sleep_ms(uint32_t ms) {
  struct timespec ts;
  ts.tv_sec = (time_t)(ms / 1000u);
  ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
  (void)nanosleep(&ts, NULL);
}

static int join_path(char *dst, size_t cap, const char *a, const char *b) {
  int n = snprintf(dst, cap, "%s/%s", a, b);
  return n > 0 && (size_t)n < cap;
}

static int read_small_text(const char *path, char *buf, size_t cap) {
  FILE *f = fopen(path, "rb");
  size_t n;
  if (f == NULL)
    return 0;
  n = fread(buf, 1u, cap - 1u, f);
  fclose(f);
  buf[n] = '\0';
  return 1;
}

/* ---- Clear Bristol Fashion evaluator (test-only) ---- */

static uint8_t eval_bf_op(BfOp op, uint8_t a, uint8_t b) {
  switch (op) {
    case BF_AND: return (uint8_t)(a & b);
    case BF_XOR: return (uint8_t)(a ^ b);
    case BF_INV: return (uint8_t)(a ^ 1u);
  }
  return 0u;
}

static int eval_bf_clear(const BfCircuit *c, const char *in_bits, char *out_str) {
  uint8_t *w = calloc(c->num_wires, 1u);
  uint32_t i;
  if (w == NULL)
    return 0;
  for (i = 0; i < c->num_in; i++)
    w[i] = in_bits[i] == '1' ? 1u : 0u;
  for (i = 0; i < c->num_gates; i++) {
    BfGate g = c->gates[i];
    w[g.out] = eval_bf_op(g.op, w[g.a], g.op == BF_INV ? 0u : w[g.b]);
  }
  for (i = 0; i < c->num_out; i++)
    out_str[i] = w[c->num_wires - c->num_out + i] != 0u ? '1' : '0';
  out_str[c->num_out] = '\0';
  free(w);
  return 1;
}

static void make_test_input(uint32_t num_in, uint32_t seed_tag, char *all_in) {
  uint32_t w;
  uint32_t st = 0x9e3779b9u ^ (seed_tag * 0x85ebca6bu);
  for (w = 0; w < num_in; w++) {
    st ^= st << 13u;
    st ^= st >> 17u;
    st ^= st << 5u;
    all_in[w] = (st & 1u) != 0u ? '1' : '0';
  }
  all_in[num_in] = '\0';
}

static void slice_own_input(const char *all_in, uint32_t num_in, uint32_t n, uint32_t me,
                            char *own_out) {
  uint32_t w;
  uint32_t pos = 0u;
  for (w = me; w < num_in; w += n)
    own_out[pos++] = all_in[w];
  own_out[pos] = '\0';
}

/* ---- Load test/gaveld-member/seeds.txt ---- */

static int store_seed_sid(unsigned nval, const char *sid, FixtureSeeds *fx) {
  if (nval < 2u || nval > WRK_N_MAX || strlen(sid) != 32u)
    return 0;
  memcpy(fx->sid[nval], sid, 33u);
  fx->has_n[nval] = 1;
  return 1;
}

static int store_party_seed(unsigned nval, unsigned pval, const char *pseed, FixtureSeeds *fx) {
  if (nval < 2u || nval > WRK_N_MAX || pval >= nval || strlen(pseed) != 64u)
    return 0;
  memcpy(fx->seed[nval][pval], pseed, 65u);
  return 1;
}

static int parse_seeds_line(const char *line, FixtureSeeds *fx) {
  unsigned nval = 0u;
  unsigned pval = 0u;
  char sid[40];
  char master[80];
  char pseed[80];
  if (line[0] == '#' || line[0] == '\n' || line[0] == '\0')
    return 1;
  if (sscanf(line, "n=%u sid=%32s master=%64s", &nval, sid, master) == 3)
    return store_seed_sid(nval, sid, fx);
  if (sscanf(line, "n%u p%u %64s", &nval, &pval, pseed) == 3)
    return store_party_seed(nval, pval, pseed, fx);
  return 0;
}

static int load_fixture_seeds(const char *repo_dir, FixtureSeeds *fx) {
  char path[MT_PATH_CAP];
  FILE *f;
  char line[256];
  memset(fx, 0, sizeof *fx);
  if (!join_path(path, sizeof path, repo_dir, "test/gaveld-member/seeds.txt"))
    return 0;
  f = fopen(path, "r");
  if (f == NULL)
    return 0;
  while (fgets(line, (int)sizeof line, f) != NULL) {
    if (!parse_seeds_line(line, fx)) {
      fclose(f);
      return 0;
    }
  }
  fclose(f);
  return fx->has_n[2] && fx->has_n[3] && fx->has_n[4];
}

/* ---- Process spawn, wait, and guaranteed kill ---- */

static void close_if_valid(int fd) {
  if (fd >= 0)
    close(fd);
}

static int spawn_child(ChildProc *cp, const char *bin, char *const argv[]) {
  int fd_out = open(cp->out_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  int fd_err = open(cp->err_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  pid_t pid;
  cp->pid = -1;
  cp->exited = 0;
  cp->exit_code = -1;
  if (fd_out < 0 || fd_err < 0) {
    close_if_valid(fd_out);
    close_if_valid(fd_err);
    return 0;
  }
  pid = fork();
  if (pid < 0) {
    close(fd_out);
    close(fd_err);
    return 0;
  }
  if (pid == 0) {
    (void)dup2(fd_out, STDOUT_FILENO);
    (void)dup2(fd_err, STDERR_FILENO);
    close(fd_out);
    close(fd_err);
    execv(bin, argv);
    _exit(127);
  }
  close(fd_out);
  close(fd_err);
  cp->pid = pid;
  return 1;
}

static void kill_and_reap(ChildProc *cp) {
  int st = 0;
  if (cp->pid <= 0 || cp->exited)
    return;
  (void)kill(cp->pid, SIGKILL);
  while (waitpid(cp->pid, &st, 0) < 0 && errno == EINTR) {}
  cp->exited = 1;
  cp->exit_code = -1;
}

static void kill_all_children(ChildProc *cps, uint32_t count) {
  uint32_t i;
  for (i = 0; i < count; i++)
    kill_and_reap(&cps[i]);
}

static int poll_child_exit(ChildProc *cp) {
  int st = 0;
  pid_t w;
  if (cp->pid <= 0 || cp->exited)
    return 1;
  w = waitpid(cp->pid, &st, WNOHANG);
  if (w <= 0)
    return 0;
  cp->exited = 1;
  cp->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
  return 1;
}

static int try_read_ready_addr(ChildProc *cp) {
  char buf[128];
  size_t len;
  if (!read_small_text(cp->ready_path, buf, sizeof buf))
    return 0;
  len = strlen(buf);
  while (len > 0u && (buf[len - 1u] == '\n' || buf[len - 1u] == '\r'))
    buf[--len] = '\0';
  if (len == 0u || len >= sizeof cp->addr)
    return 0;
  memcpy(cp->addr, buf, len + 1u);
  return 1;
}

static int wait_ready_file(ChildProc *cp, uint32_t timeout_ms) {
  uint64_t dl = mt_now_ms() + timeout_ms;
  while (mt_now_ms() < dl) {
    if (try_read_ready_addr(cp))
      return 1;
    if (poll_child_exit(cp))
      return 0;
    mt_sleep_ms(10u);
  }
  return 0;
}

static int wait_all_children(ChildProc *cps, uint32_t count, uint32_t timeout_ms) {
  uint64_t dl = mt_now_ms() + timeout_ms;
  while (mt_now_ms() < dl) {
    uint32_t done = 0u;
    uint32_t i;
    for (i = 0; i < count; i++)
      done += poll_child_exit(&cps[i]) ? 1u : 0u;
    if (done == count)
      return 1;
    mt_sleep_ms(10u);
  }
  return 0;
}

static void init_child_paths(ChildProc *cp, const char *tmp_dir, uint32_t run_id, uint32_t me) {
  memset(cp, 0, sizeof *cp);
  cp->pid = -1;
  snprintf(cp->out_path, sizeof cp->out_path, "%s/r%u-p%u.out", tmp_dir, (unsigned)run_id, (unsigned)me);
  snprintf(cp->err_path, sizeof cp->err_path, "%s/r%u-p%u.err", tmp_dir, (unsigned)run_id, (unsigned)me);
  snprintf(cp->ready_path, sizeof cp->ready_path, "%s/r%u-p%u.ready", tmp_dir, (unsigned)run_id, (unsigned)me);
  (void)unlink(cp->out_path);
  (void)unlink(cp->err_path);
  (void)unlink(cp->ready_path);
}

static void clean_child_files(const ChildProc *cp) {
  (void)unlink(cp->out_path);
  (void)unlink(cp->err_path);
  (void)unlink(cp->ready_path);
}

/* ---- Build peers CSV string ---- */

static void build_peers_csv(const ChildProc *cps, uint32_t n, uint32_t me, char *dst, size_t cap) {
  size_t pos = 0u;
  uint32_t j;
  dst[0] = '\0';
  for (j = 0; j < n; j++) {
    const char *item = j < me ? cps[j].addr : "-";
    int wr = snprintf(dst + pos, cap - pos, "%s%s", j > 0u ? "," : "", item);
    if (wr > 0 && pos + (size_t)wr < cap)
      pos += (size_t)wr;
  }
}

/* ---- Honest multi-member loopback run ---- */

static int run_honest_case(Runner *rn, uint32_t run_id, const char *circ_rel, uint32_t n,
                           uint32_t bucket_b, int use_fixture, uint32_t round_timeout_ms,
                           uint32_t wall_timeout_ms, const char *label) {
  char circ_path[MT_PATH_CAP];
  BfCircuit circ;
  char *all_in = NULL;
  char *want_out = NULL;
  char *own_in = NULL;
  ChildProc cps[WRK_N_MAX];
  uint32_t started = 0u;
  uint32_t i;
  int ok = 1;
  const char *sid_hex = use_fixture ? rn->fx.sid[n] : "676176656c2d733134632d66756c6c31";
  memset(&circ, 0, sizeof circ);
  memset(cps, 0, sizeof cps);
  if (!join_path(circ_path, sizeof circ_path, rn->repo_dir, circ_rel) || !bf_load(circ_path, &circ)) {
    fprintf(stderr, "membertool: cannot load %s\n", circ_rel);
    return 0;
  }
  all_in = calloc((size_t)circ.num_in + 1u, 1u);
  want_out = calloc((size_t)circ.num_out + 1u, 1u);
  own_in = calloc((size_t)circ.num_in + 1u, 1u);
  if (all_in == NULL || want_out == NULL || own_in == NULL) {
    free(all_in);
    free(want_out);
    free(own_in);
    bf_free(&circ);
    return 0;
  }
  make_test_input(circ.num_in, run_id, all_in);
  ok = eval_bf_clear(&circ, all_in, want_out);
  for (i = 0; ok && i < n; i++) {
    char *argv[MT_MAX_ARGS];
    char me_str[16];
    char n_str[16];
    char b_str[16];
    char to_str[16];
    char peers_csv[512];
    char fx_path[MT_PATH_CAP];
    char occupied_tmp[MT_PATH_CAP + sizeof ".tmp"] = "";
    int ac = 0;
    init_child_paths(&cps[i], rn->tmp_dir, run_id, i);
    slice_own_input(all_in, circ.num_in, n, i, own_in);
    build_peers_csv(cps, n, i, peers_csv, sizeof peers_csv);
    if (run_id == 1u && i == 1u) {
      /* The listener is IPv4-only, even when localhost resolves to IPv6 first. */
      const char *port = strrchr(cps[0].addr, ':');
      if (port == NULL) {
        ok = 0;
        break;
      }
      snprintf(peers_csv, sizeof peers_csv, "localhost%s,-", port);
    }
    snprintf(me_str, sizeof me_str, "%u", (unsigned)i);
    snprintf(n_str, sizeof n_str, "%u", (unsigned)n);
    snprintf(b_str, sizeof b_str, "%u", (unsigned)bucket_b);
    snprintf(to_str, sizeof to_str, "%u", (unsigned)round_timeout_ms);
    argv[ac++] = rn->gaveld_bin;
    argv[ac++] = "member";
    argv[ac++] = (char *)rn->wasm_path;
    argv[ac++] = circ_path;
    argv[ac++] = "--me"; argv[ac++] = me_str;
    argv[ac++] = "--n"; argv[ac++] = n_str;
    argv[ac++] = "--sid"; argv[ac++] = (char *)sid_hex;
    argv[ac++] = "--peers"; argv[ac++] = peers_csv;
    argv[ac++] = "--in"; argv[ac++] = own_in;
    argv[ac++] = "--bucket"; argv[ac++] = b_str;
    argv[ac++] = "--timeout"; argv[ac++] = to_str;
    if (i + 1u < n) {
      argv[ac++] = "--listen"; argv[ac++] = "127.0.0.1:0";
      argv[ac++] = "--ready-file"; argv[ac++] = cps[i].ready_path;
    }
    if (use_fixture) {
      snprintf(fx_path, sizeof fx_path, "%s/test/gaveld-member/baseot-n%u-p%u.bin",
               rn->repo_dir, (unsigned)n, (unsigned)i);
      argv[ac++] = "--seed"; argv[ac++] = rn->fx.seed[n][i];
      argv[ac++] = "--baseot-fixture"; argv[ac++] = fx_path;
    }
    argv[ac] = NULL;
    if (run_id == 2u && i == 0u) {
      /* Publishing the ready file must tolerate an occupied sibling path. */
      snprintf(occupied_tmp, sizeof occupied_tmp, "%s.tmp", cps[i].ready_path);
      if (mkdir(occupied_tmp, 0700) != 0) {
        ok = 0;
        break;
      }
    }
    ok = spawn_child(&cps[i], rn->gaveld_bin, argv);
    started += ok ? 1u : 0u;
    if (ok && i + 1u < n)
      ok = wait_ready_file(&cps[i], 10000u);
    if (occupied_tmp[0] != '\0') {
      if (rmdir(occupied_tmp) != 0)
        ok = 0;
      if (!ok)
        fprintf(stderr, "membertool: FAIL %s ready-file publication\n", label);
    }
  }
  if (ok)
    ok = wait_all_children(cps, started, wall_timeout_ms);
  kill_all_children(cps, started);
  for (i = 0; ok && i < n; i++) {
    char out_buf[MT_BUF_CAP];
    char err_buf[MT_BUF_CAP];
    char want_line[MT_BUF_CAP];
    if (!read_small_text(cps[i].out_path, out_buf, sizeof out_buf) ||
        !read_small_text(cps[i].err_path, err_buf, sizeof err_buf)) {
      ok = 0;
      break;
    }
    if (i == 0u)
      snprintf(want_line, sizeof want_line, "ok %s\n", want_out);
    if (i > 0u)
      snprintf(want_line, sizeof want_line, "ok\n");
    if (cps[i].exit_code != 0 || strcmp(out_buf, want_line) != 0 || err_buf[0] != '\0') {
      fprintf(stderr, "membertool: FAIL %s p%u rc=%d out=[%s] want=[%s] err=[%s]\n",
              label, (unsigned)i, cps[i].exit_code, out_buf, want_line, err_buf);
      ok = 0;
    }
  }
  for (i = 0; i < started; i++)
    clean_child_files(&cps[i]);
  free(all_in);
  free(want_out);
  free(own_in);
  bf_free(&circ);
  return ok;
}

/* ---- Poll-based 2-party GVWK frame relay for OI-18 fault rows ---- */

static int mt_set_nonblock(int fd) {
  int fl = fcntl(fd, F_GETFL, 0);
  if (fl < 0)
    return 0;
  return fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0;
}

static int relay_bind_listen(int *listen_fd, char *addr_out, size_t cap) {
  struct sockaddr_in sa;
  socklen_t slen = (socklen_t)sizeof sa;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  if (fd < 0)
    return 0;
  (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, (socklen_t)sizeof one);
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  sa.sin_port = 0;
  if (bind(fd, (struct sockaddr *)&sa, slen) != 0 || listen(fd, 4) != 0 ||
      getsockname(fd, (struct sockaddr *)&sa, &slen) != 0) {
    close(fd);
    return 0;
  }
  snprintf(addr_out, cap, "127.0.0.1:%u", (unsigned)ntohs(sa.sin_port));
  *listen_fd = fd;
  return 1;
}

static int relay_connect_addr(const char *host_port) {
  char host[128];
  char port[16];
  const char *colon = strrchr(host_port, ':');
  struct addrinfo hints;
  struct addrinfo *res = NULL;
  int fd = -1;
  size_t hlen;
  if (colon == NULL)
    return -1;
  hlen = (size_t)(colon - host_port);
  if (hlen == 0u || hlen >= sizeof host)
    return -1;
  memcpy(host, host_port, hlen);
  host[hlen] = '\0';
  snprintf(port, sizeof port, "%s", colon + 1);
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, port, &hints, &res) != 0 || res == NULL)
    return -1;
  fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  return fd;
}

typedef struct {
  unsigned char *buf;
  size_t cap;
  size_t len;
  size_t want;
  size_t tx_off;
  int sending;
  int hdr_seen;
} RelayDir;

typedef struct {
  FaultKind kind;
  int triggered;
  int drop_now;
  uint64_t hold_until_ms;
  int have_p0_apub;
  unsigned char p0_apub[128];
} FaultState;

static int relay_ensure(RelayDir *d, size_t need) {
  unsigned char *nb;
  if (d->cap >= need)
    return 1;
  nb = realloc(d->buf, need);
  if (nb == NULL)
    return 0;
  d->buf = nb;
  d->cap = need;
  return 1;
}

static void apply_p0_capture(const unsigned char *frame, FaultState *fs) {
  uint16_t mtype = wrk_get_le16(frame + 6);
  uint32_t wc = wrk_get_le32(frame + 36);
  if (mtype == (uint16_t)WRK_MSG_BASE_OT_PUB && wc == 16u) {
    memcpy(fs->p0_apub, frame + WRK_FRAME_HDR_BYTES, 128u);
    fs->have_p0_apub = 1;
  }
}

static void flip_payload_word_bit0(unsigned char *frame, uint32_t word_idx) {
  frame[WRK_FRAME_HDR_BYTES + (size_t)word_idx * 8u] ^= 1u;
}

static void rewrite_hdr_trunc(RelayDir *d, uint16_t new_type, uint32_t new_seq, uint32_t new_wc) {
  wrk_put_le16(d->buf + 6, new_type);
  wrk_put_le32(d->buf + 32, new_seq);
  wrk_put_le32(d->buf + 36, new_wc);
  d->len = WRK_FRAME_HDR_BYTES + (size_t)new_wc * 8u;
}

static void mutate_p1_to_p0_baseot(RelayDir *d, uint16_t mtype, uint32_t seq, FaultState *fs) {
  if (mtype != (uint16_t)WRK_MSG_BASE_OT_B || seq != 0u)
    return;
  if (fs->kind == FAULT_BASEOT_INF) {
    memset(d->buf + WRK_FRAME_HDR_BYTES, 0, 128u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BASEOT_OFFCURVE) {
    flip_payload_word_bit0(d->buf, 0u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BASEOT_EQ_A && fs->have_p0_apub) {
    memcpy(d->buf + WRK_FRAME_HDR_BYTES, fs->p0_apub, 128u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BASEOT_LOST) {
    fs->drop_now = 1;
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BASEOT_LATE) {
    fs->hold_until_ms = mt_now_ms() + 600u;
    fs->triggered = 1;
  }
}

static void mutate_p1_to_p0_frame(RelayDir *d, FaultState *fs) {
  uint16_t mtype = wrk_get_le16(d->buf + 6);
  uint32_t seq = wrk_get_le32(d->buf + 32);
  uint32_t wc = wrk_get_le32(d->buf + 36);
  if (fs->triggered)
    return;
  mutate_p1_to_p0_baseot(d, mtype, seq, fs);
  if (fs->triggered)
    return;
  if (fs->kind == FAULT_BAD_MAGIC && mtype == (uint16_t)WRK_MSG_KOS_U && seq == 0u) {
    d->buf[0] ^= 1u;
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_WRONG_SID && mtype == (uint16_t)WRK_MSG_KOS_U && seq == 0u) {
    d->buf[8] ^= 1u;
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BAD_HELLO && mtype == (uint16_t)WRK_MSG_HELLO) {
    flip_payload_word_bit0(d->buf, 1u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_PREMATURE_CHI && mtype == (uint16_t)WRK_MSG_KOS_U && seq == 0u) {
    rewrite_hdr_trunc(d, (uint16_t)WRK_MSG_KOS_CHI_SEED, 0u, 4u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_PREMATURE_LA_OPEN && mtype == (uint16_t)WRK_MSG_LA_PHI_COMMIT && seq == 0u) {
    rewrite_hdr_trunc(d, (uint16_t)WRK_MSG_LA_PHI_OPEN, 0u, wc / 2u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_PREMATURE_COIN_OPEN && mtype == (uint16_t)WRK_MSG_COIN_COMMIT && seq == 0u) {
    rewrite_hdr_trunc(d, (uint16_t)WRK_MSG_COIN_OPEN, 0u, 4u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BAD_KOS_THAT && mtype == (uint16_t)WRK_MSG_KOS_CHECK && seq == 0u) {
    flip_payload_word_bit0(d->buf, 4u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BAD_LA_PHI && mtype == (uint16_t)WRK_MSG_LA_PHI_OPEN && seq == 0u) {
    flip_payload_word_bit0(d->buf, 0u);
    fs->triggered = 1;
    return;
  }
  if (fs->kind == FAULT_BAD_OUT_MAC && mtype == (uint16_t)WRK_MSG_OUTPUT_MASK_OPEN && seq == 0u) {
    flip_payload_word_bit0(d->buf, 1u);
    fs->triggered = 1;
  }
}

static int relay_finish_hdr(RelayDir *d) {
  uint32_t wc = wrk_get_le32(d->buf + 36);
  if (wc > WRK_FRAME_WORDS_MAX)
    return -1;
  d->hdr_seen = 1;
  d->want = WRK_FRAME_HDR_BYTES + (size_t)wc * 8u;
  return relay_ensure(d, d->want) ? 0 : -1;
}

static void relay_finish_frame(RelayDir *d, int is_p1_to_p0, FaultState *fs) {
  if (!is_p1_to_p0)
    apply_p0_capture(d->buf, fs);
  if (is_p1_to_p0)
    mutate_p1_to_p0_frame(d, fs);
  d->sending = 1;
  d->tx_off = 0u;
}

static int relay_step_rx(int src_fd, RelayDir *d, int is_p1_to_p0, FaultState *fs) {
  ssize_t got;
  if (!relay_ensure(d, d->want))
    return -1;
  got = recv(src_fd, d->buf + d->len, d->want - d->len, 0);
  if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return 0;
  if (got <= 0)
    return -1;
  d->len += (size_t)got;
  if (!d->hdr_seen && d->len == WRK_FRAME_HDR_BYTES && relay_finish_hdr(d) < 0)
    return -1;
  if (d->hdr_seen && d->len == d->want)
    relay_finish_frame(d, is_p1_to_p0, fs);
  return 0;
}

static int relay_step_tx(int dst_fd, RelayDir *d) {
  ssize_t sent = send(dst_fd, d->buf + d->tx_off, d->len - d->tx_off, 0);
  if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return 0;
  if (sent <= 0)
    return -1;
  d->tx_off += (size_t)sent;
  if (d->tx_off == d->len) {
    d->sending = 0;
    d->hdr_seen = 0;
    d->len = 0u;
    d->want = WRK_FRAME_HDR_BYTES;
    d->tx_off = 0u;
  }
  return 0;
}

static void run_relay_loop(int fd_p0, int fd_p1, ChildProc *p0, FaultKind kind, uint32_t max_ms) {
  RelayDir d01;
  RelayDir d10;
  FaultState fs;
  uint64_t dl = mt_now_ms() + max_ms;
  memset(&d01, 0, sizeof d01);
  memset(&d10, 0, sizeof d10);
  memset(&fs, 0, sizeof fs);
  d01.want = WRK_FRAME_HDR_BYTES;
  d10.want = WRK_FRAME_HDR_BYTES;
  fs.kind = kind;
  (void)mt_set_nonblock(fd_p0);
  (void)mt_set_nonblock(fd_p1);
  while (mt_now_ms() < dl && !poll_child_exit(p0)) {
    struct pollfd pfds[2];
    uint64_t now = mt_now_ms();
    int can_tx_p0 = d10.sending && now >= fs.hold_until_ms;
    int prc;
    if (fs.drop_now)
      break;
    pfds[0].fd = fd_p0;
    pfds[0].events = (short)((!d01.sending ? POLLIN : 0) | (can_tx_p0 ? POLLOUT : 0));
    pfds[0].revents = 0;
    pfds[1].fd = fd_p1;
    pfds[1].events = (short)((!d10.sending ? POLLIN : 0) | (d01.sending ? POLLOUT : 0));
    pfds[1].revents = 0;
    prc = poll(pfds, 2, 20);
    if (prc <= 0)
      continue;
    if ((pfds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0 && !d01.sending &&
        relay_step_rx(fd_p0, &d01, 0, &fs) < 0)
      break;
    if ((pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0 && !d10.sending &&
        relay_step_rx(fd_p1, &d10, 1, &fs) < 0)
      break;
    if (fs.drop_now)
      break;
    if ((pfds[1].revents & POLLOUT) != 0 && d01.sending && relay_step_tx(fd_p1, &d01) < 0)
      break;
    if ((pfds[0].revents & POLLOUT) != 0 && can_tx_p0 && relay_step_tx(fd_p0, &d10) < 0)
      break;
  }
  free(d01.buf);
  free(d10.buf);
}

static int accept_with_timeout(int listen_fd, uint32_t timeout_ms) {
  struct pollfd pfd;
  pfd.fd = listen_fd;
  pfd.events = POLLIN;
  pfd.revents = 0;
  if (poll(&pfd, 1, (int)timeout_ms) <= 0)
    return -1;
  return accept(listen_fd, NULL, NULL);
}

static int check_fault_p0_result(const ChildProc *p0, const char *want_out, const char *label) {
  char out_buf[MT_BUF_CAP];
  char err_buf[MT_BUF_CAP];
  int ok = read_small_text(p0->out_path, out_buf, sizeof out_buf) &&
           read_small_text(p0->err_path, err_buf, sizeof err_buf) &&
           p0->exit_code == 0 && strcmp(out_buf, want_out) == 0 && err_buf[0] == '\0';
  if (!ok)
    fprintf(stderr, "membertool: FAIL %s rc=%d out=[%s] want=[%s] err=[%s]\n",
            label, p0->exit_code, out_buf, want_out, err_buf);
  return ok;
}

static int run_fault_row(Runner *rn, uint32_t run_id, FaultKind kind, int use_fixture,
                         uint32_t p0_timeout_ms, const char *want_out, const char *label) {
  char circ_path[MT_PATH_CAP];
  BfCircuit circ;
  char all_in[256];
  char in0[128];
  char in1[128];
  char fx_p0[MT_PATH_CAP];
  char fx_p1[MT_PATH_CAP];
  char relay_addr[128];
  char p1_peers[160];
  char to_p0[16];
  char to_p1[16];
  int listen_fd = -1;
  int fd_p0 = -1;
  int fd_p1 = -1;
  ChildProc cps[2];
  char *av0[MT_MAX_ARGS];
  char *av1[MT_MAX_ARGS];
  int ac0 = 0;
  int ac1 = 0;
  int ok = 1;
  const char *sid_hex = use_fixture ? rn->fx.sid[2] : "676176656c2d733134632d666c743031";
  memset(&circ, 0, sizeof circ);
  if (!join_path(circ_path, sizeof circ_path, rn->repo_dir, "test/bristol/single-fp.txt") ||
      !bf_load(circ_path, &circ) || circ.num_in >= sizeof all_in) {
    bf_free(&circ);
    return 0;
  }
  make_test_input(circ.num_in, run_id, all_in);
  slice_own_input(all_in, circ.num_in, 2u, 0u, in0);
  slice_own_input(all_in, circ.num_in, 2u, 1u, in1);
  bf_free(&circ);
  init_child_paths(&cps[0], rn->tmp_dir, run_id, 0u);
  init_child_paths(&cps[1], rn->tmp_dir, run_id, 1u);
  if (!relay_bind_listen(&listen_fd, relay_addr, sizeof relay_addr))
    return 0;
  snprintf(p1_peers, sizeof p1_peers, "%s,-", relay_addr);
  snprintf(to_p0, sizeof to_p0, "%u", (unsigned)p0_timeout_ms);
  snprintf(to_p1, sizeof to_p1, "%u", 10000u);
  snprintf(fx_p0, sizeof fx_p0, "%s/test/gaveld-member/baseot-n2-p0.bin", rn->repo_dir);
  snprintf(fx_p1, sizeof fx_p1, "%s/test/gaveld-member/baseot-n2-p1.bin", rn->repo_dir);
  av0[ac0++] = rn->gaveld_bin; av0[ac0++] = "member"; av0[ac0++] = (char *)rn->wasm_path; av0[ac0++] = circ_path;
  av0[ac0++] = "--me"; av0[ac0++] = "0"; av0[ac0++] = "--n"; av0[ac0++] = "2";
  av0[ac0++] = "--sid"; av0[ac0++] = (char *)sid_hex;
  av0[ac0++] = "--peers"; av0[ac0++] = "-,-";
  av0[ac0++] = "--in"; av0[ac0++] = in0;
  av0[ac0++] = "--bucket"; av0[ac0++] = "1";
  av0[ac0++] = "--timeout"; av0[ac0++] = to_p0;
  av0[ac0++] = "--listen"; av0[ac0++] = "127.0.0.1:0";
  av0[ac0++] = "--ready-file"; av0[ac0++] = cps[0].ready_path;
  if (use_fixture) {
    av0[ac0++] = "--seed"; av0[ac0++] = rn->fx.seed[2][0];
    av0[ac0++] = "--baseot-fixture"; av0[ac0++] = fx_p0;
  }
  av0[ac0] = NULL;
  av1[ac1++] = rn->gaveld_bin; av1[ac1++] = "member"; av1[ac1++] = (char *)rn->wasm_path; av1[ac1++] = circ_path;
  av1[ac1++] = "--me"; av1[ac1++] = "1"; av1[ac1++] = "--n"; av1[ac1++] = "2";
  av1[ac1++] = "--sid"; av1[ac1++] = (char *)sid_hex;
  av1[ac1++] = "--peers"; av1[ac1++] = p1_peers;
  av1[ac1++] = "--in"; av1[ac1++] = in1;
  av1[ac1++] = "--bucket"; av1[ac1++] = "1";
  av1[ac1++] = "--timeout"; av1[ac1++] = to_p1;
  if (use_fixture) {
    av1[ac1++] = "--seed"; av1[ac1++] = rn->fx.seed[2][1];
    av1[ac1++] = "--baseot-fixture"; av1[ac1++] = fx_p1;
  }
  av1[ac1] = NULL;
  ok = spawn_child(&cps[0], rn->gaveld_bin, av0) && spawn_child(&cps[1], rn->gaveld_bin, av1);
  if (ok)
    ok = wait_ready_file(&cps[0], 5000u);
  if (ok) {
    fd_p1 = accept_with_timeout(listen_fd, 5000u);
    fd_p0 = fd_p1 >= 0 ? relay_connect_addr(cps[0].addr) : -1;
    ok = fd_p0 >= 0 && fd_p1 >= 0;
  }
  close(listen_fd);
  if (ok)
    run_relay_loop(fd_p0, fd_p1, &cps[0], kind, 15000u);
  close_if_valid(fd_p0);
  close_if_valid(fd_p1);
  if (ok)
    ok = wait_all_children(&cps[0], 1u, 5000u);
  kill_all_children(cps, 2u);
  if (ok)
    ok = check_fault_p0_result(&cps[0], want_out, label);
  clean_child_files(&cps[0]);
  clean_child_files(&cps[1]);
  return ok;
}

/* ---- CLI / fixture refusal rows ---- */

static int run_refusal_row(Runner *rn, uint32_t run_id, char *const argv[],
                           int want_rc, const char *label) {
  ChildProc cp;
  char out_buf[MT_BUF_CAP];
  char err_buf[MT_BUF_CAP];
  int ok;
  init_child_paths(&cp, rn->tmp_dir, run_id, 0u);
  ok = spawn_child(&cp, rn->gaveld_bin, argv) && wait_all_children(&cp, 1u, 5000u);
  kill_and_reap(&cp);
  ok = ok && read_small_text(cp.out_path, out_buf, sizeof out_buf) &&
       read_small_text(cp.err_path, err_buf, sizeof err_buf) &&
       cp.exit_code == want_rc && out_buf[0] == '\0' && err_buf[0] != '\0';
  if (!ok)
    fprintf(stderr, "membertool: FAIL %s rc=%d want=%d out=[%s] err=[%s]\n",
            label, cp.exit_code, want_rc, out_buf, err_buf);
  clean_child_files(&cp);
  return ok;
}

static int run_cli_refusals(Runner *rn, uint32_t *fault_cnt, uint32_t *mis) {
  char circ_path[MT_PATH_CAP];
  char bad_fx[MT_PATH_CAP];
  char *av_usage[4];
  char *av_inlen[16];
  char *av_badfx[18];
  int ac;
  if (!join_path(circ_path, sizeof circ_path, rn->repo_dir, "test/bristol/small2-fp.txt") ||
      !join_path(bad_fx, sizeof bad_fx, rn->repo_dir, "test/gaveld-member/baseot-n2-p1.bin"))
    return 0;
  /* 15: usage exit 2 */
  av_usage[0] = rn->gaveld_bin; av_usage[1] = "member"; av_usage[2] = NULL;
  (*fault_cnt)++;
  *mis += run_refusal_row(rn, 301u, av_usage, 2, "cli_usage") ? 0u : 1u;
  /* 16: wrong --in length exit 2 */
  ac = 0;
  av_inlen[ac++] = rn->gaveld_bin; av_inlen[ac++] = "member";
  av_inlen[ac++] = (char *)rn->wasm_path; av_inlen[ac++] = circ_path;
  av_inlen[ac++] = "--me"; av_inlen[ac++] = "0";
  av_inlen[ac++] = "--n"; av_inlen[ac++] = "2";
  av_inlen[ac++] = "--sid"; av_inlen[ac++] = rn->fx.sid[2];
  av_inlen[ac++] = "--peers"; av_inlen[ac++] = "-,-";
  av_inlen[ac++] = "--listen"; av_inlen[ac++] = "127.0.0.1:0";
  av_inlen[ac++] = "--in"; av_inlen[ac++] = "01";
  av_inlen[ac] = NULL;
  (*fault_cnt)++;
  *mis += run_refusal_row(rn, 302u, av_inlen, 2, "cli_bad_in_len") ? 0u : 1u;
  /* 17: mismatched fixture header (p1 fixture passed to p0) exit 1 */
  ac = 0;
  av_badfx[ac++] = rn->gaveld_bin; av_badfx[ac++] = "member";
  av_badfx[ac++] = (char *)rn->wasm_path; av_badfx[ac++] = circ_path;
  av_badfx[ac++] = "--me"; av_badfx[ac++] = "0";
  av_badfx[ac++] = "--n"; av_badfx[ac++] = "2";
  av_badfx[ac++] = "--sid"; av_badfx[ac++] = rn->fx.sid[2];
  av_badfx[ac++] = "--peers"; av_badfx[ac++] = "-,-";
  av_badfx[ac++] = "--listen"; av_badfx[ac++] = "127.0.0.1:0";
  av_badfx[ac++] = "--in"; av_badfx[ac++] = "01010";
  av_badfx[ac++] = "--seed"; av_badfx[ac++] = rn->fx.seed[2][0];
  av_badfx[ac++] = "--baseot-fixture"; av_badfx[ac++] = bad_fx;
  av_badfx[ac] = NULL;
  (*fault_cnt)++;
  *mis += run_refusal_row(rn, 303u, av_badfx, 1, "bad_fixture_hdr") ? 0u : 1u;
  return 1;
}

static int run_fast_suite(Runner *rn) {
  uint32_t honest = 0u;
  uint32_t fault = 0u;
  uint32_t mis = 0u;
  /* 6 honest rows (fixture Base OT) */
  honest++; mis += run_honest_case(rn, 1u, "test/bristol/small2-fp.txt", 2u, 3u, 1, 15000u, 45000u, "n2_small2_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 2u, "test/bristol/small2-sp.txt", 2u, 3u, 1, 15000u, 45000u, "n2_small2_sp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 3u, "test/bristol/single-fp.txt", 2u, 3u, 1, 15000u, 45000u, "n2_single_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 4u, "test/bristol/small2-fp.txt", 3u, 3u, 1, 15000u, 45000u, "n3_small2_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 5u, "test/bristol/tally-frozen.txt", 3u, 3u, 1, 15000u, 45000u, "n3_tally_frozen") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 6u, "test/bristol/tally4.txt", 4u, 3u, 1, 15000u, 45000u, "n4_tally4") ? 0u : 1u;
  /* 14 OI-18 fault rows */
  fault++; mis += run_fault_row(rn, 101u, FAULT_BASEOT_INF, 0, 10000u, "invalid malformed bad_message\n", "f01_baseot_inf") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 102u, FAULT_BASEOT_OFFCURVE, 0, 10000u, "invalid malformed bad_message\n", "f02_baseot_offcurve") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 103u, FAULT_BASEOT_EQ_A, 0, 10000u, "invalid malformed bad_message\n", "f03_baseot_eq_a") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 104u, FAULT_BASEOT_LOST, 0, 10000u, "invalid malformed lost_link\n", "f04_baseot_lost") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 105u, FAULT_BASEOT_LATE, 0, 150u, "invalid late timeout\n", "f05_baseot_late") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 106u, FAULT_BAD_MAGIC, 1, 10000u, "invalid malformed bad_frame\n", "f06_bad_magic") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 107u, FAULT_WRONG_SID, 1, 10000u, "invalid malformed bad_frame\n", "f07_wrong_sid") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 108u, FAULT_BAD_HELLO, 1, 10000u, "invalid malformed bad_hello\n", "f08_bad_hello") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 109u, FAULT_PREMATURE_CHI, 1, 10000u, "invalid malformed bad_round\n", "f09_premature_chi") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 110u, FAULT_PREMATURE_LA_OPEN, 1, 10000u, "invalid malformed bad_round\n", "f10_premature_la_open") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 111u, FAULT_PREMATURE_COIN_OPEN, 1, 10000u, "invalid malformed bad_round\n", "f11_premature_coin_open") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 112u, FAULT_BAD_KOS_THAT, 1, 10000u, "invalid malformed bad_mac\n", "f12_bad_kos_that") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 113u, FAULT_BAD_LA_PHI, 1, 10000u, "invalid malformed bad_commit\n", "f13_bad_la_phi") ? 0u : 1u;
  fault++; mis += run_fault_row(rn, 114u, FAULT_BAD_OUT_MAC, 1, 10000u, "invalid malformed bad_mac\n", "f14_bad_out_mac") ? 0u : 1u;
  /* 3 CLI / fixture refusal rows */
  if (!run_cli_refusals(rn, &fault, &mis))
    mis++;
  printf("gaveld member: %u honest, %u fault, %u mismatches\n", (unsigned)honest, (unsigned)fault, (unsigned)mis);
  return mis == 0u ? 0 : 1;
}

static int run_full_suite(Runner *rn) {
  uint32_t honest = 0u;
  uint32_t mis = 0u;
  honest++; mis += run_honest_case(rn, 201u, "test/bristol/small2-fp.txt", 2u, 3u, 0, 60000u, 900000u, "full_n2_small2_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 202u, "test/bristol/auction-fp.txt", 2u, 3u, 0, 60000u, 900000u, "full_n2_auction_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 203u, "test/bristol/small2-fp.txt", 3u, 3u, 0, 60000u, 900000u, "full_n3_small2_fp") ? 0u : 1u;
  honest++; mis += run_honest_case(rn, 204u, "test/bristol/tally-frozen.txt", 3u, 3u, 0, 60000u, 900000u, "full_n3_tally_frozen") ? 0u : 1u;
  printf("gaveld member full: %u honest, %u mismatches\n", (unsigned)honest, (unsigned)mis);
  return mis == 0u ? 0 : 1;
}

int main(int argc, char **argv) {
  Runner rn;
  char tmpl[MT_PATH_CAP];
  int i;
  int rc;
  memset(&rn, 0, sizeof rn);
  rn.repo_dir = ".";
  if (argc < 2) {
    fprintf(stderr, "usage: membertool WRK_WASM [--dir REPO_DIR] [--full]\n");
    return 2;
  }
  rn.wasm_path = argv[1];
  for (i = 2; i < argc; i++) {
    if (strcmp(argv[i], "--full") == 0) {
      rn.full_mode = 1;
      continue;
    }
    if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
      rn.repo_dir = argv[++i];
      continue;
    }
    fprintf(stderr, "membertool: bad argument %s\n", argv[i]);
    return 2;
  }
  signal(SIGPIPE, SIG_IGN);
  if (!join_path(rn.gaveld_bin, sizeof rn.gaveld_bin, rn.repo_dir, "build/gaveld")) {
    fprintf(stderr, "membertool: path too long\n");
    return 1;
  }
  if (!rn.full_mode && !load_fixture_seeds(rn.repo_dir, &rn.fx)) {
    fprintf(stderr, "membertool: cannot load test/gaveld-member/seeds.txt\n");
    return 1;
  }
  snprintf(tmpl, sizeof tmpl, "/tmp/gavel-member.XXXXXX");
  if (mkdtemp(tmpl) == NULL) {
    fprintf(stderr, "membertool: mkdtemp failed\n");
    return 1;
  }
  snprintf(rn.tmp_dir, sizeof rn.tmp_dir, "%s", tmpl);
  rc = rn.full_mode ? run_full_suite(&rn) : run_fast_suite(&rn);
  (void)rmdir(rn.tmp_dir);
  return rc;
}
