/* x402stub: local HTTP/1.1 stub facilitator for S18 offline tests
   (Q-S18-5, Q-S18-6, Q-S18-9 (a); port of rampart-lang a14f8ef
   test/x402stub.c). It links jsonin.c, base.c and keccak.c only, not
   src/x402.c or src/b64.c, so it is a second wire implementation. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "crypto/keccak.h"
#include "jsonin.h"

#define STUB_REQ_MAX ((size_t)262144)
#define STUB_ARENA_BYTES ((size_t)8 << 20)
#define STUB_SPENT_MAX 256
#define STUB_ACCEPT_POLL_MS 200
#define STUB_READ_TIMEOUT_MS 5000

static volatile sig_atomic_t stop_flag = 0;

static void on_stop(int sig) {
  (void)sig;
  stop_flag = 1;
}

typedef struct {
  unsigned long verify_calls;
  unsigned long settle_calls;
  unsigned char spent[STUB_SPENT_MAX][32];
  size_t spent_count;
} StubState;

typedef struct {
  char method[16];
  char target[128];
  size_t body_off;
  int has_cl;
  size_t content_len;
} ReqHead;

static char req_buf[STUB_REQ_MAX + 1];

static int is_digit(char c) {
  return c >= '0' && c <= '9';
}

static int is_letter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int is_hex(char c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static long long now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    return 0;
  }
  return (long long)ts.tv_sec * 1000 + (long long)(ts.tv_nsec / 1000000);
}

/* parse_u32 parses a base-10 integer in [0, max_v] with no sign or spaces. */
static int parse_u32(const char *s, unsigned long max_v, unsigned long *out) {
  unsigned long v = 0;
  size_t i;
  if (s == NULL || s[0] == '\0') {
    return 0;
  }
  for (i = 0; s[i] != '\0'; i++) {
    unsigned long d;
    if (!is_digit(s[i])) {
      return 0;
    }
    d = (unsigned long)(s[i] - '0');
    if (v > (max_v - d) / 10) {
      return 0;
    }
    v = v * 10 + d;
  }
  *out = v;
  return 1;
}

static int parse_args(int argc, char **argv, int *port_out, unsigned long *max_req_out) {
  int got_port = 0;
  int got_max = 0;
  int i = 1;
  *port_out = 0;
  *max_req_out = 0;
  while (i < argc) {
    unsigned long v = 0;
    if (strcmp(argv[i], "--port") == 0) {
      if (got_port || i + 1 >= argc || !parse_u32(argv[i + 1], 65535UL, &v)) {
        return 0;
      }
      got_port = 1;
      *port_out = (int)v;
      i += 2;
      continue;
    }
    if (strcmp(argv[i], "--max-requests") == 0) {
      if (got_max || i + 1 >= argc || !parse_u32(argv[i + 1], 1000000000UL, &v)) {
        return 0;
      }
      got_max = 1;
      *max_req_out = v;
      i += 2;
      continue;
    }
    return 0;
  }
  return 1;
}

static int write_all(int fd, const char *p, size_t n) {
  size_t off = 0;
  while (off < n) {
    ssize_t w = write(fd, p + off, n - off);
    if (w > 0) {
      off += (size_t)w;
      continue;
    }
    if (w < 0 && errno == EINTR) {
      continue;
    }
    return 0;
  }
  return 1;
}

static void send_json(int fd, int status, const char *reason, const char *body) {
  char head[256];
  size_t body_len = strlen(body);
  int head_len = snprintf(head, sizeof head,
                          "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\n"
                          "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                          status, reason, body_len);
  if (head_len <= 0 || (size_t)head_len >= sizeof head) {
    return;
  }
  if (!write_all(fd, head, (size_t)head_len)) {
    return;
  }
  write_all(fd, body, body_len);
}

static size_t find_head_end(const char *buf, size_t n) {
  size_t i;
  for (i = 0; i + 4 <= n; i++) {
    if (memcmp(buf + i, "\r\n\r\n", 4) == 0) {
      return i + 4;
    }
  }
  return 0;
}

static int parse_cl_value(const char *p, const char *end, size_t *out) {
  size_t v = 0;
  size_t digits = 0;
  while (p < end && (*p == ' ' || *p == '\t')) {
    p++;
  }
  while (p < end && is_digit(*p)) {
    size_t d = (size_t)(*p - '0');
    if (v > (STUB_REQ_MAX - d) / 10) {
      return 0;
    }
    v = v * 10 + d;
    digits++;
    p++;
  }
  while (p < end && (*p == ' ' || *p == '\t')) {
    p++;
  }
  *out = v;
  return digits > 0 && p == end;
}

static int parse_req_line(const char *p, const char *end, ReqHead *h) {
  const char *sp1;
  const char *sp2;
  size_t mlen;
  size_t tlen;
  size_t vlen;
  if (memchr(p, '\0', (size_t)(end - p)) != NULL) {
    return 0;
  }
  sp1 = memchr(p, ' ', (size_t)(end - p));
  if (sp1 == NULL || sp1 == p) {
    return 0;
  }
  sp2 = memchr(sp1 + 1, ' ', (size_t)(end - (sp1 + 1)));
  if (sp2 == NULL || sp2 == sp1 + 1) {
    return 0;
  }
  mlen = (size_t)(sp1 - p);
  tlen = (size_t)(sp2 - (sp1 + 1));
  vlen = (size_t)(end - (sp2 + 1));
  if (mlen >= sizeof h->method || tlen >= sizeof h->target || sp1[1] != '/') {
    return 0;
  }
  if (vlen != 8 || (memcmp(sp2 + 1, "HTTP/1.1", 8) != 0 && memcmp(sp2 + 1, "HTTP/1.0", 8) != 0)) {
    return 0;
  }
  memcpy(h->method, p, mlen);
  h->method[mlen] = '\0';
  memcpy(h->target, sp1 + 1, tlen);
  h->target[tlen] = '\0';
  return 1;
}

static int parse_head(const char *buf, size_t head_len, ReqHead *h) {
  static const char cl[] = "content-length:";
  static const char te[] = "transfer-encoding:";
  const char *end = buf + head_len - 2;
  const char *nl = memchr(buf, '\n', head_len);
  const char *line;
  memset(h, 0, sizeof *h);
  h->body_off = head_len;
  if (nl == NULL || nl == buf || nl[-1] != '\r') {
    return 0;
  }
  if (!parse_req_line(buf, nl - 1, h)) {
    return 0;
  }
  line = nl;
  while (line + 1 < end) {
    const char *next = memchr(line + 1, '\n', (size_t)(end - (line + 1)));
    const char *stop;
    size_t len;
    if (next == NULL || next[-1] != '\r') {
      return 0;
    }
    line++;
    stop = next - 1;
    len = (size_t)(stop - line);
    if (memchr(line, ':', len) == NULL || line[0] == ':') {
      return 0;
    }
    if (len >= sizeof te - 1 && strncasecmp(line, te, sizeof te - 1) == 0) {
      return 0;
    }
    if (len >= sizeof cl - 1 && strncasecmp(line, cl, sizeof cl - 1) == 0) {
      if (h->has_cl || !parse_cl_value(line + sizeof cl - 1, stop, &h->content_len)) {
        return 0;
      }
      h->has_cl = 1;
    }
    line = next;
  }
  return 1;
}

/* read_request returns 1 on a full request, 0 on clean EOF before any
   byte, -1 on a bad or over-cap request, and -2 on timeout or I/O error. */
static int read_request(int fd, char *buf, size_t cap, ReqHead *h, size_t *body_len_out) {
  long long deadline = now_ms() + STUB_READ_TIMEOUT_MS;
  size_t len = 0;
  int head_parsed = 0;
  for (;;) {
    long long left;
    struct pollfd p;
    int pr;
    ssize_t r;
    if (!head_parsed) {
      size_t off = find_head_end(buf, len);
      if (off != 0) {
        if (!parse_head(buf, off, h) || h->content_len > cap - off) {
          return -1;
        }
        head_parsed = 1;
      }
    }
    if (head_parsed && len >= h->body_off + h->content_len) {
      *body_len_out = h->content_len;
      return 1;
    }
    if (len == cap) {
      return -1;
    }
    left = deadline - now_ms();
    if (left <= 0 || stop_flag) {
      return -2;
    }
    p.fd = fd;
    p.events = POLLIN;
    p.revents = 0;
    pr = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (pr < 0 && errno == EINTR) {
      continue;
    }
    if (pr <= 0) {
      return -2;
    }
    r = read(fd, buf + len, cap - len);
    if (r > 0) {
      len += (size_t)r;
      continue;
    }
    if (r == 0) {
      return len == 0 ? 0 : -1;
    }
    if (errno == EINTR) {
      continue;
    }
    return -2;
  }
}

static const char *str_no_nul(const JsonValue *v) {
  return (v != NULL && v->kind == JSON_STRING && strlen(v->text) == v->len) ? v->text : NULL;
}

static int addr_ok(const char *s) {
  size_t i;
  if (s == NULL || strlen(s) != 42 || s[0] != '0' || s[1] != 'x') {
    return 0;
  }
  for (i = 2; i < 42; i++) {
    if (!is_hex(s[i])) {
      return 0;
    }
  }
  return 1;
}

static int sig_ok(const char *s) {
  size_t i;
  if (s == NULL || s[0] != '0' || s[1] != 'x' || s[2] == '\0') {
    return 0;
  }
  for (i = 2; s[i] != '\0'; i++) {
    if (!is_letter(s[i]) && !is_digit(s[i])) {
      return 0;
    }
  }
  return 1;
}

static int net_ok(const char *s) {
  size_t i;
  if (s == NULL || s[0] == '\0' || strlen(s) > 128) {
    return 0;
  }
  for (i = 0; s[i] != '\0'; i++) {
    char c = s[i];
    if (!is_letter(c) && !is_digit(c) && c != ':' && c != '_' && c != '-') {
      return 0;
    }
  }
  return 1;
}

static int member_eq(const JsonValue *a, const JsonValue *b, const char *key) {
  const char *sa = str_no_nul(json_member(a, key));
  const char *sb = str_no_nul(json_member(b, key));
  return sa != NULL && sb != NULL && strcmp(sa, sb) == 0;
}

static int nonce_is_spent(const StubState *st, const unsigned char digest[32]) {
  size_t i;
  for (i = 0; i < st->spent_count; i++) {
    if (memcmp(st->spent[i], digest, 32) == 0) {
      return 1;
    }
  }
  return 0;
}

static void hex_tx(const unsigned char digest[32], char out[67]) {
  static const char hex[] = "0123456789abcdef";
  size_t i;
  out[0] = '0';
  out[1] = 'x';
  for (i = 0; i < 32; i++) {
    out[2 + i * 2] = hex[(digest[i] >> 4) & 15];
    out[3 + i * 2] = hex[digest[i] & 15];
  }
  out[66] = '\0';
}

/* check_request runs checks 1 to 5 in order. It sets *payer_out and
   *net_out whenever those fields pass their own checks, sets digest when
   checks 1 to 4 pass, and returns NULL on pass or the refusal word. */
static const char *check_request(const StubState *st, const JsonValue *root, const char **payer_out,
                                 const char **net_out, const char **sig_out, unsigned char digest[32]) {
  const JsonValue *ver = root->kind == JSON_OBJECT ? json_member(root, "x402Version") : NULL;
  const JsonValue *pp = root->kind == JSON_OBJECT ? json_member(root, "paymentPayload") : NULL;
  const JsonValue *req = root->kind == JSON_OBJECT ? json_member(root, "paymentRequirements") : NULL;
  const JsonValue *acc = (pp != NULL && pp->kind == JSON_OBJECT) ? json_member(pp, "accepted") : NULL;
  const JsonValue *pl = (pp != NULL && pp->kind == JSON_OBJECT) ? json_member(pp, "payload") : NULL;
  const JsonValue *auth = (pl != NULL && pl->kind == JSON_OBJECT) ? json_member(pl, "authorization") : NULL;
  const char *net = (req != NULL && req->kind == JSON_OBJECT) ? str_no_nul(json_member(req, "network")) : NULL;
  const char *from = (auth != NULL && auth->kind == JSON_OBJECT) ? str_no_nul(json_member(auth, "from")) : NULL;
  const char *sig = (pl != NULL && pl->kind == JSON_OBJECT) ? str_no_nul(json_member(pl, "signature")) : NULL;
  const char *nonce = (auth != NULL && auth->kind == JSON_OBJECT) ? str_no_nul(json_member(auth, "nonce")) : NULL;
  const char *val = (auth != NULL && auth->kind == JSON_OBJECT) ? str_no_nul(json_member(auth, "value")) : NULL;
  const char *req_amt = (req != NULL && req->kind == JSON_OBJECT) ? str_no_nul(json_member(req, "amount")) : NULL;
  const char *acc_amt;
  *payer_out = addr_ok(from) ? from : "";
  *net_out = net_ok(net) ? net : "";
  *sig_out = sig;
  if (root->kind != JSON_OBJECT || ver == NULL || ver->kind != JSON_NUMBER || strcmp(ver->text, "2") != 0 ||
      pp == NULL || pp->kind != JSON_OBJECT || req == NULL || req->kind != JSON_OBJECT || acc == NULL ||
      acc->kind != JSON_OBJECT || pl == NULL || pl->kind != JSON_OBJECT || auth == NULL ||
      auth->kind != JSON_OBJECT || !sig_ok(sig) || (*payer_out)[0] == '\0' || nonce == NULL || nonce[0] == '\0' ||
      val == NULL || req_amt == NULL || (*net_out)[0] == '\0') {
    return "invalid_payload";
  }
  if (!member_eq(acc, req, "scheme") || !member_eq(acc, req, "network") || !member_eq(acc, req, "asset") ||
      !member_eq(acc, req, "payTo")) {
    return "invalid_payment_requirements";
  }
  if (strncmp(sig, "0xbad", 5) == 0) {
    return "invalid_signature";
  }
  acc_amt = str_no_nul(json_member(acc, "amount"));
  if (acc_amt == NULL || strcmp(acc_amt, req_amt) != 0 || strcmp(val, req_amt) != 0) {
    return "insufficient_funds";
  }
  keccak256((const unsigned char *)nonce, strlen(nonce), digest);
  if (nonce_is_spent(st, digest)) {
    return "replay";
  }
  return NULL;
}

static void handle_x402(int fd, StubState *st, int settle, const char *body, size_t body_len) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const char *payer = "";
  const char *net = "";
  const char *sig = NULL;
  const char *reason;
  unsigned char digest[32];
  static char out[60001];
  if (settle) {
    st->settle_calls++;
  }
  if (!settle) {
    st->verify_calls++;
  }
  arena_init(&arena, STUB_ARENA_BYTES);
  diag_init(&diag);
  if (!json_parse(&arena, body, body_len, &root, &diag)) {
    arena_release(&arena);
    send_json(fd, 400, "Bad Request", "{\"error\":\"bad request\"}");
    return;
  }
  reason = check_request(st, &root, &payer, &net, &sig, digest);
  if (!settle) {
    if (reason == NULL) {
      snprintf(out, sizeof out, "{\"isValid\":true,\"payer\":\"%s\"}", payer);
    }
    if (reason != NULL && payer[0] != '\0') {
      snprintf(out, sizeof out, "{\"isValid\":false,\"invalidReason\":\"%s\",\"payer\":\"%s\"}", reason, payer);
    }
    if (reason != NULL && payer[0] == '\0') {
      snprintf(out, sizeof out, "{\"isValid\":false,\"invalidReason\":\"%s\"}", reason);
    }
    send_json(fd, 200, "OK", out);
    arena_release(&arena);
    return;
  }
  if (reason == NULL && strncmp(sig, "0xfailsettle", 12) == 0) {
    reason = "settlement_failed";
  }
  if (reason == NULL && st->spent_count >= STUB_SPENT_MAX) {
    reason = "stub_table_full";
  }
  if (reason != NULL) {
    snprintf(out, sizeof out,
             "{\"success\":false,\"errorReason\":\"%s\",\"transaction\":\"\",\"network\":\"%s\",\"payer\":\"%s\"}",
             reason, net, payer);
    send_json(fd, 200, "OK", out);
    arena_release(&arena);
    return;
  }
  memcpy(st->spent[st->spent_count], digest, 32);
  st->spent_count++;
  {
    char tx[67];
    hex_tx(digest, tx);
    snprintf(out, sizeof out,
             "{\"success\":true,\"transaction\":\"%s\",\"network\":\"%s\",\"payer\":\"%s\"}", tx, net, payer);
  }
  if (strcmp(sig, "0xlarge") == 0) {
    size_t len = strlen(out);
    memset(out + len, ' ', sizeof out - len - 1);
    out[sizeof out - 1] = '\0';
  }
  send_json(fd, 200, "OK", out);
  arena_release(&arena);
}

static void handle_conn(int fd, StubState *st) {
  ReqHead h;
  size_t body_len = 0;
  int rc = read_request(fd, req_buf, STUB_REQ_MAX, &h, &body_len);
  if (rc == 0 || rc == -2) {
    return;
  }
  if (rc < 0) {
    send_json(fd, 400, "Bad Request", "{\"error\":\"bad request\"}");
    return;
  }
  if (strcmp(h.method, "GET") == 0 && strcmp(h.target, "/health") == 0) {
    send_json(fd, 200, "OK", "{\"status\":\"ok\",\"stub\":\"x402\"}");
    return;
  }
  if (strcmp(h.method, "GET") == 0 && strcmp(h.target, "/stats") == 0) {
    char out[160];
    snprintf(out, sizeof out, "{\"verify_calls\":%lu,\"settle_calls\":%lu,\"settled_nonces\":%zu}",
             st->verify_calls, st->settle_calls, st->spent_count);
    send_json(fd, 200, "OK", out);
    return;
  }
  if (strcmp(h.method, "POST") == 0 && strcmp(h.target, "/verify") == 0) {
    handle_x402(fd, st, 0, req_buf + h.body_off, body_len);
    return;
  }
  if (strcmp(h.method, "POST") == 0 && strcmp(h.target, "/settle") == 0) {
    handle_x402(fd, st, 1, req_buf + h.body_off, body_len);
    return;
  }
  send_json(fd, 404, "Not Found", "{\"error\":\"not found\"}");
}

static int open_listener(int port, unsigned *actual_port) {
  struct sockaddr_in sa;
  socklen_t slen = (socklen_t)sizeof sa;
  int one = 1;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, (socklen_t)sizeof one) != 0) {
    close(fd);
    return -1;
  }
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  if (inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr) != 1 || bind(fd, (struct sockaddr *)&sa, slen) != 0 ||
      listen(fd, 16) != 0 || getsockname(fd, (struct sockaddr *)&sa, &slen) != 0) {
    close(fd);
    return -1;
  }
  *actual_port = (unsigned)ntohs(sa.sin_port);
  return fd;
}

int main(int argc, char **argv) {
  static StubState st;
  struct sigaction sa;
  int port = 0;
  unsigned long max_req = 0;
  unsigned long handled = 0;
  unsigned actual_port = 0;
  int lfd;
  if (!parse_args(argc, argv, &port, &max_req)) {
    fprintf(stderr, "usage: x402stub [--port N] [--max-requests N]\n");
    return 2;
  }
  signal(SIGPIPE, SIG_IGN);
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_stop;
  sigemptyset(&sa.sa_mask);
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  lfd = open_listener(port, &actual_port);
  if (lfd < 0) {
    fprintf(stderr, "x402stub: cannot bind 127.0.0.1:%d\n", port);
    return 2;
  }
  printf("listening http://127.0.0.1:%u\n", actual_port);
  fflush(stdout);
  while (!stop_flag && (max_req == 0 || handled < max_req)) {
    struct pollfd p;
    int pr;
    int cfd;
    p.fd = lfd;
    p.events = POLLIN;
    p.revents = 0;
    pr = poll(&p, 1, STUB_ACCEPT_POLL_MS);
    if (pr == 0 || (pr < 0 && errno == EINTR)) {
      continue;
    }
    if (pr < 0) {
      break;
    }
    cfd = accept(lfd, NULL, NULL);
    if (cfd < 0) {
      continue;
    }
    handle_conn(cfd, &st);
    close(cfd);
    handled++;
  }
  close(lfd);
  return 0;
}
