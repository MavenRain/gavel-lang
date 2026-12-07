#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif

/* wrk_net.c: gaveld member mode (S14c).
 * Single-member WRK protocol driver over TCP links (TLS via external proxy),
 * 32-byte OS entropy via getentropy(32), 40-byte LE GVWK v1 framing, and
 * non-blocking poll() round exchanges.
 * Zero crypto in C; all cryptographic work executes in wrk.wasm via engine.c.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "wrk_common.h"
#include "wrk_net.h"

enum {
  WRK_TIMEOUT_DEFAULT_MS = 30000u,
  WRK_TIMEOUT_MAX_MS = 3600000u,
  WRK_DIAL_BACKOFF_MS = 50u,
  WRK_DIAL_FALLBACK_MS = 1000u,
  WRK_HELLO_WORDS = 8u,
  WRK_HELLO_BYTES = 104u
};

typedef enum {
  NET_OK = 0,
  NET_INVALID = 1,
  NET_LOCAL = 2
} NetStatus;

typedef struct {
  NetStatus status;
  const char *reason;
  const char *detail;
  const char *local_msg;
} NetRes;

typedef struct {
  char host[256];
  char port[16];
  uint16_t port_num;
  int valid;
} HostPort;

typedef struct {
  const char *wasm_path;
  const char *circ_path;
  const char *in_bits;
  const char *ready_file;
  const char *fixture_path;
  uint32_t me;
  uint32_t n;
  uint32_t bucket_b;
  uint32_t timeout_ms;
  Blk128 sid;
  Seed8 explicit_seed;
  HostPort peers[WRK_N_MAX];
  HostPort listen_ep;
  int has_me;
  int has_n;
  int has_sid;
  int has_peers;
  int has_in;
  int has_listen;
  int has_ready;
  int has_bucket;
  int has_timeout;
  int has_seed;
  int has_fixture;
} MemberCfg;

typedef struct {
  MemberCfg cfg;
  BfCircuit circ;
  WrkParty party;
  int party_loaded;
  int peer_fd[WRK_N_MAX];
  unsigned char *tx_buf[WRK_N_MAX];
  size_t tx_cap[WRK_N_MAX];
  unsigned char *rx_buf[WRK_N_MAX];
  size_t rx_cap[WRK_N_MAX];
  uint32_t n_need;
  uint32_t abit_cur;
  ATriple *triples;
  ABit *eval_r;
  GarbGate *eval_garbled;
  GarbGate *my_garbled;
  char *out_str;
} NetCtx;

static NetRes net_ok(void) {
  NetRes r;
  r.status = NET_OK;
  r.reason = NULL;
  r.detail = NULL;
  r.local_msg = NULL;
  return r;
}

static NetRes net_invalid(const char *reason, const char *detail) {
  NetRes r;
  r.status = NET_INVALID;
  r.reason = reason;
  r.detail = detail;
  r.local_msg = NULL;
  return r;
}

static NetRes net_local(const char *msg) {
  NetRes r;
  r.status = NET_LOCAL;
  r.reason = NULL;
  r.detail = NULL;
  r.local_msg = msg;
  return r;
}

static NetRes net_from_wrk(WrkCode code) {
  switch (code) {
    case WRK_OK:
      return net_ok();
    case WRK_BAD_PARAMS:
      return net_invalid("malformed", "bad_params");
    case WRK_BAD_ROUND:
      return net_invalid("malformed", "bad_round");
    case WRK_BAD_MESSAGE:
      return net_invalid("malformed", "bad_message");
    case WRK_BAD_MAC:
      return net_invalid("malformed", "bad_mac");
    case WRK_BAD_COMMIT:
      return net_invalid("malformed", "bad_commit");
    case WRK_LATE_MESSAGE:
      return net_invalid("late", "timeout");
    case WRK_ERR_ENGINE:
      return net_local("wasm engine error");
  }
  return net_local("unknown wrk code");
}

static uint64_t now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0u;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

/* ---- Word packing / unpacking helpers ---- */

static void pack_blk(uint64_t *dst, const Blk128 *b) {
  dst[0] = b->w[0];
  dst[1] = b->w[1];
  dst[2] = b->w[2];
  dst[3] = b->w[3];
}

static void unpack_blk(const uint64_t *src, Blk128 *b) {
  b->w[0] = (uint32_t)src[0];
  b->w[1] = (uint32_t)src[1];
  b->w[2] = (uint32_t)src[2];
  b->w[3] = (uint32_t)src[3];
}

static void pack_pt1(uint64_t *dst, const Pt1 *p) {
  uint32_t k;
  for (k = 0; k < 8u; k++)
    dst[k] = p->x.w[k];
  for (k = 0; k < 8u; k++)
    dst[8u + k] = p->y.w[k];
}

static void unpack_pt1(const uint64_t *src, Pt1 *p) {
  uint32_t k;
  for (k = 0; k < 8u; k++)
    p->x.w[k] = (uint32_t)src[k];
  for (k = 0; k < 8u; k++)
    p->y.w[k] = (uint32_t)src[8u + k];
}

static void pack_grow(uint64_t *dst, const GarbRow *r) {
  uint32_t i;
  dst[0] = r->bit;
  pack_blk(&dst[1], &r->mac0);
  for (i = 0; i < WRK_N_MAX; i++)
    pack_blk(&dst[5u + i * 4u], &r->slots.b[i]);
}

static void unpack_grow(const uint64_t *src, GarbRow *r) {
  uint32_t i;
  r->bit = (uint32_t)src[0];
  unpack_blk(&src[1], &r->mac0);
  for (i = 0; i < WRK_N_MAX; i++)
    unpack_blk(&src[5u + i * 4u], &r->slots.b[i]);
}

static void pack_ggate(uint64_t *dst, const GarbGate *g) {
  uint32_t q;
  for (q = 0; q < 4u; q++)
    pack_grow(&dst[q * 37u], &g->row[q]);
}

static void unpack_ggate(const uint64_t *src, GarbGate *g) {
  uint32_t q;
  for (q = 0; q < 4u; q++)
    unpack_grow(&src[q * 37u], &g->row[q]);
}

/* ---- CLI parsing ---- */

static int parse_bracketed_host(const char *s, const char **colon_out, HostPort *out) {
  const char *rb = strchr(s, ']');
  size_t hlen;
  if (rb == NULL || rb[1] != ':')
    return 0;
  hlen = (size_t)(rb - (s + 1));
  if (hlen == 0u || hlen >= sizeof out->host)
    return 0;
  memcpy(out->host, s + 1, hlen);
  out->host[hlen] = '\0';
  *colon_out = rb + 1;
  return 1;
}

static int parse_plain_host(const char *s, const char **colon_out, HostPort *out) {
  const char *colon = strrchr(s, ':');
  size_t hlen;
  if (colon == NULL)
    return 0;
  hlen = (size_t)(colon - s);
  if (hlen == 0u || hlen >= sizeof out->host)
    return 0;
  memcpy(out->host, s, hlen);
  out->host[hlen] = '\0';
  *colon_out = colon;
  return 1;
}

static int parse_host_port(const char *s, int allow_zero, HostPort *out) {
  const char *colon = NULL;
  size_t plen;
  uint32_t pval = 0u;
  memset(out, 0, sizeof *out);
  if (s == NULL || s[0] == '\0')
    return 0;
  if (s[0] == '[' && !parse_bracketed_host(s, &colon, out))
    return 0;
  if (s[0] != '[' && !parse_plain_host(s, &colon, out))
    return 0;
  plen = strlen(colon + 1);
  if (plen == 0u || plen >= sizeof out->port)
    return 0;
  if (!parse_u32_str(colon + 1, &pval))
    return 0;
  if (pval > 65535u || (!allow_zero && pval == 0u))
    return 0;
  memcpy(out->port, colon + 1, plen + 1u);
  out->port_num = (uint16_t)pval;
  out->valid = 1;
  return 1;
}

static int parse_peers_list(const char *s, HostPort out[WRK_N_MAX], uint32_t *count_out) {
  const char *cur = s;
  uint32_t idx = 0u;
  if (s == NULL || s[0] == '\0')
    return 0;
  while (1) {
    const char *comma = strchr(cur, ',');
    size_t tok_len = comma != NULL ? (size_t)(comma - cur) : strlen(cur);
    char tok[300];
    if (idx >= WRK_N_MAX || tok_len == 0u || tok_len >= sizeof tok)
      return 0;
    memcpy(tok, cur, tok_len);
    tok[tok_len] = '\0';
    memset(&out[idx], 0, sizeof out[idx]);
    if (strcmp(tok, "-") != 0 && !parse_host_port(tok, 0, &out[idx]))
      return 0;
    idx++;
    if (comma == NULL)
      break;
    cur = comma + 1;
  }
  *count_out = idx;
  return 1;
}

static int check_bitstring(const char *s) {
  size_t i;
  for (i = 0; s[i] != '\0'; i++) {
    if (s[i] != '0' && s[i] != '1')
      return 0;
  }
  return 1;
}

static int parse_flag_pair_a(const char *flag, const char *val, MemberCfg *cfg, uint32_t *peer_cnt) {
  if (strcmp(flag, "--me") == 0)
    return (!cfg->has_me && parse_u32_str(val, &cfg->me)) ? (cfg->has_me = 1, 1) : -1;
  if (strcmp(flag, "--n") == 0)
    return (!cfg->has_n && parse_u32_str(val, &cfg->n) && cfg->n >= 2u && cfg->n <= WRK_N_MAX)
               ? (cfg->has_n = 1, 1)
               : -1;
  if (strcmp(flag, "--sid") == 0)
    return (!cfg->has_sid && parse_blk_hex_exact(val, &cfg->sid)) ? (cfg->has_sid = 1, 1) : -1;
  if (strcmp(flag, "--peers") == 0)
    return (!cfg->has_peers && parse_peers_list(val, cfg->peers, peer_cnt))
               ? (cfg->has_peers = 1, 1)
               : -1;
  if (strcmp(flag, "--in") == 0)
    return (!cfg->has_in && check_bitstring(val)) ? (cfg->in_bits = val, cfg->has_in = 1, 1) : -1;
  return 0;
}

static int parse_flag_pair_b(const char *flag, const char *val, MemberCfg *cfg) {
  if (strcmp(flag, "--listen") == 0)
    return (!cfg->has_listen && parse_host_port(val, 1, &cfg->listen_ep))
               ? (cfg->has_listen = 1, 1)
               : -1;
  if (strcmp(flag, "--ready-file") == 0)
    return (!cfg->has_ready && val[0] != '\0') ? (cfg->ready_file = val, cfg->has_ready = 1, 1) : -1;
  if (strcmp(flag, "--bucket") == 0)
    return (!cfg->has_bucket && parse_u32_str(val, &cfg->bucket_b) && cfg->bucket_b >= 1u)
               ? (cfg->has_bucket = 1, 1)
               : -1;
  if (strcmp(flag, "--timeout") == 0)
    return (!cfg->has_timeout && parse_u32_str(val, &cfg->timeout_ms) &&
            cfg->timeout_ms >= 1u && cfg->timeout_ms <= WRK_TIMEOUT_MAX_MS)
               ? (cfg->has_timeout = 1, 1)
               : -1;
  if (strcmp(flag, "--seed") == 0)
    return (!cfg->has_seed && parse_seed_hex_exact(val, &cfg->explicit_seed))
               ? (cfg->has_seed = 1, 1)
               : -1;
  if (strcmp(flag, "--baseot-fixture") == 0)
    return (!cfg->has_fixture && val[0] != '\0')
               ? (cfg->fixture_path = val, cfg->has_fixture = 1, 1)
               : -1;
  return 0;
}

static int parse_member_cli(int argc, char **argv, MemberCfg *cfg) {
  uint32_t peer_cnt = 0u;
  uint32_t j;
  int i;
  memset(cfg, 0, sizeof *cfg);
  cfg->bucket_b = 3u;
  cfg->timeout_ms = WRK_TIMEOUT_DEFAULT_MS;
  cfg->in_bits = "";
  if (argc < 3) {
    fprintf(stderr, "usage: gaveld member WRK_WASM CIRCUIT --me ID --n N --sid HEX --peers LIST "
                    "[--in OWN_BITS] [--listen HOST:PORT] [--ready-file PATH] "
                    "[--bucket B] [--timeout MS] [--seed HEX] [--baseot-fixture FILE]\n");
    return 0;
  }
  cfg->wasm_path = argv[1];
  cfg->circ_path = argv[2];
  for (i = 3; i < argc; i += 2) {
    int rc_a;
    int rc_b;
    if (i + 1 >= argc) {
      fprintf(stderr, "gaveld: member: missing value for %s\n", argv[i]);
      return 0;
    }
    rc_a = parse_flag_pair_a(argv[i], argv[i + 1], cfg, &peer_cnt);
    if (rc_a < 0) {
      fprintf(stderr, "gaveld: member: bad value for %s\n", argv[i]);
      return 0;
    }
    if (rc_a > 0)
      continue;
    rc_b = parse_flag_pair_b(argv[i], argv[i + 1], cfg);
    if (rc_b <= 0) {
      fprintf(stderr, "gaveld: member: bad flag %s\n", argv[i]);
      return 0;
    }
  }
  if (!cfg->has_me || !cfg->has_n || !cfg->has_sid || !cfg->has_peers) {
    fprintf(stderr, "gaveld: member: missing required flags\n");
    return 0;
  }
  if (cfg->me >= cfg->n || peer_cnt != cfg->n) {
    fprintf(stderr, "gaveld: member: bad --me or --peers count\n");
    return 0;
  }
  if (cfg->me + 1u < cfg->n && !cfg->has_listen) {
    fprintf(stderr, "gaveld: member: --listen required when me < n - 1\n");
    return 0;
  }
  for (j = 0; j < cfg->me; j++) {
    if (!cfg->peers[j].valid) {
      fprintf(stderr, "gaveld: member: peer %u requires HOST:PORT\n", (unsigned)j);
      return 0;
    }
  }
  return 1;
}

/* ---- Fixture loader ---- */

static int load_baseot_fixture(WrkParty *p, const Blk128 *sid, const char *path) {
  size_t raw_len = 0;
  unsigned char *raw = read_all(path, &raw_len);
  size_t want_len = (size_t)WRK_BOTF_HDR_BYTES + (size_t)(p->n - 1u) * (size_t)WRK_KAPPA * 48u;
  const unsigned char *cur;
  uint32_t magic;
  uint32_t ver;
  uint32_t f_me;
  uint32_t f_n;
  Blk128 f_sid;
  Blk128 f_delta;
  uint32_t peer;
  uint32_t c;
  uint32_t k;
  if (raw == NULL)
    return 0;
  if (raw_len != want_len) {
    wrk_zero(raw, raw_len);
    free(raw);
    return 0;
  }
  cur = raw;
  magic = wrk_get_le32(cur); cur += 4;
  ver = wrk_get_le32(cur); cur += 4;
  f_me = wrk_get_le32(cur); cur += 4;
  f_n = wrk_get_le32(cur); cur += 4;
  for (k = 0; k < 4u; k++) { f_sid.w[k] = wrk_get_le32(cur); cur += 4; }
  for (k = 0; k < 4u; k++) { f_delta.w[k] = wrk_get_le32(cur); cur += 4; }
  if (magic != WRK_BOTF_MAGIC || ver != WRK_BOTF_VER || f_me != p->me || f_n != p->n ||
      !blk_eq(f_sid, *sid) || !blk_eq(f_delta, p->delta)) {
    wrk_zero(raw, raw_len);
    free(raw);
    return 0;
  }
  for (peer = 0; peer < p->n; peer++) {
    if (peer == p->me)
      continue;
    for (c = 0; c < WRK_KAPPA; c++) {
      for (k = 0; k < 4u; k++) { p->ot_k0[peer][c].w[k] = wrk_get_le32(cur); cur += 4; }
      for (k = 0; k < 4u; k++) { p->ot_k1[peer][c].w[k] = wrk_get_le32(cur); cur += 4; }
      for (k = 0; k < 4u; k++) { p->ot_kd[peer][c].w[k] = wrk_get_le32(cur); cur += 4; }
    }
  }
  wrk_zero(raw, raw_len);
  free(raw);
  return 1;
}

/* ---- Socket helpers, accept/dial topology, ready-file ---- */

static int set_nonblock(int fd) {
  int fl = fcntl(fd, F_GETFL, 0);
  if (fl < 0)
    return 0;
  return fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0;
}

static void set_nodelay(int fd) {
  int one = 1;
  (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, (socklen_t)sizeof one);
}

static int bind_listen_socket(const HostPort *ep, int *out_fd) {
  struct addrinfo hints;
  struct addrinfo *res = NULL;
  struct addrinfo *ai;
  int fd = -1;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(ep->host, ep->port, &hints, &res) != 0)
    return 0;
  for (ai = res; ai != NULL; ai = ai->ai_next) {
    int one = 1;
    fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
      continue;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, (socklen_t)sizeof one);
    if (bind(fd, ai->ai_addr, ai->ai_addrlen) == 0 && listen(fd, 16) == 0)
      break;
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (fd < 0)
    return 0;
  if (!set_nonblock(fd)) {
    close(fd);
    return 0;
  }
  *out_fd = fd;
  return 1;
}

static int format_bound_addr(const struct sockaddr_storage *ss, char *line, size_t cap) {
  char addr_str[INET6_ADDRSTRLEN];
  if (ss->ss_family == AF_INET) {
    const struct sockaddr_in *s4 = (const struct sockaddr_in *)ss;
    return inet_ntop(AF_INET, &s4->sin_addr, addr_str, (socklen_t)sizeof addr_str) != NULL
               ? snprintf(line, cap, "%s:%u\n", addr_str, (unsigned)ntohs(s4->sin_port))
               : -1;
  }
  if (ss->ss_family == AF_INET6) {
    const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)ss;
    return inet_ntop(AF_INET6, &s6->sin6_addr, addr_str, (socklen_t)sizeof addr_str) != NULL
               ? snprintf(line, cap, "[%s]:%u\n", addr_str, (unsigned)ntohs(s6->sin6_port))
               : -1;
  }
  return -1;
}

static int write_ready_file(int listen_fd, const char *path) {
  struct sockaddr_storage ss;
  socklen_t slen = (socklen_t)sizeof ss;
  char line[128];
  char tmp_path[PATH_MAX];
  FILE *f;
  int fd;
  int ntmp;
  int nline;
  size_t wrote;
  int closed;
  memset(&ss, 0, sizeof ss);
  if (getsockname(listen_fd, (struct sockaddr *)&ss, &slen) != 0)
    return 0;
  nline = format_bound_addr(&ss, line, sizeof line);
  if (nline <= 0 || (size_t)nline >= sizeof line)
    return 0;
  ntmp = snprintf(tmp_path, sizeof tmp_path, "%s.XXXXXX", path);
  if (ntmp <= 0 || (size_t)ntmp >= sizeof tmp_path)
    return 0;
  fd = mkstemp(tmp_path);
  if (fd < 0)
    return 0;
  f = fdopen(fd, "wb");
  if (f == NULL) {
    close(fd);
    unlink(tmp_path);
    return 0;
  }
  wrote = fwrite(line, 1u, (size_t)nline, f);
  closed = fclose(f);
  if (wrote == (size_t)nline && closed == 0 && rename(tmp_path, path) == 0)
    return 1;
  unlink(tmp_path);
  return 0;
}

typedef enum {
  DIAL_IDLE = 0,
  DIAL_CONNECTING = 1,
  DIAL_CONNECTED = 2
} DialState;

typedef struct {
  struct addrinfo *addresses;
  const struct addrinfo *next_addr;
  int fd;
  DialState state;
  uint64_t next_try_ms;
  uint32_t attempt_ms;
  int last_err;
} DialPeer;

static int resolve_dial_peer(const HostPort *ep, uint32_t timeout_ms, DialPeer *dp) {
  struct addrinfo hints;
  const struct addrinfo *addr;
  uint32_t count = 0u;
  memset(dp, 0, sizeof *dp);
  dp->fd = -1;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(ep->host, ep->port, &hints, &dp->addresses) != 0 ||
      dp->addresses == NULL)
    return 0;
  dp->next_addr = dp->addresses;
  for (addr = dp->addresses; addr != NULL; addr = addr->ai_next)
    count++;
  if (count > 1u) {
    /* Give each address a chance before the shared setup deadline. */
    dp->attempt_ms = timeout_ms / count;
    if (dp->attempt_ms > WRK_DIAL_FALLBACK_MS)
      dp->attempt_ms = WRK_DIAL_FALLBACK_MS;
    if (dp->attempt_ms == 0u)
      dp->attempt_ms = 1u;
  }
  return 1;
}

static void start_dial_attempt(DialPeer *dp, uint64_t now) {
  const struct addrinfo *addr = dp->next_addr;
  int fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
  int rc;
  dp->next_addr = addr->ai_next != NULL ? addr->ai_next : dp->addresses;
  if (fd < 0) {
    dp->last_err = errno;
    dp->next_try_ms = now + WRK_DIAL_BACKOFF_MS;
    return;
  }
  if (!set_nonblock(fd)) {
    dp->last_err = errno;
    close(fd);
    dp->next_try_ms = now + WRK_DIAL_BACKOFF_MS;
    return;
  }
  rc = connect(fd, addr->ai_addr, addr->ai_addrlen);
  if (rc == 0) {
    set_nodelay(fd);
    dp->fd = fd;
    dp->state = DIAL_CONNECTED;
    dp->last_err = 0;
    return;
  }
  if (errno == EINPROGRESS) {
    dp->fd = fd;
    dp->state = DIAL_CONNECTING;
    dp->next_try_ms = now + dp->attempt_ms;
    return;
  }
  dp->last_err = errno;
  close(fd);
  dp->next_try_ms = now + WRK_DIAL_BACKOFF_MS;
}

static void finish_dial_attempt(DialPeer *dp, uint64_t now) {
  int so_err = 0;
  socklen_t elen = (socklen_t)sizeof so_err;
  if (getsockopt(dp->fd, SOL_SOCKET, SO_ERROR, &so_err, &elen) == 0 && so_err == 0) {
    set_nodelay(dp->fd);
    dp->state = DIAL_CONNECTED;
    dp->last_err = 0;
    return;
  }
  dp->last_err = so_err != 0 ? so_err : ECONNREFUSED;
  close(dp->fd);
  dp->fd = -1;
  dp->state = DIAL_IDLE;
  dp->next_try_ms = now + WRK_DIAL_BACKOFF_MS;
}

static void accept_one_inbound(int listen_fd, int *in_fds, uint32_t *accepted, uint32_t need_in) {
  while (*accepted < need_in) {
    int cfd = accept(listen_fd, NULL, NULL);
    if (cfd < 0)
      return;
    if (!set_nonblock(cfd)) {
      close(cfd);
      return;
    }
    set_nodelay(cfd);
    in_fds[*accepted] = cfd;
    (*accepted)++;
  }
}

static void close_setup_fds(int listen_fd, DialPeer dial[WRK_N_MAX], uint32_t me,
                            int in_fds[WRK_N_MAX], uint32_t accepted) {
  uint32_t j;
  if (listen_fd >= 0)
    close(listen_fd);
  for (j = 0; j < me; j++) {
    if (dial[j].fd >= 0)
      close(dial[j].fd);
    freeaddrinfo(dial[j].addresses);
  }
  for (j = 0; j < accepted; j++)
    close(in_fds[j]);
}

static NetRes setup_tcp_links(NetCtx *ctx, int in_fds[WRK_N_MAX], uint64_t deadline) {
  DialPeer dial[WRK_N_MAX];
  int listen_fd = -1;
  uint32_t need_in = ctx->cfg.n - 1u - ctx->cfg.me;
  uint32_t accepted = 0u;
  uint32_t j;
  int dial_err_seen = 0;
  for (j = 0; j < WRK_N_MAX; j++)
    in_fds[j] = -1;
  for (j = 0; j < ctx->cfg.me; j++) {
    if (!resolve_dial_peer(&ctx->cfg.peers[j], ctx->cfg.timeout_ms, &dial[j])) {
      close_setup_fds(listen_fd, dial, j, in_fds, accepted);
      return net_invalid("malformed", "lost_link");
    }
  }
  if (need_in > 0u && !bind_listen_socket(&ctx->cfg.listen_ep, &listen_fd)) {
    close_setup_fds(listen_fd, dial, ctx->cfg.me, in_fds, accepted);
    return net_local("bind/listen failed");
  }
  if (need_in > 0u && ctx->cfg.has_ready && !write_ready_file(listen_fd, ctx->cfg.ready_file)) {
    close_setup_fds(listen_fd, dial, ctx->cfg.me, in_fds, accepted);
    return net_local("write ready-file failed");
  }
  while (1) {
    struct pollfd pfds[WRK_N_MAX + 1];
    int pmap[WRK_N_MAX + 1];
    nfds_t npfds = 0;
    uint32_t connected = 0u;
    uint64_t now = now_ms();
    uint64_t wait_until = deadline;
    int prc;
    nfds_t k;
    for (j = 0; j < ctx->cfg.me; j++) {
      DialPeer *dp = &dial[j];
      if (dp->state == DIAL_CONNECTING && dp->attempt_ms > 0u && now >= dp->next_try_ms) {
        close(dp->fd);
        dp->fd = -1;
        dp->state = DIAL_IDLE;
      }
      if (dp->state == DIAL_IDLE && now >= dp->next_try_ms)
        start_dial_attempt(dp, now);
      if (dp->state == DIAL_CONNECTED)
        connected++;
      if ((dp->state == DIAL_IDLE || (dp->state == DIAL_CONNECTING && dp->attempt_ms > 0u)) &&
          dp->next_try_ms < wait_until)
        wait_until = dp->next_try_ms;
      if (dp->state == DIAL_IDLE && dp->last_err != 0)
        dial_err_seen = 1;
    }
    if (connected == ctx->cfg.me && accepted == need_in)
      break;
    if (now >= deadline) {
      close_setup_fds(listen_fd, dial, ctx->cfg.me, in_fds, accepted);
      return (connected < ctx->cfg.me && dial_err_seen)
                 ? net_invalid("malformed", "lost_link")
                 : net_invalid("late", "timeout");
    }
    if (accepted < need_in) {
      pfds[npfds].fd = listen_fd;
      pfds[npfds].events = POLLIN;
      pfds[npfds].revents = 0;
      pmap[npfds] = -1;
      npfds++;
    }
    for (j = 0; j < ctx->cfg.me; j++) {
      if (dial[j].state == DIAL_CONNECTING) {
        pfds[npfds].fd = dial[j].fd;
        pfds[npfds].events = POLLOUT;
        pfds[npfds].revents = 0;
        pmap[npfds] = (int)j;
        npfds++;
      }
    }
    prc = poll(pfds, npfds, wait_until > now ? (int)(wait_until - now) : 1);
    if (prc < 0 && errno != EINTR) {
      close_setup_fds(listen_fd, dial, ctx->cfg.me, in_fds, accepted);
      return net_invalid("malformed", "lost_link");
    }
    now = now_ms();
    for (k = 0; prc > 0 && k < npfds; k++) {
      if (pfds[k].revents == 0)
        continue;
      if (pmap[k] == -1)
        accept_one_inbound(listen_fd, in_fds, &accepted, need_in);
      if (pmap[k] >= 0)
        finish_dial_attempt(&dial[pmap[k]], now);
    }
  }
  if (listen_fd >= 0)
    close(listen_fd);
  for (j = 0; j < ctx->cfg.me; j++) {
    ctx->peer_fd[j] = dial[j].fd;
    freeaddrinfo(dial[j].addresses);
  }
  return net_ok();
}

/* ---- 40-byte GVWK v1 frame codec ---- */

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint16_t msg_type;
  Blk128 sid;
  uint16_t phase;
  uint16_t sender;
  uint16_t receiver;
  uint16_t flags;
  uint32_t seq;
  uint32_t word_count;
} FrameHdr;

static void encode_frame_hdr(unsigned char hdr[WRK_FRAME_HDR_BYTES], WrkMsgType msg_type,
                             const Blk128 *sid, uint16_t phase, uint16_t sender,
                             uint16_t receiver, uint32_t seq, uint32_t word_count) {
  wrk_put_le32(hdr + 0, WRK_WIRE_MAGIC);
  wrk_put_le16(hdr + 4, (uint16_t)WRK_WIRE_VER);
  wrk_put_le16(hdr + 6, (uint16_t)msg_type);
  wrk_put_le32(hdr + 8, sid->w[0]);
  wrk_put_le32(hdr + 12, sid->w[1]);
  wrk_put_le32(hdr + 16, sid->w[2]);
  wrk_put_le32(hdr + 20, sid->w[3]);
  wrk_put_le16(hdr + 24, phase);
  wrk_put_le16(hdr + 26, sender);
  wrk_put_le16(hdr + 28, receiver);
  wrk_put_le16(hdr + 30, 0u);
  wrk_put_le32(hdr + 32, seq);
  wrk_put_le32(hdr + 36, word_count);
}

static void decode_frame_hdr(const unsigned char hdr[WRK_FRAME_HDR_BYTES], FrameHdr *out) {
  out->magic = wrk_get_le32(hdr + 0);
  out->version = wrk_get_le16(hdr + 4);
  out->msg_type = wrk_get_le16(hdr + 6);
  out->sid.w[0] = wrk_get_le32(hdr + 8);
  out->sid.w[1] = wrk_get_le32(hdr + 12);
  out->sid.w[2] = wrk_get_le32(hdr + 16);
  out->sid.w[3] = wrk_get_le32(hdr + 20);
  out->phase = wrk_get_le16(hdr + 24);
  out->sender = wrk_get_le16(hdr + 26);
  out->receiver = wrk_get_le16(hdr + 28);
  out->flags = wrk_get_le16(hdr + 30);
  out->seq = wrk_get_le32(hdr + 32);
  out->word_count = wrk_get_le32(hdr + 36);
}

static NetRes validate_frame_hdr(const FrameHdr *h, const Blk128 *my_sid, uint32_t me,
                                 uint32_t want_sender, WrkMsgType want_type, uint16_t want_phase,
                                 uint32_t want_seq, uint32_t want_words) {
  if (h->magic != WRK_WIRE_MAGIC || h->version != WRK_WIRE_VER || h->flags != 0u)
    return net_invalid("malformed", "bad_frame");
  if (!blk_eq(h->sid, *my_sid) || h->receiver != me || h->sender != want_sender)
    return net_invalid("malformed", "bad_frame");
  if (h->word_count > WRK_FRAME_WORDS_MAX)
    return net_invalid("malformed", "bad_frame");
  if (h->msg_type != (uint16_t)want_type || h->phase != want_phase || h->seq != want_seq)
    return net_invalid("malformed", "bad_round");
  if (h->word_count != want_words)
    return net_invalid("malformed", "bad_frame");
  return net_ok();
}

/* ---- Stage 0: HELLO handshake ---- */

typedef struct {
  int fd;
  int is_outbound;
  int bound_peer;
  int tx_ready;
  int rx_hdr_ok;
  int rx_done;
  size_t tx_off;
  size_t rx_off;
  unsigned char tx_buf[WRK_HELLO_BYTES];
  unsigned char rx_buf[WRK_HELLO_BYTES];
} HelloLink;

static void build_hello_frame(const NetCtx *ctx, uint32_t peer, unsigned char out[WRK_HELLO_BYTES]) {
  uint64_t w[WRK_HELLO_WORDS];
  uint32_t k;
  w[0] = ctx->cfg.n;
  w[1] = ctx->cfg.bucket_b;
  w[2] = ctx->circ.num_in;
  w[3] = ctx->circ.num_out;
  w[4] = ctx->circ.num_gates;
  w[5] = ctx->circ.num_ands;
  w[6] = ctx->cfg.has_fixture ? 1u : 0u;
  w[7] = 0u;
  encode_frame_hdr(out, WRK_MSG_HELLO, &ctx->cfg.sid, 0u, (uint16_t)ctx->cfg.me,
                   (uint16_t)peer, 0u, WRK_HELLO_WORDS);
  for (k = 0; k < WRK_HELLO_WORDS; k++)
    wrk_put_le64(out + WRK_FRAME_HDR_BYTES + k * 8u, w[k]);
}

static NetRes check_hello_hdr(NetCtx *ctx, HelloLink *lk) {
  FrameHdr h;
  decode_frame_hdr(lk->rx_buf, &h);
  if (h.magic != WRK_WIRE_MAGIC || h.version != WRK_WIRE_VER || h.flags != 0u)
    return net_invalid("malformed", "bad_frame");
  if (!blk_eq(h.sid, ctx->cfg.sid) || h.receiver != ctx->cfg.me)
    return net_invalid("malformed", "bad_frame");
  if (h.word_count > WRK_FRAME_WORDS_MAX)
    return net_invalid("malformed", "bad_frame");
  if (h.msg_type != (uint16_t)WRK_MSG_HELLO || h.phase != 0u || h.seq != 0u)
    return net_invalid("malformed", "bad_round");
  if (h.word_count != WRK_HELLO_WORDS)
    return net_invalid("malformed", "bad_frame");
  if (lk->is_outbound && (int)h.sender != lk->bound_peer)
    return net_invalid("malformed", "bad_hello");
  if (!lk->is_outbound && ((uint32_t)h.sender <= ctx->cfg.me || (uint32_t)h.sender >= ctx->cfg.n ||
                           ctx->peer_fd[h.sender] >= 0))
    return net_invalid("malformed", "bad_hello");
  if (!lk->is_outbound) {
    lk->bound_peer = (int)h.sender;
    ctx->peer_fd[h.sender] = lk->fd;
  }
  lk->rx_hdr_ok = 1;
  return net_ok();
}

static NetRes check_hello_body(const NetCtx *ctx, HelloLink *lk) {
  uint64_t w[WRK_HELLO_WORDS];
  uint32_t k;
  uint64_t want_flag = ctx->cfg.has_fixture ? 1u : 0u;
  for (k = 0; k < WRK_HELLO_WORDS; k++) {
    w[k] = wrk_get_le64(lk->rx_buf + WRK_FRAME_HDR_BYTES + k * 8u);
    if ((w[k] >> 32u) != 0u)
      return net_invalid("malformed", "bad_frame");
  }
  if (w[0] != ctx->cfg.n || w[1] != ctx->cfg.bucket_b || w[2] != ctx->circ.num_in ||
      w[3] != ctx->circ.num_out || w[4] != ctx->circ.num_gates || w[5] != ctx->circ.num_ands ||
      w[6] != want_flag || w[7] != 0u)
    return net_invalid("malformed", "bad_hello");
  lk->rx_done = 1;
  if (!lk->tx_ready) {
    build_hello_frame(ctx, (uint32_t)lk->bound_peer, lk->tx_buf);
    lk->tx_ready = 1;
  }
  return net_ok();
}

static NetRes step_hello_rx(NetCtx *ctx, HelloLink *lk) {
  size_t want = lk->rx_hdr_ok ? WRK_HELLO_BYTES : WRK_FRAME_HDR_BYTES;
  ssize_t got = recv(lk->fd, lk->rx_buf + lk->rx_off, want - lk->rx_off, 0);
  if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return net_ok();
  if (got <= 0)
    return net_invalid("malformed", "lost_link");
  lk->rx_off += (size_t)got;
  if (!lk->rx_hdr_ok && lk->rx_off == WRK_FRAME_HDR_BYTES)
    return check_hello_hdr(ctx, lk);
  if (lk->rx_hdr_ok && lk->rx_off == WRK_HELLO_BYTES)
    return check_hello_body(ctx, lk);
  return net_ok();
}

static NetRes step_hello_tx(HelloLink *lk) {
  ssize_t sent = send(lk->fd, lk->tx_buf + lk->tx_off, WRK_HELLO_BYTES - lk->tx_off, 0);
  if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return net_ok();
  if (sent <= 0)
    return net_invalid("malformed", "lost_link");
  lk->tx_off += (size_t)sent;
  return net_ok();
}

static void close_unbound_in_fds(const int in_fds[WRK_N_MAX], uint32_t need_in, const NetCtx *ctx) {
  uint32_t k;
  for (k = 0; k < need_in; k++) {
    int fd = in_fds[k];
    int bound = 0;
    uint32_t j;
    if (fd < 0)
      continue;
    for (j = 0; j < ctx->cfg.n; j++) {
      if (ctx->peer_fd[j] == fd)
        bound = 1;
    }
    if (!bound)
      close(fd);
  }
}

static NetRes exchange_hello(NetCtx *ctx, int in_fds[WRK_N_MAX], uint64_t deadline) {
  HelloLink links[WRK_N_MAX];
  uint32_t total = ctx->cfg.n - 1u;
  uint32_t need_in = ctx->cfg.n - 1u - ctx->cfg.me;
  uint32_t i;
  NetRes r = net_ok();
  memset(links, 0, sizeof links);
  for (i = 0; i < ctx->cfg.me; i++) {
    links[i].fd = ctx->peer_fd[i];
    links[i].is_outbound = 1;
    links[i].bound_peer = (int)i;
    build_hello_frame(ctx, i, links[i].tx_buf);
    links[i].tx_ready = 1;
  }
  for (i = 0; i < need_in; i++) {
    uint32_t slot = ctx->cfg.me + i;
    links[slot].fd = in_fds[i];
    links[slot].is_outbound = 0;
    links[slot].bound_peer = -1;
  }
  while (r.status == NET_OK) {
    struct pollfd pfds[WRK_N_MAX];
    uint32_t pmap[WRK_N_MAX];
    nfds_t npfds = 0;
    uint64_t now = now_ms();
    int prc;
    nfds_t k;
    for (i = 0; i < total; i++) {
      short ev = 0;
      if (!links[i].rx_done)
        ev |= POLLIN;
      if (links[i].tx_ready && links[i].tx_off < WRK_HELLO_BYTES)
        ev |= POLLOUT;
      if (ev != 0) {
        pfds[npfds].fd = links[i].fd;
        pfds[npfds].events = ev;
        pfds[npfds].revents = 0;
        pmap[npfds] = i;
        npfds++;
      }
    }
    if (npfds == 0)
      break;
    if (now >= deadline) {
      r = net_invalid("late", "timeout");
      break;
    }
    prc = poll(pfds, npfds, (int)(deadline - now));
    if (prc == 0) {
      r = net_invalid("late", "timeout");
      break;
    }
    if (prc < 0 && errno != EINTR) {
      r = net_invalid("malformed", "lost_link");
      break;
    }
    for (k = 0; prc > 0 && k < npfds && r.status == NET_OK; k++) {
      HelloLink *lk = &links[pmap[k]];
      short rev = pfds[k].revents;
      if ((rev & (POLLIN | POLLHUP | POLLERR)) != 0 && !lk->rx_done)
        r = step_hello_rx(ctx, lk);
      if (r.status == NET_OK && (rev & (POLLOUT | POLLERR | POLLHUP)) != 0 &&
          lk->tx_ready && lk->tx_off < WRK_HELLO_BYTES)
        r = step_hello_tx(lk);
    }
  }
  close_unbound_in_fds(in_fds, need_in, ctx);
  wrk_zero(links, sizeof links);
  return r;
}

/* ---- Generic deadlock-free multi-peer round exchange ---- */

static int ensure_buf(unsigned char **buf, size_t *cap, size_t need) {
  unsigned char *nb;
  if (*cap >= need)
    return 1;
  nb = malloc(need);
  if (nb == NULL)
    return 0;
  if (*buf != NULL)
    wrk_zero(*buf, *cap);
  free(*buf);
  *buf = nb;
  *cap = need;
  return 1;
}

typedef struct {
  int tx_active;
  int rx_active;
  int rx_hdr_ok;
  size_t tx_len;
  size_t tx_off;
  size_t rx_len;
  size_t rx_off;
  uint32_t rx_words;
  uint64_t *rx_dst;
} PeerXfer;

static NetRes unpack_rx_words(const unsigned char *buf, uint64_t *dst, uint32_t count) {
  uint32_t k;
  for (k = 0; k < count; k++) {
    uint64_t v = wrk_get_le64(buf + WRK_FRAME_HDR_BYTES + (size_t)k * 8u);
    if ((v >> 32u) != 0u)
      return net_invalid("malformed", "bad_frame");
    dst[k] = v;
  }
  return net_ok();
}

static NetRes check_xfer_hdr(const NetCtx *ctx, uint32_t peer, PeerXfer *xf,
                             WrkMsgType msg_type, uint16_t phase, uint32_t seq) {
  FrameHdr h;
  NetRes vr;
  decode_frame_hdr(ctx->rx_buf[peer], &h);
  vr = validate_frame_hdr(&h, &ctx->cfg.sid, ctx->cfg.me, peer,
                          msg_type, phase, seq, xf->rx_words);
  if (vr.status != NET_OK)
    return vr;
  xf->rx_hdr_ok = 1;
  return net_ok();
}

static NetRes step_xfer_rx(NetCtx *ctx, uint32_t peer, PeerXfer *xf,
                           WrkMsgType msg_type, uint16_t phase, uint32_t seq) {
  size_t want = xf->rx_hdr_ok ? xf->rx_len : WRK_FRAME_HDR_BYTES;
  ssize_t got = recv(ctx->peer_fd[peer], ctx->rx_buf[peer] + xf->rx_off, want - xf->rx_off, 0);
  if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return net_ok();
  if (got <= 0)
    return net_invalid("malformed", "lost_link");
  xf->rx_off += (size_t)got;
  if (!xf->rx_hdr_ok && xf->rx_off == WRK_FRAME_HDR_BYTES)
    return check_xfer_hdr(ctx, peer, xf, msg_type, phase, seq);
  if (xf->rx_hdr_ok && xf->rx_off == xf->rx_len)
    return unpack_rx_words(ctx->rx_buf[peer], xf->rx_dst, xf->rx_words);
  return net_ok();
}

static NetRes step_xfer_tx(NetCtx *ctx, uint32_t peer, PeerXfer *xf) {
  ssize_t sent = send(ctx->peer_fd[peer], ctx->tx_buf[peer] + xf->tx_off, xf->tx_len - xf->tx_off, 0);
  if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return net_ok();
  if (sent <= 0)
    return net_invalid("malformed", "lost_link");
  xf->tx_off += (size_t)sent;
  return net_ok();
}

static int prep_peer_tx(NetCtx *ctx, uint32_t peer, WrkMsgType msg_type, uint16_t phase,
                        uint32_t seq, const uint64_t *tx_w, uint32_t tx_n, PeerXfer *xf) {
  size_t tlen;
  uint32_t k;
  if (tx_w == NULL || tx_n == 0u)
    return 1;
  tlen = WRK_FRAME_HDR_BYTES + (size_t)tx_n * 8u;
  if (tx_n > WRK_FRAME_WORDS_MAX || !ensure_buf(&ctx->tx_buf[peer], &ctx->tx_cap[peer], tlen))
    return 0;
  encode_frame_hdr(ctx->tx_buf[peer], msg_type, &ctx->cfg.sid, phase,
                   (uint16_t)ctx->cfg.me, (uint16_t)peer, seq, tx_n);
  for (k = 0; k < tx_n; k++)
    wrk_put_le64(ctx->tx_buf[peer] + WRK_FRAME_HDR_BYTES + (size_t)k * 8u, tx_w[k]);
  xf->tx_active = 1;
  xf->tx_len = tlen;
  return 1;
}

static int prep_peer_rx(NetCtx *ctx, uint32_t peer, uint64_t *rx_w, uint32_t rx_n, PeerXfer *xf) {
  size_t rlen;
  if (rx_w == NULL || rx_n == 0u)
    return 1;
  rlen = WRK_FRAME_HDR_BYTES + (size_t)rx_n * 8u;
  if (rx_n > WRK_FRAME_WORDS_MAX || !ensure_buf(&ctx->rx_buf[peer], &ctx->rx_cap[peer], rlen))
    return 0;
  xf->rx_active = 1;
  xf->rx_len = rlen;
  xf->rx_words = rx_n;
  xf->rx_dst = rx_w;
  return 1;
}

static NetRes wrk_net_exchange(NetCtx *ctx, WrkMsgType msg_type, uint16_t phase, uint32_t seq,
                               const uint64_t *const tx_w[WRK_N_MAX], const uint32_t tx_n[WRK_N_MAX],
                               uint64_t *const rx_w[WRK_N_MAX], const uint32_t rx_n[WRK_N_MAX],
                               int *timed_out) {
  PeerXfer xf[WRK_N_MAX];
  uint64_t deadline = now_ms() + ctx->cfg.timeout_ms;
  uint32_t j;
  NetRes r = net_ok();
  *timed_out = 0;
  memset(xf, 0, sizeof xf);
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    if (!prep_peer_tx(ctx, j, msg_type, phase, seq, tx_w[j], tx_n[j], &xf[j]) ||
        !prep_peer_rx(ctx, j, rx_w[j], rx_n[j], &xf[j]))
      return net_local("out of memory");
  }
  while (r.status == NET_OK) {
    struct pollfd pfds[WRK_N_MAX];
    uint32_t pmap[WRK_N_MAX];
    nfds_t npfds = 0;
    uint64_t now = now_ms();
    int prc;
    nfds_t k;
    for (j = 0; j < ctx->cfg.n; j++) {
      short ev = 0;
      if (j == ctx->cfg.me)
        continue;
      if (xf[j].tx_active && xf[j].tx_off < xf[j].tx_len)
        ev |= POLLOUT;
      if (xf[j].rx_active && xf[j].rx_off < xf[j].rx_len)
        ev |= POLLIN;
      if (ev != 0) {
        pfds[npfds].fd = ctx->peer_fd[j];
        pfds[npfds].events = ev;
        pfds[npfds].revents = 0;
        pmap[npfds] = j;
        npfds++;
      }
    }
    if (npfds == 0)
      break;
    if (now >= deadline) {
      *timed_out = 1;
      r = net_invalid("late", "timeout");
      break;
    }
    prc = poll(pfds, npfds, (int)(deadline - now));
    if (prc == 0) {
      *timed_out = 1;
      r = net_invalid("late", "timeout");
      break;
    }
    if (prc < 0 && errno != EINTR) {
      r = net_invalid("malformed", "lost_link");
      break;
    }
    for (k = 0; prc > 0 && k < npfds && r.status == NET_OK; k++) {
      uint32_t p = pmap[k];
      short rev = pfds[k].revents;
      if ((rev & (POLLIN | POLLHUP | POLLERR)) != 0 && xf[p].rx_active && xf[p].rx_off < xf[p].rx_len)
        r = step_xfer_rx(ctx, p, &xf[p], msg_type, phase, seq);
      if (r.status == NET_OK && (rev & (POLLOUT | POLLERR | POLLHUP)) != 0 &&
          xf[p].tx_active && xf[p].tx_off < xf[p].tx_len)
        r = step_xfer_tx(ctx, p, &xf[p]);
    }
  }
  for (j = 0; j < ctx->cfg.n; j++) {
    if (xf[j].tx_len > 0u)
      wrk_zero(ctx->tx_buf[j], xf[j].tx_len);
    if (xf[j].rx_len > 0u)
      wrk_zero(ctx->rx_buf[j], xf[j].rx_len);
  }
  return r;
}

static NetRes net_late_wasm(NetCtx *ctx, uint32_t phase) {
  Blk128 zb;
  WrkCode vc;
  blk_zero(&zb);
  if (phase == 1u) {
    Pt1 zp;
    Pt1 out_b;
    Blk128 out_k;
    uint32_t peer = ctx->cfg.me == 0u ? 1u : 0u;
    memset(&zp, 0, sizeof zp);
    vc = call_base_ot_recv(&ctx->party, 1u, 1u, &ctx->party.seed_ot, &ctx->cfg.sid,
                           ctx->cfg.me, ctx->cfg.n, peer, 0u, 0u, &zp, &out_b, &out_k);
    return net_from_wrk(vc);
  }
  if (phase == 2u) {
    vc = call_ot_check_verify(&ctx->party, 2u, 1u, &ctx->party.delta, &zb, &zb, &zb);
    return net_from_wrk(vc);
  }
  vc = call_open_verify(&ctx->party, phase, 1u, &ctx->party.delta, &zb, 0u, &zb);
  return net_from_wrk(vc);
}

static NetRes exchange_checked(NetCtx *ctx, WrkMsgType msg_type, uint16_t phase, uint32_t seq,
                               const uint64_t *const tx_w[WRK_N_MAX], const uint32_t tx_n[WRK_N_MAX],
                               uint64_t *const rx_w[WRK_N_MAX], const uint32_t rx_n[WRK_N_MAX]) {
  int timed_out = 0;
  NetRes r = wrk_net_exchange(ctx, msg_type, phase, seq, tx_w, tx_n, rx_w, rx_n, &timed_out);
  if (timed_out)
    return net_late_wasm(ctx, (uint32_t)phase);
  return r;
}

/* ---- Stage 1: Real Chou-Orlandi Base OT over TCP ---- */

static NetRes run_net_stage1(NetCtx *ctx) {
  Pt1 peer_a[WRK_N_MAX];
  uint64_t tx_pub[16];
  uint64_t rx_pub[WRK_N_MAX][16];
  const uint64_t *tx_ptrs[WRK_N_MAX];
  uint64_t *rx_ptrs[WRK_N_MAX];
  uint32_t tx_lens[WRK_N_MAX];
  uint32_t rx_lens[WRK_N_MAX];
  uint32_t j;
  uint32_t c;
  NetRes r;
  if (ctx->cfg.has_fixture)
    return net_ok();
  memset(peer_a, 0, sizeof peer_a);
  memset(tx_ptrs, 0, sizeof tx_ptrs);
  memset(rx_ptrs, 0, sizeof rx_ptrs);
  memset(tx_lens, 0, sizeof tx_lens);
  memset(rx_lens, 0, sizeof rx_lens);
  pack_pt1(tx_pub, &ctx->party.a_pub);
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    tx_ptrs[j] = tx_pub;
    tx_lens[j] = 16u;
    rx_ptrs[j] = rx_pub[j];
    rx_lens[j] = 16u;
  }
  r = exchange_checked(ctx, WRK_MSG_BASE_OT_PUB, 1u, 0u, tx_ptrs, tx_lens, rx_ptrs, rx_lens);
  if (r.status != NET_OK)
    return r;
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j != ctx->cfg.me)
      unpack_pt1(rx_pub[j], &peer_a[j]);
  }
  for (c = 0; c < WRK_KAPPA; c++) {
    uint64_t tx_b[WRK_N_MAX][16];
    uint64_t rx_b[WRK_N_MAX][16];
    uint32_t choice = blk_bit(ctx->party.delta, c);
    for (j = 0; j < ctx->cfg.n; j++) {
      Pt1 my_b;
      Blk128 my_kd;
      WrkCode vc;
      if (j == ctx->cfg.me)
        continue;
      vc = call_base_ot_recv(&ctx->party, 1u, 0u, &ctx->party.seed_ot, &ctx->cfg.sid,
                             ctx->cfg.me, ctx->cfg.n, j, c, choice, &peer_a[j], &my_b, &my_kd);
      if (vc != WRK_OK) {
        wrk_zero(&my_kd, sizeof my_kd);
        return net_from_wrk(vc);
      }
      ctx->party.ot_kd[j][c] = my_kd;
      wrk_zero(&my_kd, sizeof my_kd);
      pack_pt1(tx_b[j], &my_b);
      tx_ptrs[j] = tx_b[j];
      rx_ptrs[j] = rx_b[j];
    }
    r = exchange_checked(ctx, WRK_MSG_BASE_OT_B, 1u, c, tx_ptrs, tx_lens, rx_ptrs, rx_lens);
    wrk_zero(tx_b, sizeof tx_b);
    if (r.status != NET_OK) {
      wrk_zero(rx_b, sizeof rx_b);
      return r;
    }
    for (j = 0; j < ctx->cfg.n; j++) {
      Pt1 peer_b;
      Blk128 k0;
      Blk128 k1;
      WrkCode vc;
      if (j == ctx->cfg.me)
        continue;
      unpack_pt1(rx_b[j], &peer_b);
      vc = call_base_ot_send(&ctx->party, 1u, 0u, &ctx->party.a_sec, &ctx->party.a_pub,
                             &ctx->party.aa_pub, &ctx->cfg.sid, ctx->cfg.me, ctx->cfg.n,
                             j, c, &peer_b, &k0, &k1);
      if (vc != WRK_OK) {
        wrk_zero(&k0, sizeof k0);
        wrk_zero(&k1, sizeof k1);
        wrk_zero(rx_b, sizeof rx_b);
        return net_from_wrk(vc);
      }
      ctx->party.ot_k0[j][c] = k0;
      ctx->party.ot_k1[j][c] = k1;
      wrk_zero(&k0, sizeof k0);
      wrk_zero(&k1, sizeof k1);
    }
    wrk_zero(rx_b, sizeof rx_b);
  }
  return net_ok();
}

/* ---- Stage 2: KOS15 Correlated OT Extension ---- */

typedef struct {
  uint32_t n_need;
  uint32_t data_chunks;
  uint32_t n_chunks;
  uint32_t total_rows;
  uint32_t data_batches;
  Blk128 *x_chunks;
  Blk128 padding[WRK_N_MAX][4];
  Blk128 *t_cols[WRK_N_MAX];
  Blk128 *q_cols[WRK_N_MAX];
  Blk128 *t_rows[WRK_N_MAX];
  Blk128 *q_rows[WRK_N_MAX];
  uint64_t *u_tx[WRK_N_MAX];
  uint64_t *u_rx[WRK_N_MAX];
} KosBufs;

static void kos_bufs_free(KosBufs *kb, uint32_t n) {
  uint32_t j;
  size_t rows_bytes = (size_t)kb->total_rows * sizeof(Blk128);
  size_t u_bytes = (size_t)kb->n_chunks * 4u * sizeof(uint64_t);
  if (kb->x_chunks != NULL)
    wrk_zero(kb->x_chunks, (size_t)kb->data_chunks * sizeof(Blk128));
  free(kb->x_chunks);
  for (j = 0; j < n; j++) {
    if (kb->t_cols[j] != NULL)
      wrk_zero(kb->t_cols[j], rows_bytes);
    if (kb->q_cols[j] != NULL)
      wrk_zero(kb->q_cols[j], rows_bytes);
    if (kb->t_rows[j] != NULL)
      wrk_zero(kb->t_rows[j], rows_bytes);
    if (kb->q_rows[j] != NULL)
      wrk_zero(kb->q_rows[j], rows_bytes);
    if (kb->u_tx[j] != NULL)
      wrk_zero(kb->u_tx[j], u_bytes);
    if (kb->u_rx[j] != NULL)
      wrk_zero(kb->u_rx[j], u_bytes);
    free(kb->t_cols[j]);
    free(kb->q_cols[j]);
    free(kb->t_rows[j]);
    free(kb->q_rows[j]);
    free(kb->u_tx[j]);
    free(kb->u_rx[j]);
  }
  wrk_zero(kb, sizeof *kb);
}

static int kos_bufs_alloc(KosBufs *kb, uint32_t me, uint32_t n, uint32_t n_need) {
  uint32_t j;
  memset(kb, 0, sizeof *kb);
  kb->n_need = n_need;
  kb->data_chunks = (n_need + 127u) / 128u;
  kb->n_chunks = kb->data_chunks + 1u;
  kb->total_rows = kb->n_chunks * 128u;
  kb->data_batches = (n_need + 3u) / 4u;
  kb->x_chunks = calloc(kb->data_chunks, sizeof(Blk128));
  if (kb->x_chunks == NULL)
    return 0;
  for (j = 0; j < n; j++) {
    if (j == me)
      continue;
    kb->t_cols[j] = calloc(kb->total_rows, sizeof(Blk128));
    kb->q_cols[j] = calloc(kb->total_rows, sizeof(Blk128));
    kb->t_rows[j] = calloc(kb->total_rows, sizeof(Blk128));
    kb->q_rows[j] = calloc(kb->total_rows, sizeof(Blk128));
    kb->u_tx[j] = calloc((size_t)kb->n_chunks * 4u, sizeof(uint64_t));
    kb->u_rx[j] = calloc((size_t)kb->n_chunks * 4u, sizeof(uint64_t));
    if (kb->t_cols[j] == NULL || kb->q_cols[j] == NULL || kb->t_rows[j] == NULL ||
        kb->q_rows[j] == NULL || kb->u_tx[j] == NULL || kb->u_rx[j] == NULL)
      return 0;
  }
  return 1;
}

static NetRes kos_run_cols(NetCtx *ctx, KosBufs *kb) {
  const uint64_t *tx_ptrs[WRK_N_MAX];
  uint64_t *rx_ptrs[WRK_N_MAX];
  uint32_t tx_lens[WRK_N_MAX];
  uint32_t rx_lens[WRK_N_MAX];
  uint32_t col;
  uint32_t j;
  memset(tx_ptrs, 0, sizeof tx_ptrs);
  memset(rx_ptrs, 0, sizeof rx_ptrs);
  memset(tx_lens, 0, sizeof tx_lens);
  memset(rx_lens, 0, sizeof rx_lens);
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    tx_ptrs[j] = kb->u_tx[j];
    rx_ptrs[j] = kb->u_rx[j];
    tx_lens[j] = kb->n_chunks * 4u;
    rx_lens[j] = kb->n_chunks * 4u;
  }
  for (col = 0; col < WRK_KAPPA; col++) {
    NetRes r;
    uint32_t dbit = blk_bit(ctx->party.delta, col);
    for (j = 0; j < ctx->cfg.n; j++) {
      uint32_t ch;
      if (j == ctx->cfg.me)
        continue;
      for (ch = 0; ch < kb->n_chunks; ch += 4u) {
        Blk128 x4[4];
        Blk128 t4[4];
        Blk128 u4[4];
        uint32_t k;
        WrkCode vc;
        memset(x4, 0, sizeof x4);
        for (k = 0; k < 4u && ch + k < kb->n_chunks; k++)
          x4[k] = (ch + k == kb->data_chunks) ? kb->padding[j][0] : kb->x_chunks[ch + k];
        vc = call_ot_ext_recv_col4(&ctx->party, 2u, 0u, &ctx->cfg.sid, col, ch >> 2u,
                                   &ctx->party.ot_k0[j][col], &ctx->party.ot_k1[j][col],
                                   x4, t4, u4);
        wrk_zero(x4, sizeof x4);
        if (vc != WRK_OK) {
          wrk_zero(t4, sizeof t4);
          return net_from_wrk(vc);
        }
        for (k = 0; k < 4u && ch + k < kb->n_chunks; k++) {
          kb->t_cols[j][(ch + k) * 128u + col] = t4[k];
          pack_blk(&kb->u_tx[j][(ch + k) * 4u], &u4[k]);
        }
        wrk_zero(t4, sizeof t4);
      }
    }
    r = exchange_checked(ctx, WRK_MSG_KOS_U, 2u, col, tx_ptrs, tx_lens, rx_ptrs, rx_lens);
    if (r.status != NET_OK)
      return r;
    for (j = 0; j < ctx->cfg.n; j++) {
      uint32_t ch;
      if (j == ctx->cfg.me)
        continue;
      for (ch = 0; ch < kb->n_chunks; ch += 4u) {
        Blk128 u4[4];
        Blk128 q4[4];
        uint32_t k;
        WrkCode vc;
        memset(u4, 0, sizeof u4);
        for (k = 0; k < 4u && ch + k < kb->n_chunks; k++)
          unpack_blk(&kb->u_rx[j][(ch + k) * 4u], &u4[k]);
        vc = call_ot_ext_send_col4(&ctx->party, 2u, 0u, &ctx->cfg.sid, col, ch >> 2u,
                                   dbit, &ctx->party.ot_kd[j][col], u4, q4);
        if (vc != WRK_OK) {
          wrk_zero(q4, sizeof q4);
          return net_from_wrk(vc);
        }
        for (k = 0; k < 4u && ch + k < kb->n_chunks; k++)
          kb->q_cols[j][(ch + k) * 128u + col] = q4[k];
        wrk_zero(q4, sizeof q4);
      }
    }
  }
  return net_ok();
}

static NetRes kos_run_check(NetCtx *ctx, KosBufs *kb) {
  Blk128 chi_send[WRK_N_MAX];
  Blk128 chi_recv[WRK_N_MAX];
  Blk128 acc_q[WRK_N_MAX];
  uint64_t tx_chi[WRK_N_MAX][4];
  uint64_t rx_chi[WRK_N_MAX][4];
  uint64_t tx_chk[WRK_N_MAX][8];
  uint64_t rx_chk[WRK_N_MAX][8];
  const uint64_t *tx_ptrs[WRK_N_MAX];
  uint64_t *rx_ptrs[WRK_N_MAX];
  uint32_t tx_lens[WRK_N_MAX];
  uint32_t rx_lens[WRK_N_MAX];
  uint32_t j;
  NetRes r;
  memset(chi_send, 0, sizeof chi_send);
  memset(chi_recv, 0, sizeof chi_recv);
  memset(acc_q, 0, sizeof acc_q);
  memset(tx_ptrs, 0, sizeof tx_ptrs);
  memset(rx_ptrs, 0, sizeof rx_ptrs);
  memset(tx_lens, 0, sizeof tx_lens);
  memset(rx_lens, 0, sizeof rx_lens);
  for (j = 0; j < ctx->cfg.n; j++) {
    Blk128 samp[4];
    WrkCode vc;
    if (j == ctx->cfg.me)
      continue;
    vc = call_sample_block(&ctx->party, &ctx->party.seed_pre, WRK_TAG_KOS_CHI, j, samp);
    if (vc != WRK_OK)
      return net_from_wrk(vc);
    chi_send[j] = samp[0];
    pack_blk(tx_chi[j], &chi_send[j]);
    tx_ptrs[j] = tx_chi[j];
    rx_ptrs[j] = rx_chi[j];
    tx_lens[j] = 4u;
    rx_lens[j] = 4u;
  }
  r = exchange_checked(ctx, WRK_MSG_KOS_CHI_SEED, 2u, 0u, tx_ptrs, tx_lens, rx_ptrs, rx_lens);
  if (r.status != NET_OK)
    return r;
  for (j = 0; j < ctx->cfg.n; j++) {
    Blk128 acc_x;
    Blk128 acc_t;
    Blk128 dummy_x;
    uint32_t b;
    if (j == ctx->cfg.me)
      continue;
    unpack_blk(rx_chi[j], &chi_recv[j]);
    blk_zero(&acc_x);
    blk_zero(&acc_t);
    blk_zero(&dummy_x);
    for (b = 0; b < kb->data_batches + 32u; b++) {
      uint32_t is_pad = b >= kb->data_batches ? 1u : 0u;
      uint32_t bidx = is_pad ? b - kb->data_batches : b;
      uint32_t base = is_pad ? (kb->data_chunks * 128u + bidx * 4u) : (b * 4u);
      uint32_t xb4 = is_pad ? x_bits4_at(kb->padding[j], bidx * 4u) : x_bits4_at(kb->x_chunks, b * 4u);
      WrkCode vr = call_ot_check_step(&ctx->party, &ctx->cfg.sid, &chi_recv[j], bidx, is_pad, 0u, xb4,
                                      &kb->t_rows[j][base], &kb->t_rows[j][base + 1u],
                                      &kb->t_rows[j][base + 2u], &kb->t_rows[j][base + 3u],
                                      &acc_x, &acc_t, &acc_x, &acc_t);
      WrkCode vs = call_ot_check_step(&ctx->party, &ctx->cfg.sid, &chi_send[j], bidx, is_pad, 1u, 0u,
                                      &kb->q_rows[j][base], &kb->q_rows[j][base + 1u],
                                      &kb->q_rows[j][base + 2u], &kb->q_rows[j][base + 3u],
                                      &dummy_x, &acc_q[j], &dummy_x, &acc_q[j]);
      if (vr != WRK_OK)
        return net_from_wrk(vr);
      if (vs != WRK_OK)
        return net_from_wrk(vs);
    }
    pack_blk(&tx_chk[j][0], &acc_x);
    pack_blk(&tx_chk[j][4], &acc_t);
    tx_ptrs[j] = tx_chk[j];
    rx_ptrs[j] = rx_chk[j];
    tx_lens[j] = 8u;
    rx_lens[j] = 8u;
  }
  r = exchange_checked(ctx, WRK_MSG_KOS_CHECK, 2u, 0u, tx_ptrs, tx_lens, rx_ptrs, rx_lens);
  if (r.status != NET_OK)
    return r;
  for (j = 0; j < ctx->cfg.n; j++) {
    Blk128 px;
    Blk128 pt;
    WrkCode vc;
    if (j == ctx->cfg.me)
      continue;
    unpack_blk(&rx_chk[j][0], &px);
    unpack_blk(&rx_chk[j][4], &pt);
    vc = call_ot_check_verify(&ctx->party, 2u, 0u, &ctx->party.delta, &acc_q[j], &px, &pt);
    if (vc != WRK_OK)
      return net_from_wrk(vc);
  }
  wrk_zero(acc_q, sizeof acc_q);
  return net_ok();
}

static void copy_kos_results(NetCtx *ctx, const KosBufs *kb, uint32_t n_eff) {
  uint32_t j;
  uint32_t r_idx;
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    for (r_idx = 0; r_idx < n_eff; r_idx++) {
      ctx->party.abits[r_idx].mac.b[j] = kb->t_rows[j][r_idx];
      ctx->party.abits[r_idx].key.b[j] = kb->q_rows[j][r_idx];
    }
  }
}

static NetRes run_net_stage2(NetCtx *ctx) {
  uint32_t n_eff = ctx->n_need > 0u ? ctx->n_need : 1u;
  KosBufs kb;
  uint32_t ch;
  uint32_t r_idx;
  uint32_t j;
  NetRes r;
  ctx->party.abits = calloc(n_eff, sizeof(ABit));
  ctx->party.nabits = n_eff;
  if (ctx->party.abits == NULL)
    return net_local("out of memory");
  if (!kos_bufs_alloc(&kb, ctx->cfg.me, ctx->cfg.n, n_eff)) {
    kos_bufs_free(&kb, ctx->cfg.n);
    return net_local("out of memory");
  }
  for (ch = 0; ch < kb.data_chunks; ch += 4u) {
    Blk128 blk4[4];
    uint32_t k;
    WrkCode vc = call_sample_block(&ctx->party, &ctx->party.seed_pre, WRK_TAG_BITS, ch / 4u, blk4);
    if (vc != WRK_OK) {
      wrk_zero(blk4, sizeof blk4);
      kos_bufs_free(&kb, ctx->cfg.n);
      return net_from_wrk(vc);
    }
    for (k = 0; k < 4u && ch + k < kb.data_chunks; k++)
      kb.x_chunks[ch + k] = blk4[k];
    wrk_zero(blk4, sizeof blk4);
  }
  for (r_idx = 0; r_idx < n_eff; r_idx++)
    ctx->party.abits[r_idx].bit = blk_bit(kb.x_chunks[r_idx >> 7u], r_idx & 127u);
  for (j = 0; j < ctx->cfg.n; j++) {
    WrkCode vc;
    if (j == ctx->cfg.me)
      continue;
    vc = call_sample_block(&ctx->party, &ctx->party.seed_pre, WRK_TAG_KOS_PAD, j, kb.padding[j]);
    if (vc != WRK_OK) {
      kos_bufs_free(&kb, ctx->cfg.n);
      return net_from_wrk(vc);
    }
  }
  r = kos_run_cols(ctx, &kb);
  if (r.status != NET_OK) {
    kos_bufs_free(&kb, ctx->cfg.n);
    return r;
  }
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    for (ch = 0; ch < kb.n_chunks; ch++) {
      if (!transpose_128x128(&ctx->party, &kb.t_cols[j][ch * 128u], &kb.t_rows[j][ch * 128u]) ||
          !transpose_128x128(&ctx->party, &kb.q_cols[j][ch * 128u], &kb.q_rows[j][ch * 128u])) {
        kos_bufs_free(&kb, ctx->cfg.n);
        return net_local("transpose engine error");
      }
    }
  }
  r = kos_run_check(ctx, &kb);
  if (r.status == NET_OK)
    copy_kos_results(ctx, &kb, n_eff);
  kos_bufs_free(&kb, ctx->cfg.n);
  return r;
}

/* ---- Stage 3: HaAND + LaAND + Commit/Open Coin + Bucketing ---- */

typedef struct {
  uint32_t n_raw;
  ATriple *raw;
  PeerBits *s_bits;
  PeerBits *t_bits;
  uint32_t *e_my;
  Blk128 *ly;
  Blk128 *lz;
  PeerBlks *s_blks;
  PeerBlks *t_blks;
  PeerBlks *com0s;
  PeerBlks *com1s;
  PeerBlks *phis;
  uint32_t *perm;
} Stage3Bufs;

static void s3_bufs_free(Stage3Bufs *b) {
  if (b->raw != NULL)
    wrk_zero(b->raw, (size_t)b->n_raw * sizeof(ATriple));
  if (b->s_bits != NULL)
    wrk_zero(b->s_bits, (size_t)b->n_raw * sizeof(PeerBits));
  if (b->t_bits != NULL)
    wrk_zero(b->t_bits, (size_t)b->n_raw * sizeof(PeerBits));
  if (b->e_my != NULL)
    wrk_zero(b->e_my, (size_t)b->n_raw * sizeof(uint32_t));
  if (b->ly != NULL)
    wrk_zero(b->ly, (size_t)b->n_raw * sizeof(Blk128));
  if (b->lz != NULL)
    wrk_zero(b->lz, (size_t)b->n_raw * sizeof(Blk128));
  if (b->s_blks != NULL)
    wrk_zero(b->s_blks, (size_t)b->n_raw * sizeof(PeerBlks));
  if (b->t_blks != NULL)
    wrk_zero(b->t_blks, (size_t)b->n_raw * sizeof(PeerBlks));
  if (b->com0s != NULL)
    wrk_zero(b->com0s, (size_t)b->n_raw * sizeof(PeerBlks));
  if (b->com1s != NULL)
    wrk_zero(b->com1s, (size_t)b->n_raw * sizeof(PeerBlks));
  if (b->phis != NULL)
    wrk_zero(b->phis, (size_t)b->n_raw * sizeof(PeerBlks));
  free(b->raw);
  free(b->s_bits);
  free(b->t_bits);
  free(b->e_my);
  free(b->ly);
  free(b->lz);
  free(b->s_blks);
  free(b->t_blks);
  free(b->com0s);
  free(b->com1s);
  free(b->phis);
  free(b->perm);
  memset(b, 0, sizeof *b);
}

static int s3_bufs_alloc(Stage3Bufs *b, uint32_t n_raw) {
  memset(b, 0, sizeof *b);
  b->n_raw = n_raw;
  b->raw = calloc(n_raw, sizeof(ATriple));
  b->s_bits = calloc(n_raw, sizeof(PeerBits));
  b->t_bits = calloc(n_raw, sizeof(PeerBits));
  b->e_my = calloc(n_raw, sizeof(uint32_t));
  b->ly = calloc(n_raw, sizeof(Blk128));
  b->lz = calloc(n_raw, sizeof(Blk128));
  b->s_blks = calloc(n_raw, sizeof(PeerBlks));
  b->t_blks = calloc(n_raw, sizeof(PeerBlks));
  b->com0s = calloc(n_raw, sizeof(PeerBlks));
  b->com1s = calloc(n_raw, sizeof(PeerBlks));
  b->phis = calloc(n_raw, sizeof(PeerBlks));
  b->perm = calloc(n_raw, sizeof(uint32_t));
  return b->raw != NULL && b->s_bits != NULL && b->t_bits != NULL && b->e_my != NULL &&
         b->ly != NULL && b->lz != NULL && b->s_blks != NULL && b->t_blks != NULL &&
         b->com0s != NULL && b->com1s != NULL && b->phis != NULL && b->perm != NULL;
}

static void free_word_vecs(uint64_t *vecs[WRK_N_MAX], uint32_t n, size_t count) {
  uint32_t j;
  for (j = 0; j < n; j++) {
    if (vecs[j] != NULL)
      wrk_zero(vecs[j], count * sizeof(uint64_t));
    free(vecs[j]);
    vecs[j] = NULL;
  }
}

static int alloc_word_vecs(uint64_t *vecs[WRK_N_MAX], uint32_t me, uint32_t n, size_t count) {
  uint32_t j;
  memset(vecs, 0, WRK_N_MAX * sizeof(uint64_t *));
  for (j = 0; j < n; j++) {
    if (j == me)
      continue;
    vecs[j] = calloc(count, sizeof(uint64_t));
    if (vecs[j] == NULL) {
      free_word_vecs(vecs, n, count);
      return 0;
    }
  }
  return 1;
}

static NetRes run_s3_ha(NetCtx *ctx, Stage3Bufs *b) {
  uint32_t cap = WRK_FRAME_WORDS_MAX;
  uint32_t max_cnt = b->n_raw < cap ? b->n_raw : cap;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t lens[WRK_N_MAX];
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t t;
  uint32_t j;
  NetRes r = net_ok();
  if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_cnt) ||
      !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_cnt)) {
    free_word_vecs(tx_v, ctx->cfg.n, max_cnt);
    return net_local("out of memory");
  }
  for (off = 0; off < b->n_raw && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = b->n_raw - off < cap ? b->n_raw - off : cap;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        uint32_t sb = 0u;
        uint32_t db = 0u;
        WrkCode vc = call_ha_and_send(&ctx->party, 3u, &ctx->cfg.sid, tix, ctx->cfg.me,
                                      ctx->cfg.n, j, &ctx->party.delta, b->raw[tix].y.bit,
                                      &b->raw[tix].x.key.b[j], &sb, &db);
        if (vc != WRK_OK) {
          r = net_from_wrk(vc);
          break;
        }
        b->s_bits[tix].bit[j] = sb;
        tx_v[j][k] = db;
      }
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt;
    }
    if (r.status == NET_OK)
      r = exchange_checked(ctx, WRK_MSG_HA_D_BIT, 3u, seq, tx_p, lens, rx_p, lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        uint32_t tb = 0u;
        WrkCode vc = call_ha_and_recv(&ctx->party, 3u, 0u, &ctx->cfg.sid, tix, ctx->cfg.me,
                                      ctx->cfg.n, j, b->raw[tix].x.bit,
                                      &b->raw[tix].x.mac.b[j], (uint32_t)rx_v[j][k], &tb);
        if (vc != WRK_OK) {
          r = net_from_wrk(vc);
          break;
        }
        b->t_bits[tix].bit[j] = tb;
      }
    }
  }
  for (t = 0; t < b->n_raw && r.status == NET_OK; t++) {
    uint32_t zb = 0u;
    WrkCode vc = call_ha_and_combine(&ctx->party, ctx->cfg.me, ctx->cfg.n,
                                     b->raw[t].x.bit, b->raw[t].y.bit,
                                     ctx->party.abits[t * 3u + 2u].bit,
                                     &b->s_bits[t], &b->t_bits[t], &zb, &b->e_my[t]);
    if (vc != WRK_OK)
      r = net_from_wrk(vc);
  }
  seq = 0u;
  for (off = 0; off < b->n_raw && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = b->n_raw - off < cap ? b->n_raw - off : cap;
    uint32_t k;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (j = 0; j < ctx->cfg.n; j++) {
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++)
        tx_v[j][k] = b->e_my[off + k];
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt;
    }
    r = exchange_checked(ctx, WRK_MSG_HA_E_BIT, 3u, seq, tx_p, lens, rx_p, lens);
    for (k = 0; k < cnt && r.status == NET_OK; k++) {
      uint32_t tix = off + k;
      uint32_t e_all = b->e_my[tix];
      WrkCode vc;
      for (j = 0; j < ctx->cfg.n; j++) {
        if (j == ctx->cfg.me)
          continue;
        if (rx_v[j][k] > 1u) {
          r = net_invalid("malformed", "bad_message");
          break;
        }
        e_all ^= (uint32_t)rx_v[j][k];
      }
      if (r.status != NET_OK)
        break;
      vc = call_abit_xor_const(&ctx->party, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                               e_all, &ctx->party.abits[tix * 3u + 2u], &b->raw[tix].z);
      if (vc == WRK_OK)
        vc = call_la_compute_l(&ctx->party, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                               &b->raw[tix].y, &b->ly[tix]);
      if (vc == WRK_OK)
        vc = call_la_compute_l(&ctx->party, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                               &b->raw[tix].z, &b->lz[tix]);
      if (vc != WRK_OK)
        r = net_from_wrk(vc);
    }
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_cnt);
  free_word_vecs(rx_v, ctx->cfg.n, max_cnt);
  return r;
}

static NetRes run_s3_la_check_d(NetCtx *ctx, Stage3Bufs *b) {
  uint32_t cap = WRK_FRAME_WORDS_MAX / 4u;
  uint32_t max_w = (b->n_raw < cap ? b->n_raw : cap) * 4u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t lens[WRK_N_MAX];
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t j;
  NetRes r = net_ok();
  if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_w) ||
      !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_w)) {
    free_word_vecs(tx_v, ctx->cfg.n, max_w);
    return net_local("out of memory");
  }
  for (off = 0; off < b->n_raw && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = b->n_raw - off < cap ? b->n_raw - off : cap;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        Blk128 sb;
        Blk128 db;
        WrkCode vc = call_la_check_send(&ctx->party, 3u, &ctx->cfg.sid, tix, ctx->cfg.me,
                                        ctx->cfg.n, j, &ctx->party.delta, &b->ly[tix],
                                        &b->raw[tix].x.key.b[j], &sb, &db);
        if (vc != WRK_OK) {
          r = net_from_wrk(vc);
          break;
        }
        b->s_blks[tix].b[j] = sb;
        pack_blk(&tx_v[j][k * 4u], &db);
      }
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt * 4u;
    }
    if (r.status == NET_OK)
      r = exchange_checked(ctx, WRK_MSG_LA_D_BLK, 3u, seq, tx_p, lens, rx_p, lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        Blk128 db;
        Blk128 tb;
        WrkCode vc;
        unpack_blk(&rx_v[j][k * 4u], &db);
        vc = call_la_check_recv(&ctx->party, 3u, 0u, &ctx->cfg.sid, tix, ctx->cfg.me,
                                ctx->cfg.n, j, b->raw[tix].x.bit, &b->raw[tix].x.mac.b[j],
                                &db, &tb);
        if (vc != WRK_OK) {
          r = net_from_wrk(vc);
          break;
        }
        b->t_blks[tix].b[j] = tb;
      }
    }
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static NetRes run_s3_la_commit_open(NetCtx *ctx, Stage3Bufs *b) {
  uint32_t cap_c = WRK_FRAME_WORDS_MAX / 8u;
  uint32_t cap_o = WRK_FRAME_WORDS_MAX / 4u;
  uint32_t max_w = (b->n_raw < cap_c ? b->n_raw : cap_c) * 8u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t lens[WRK_N_MAX];
  uint32_t t;
  uint32_t off;
  uint32_t seq;
  uint32_t j;
  NetRes r = net_ok();
  if ((b->n_raw < cap_o ? b->n_raw : cap_o) * 4u > max_w)
    max_w = (b->n_raw < cap_o ? b->n_raw : cap_o) * 4u;
  for (t = 0; t < b->n_raw; t++) {
    WrkCode vc = call_la_combine_phi(&ctx->party, ctx->cfg.me, ctx->cfg.n, b->raw[t].x.bit,
                                     &b->lz[t], &b->ly[t], &b->s_blks[t], &b->t_blks[t],
                                     &b->phis[t].b[ctx->cfg.me]);
    if (vc == WRK_OK)
      vc = call_commit(&ctx->party, &ctx->cfg.sid, 0u, t, ctx->cfg.me,
                       &b->phis[t].b[ctx->cfg.me], &b->com0s[t].b[ctx->cfg.me],
                       &b->com1s[t].b[ctx->cfg.me]);
    if (vc != WRK_OK)
      return net_from_wrk(vc);
  }
  if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_w) ||
      !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_w)) {
    free_word_vecs(tx_v, ctx->cfg.n, max_w);
    return net_local("out of memory");
  }
  /* Round 3D: LA_PHI_COMMIT (strict commit-before-open barrier across all n_raw) */
  seq = 0u;
  for (off = 0; off < b->n_raw && r.status == NET_OK; off += cap_c, seq++) {
    uint32_t cnt = b->n_raw - off < cap_c ? b->n_raw - off : cap_c;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (j = 0; j < ctx->cfg.n; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        pack_blk(&tx_v[j][k * 8u], &b->com0s[tix].b[ctx->cfg.me]);
        pack_blk(&tx_v[j][k * 8u + 4u], &b->com1s[tix].b[ctx->cfg.me]);
      }
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt * 8u;
    }
    r = exchange_checked(ctx, WRK_MSG_LA_PHI_COMMIT, 3u, seq, tx_p, lens, rx_p, lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++) {
        uint32_t tix = off + k;
        unpack_blk(&rx_v[j][k * 8u], &b->com0s[tix].b[j]);
        unpack_blk(&rx_v[j][k * 8u + 4u], &b->com1s[tix].b[j]);
      }
    }
  }
  /* Round 3E: LA_PHI_OPEN (only after ALL 3D commits have arrived) */
  seq = 0u;
  for (off = 0; off < b->n_raw && r.status == NET_OK; off += cap_o, seq++) {
    uint32_t cnt = b->n_raw - off < cap_o ? b->n_raw - off : cap_o;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (j = 0; j < ctx->cfg.n; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++)
        pack_blk(&tx_v[j][k * 4u], &b->phis[off + k].b[ctx->cfg.me]);
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt * 4u;
    }
    r = exchange_checked(ctx, WRK_MSG_LA_PHI_OPEN, 3u, seq, tx_p, lens, rx_p, lens);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t k;
      if (j == ctx->cfg.me)
        continue;
      for (k = 0; k < cnt; k++)
        unpack_blk(&rx_v[j][k * 4u], &b->phis[off + k].b[j]);
    }
  }
  for (t = 0; t < b->n_raw && r.status == NET_OK; t++) {
    WrkCode vc = call_la_verify(&ctx->party, 3u, 0u, &ctx->cfg.sid, t, ctx->cfg.n,
                                &b->com0s[t], &b->com1s[t], &b->phis[t]);
    if (vc != WRK_OK)
      r = net_from_wrk(vc);
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static NetRes run_s3_coin(NetCtx *ctx, Stage3Bufs *b) {
  PeerBlks rhos;
  PeerBlks c0s;
  PeerBlks c1s;
  Blk128 samp[4];
  Blk128 rho;
  uint64_t tx_c[8];
  uint64_t rx_c[WRK_N_MAX][8];
  uint64_t tx_o[4];
  uint64_t rx_o[WRK_N_MAX][4];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t lens[WRK_N_MAX];
  uint32_t j;
  WrkCode vc;
  NetRes r;
  memset(&rhos, 0, sizeof rhos);
  memset(&c0s, 0, sizeof c0s);
  memset(&c1s, 0, sizeof c1s);
  vc = call_sample_block(&ctx->party, &ctx->party.seed_pre, WRK_TAG_COIN, 0u, samp);
  if (vc != WRK_OK)
    return net_from_wrk(vc);
  rhos.b[ctx->cfg.me] = samp[0];
  vc = call_commit(&ctx->party, &ctx->cfg.sid, 1u, 0u, ctx->cfg.me, &rhos.b[ctx->cfg.me],
                   &c0s.b[ctx->cfg.me], &c1s.b[ctx->cfg.me]);
  if (vc != WRK_OK)
    return net_from_wrk(vc);
  pack_blk(&tx_c[0], &c0s.b[ctx->cfg.me]);
  pack_blk(&tx_c[4], &c1s.b[ctx->cfg.me]);
  memset(tx_p, 0, sizeof tx_p);
  memset(rx_p, 0, sizeof rx_p);
  memset(lens, 0, sizeof lens);
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    tx_p[j] = tx_c;
    rx_p[j] = rx_c[j];
    lens[j] = 8u;
  }
  /* Round 3F: COIN_COMMIT barrier */
  r = exchange_checked(ctx, WRK_MSG_COIN_COMMIT, 3u, 0u, tx_p, lens, rx_p, lens);
  if (r.status != NET_OK)
    return r;
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    unpack_blk(&rx_c[j][0], &c0s.b[j]);
    unpack_blk(&rx_c[j][4], &c1s.b[j]);
  }
  /* Round 3G: COIN_OPEN */
  pack_blk(tx_o, &rhos.b[ctx->cfg.me]);
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    tx_p[j] = tx_o;
    rx_p[j] = rx_o[j];
    lens[j] = 4u;
  }
  r = exchange_checked(ctx, WRK_MSG_COIN_OPEN, 3u, 0u, tx_p, lens, rx_p, lens);
  if (r.status != NET_OK)
    return r;
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j != ctx->cfg.me)
      unpack_blk(rx_o[j], &rhos.b[j]);
  }
  vc = call_coin_combine(&ctx->party, 3u, 0u, &ctx->cfg.sid, 0u, ctx->cfg.n, &c0s, &c1s, &rhos, &rho);
  if (vc != WRK_OK)
    return net_from_wrk(vc);
  if (!wrk_coin_permute(&ctx->party, &ctx->cfg.sid, &rho, b->n_raw, b->perm))
    return net_local("coin permute engine error");
  return net_ok();
}

static NetRes run_s3_bucket(NetCtx *ctx, Stage3Bufs *b) {
  uint32_t B = ctx->cfg.bucket_b;
  uint32_t num_ands = ctx->circ.num_ands;
  uint32_t a;
  if (B == 1u) {
    for (a = 0; a < num_ands; a++)
      ctx->triples[a] = b->raw[b->perm[a]];
    return net_ok();
  }
  {
    uint32_t step_cnt = B - 1u;
    uint32_t total = num_ands * step_cnt;
    uint32_t cap = WRK_FRAME_WORDS_MAX / 5u;
    uint32_t max_w = (total < cap ? total : cap) * 5u;
    uint64_t *tx_v[WRK_N_MAX];
    uint64_t *rx_v[WRK_N_MAX];
    const uint64_t *tx_p[WRK_N_MAX];
    uint64_t *rx_p[WRK_N_MAX];
    uint32_t lens[WRK_N_MAX];
    uint32_t off;
    uint32_t seq = 0u;
    uint32_t j;
    NetRes r = net_ok();
    for (a = 0; a < num_ands; a++)
      ctx->triples[a] = b->raw[b->perm[a * B]];
    if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_w) ||
        !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_w)) {
      free_word_vecs(tx_v, ctx->cfg.n, max_w);
      return net_local("out of memory");
    }
    for (off = 0; off < total && r.status == NET_OK; off += cap, seq++) {
      uint32_t cnt = total - off < cap ? total - off : cap;
      uint32_t idx;
      memset(tx_p, 0, sizeof tx_p);
      memset(rx_p, 0, sizeof rx_p);
      memset(lens, 0, sizeof lens);
      for (idx = 0; idx < cnt && r.status == NET_OK; idx++) {
        uint32_t item = off + idx;
        uint32_t ga = item / step_cnt;
        uint32_t sk = 1u + (item % step_cnt);
        ABit d_ab;
        if (!call_abit_xor(&ctx->party, &b->raw[b->perm[ga * B]].y,
                           &b->raw[b->perm[ga * B + sk]].y, &d_ab)) {
          r = net_local("abit_xor engine error");
          break;
        }
        for (j = 0; j < ctx->cfg.n; j++) {
          if (j == ctx->cfg.me)
            continue;
          tx_v[j][idx * 5u] = d_ab.bit;
          pack_blk(&tx_v[j][idx * 5u + 1u], &d_ab.mac.b[j]);
        }
        wrk_zero(&d_ab, sizeof d_ab);
      }
      for (j = 0; j < ctx->cfg.n; j++) {
        if (j == ctx->cfg.me)
          continue;
        tx_p[j] = tx_v[j];
        rx_p[j] = rx_v[j];
        lens[j] = cnt * 5u;
      }
      if (r.status == NET_OK)
        r = exchange_checked(ctx, WRK_MSG_BUCKET_OPEN, 3u, seq, tx_p, lens, rx_p, lens);
      for (idx = 0; idx < cnt && r.status == NET_OK; idx++) {
        uint32_t item = off + idx;
        uint32_t ga = item / step_cnt;
        uint32_t sk = 1u + (item % step_cnt);
        PeerBits obits;
        PeerBlks omacs;
        ATriple res;
        WrkCode vc;
        memset(&obits, 0, sizeof obits);
        memset(&omacs, 0, sizeof omacs);
        for (j = 0; j < ctx->cfg.n; j++) {
          if (j == ctx->cfg.me)
            continue;
          obits.bit[j] = (uint32_t)rx_v[j][idx * 5u];
          unpack_blk(&rx_v[j][idx * 5u + 1u], &omacs.b[j]);
        }
        vc = call_bucket_step(&ctx->party, 3u, 0u, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                              &ctx->triples[ga], &b->raw[b->perm[ga * B + sk]],
                              &obits, &omacs, &res);
        if (vc != WRK_OK) {
          r = net_from_wrk(vc);
          break;
        }
        ctx->triples[ga] = res;
        wrk_zero(&res, sizeof res);
      }
    }
    free_word_vecs(tx_v, ctx->cfg.n, max_w);
    free_word_vecs(rx_v, ctx->cfg.n, max_w);
    return r;
  }
}

static NetRes run_net_stage3(NetCtx *ctx) {
  Stage3Bufs b;
  uint32_t n_raw = ctx->circ.num_ands * ctx->cfg.bucket_b;
  uint32_t t;
  NetRes r;
  if (ctx->circ.num_ands == 0u)
    return net_ok();
  ctx->triples = calloc(ctx->circ.num_ands, sizeof(ATriple));
  if (ctx->triples == NULL)
    return net_local("out of memory");
  if (!s3_bufs_alloc(&b, n_raw)) {
    s3_bufs_free(&b);
    return net_local("out of memory");
  }
  for (t = 0; t < n_raw; t++) {
    b.raw[t].x = ctx->party.abits[ctx->abit_cur];
    b.raw[t].y = ctx->party.abits[ctx->abit_cur + 1u];
    ctx->abit_cur += 3u;
  }
  r = run_s3_ha(ctx, &b);
  if (r.status == NET_OK)
    r = run_s3_la_check_d(ctx, &b);
  if (r.status == NET_OK)
    r = run_s3_la_commit_open(ctx, &b);
  if (r.status == NET_OK)
    r = run_s3_coin(ctx, &b);
  if (r.status == NET_OK)
    r = run_s3_bucket(ctx, &b);
  s3_bufs_free(&b);
  return r;
}

/* ---- Stage 4: Wire Masks & Garbling ---- */

static NetRes garble_one_and(NetCtx *ctx, uint32_t a, BfGate gt, const ABit r_tbl[4]) {
  WrkCode vc = call_garble_and(&ctx->party, 4u, &ctx->cfg.sid, ctx->cfg.me, ctx->cfg.n, a,
                               &ctx->party.delta, &ctx->party.wires[gt.a].label0,
                               &ctx->party.wires[gt.b].label0, &ctx->party.wires[gt.out].label0,
                               r_tbl, &ctx->my_garbled[a]);
  return net_from_wrk(vc);
}

static NetRes run_s4_and_prep(NetCtx *ctx, const BfGate *and_gates) {
  uint32_t num_ands = ctx->circ.num_ands;
  uint32_t cap = WRK_FRAME_WORDS_MAX / 10u;
  uint32_t max_w = (num_ands < cap ? num_ands : cap) * 10u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t lens[WRK_N_MAX];
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t j;
  NetRes r = net_ok();
  if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_w) ||
      !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_w)) {
    free_word_vecs(tx_v, ctx->cfg.n, max_w);
    return net_local("out of memory");
  }
  for (off = 0; off < num_ands && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = num_ands - off < cap ? num_ands - off : cap;
    uint32_t k;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(lens, 0, sizeof lens);
    for (k = 0; k < cnt && r.status == NET_OK; k++) {
      BfGate gt = and_gates[off + k];
      ABit d_ab;
      ABit e_ab;
      if (!call_abit_xor(&ctx->party, &ctx->party.wires[gt.a].mask, &ctx->triples[off + k].x, &d_ab) ||
          !call_abit_xor(&ctx->party, &ctx->party.wires[gt.b].mask, &ctx->triples[off + k].y, &e_ab)) {
        wrk_zero(&d_ab, sizeof d_ab);
        wrk_zero(&e_ab, sizeof e_ab);
        r = net_local("abit_xor engine error");
        break;
      }
      for (j = 0; j < ctx->cfg.n; j++) {
        if (j == ctx->cfg.me)
          continue;
        tx_v[j][k * 10u + 0u] = d_ab.bit;
        tx_v[j][k * 10u + 1u] = e_ab.bit;
        pack_blk(&tx_v[j][k * 10u + 2u], &d_ab.mac.b[j]);
        pack_blk(&tx_v[j][k * 10u + 6u], &e_ab.mac.b[j]);
      }
      wrk_zero(&d_ab, sizeof d_ab);
      wrk_zero(&e_ab, sizeof e_ab);
    }
    for (j = 0; j < ctx->cfg.n; j++) {
      if (j == ctx->cfg.me)
        continue;
      tx_p[j] = tx_v[j];
      rx_p[j] = rx_v[j];
      lens[j] = cnt * 10u;
    }
    if (r.status == NET_OK)
      r = exchange_checked(ctx, WRK_MSG_AND_PREP_OPEN, 4u, seq, tx_p, lens, rx_p, lens);
    for (k = 0; k < cnt && r.status == NET_OK; k++) {
      uint32_t a = off + k;
      BfGate gt = and_gates[a];
      PeerBits d_bits;
      PeerBits e_bits;
      PeerBlks d_macs;
      PeerBlks e_macs;
      ABit r_tbl[4];
      WrkCode vc;
      memset(&d_bits, 0, sizeof d_bits);
      memset(&e_bits, 0, sizeof e_bits);
      memset(&d_macs, 0, sizeof d_macs);
      memset(&e_macs, 0, sizeof e_macs);
      for (j = 0; j < ctx->cfg.n; j++) {
        if (j == ctx->cfg.me)
          continue;
        d_bits.bit[j] = (uint32_t)rx_v[j][k * 10u + 0u];
        e_bits.bit[j] = (uint32_t)rx_v[j][k * 10u + 1u];
        unpack_blk(&rx_v[j][k * 10u + 2u], &d_macs.b[j]);
        unpack_blk(&rx_v[j][k * 10u + 6u], &e_macs.b[j]);
      }
      vc = call_and_prepare(&ctx->party, 4u, 0u, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                            &ctx->party.wires[gt.a].mask, &ctx->party.wires[gt.b].mask,
                            &ctx->party.wires[gt.out].mask, &ctx->triples[a],
                            &d_bits, &e_bits, &d_macs, &e_macs, r_tbl);
      if (vc != WRK_OK) {
        wrk_zero(r_tbl, sizeof r_tbl);
        r = net_from_wrk(vc);
        break;
      }
      if (ctx->cfg.me == 0u)
        memcpy(&ctx->eval_r[a * 4u], r_tbl, 4u * sizeof(ABit));
      if (ctx->cfg.me > 0u)
        r = garble_one_and(ctx, a, gt, r_tbl);
      wrk_zero(r_tbl, sizeof r_tbl);
    }
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static int alloc_p0_or_garbler_vecs(uint32_t me, uint32_t n, uint32_t max_w,
                                    uint64_t *tx_v[WRK_N_MAX], uint64_t *rx_v[WRK_N_MAX]) {
  memset(tx_v, 0, WRK_N_MAX * sizeof(uint64_t *));
  memset(rx_v, 0, WRK_N_MAX * sizeof(uint64_t *));
  if (me == 0u)
    return alloc_word_vecs(rx_v, 0u, n, max_w);
  tx_v[0] = calloc(max_w, sizeof(uint64_t));
  return tx_v[0] != NULL;
}

static NetRes run_s4_send_garbled(NetCtx *ctx) {
  uint32_t num_ands = ctx->circ.num_ands;
  uint32_t cap = WRK_FRAME_WORDS_MAX / 148u;
  uint32_t max_w = (num_ands < cap ? num_ands : cap) * 148u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t tx_n[WRK_N_MAX];
  uint32_t rx_n[WRK_N_MAX];
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t j;
  NetRes r = net_ok();
  if (!alloc_p0_or_garbler_vecs(ctx->cfg.me, ctx->cfg.n, max_w, tx_v, rx_v))
    return net_local("out of memory");
  for (off = 0; off < num_ands && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = num_ands - off < cap ? num_ands - off : cap;
    uint32_t k;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(tx_n, 0, sizeof tx_n);
    memset(rx_n, 0, sizeof rx_n);
    if (ctx->cfg.me > 0u) {
      for (k = 0; k < cnt; k++)
        pack_ggate(&tx_v[0][k * 148u], &ctx->my_garbled[off + k]);
      tx_p[0] = tx_v[0];
      tx_n[0] = cnt * 148u;
    }
    if (ctx->cfg.me == 0u) {
      for (j = 1u; j < ctx->cfg.n; j++) {
        rx_p[j] = rx_v[j];
        rx_n[j] = cnt * 148u;
      }
    }
    r = exchange_checked(ctx, WRK_MSG_GARBLED_GATE, 4u, seq, tx_p, tx_n, rx_p, rx_n);
    if (r.status == NET_OK && ctx->cfg.me == 0u) {
      for (j = 1u; j < ctx->cfg.n; j++) {
        for (k = 0; k < cnt; k++)
          unpack_ggate(&rx_v[j][k * 148u], &ctx->eval_garbled[(size_t)(off + k) * WRK_N_MAX + j]);
      }
    }
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static int alloc_s4_ctx(NetCtx *ctx, BfGate **and_gates) {
  *and_gates = NULL;
  if (ctx->circ.num_ands == 0u)
    return 1;
  *and_gates = calloc(ctx->circ.num_ands, sizeof(BfGate));
  if (ctx->cfg.me == 0u) {
    ctx->eval_r = calloc((size_t)ctx->circ.num_ands * 4u, sizeof(ABit));
    ctx->eval_garbled = calloc((size_t)ctx->circ.num_ands * WRK_N_MAX, sizeof(GarbGate));
    return *and_gates != NULL && ctx->eval_r != NULL && ctx->eval_garbled != NULL;
  }
  ctx->my_garbled = calloc(ctx->circ.num_ands, sizeof(GarbGate));
  return *and_gates != NULL && ctx->my_garbled != NULL;
}

static NetRes sample_wire_label0(NetCtx *ctx, uint32_t wire) {
  Blk128 samp[4];
  WrkCode vc;
  if (ctx->cfg.me == 0u)
    return net_ok();
  vc = call_sample_block(&ctx->party, &ctx->party.seed_garb, WRK_TAG_BITS, wire, samp);
  if (vc != WRK_OK) {
    wrk_zero(samp, sizeof samp);
    return net_from_wrk(vc);
  }
  ctx->party.wires[wire].label0 = samp[0];
  wrk_zero(samp, sizeof samp);
  return net_ok();
}

static NetRes run_net_stage4_gate(NetCtx *ctx, BfGate gt, BfGate *and_gates, uint32_t *and_idx) {
  if (gt.op == BF_XOR)
    return call_wire_xor(&ctx->party, &ctx->party.wires[gt.a], &ctx->party.wires[gt.b],
                         &ctx->party.wires[gt.out])
               ? net_ok()
               : net_local("wire_xor engine error");
  if (gt.op == BF_INV)
    return net_from_wrk(call_wire_inv(&ctx->party, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                                      &ctx->party.wires[gt.a], &ctx->party.wires[gt.out]));
  and_gates[(*and_idx)++] = gt;
  ctx->party.wires[gt.out].mask = ctx->party.abits[ctx->abit_cur++];
  return sample_wire_label0(ctx, gt.out);
}

static NetRes run_net_stage4(NetCtx *ctx) {
  BfGate *and_gates = NULL;
  uint32_t w;
  uint32_t g;
  uint32_t and_idx = 0u;
  NetRes r = net_ok();
  ctx->party.wires = calloc(ctx->circ.num_wires, sizeof(WrkWire));
  ctx->party.nwires = ctx->circ.num_wires;
  if (ctx->party.wires == NULL || !alloc_s4_ctx(ctx, &and_gates)) {
    free(and_gates);
    return net_local("out of memory");
  }
  for (w = 0; w < ctx->circ.num_in && r.status == NET_OK; w++) {
    ctx->party.wires[w].mask = ctx->party.abits[ctx->abit_cur++];
    r = sample_wire_label0(ctx, w);
  }
  for (g = 0; g < ctx->circ.num_gates && r.status == NET_OK; g++)
    r = run_net_stage4_gate(ctx, ctx->circ.gates[g], and_gates, &and_idx);
  if (r.status == NET_OK && ctx->circ.num_ands > 0u)
    r = run_s4_and_prep(ctx, and_gates);
  if (r.status == NET_OK && ctx->circ.num_ands > 0u)
    r = run_s4_send_garbled(ctx);
  free(and_gates);
  return r;
}

/* ---- Stage 5: Input Opening, Local Evaluation, Output Decoding ---- */

static uint32_t owner_wire_count(uint32_t num_in, uint32_t n, uint32_t owner) {
  if (owner >= num_in)
    return 0u;
  return (num_in - 1u - owner) / n + 1u;
}

static int alloc_owner_in_bufs(uint32_t cnt, PeerBits **bits_out, PeerBlks **macs_out) {
  *bits_out = NULL;
  *macs_out = NULL;
  if (cnt == 0u)
    return 1;
  *bits_out = calloc(cnt, sizeof(PeerBits));
  *macs_out = calloc(cnt, sizeof(PeerBlks));
  return *bits_out != NULL && *macs_out != NULL;
}

static void unpack_s5a_chunk(const NetCtx *ctx, uint32_t base, uint32_t cnt,
                             uint64_t *const rx_v[WRK_N_MAX], PeerBits *in_bits_all,
                             PeerBlks *in_macs_all) {
  uint32_t j;
  uint32_t k;
  for (j = 0; j < ctx->cfg.n; j++) {
    if (j == ctx->cfg.me)
      continue;
    for (k = 0; k < cnt; k++) {
      in_bits_all[base + k].bit[j] = (uint32_t)rx_v[j][k * 5u];
      unpack_blk(&rx_v[j][k * 5u + 1u], &in_macs_all[base + k].b[j]);
    }
  }
}

static NetRes run_s5_inputs(NetCtx *ctx, uint32_t *x_hat) {
  uint32_t owner_cnt[WRK_N_MAX];
  uint32_t max_cnt = 0u;
  uint32_t p;
  uint32_t j;
  uint32_t cap5a = WRK_FRAME_WORDS_MAX / 5u;
  uint32_t cap5b = WRK_FRAME_WORDS_MAX;
  uint32_t max_w;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t tx_n[WRK_N_MAX];
  uint32_t rx_n[WRK_N_MAX];
  PeerBits *in_bits_all = NULL;
  PeerBlks *in_macs_all = NULL;
  uint32_t seq;
  uint32_t idx;
  NetRes r = net_ok();
  for (p = 0; p < ctx->cfg.n; p++) {
    owner_cnt[p] = owner_wire_count(ctx->circ.num_in, ctx->cfg.n, p);
    if (owner_cnt[p] > max_cnt)
      max_cnt = owner_cnt[p];
  }
  if (max_cnt == 0u)
    return net_ok();
  max_w = (max_cnt < cap5a ? max_cnt : cap5a) * 5u;
  if (max_cnt > max_w)
    max_w = max_cnt < cap5b ? max_cnt : cap5b;
  if (!alloc_owner_in_bufs(owner_cnt[ctx->cfg.me], &in_bits_all, &in_macs_all)) {
    free(in_bits_all);
    free(in_macs_all);
    return net_local("out of memory");
  }
  if (!alloc_word_vecs(tx_v, ctx->cfg.me, ctx->cfg.n, max_w) ||
      !alloc_word_vecs(rx_v, ctx->cfg.me, ctx->cfg.n, max_w)) {
    free_word_vecs(tx_v, ctx->cfg.n, max_w);
    free(in_bits_all);
    free(in_macs_all);
    return net_local("out of memory");
  }
  /* Round 5A: INPUT_MASK_OPEN */
  for (seq = 0u; seq * cap5a < max_cnt && r.status == NET_OK; seq++) {
    uint32_t base = seq * cap5a;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(tx_n, 0, sizeof tx_n);
    memset(rx_n, 0, sizeof rx_n);
    for (j = 0; j < ctx->cfg.n; j++) {
      if (j == ctx->cfg.me)
        continue;
      if (base < owner_cnt[j]) {
        uint32_t cnt = owner_cnt[j] - base < cap5a ? owner_cnt[j] - base : cap5a;
        uint32_t k;
        for (k = 0; k < cnt; k++) {
          uint32_t w = j + (base + k) * ctx->cfg.n;
          tx_v[j][k * 5u] = ctx->party.wires[w].mask.bit;
          pack_blk(&tx_v[j][k * 5u + 1u], &ctx->party.wires[w].mask.mac.b[j]);
        }
        tx_p[j] = tx_v[j];
        tx_n[j] = cnt * 5u;
      }
      if (base < owner_cnt[ctx->cfg.me]) {
        uint32_t cnt = owner_cnt[ctx->cfg.me] - base < cap5a ? owner_cnt[ctx->cfg.me] - base : cap5a;
        rx_p[j] = rx_v[j];
        rx_n[j] = cnt * 5u;
      }
    }
    r = exchange_checked(ctx, WRK_MSG_INPUT_MASK_OPEN, 5u, seq, tx_p, tx_n, rx_p, rx_n);
    if (r.status == NET_OK && base < owner_cnt[ctx->cfg.me]) {
      uint32_t cnt = owner_cnt[ctx->cfg.me] - base < cap5a ? owner_cnt[ctx->cfg.me] - base : cap5a;
      unpack_s5a_chunk(ctx, base, cnt, rx_v, in_bits_all, in_macs_all);
    }
  }
  for (idx = 0; idx < owner_cnt[ctx->cfg.me] && r.status == NET_OK; idx++) {
    uint32_t w = ctx->cfg.me + idx * ctx->cfg.n;
    uint32_t own_bit = ctx->cfg.in_bits[idx] == '1' ? 1u : 0u;
    WrkCode vc = call_input_mask(&ctx->party, 5u, 0u, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                                 &ctx->party.wires[w].mask, own_bit,
                                 &in_bits_all[idx], &in_macs_all[idx], &x_hat[w]);
    if (vc != WRK_OK)
      r = net_from_wrk(vc);
  }
  /* Round 5B: INPUT_XHAT */
  for (seq = 0u; seq * cap5b < max_cnt && r.status == NET_OK; seq++) {
    uint32_t base = seq * cap5b;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(tx_n, 0, sizeof tx_n);
    memset(rx_n, 0, sizeof rx_n);
    for (j = 0; j < ctx->cfg.n; j++) {
      if (j == ctx->cfg.me)
        continue;
      if (base < owner_cnt[ctx->cfg.me]) {
        uint32_t cnt = owner_cnt[ctx->cfg.me] - base < cap5b ? owner_cnt[ctx->cfg.me] - base : cap5b;
        uint32_t k;
        for (k = 0; k < cnt; k++)
          tx_v[j][k] = x_hat[ctx->cfg.me + (base + k) * ctx->cfg.n];
        tx_p[j] = tx_v[j];
        tx_n[j] = cnt;
      }
      if (base < owner_cnt[j]) {
        uint32_t cnt = owner_cnt[j] - base < cap5b ? owner_cnt[j] - base : cap5b;
        rx_p[j] = rx_v[j];
        rx_n[j] = cnt;
      }
    }
    r = exchange_checked(ctx, WRK_MSG_INPUT_XHAT, 5u, seq, tx_p, tx_n, rx_p, rx_n);
    for (j = 0; j < ctx->cfg.n && r.status == NET_OK; j++) {
      uint32_t cnt;
      uint32_t k;
      if (j == ctx->cfg.me || base >= owner_cnt[j])
        continue;
      cnt = owner_cnt[j] - base < cap5b ? owner_cnt[j] - base : cap5b;
      for (k = 0; k < cnt; k++) {
        if (rx_v[j][k] > 1u) {
          r = net_invalid("malformed", "bad_message");
          break;
        }
        x_hat[j + (base + k) * ctx->cfg.n] = (uint32_t)rx_v[j][k];
      }
    }
  }
  if (in_bits_all != NULL)
    wrk_zero(in_bits_all, (size_t)owner_cnt[ctx->cfg.me] * sizeof(PeerBits));
  if (in_macs_all != NULL)
    wrk_zero(in_macs_all, (size_t)owner_cnt[ctx->cfg.me] * sizeof(PeerBlks));
  free(in_bits_all);
  free(in_macs_all);
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static NetRes pack_s5c_garbler(NetCtx *ctx, uint32_t off, uint32_t cnt, const uint32_t *x_hat,
                               uint64_t *dst) {
  uint32_t k;
  for (k = 0; k < cnt; k++) {
    Blk128 active;
    WrkCode vc = call_input_label(&ctx->party, 5u, ctx->cfg.me, ctx->cfg.n, &ctx->party.delta,
                                  &ctx->party.wires[off + k].label0, x_hat[off + k], &active);
    if (vc != WRK_OK) {
      wrk_zero(&active, sizeof active);
      return net_from_wrk(vc);
    }
    pack_blk(&dst[k * 4u], &active);
    wrk_zero(&active, sizeof active);
  }
  return net_ok();
}

static NetRes run_s5_labels(NetCtx *ctx, const uint32_t *x_hat) {
  uint32_t num_in = ctx->circ.num_in;
  uint32_t cap = WRK_FRAME_WORDS_MAX / 4u;
  uint32_t max_w = (num_in < cap ? num_in : cap) * 4u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t tx_n[WRK_N_MAX];
  uint32_t rx_n[WRK_N_MAX];
  uint32_t w;
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t j;
  NetRes r = net_ok();
  if (num_in == 0u)
    return net_ok();
  if (ctx->cfg.me == 0u) {
    for (w = 0; w < num_in; w++)
      ctx->party.wires[w].hat = x_hat[w];
  }
  if (!alloc_p0_or_garbler_vecs(ctx->cfg.me, ctx->cfg.n, max_w, tx_v, rx_v))
    return net_local("out of memory");
  for (off = 0; off < num_in && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = num_in - off < cap ? num_in - off : cap;
    uint32_t k;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(tx_n, 0, sizeof tx_n);
    memset(rx_n, 0, sizeof rx_n);
    if (ctx->cfg.me > 0u) {
      r = pack_s5c_garbler(ctx, off, cnt, x_hat, tx_v[0]);
      tx_p[0] = tx_v[0];
      tx_n[0] = cnt * 4u;
    }
    if (ctx->cfg.me == 0u) {
      for (j = 1u; j < ctx->cfg.n; j++) {
        rx_p[j] = rx_v[j];
        rx_n[j] = cnt * 4u;
      }
    }
    if (r.status == NET_OK)
      r = exchange_checked(ctx, WRK_MSG_INPUT_LABEL, 5u, seq, tx_p, tx_n, rx_p, rx_n);
    if (r.status == NET_OK && ctx->cfg.me == 0u) {
      for (j = 1u; j < ctx->cfg.n; j++) {
        for (k = 0; k < cnt; k++)
          unpack_blk(&rx_v[j][k * 4u], &ctx->party.wires[off + k].active.b[j]);
      }
    }
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static NetRes eval_one_gate(NetCtx *ctx, BfGate gt, uint32_t *and_idx) {
  uint32_t u_hat;
  uint32_t v_hat;
  uint32_t pq;
  GarbRow rows[7];
  uint32_t k;
  WrkCode vc;
  if (gt.op == BF_XOR)
    return call_wire_xor(&ctx->party, &ctx->party.wires[gt.a], &ctx->party.wires[gt.b],
                         &ctx->party.wires[gt.out])
               ? net_ok()
               : net_local("wire_xor engine error");
  if (gt.op == BF_INV)
    return net_from_wrk(call_wire_inv(&ctx->party, 0u, ctx->cfg.n, &ctx->party.delta,
                                      &ctx->party.wires[gt.a], &ctx->party.wires[gt.out]));
  u_hat = ctx->party.wires[gt.a].hat;
  v_hat = ctx->party.wires[gt.b].hat;
  if (u_hat > 1u || v_hat > 1u)
    return net_invalid("malformed", "bad_message");
  pq = (u_hat << 1u) | v_hat;
  memset(rows, 0, sizeof rows);
  for (k = 1u; k < ctx->cfg.n; k++)
    rows[k - 1u] = ctx->eval_garbled[(size_t)(*and_idx) * WRK_N_MAX + k].row[pq];
  vc = call_eval_and(&ctx->party, 5u, 0u, &ctx->cfg.sid, ctx->cfg.n, *and_idx,
                     &ctx->party.delta, u_hat, v_hat,
                     &ctx->party.wires[gt.a].active, &ctx->party.wires[gt.b].active,
                     &ctx->eval_r[(*and_idx) * 4u + pq], rows,
                     &ctx->party.wires[gt.out].hat, &ctx->party.wires[gt.out].active);
  wrk_zero(rows, sizeof rows);
  (*and_idx)++;
  return net_from_wrk(vc);
}

static NetRes run_s5_eval_local(NetCtx *ctx) {
  uint32_t g;
  uint32_t and_idx = 0u;
  NetRes r = net_ok();
  if (ctx->cfg.me != 0u)
    return net_ok();
  for (g = 0; g < ctx->circ.num_gates && r.status == NET_OK; g++)
    r = eval_one_gate(ctx, ctx->circ.gates[g], &and_idx);
  return r;
}

static NetRes decode_s5d_chunk(NetCtx *ctx, uint32_t off, uint32_t cnt,
                               uint64_t *const rx_v[WRK_N_MAX]) {
  uint32_t k;
  uint32_t j;
  for (k = 0; k < cnt; k++) {
    uint32_t wire = ctx->circ.num_wires - ctx->circ.num_out + off + k;
    PeerBits pbits;
    PeerBlks pmacs;
    uint32_t bit = 0u;
    WrkCode vc;
    memset(&pbits, 0, sizeof pbits);
    memset(&pmacs, 0, sizeof pmacs);
    for (j = 1u; j < ctx->cfg.n; j++) {
      pbits.bit[j] = (uint32_t)rx_v[j][k * 5u];
      unpack_blk(&rx_v[j][k * 5u + 1u], &pmacs.b[j]);
    }
    vc = call_output_decode(&ctx->party, 5u, 0u, ctx->cfg.n, &ctx->party.delta,
                            &ctx->party.wires[wire].mask, ctx->party.wires[wire].hat,
                            &pbits, &pmacs, &bit);
    if (vc != WRK_OK)
      return net_from_wrk(vc);
    ctx->out_str[off + k] = (bit & 1u) != 0u ? '1' : '0';
  }
  return net_ok();
}

static NetRes run_s5_output(NetCtx *ctx) {
  uint32_t num_out = ctx->circ.num_out;
  uint32_t cap = WRK_FRAME_WORDS_MAX / 5u;
  uint32_t max_w = (num_out < cap ? num_out : cap) * 5u;
  uint64_t *tx_v[WRK_N_MAX];
  uint64_t *rx_v[WRK_N_MAX];
  const uint64_t *tx_p[WRK_N_MAX];
  uint64_t *rx_p[WRK_N_MAX];
  uint32_t tx_n[WRK_N_MAX];
  uint32_t rx_n[WRK_N_MAX];
  uint32_t off;
  uint32_t seq = 0u;
  uint32_t j;
  NetRes r = net_ok();
  ctx->out_str = ctx->cfg.me == 0u ? calloc((size_t)num_out + 1u, 1u) : NULL;
  if (ctx->cfg.me == 0u && ctx->out_str == NULL)
    return net_local("out of memory");
  if (num_out == 0u)
    return net_ok();
  if (!alloc_p0_or_garbler_vecs(ctx->cfg.me, ctx->cfg.n, max_w, tx_v, rx_v))
    return net_local("out of memory");
  for (off = 0; off < num_out && r.status == NET_OK; off += cap, seq++) {
    uint32_t cnt = num_out - off < cap ? num_out - off : cap;
    uint32_t k;
    memset(tx_p, 0, sizeof tx_p);
    memset(rx_p, 0, sizeof rx_p);
    memset(tx_n, 0, sizeof tx_n);
    memset(rx_n, 0, sizeof rx_n);
    if (ctx->cfg.me > 0u) {
      for (k = 0; k < cnt; k++) {
        uint32_t wire = ctx->circ.num_wires - num_out + off + k;
        tx_v[0][k * 5u] = ctx->party.wires[wire].mask.bit;
        pack_blk(&tx_v[0][k * 5u + 1u], &ctx->party.wires[wire].mask.mac.b[0]);
      }
      tx_p[0] = tx_v[0];
      tx_n[0] = cnt * 5u;
    }
    if (ctx->cfg.me == 0u) {
      for (j = 1u; j < ctx->cfg.n; j++) {
        rx_p[j] = rx_v[j];
        rx_n[j] = cnt * 5u;
      }
    }
    r = exchange_checked(ctx, WRK_MSG_OUTPUT_MASK_OPEN, 5u, seq, tx_p, tx_n, rx_p, rx_n);
    if (r.status == NET_OK && ctx->cfg.me == 0u)
      r = decode_s5d_chunk(ctx, off, cnt, rx_v);
  }
  free_word_vecs(tx_v, ctx->cfg.n, max_w);
  free_word_vecs(rx_v, ctx->cfg.n, max_w);
  return r;
}

static NetRes run_net_stage5(NetCtx *ctx) {
  uint32_t *x_hat = ctx->circ.num_in > 0u ? calloc(ctx->circ.num_in, sizeof(uint32_t)) : NULL;
  NetRes r;
  if (ctx->circ.num_in > 0u && x_hat == NULL)
    return net_local("out of memory");
  r = run_s5_inputs(ctx, x_hat);
  if (r.status == NET_OK)
    r = run_s5_labels(ctx, x_hat);
  if (r.status == NET_OK)
    r = run_s5_eval_local(ctx);
  if (r.status == NET_OK)
    r = run_s5_output(ctx);
  if (x_hat != NULL)
    wrk_zero(x_hat, (size_t)ctx->circ.num_in * sizeof(uint32_t));
  free(x_hat);
  return r;
}

/* ---- Cleanup and main entry ---- */

static void net_ctx_cleanup(NetCtx *ctx) {
  uint32_t j;
  for (j = 0; j < WRK_N_MAX; j++) {
    if (ctx->peer_fd[j] >= 0) {
      shutdown(ctx->peer_fd[j], SHUT_WR);
      close(ctx->peer_fd[j]);
      ctx->peer_fd[j] = -1;
    }
    if (ctx->tx_buf[j] != NULL)
      wrk_zero(ctx->tx_buf[j], ctx->tx_cap[j]);
    if (ctx->rx_buf[j] != NULL)
      wrk_zero(ctx->rx_buf[j], ctx->rx_cap[j]);
    free(ctx->tx_buf[j]);
    free(ctx->rx_buf[j]);
  }
  if (ctx->triples != NULL)
    wrk_zero(ctx->triples, (size_t)ctx->circ.num_ands * sizeof(ATriple));
  if (ctx->eval_r != NULL)
    wrk_zero(ctx->eval_r, (size_t)ctx->circ.num_ands * 4u * sizeof(ABit));
  if (ctx->eval_garbled != NULL)
    wrk_zero(ctx->eval_garbled, (size_t)ctx->circ.num_ands * WRK_N_MAX * sizeof(GarbGate));
  if (ctx->my_garbled != NULL)
    wrk_zero(ctx->my_garbled, (size_t)ctx->circ.num_ands * sizeof(GarbGate));
  free(ctx->triples);
  free(ctx->eval_r);
  free(ctx->eval_garbled);
  free(ctx->my_garbled);
  free(ctx->out_str);
  if (ctx->party_loaded)
    party_free(&ctx->party);
  bf_free(&ctx->circ);
  wrk_zero(ctx, sizeof *ctx);
}

static int init_member_seed(const MemberCfg *cfg, Seed8 *out) {
  unsigned char raw[32];
  uint32_t k;
  if (cfg->has_seed) {
    *out = cfg->explicit_seed;
    return 1;
  }
  if (getentropy(raw, sizeof raw) != 0) {
    wrk_zero(raw, sizeof raw);
    return 0;
  }
  for (k = 0; k < 8u; k++)
    out->w[k] = wrk_get_le32(raw + k * 4u);
  wrk_zero(raw, sizeof raw);
  return 1;
}

int gaveld_member_main(int argc, char **argv) {
  NetCtx ctx;
  Seed8 seed;
  unsigned char *wasm = NULL;
  size_t wasm_len = 0;
  int in_fds[WRK_N_MAX];
  uint32_t own_in;
  uint32_t n_eff;
  uint32_t n_chunks;
  uint32_t j;
  int exit_code = 0;
  NetRes r = net_ok();
  memset(&ctx, 0, sizeof ctx);
  memset(&seed, 0, sizeof seed);
  for (j = 0; j < WRK_N_MAX; j++)
    ctx.peer_fd[j] = -1;
  if (!parse_member_cli(argc, argv, &ctx.cfg)) {
    wrk_zero(&ctx.cfg, sizeof ctx.cfg);
    return 2;
  }
  if (!bf_load(ctx.cfg.circ_path, &ctx.circ)) {
    fprintf(stderr, "gaveld: member: cannot load circuit %s\n", ctx.cfg.circ_path);
    net_ctx_cleanup(&ctx);
    return 1;
  }
  own_in = owner_wire_count(ctx.circ.num_in, ctx.cfg.n, ctx.cfg.me);
  if (strlen(ctx.cfg.in_bits) != (size_t)own_in) {
    fprintf(stderr, "gaveld: member: bad --in length (got %u, want %u)\n",
            (unsigned)strlen(ctx.cfg.in_bits), (unsigned)own_in);
    net_ctx_cleanup(&ctx);
    return 2;
  }
  if (!protocol_bit_count(&ctx.circ, ctx.cfg.bucket_b, &ctx.n_need)) {
    fprintf(stderr, "gaveld: member: circuit/bucket bit count overflow\n");
    net_ctx_cleanup(&ctx);
    return 2;
  }
  n_eff = ctx.n_need > 0u ? ctx.n_need : 1u;
  n_chunks = (n_eff + 127u) / 128u + 1u;
  if (n_chunks > WRK_FRAME_WORDS_MAX / 4u) {
    fprintf(stderr, "gaveld: member: KOS frame size overflow\n");
    net_ctx_cleanup(&ctx);
    return 2;
  }
  signal(SIGPIPE, SIG_IGN);
  if (!init_member_seed(&ctx.cfg, &seed)) {
    fprintf(stderr, "gaveld: member: getentropy failed\n");
    net_ctx_cleanup(&ctx);
    return 1;
  }
  wasm = read_all(ctx.cfg.wasm_path, &wasm_len);
  if (wasm == NULL || !party_load(&ctx.party, wasm, wasm_len, ctx.cfg.me, ctx.cfg.n)) {
    free(wasm);
    wrk_zero(&seed, sizeof seed);
    fprintf(stderr, "gaveld: member: cannot load wasm %s\n", ctx.cfg.wasm_path);
    net_ctx_cleanup(&ctx);
    return 1;
  }
  free(wasm);
  ctx.party_loaded = 1;
  if (call_init(&ctx.party, &seed, &ctx.cfg.sid, ctx.cfg.me, ctx.cfg.n) != WRK_OK) {
    wrk_zero(&seed, sizeof seed);
    fprintf(stderr, "gaveld: member: wrkInit failed\n");
    net_ctx_cleanup(&ctx);
    return 1;
  }
  wrk_zero(&seed, sizeof seed);
  if (ctx.cfg.has_fixture && !load_baseot_fixture(&ctx.party, &ctx.cfg.sid, ctx.cfg.fixture_path)) {
    fprintf(stderr, "gaveld: member: bad baseot fixture %s\n", ctx.cfg.fixture_path);
    net_ctx_cleanup(&ctx);
    return 1;
  }
  {
    uint64_t setup_dl = now_ms() + ctx.cfg.timeout_ms;
    r = setup_tcp_links(&ctx, in_fds, setup_dl);
    if (r.status == NET_OK)
      r = exchange_hello(&ctx, in_fds, setup_dl);
  }
  if (r.status == NET_OK)
    r = run_net_stage1(&ctx);
  if (r.status == NET_OK)
    r = run_net_stage2(&ctx);
  if (r.status == NET_OK)
    r = run_net_stage3(&ctx);
  if (r.status == NET_OK)
    r = run_net_stage4(&ctx);
  if (r.status == NET_OK)
    r = run_net_stage5(&ctx);
  if (r.status == NET_OK && ctx.cfg.me == 0u)
    printf("ok %s\n", ctx.out_str != NULL ? ctx.out_str : "");
  if (r.status == NET_OK && ctx.cfg.me > 0u)
    printf("ok\n");
  if (r.status == NET_INVALID)
    printf("invalid %s %s\n", r.reason, r.detail);
  if (r.status == NET_LOCAL) {
    fprintf(stderr, "gaveld: member: %s\n", r.local_msg);
    exit_code = 1;
  }
  fflush(stdout);
  net_ctx_cleanup(&ctx);
  return exit_code;
}
