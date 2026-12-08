/* servetool: unit, startup, stub, routes, http, x402, count-log and negative
 * checks for `langc serve` (S18 u2/u3/u4, Q-S18-1..9 (a); port of
 * rampart-lang a14f8ef test/servetool.c).
 *
 * Modes:
 *   --unit      : in-process unit checks (`serve unit: N passed`)
 *   --startup   : CLI/env/signal startup checks (`serve startup: N of N`)
 *   --stub      : x402stub facilitator checks (`serve stub: N passed`)
 *   --routes    : live paid tool and /mcp tool checks (`serve routes: N of N`)
 *   --http      : live HTTP and /mcp protocol checks (`serve http: N passed`)
 *   --x402      : live x402 payment/refusal/replay checks (`serve x402: N passed`)
 *   --count-log : live --count-log 6-state TSV checks (`serve count log: 1 of 1`)
 *   --negatives : facilitator upstream/502 and exit-2 checks (`serve negatives: N of N`)
 *
 * Uses pipe, fork, execv and poll, with no shell. `--count-log` creates a
 * temporary directory under /tmp and removes it before exit.
 * Run from the repo root.
 */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "b64.h"
#include "jsonin.h"
#include "mcp.h"
#include "serve.h"
#include "x402.h"

#define UNIT_CHECKS 7
#define STARTUP_CHECKS 7
#define STUB_CHECKS 5
#define ROUTES_CHECKS 11
#define HTTP_CHECKS 6
#define X402_CHECKS 7
#define COUNT_LOG_CHECKS 1
#define NEGATIVES_CHECKS 8
#define SERVE_ARENA_BYTES ((size_t)8 << 20)
#define IO_TIMEOUT_MS 10000

static const char TEST_PAY_TO[] = "0x1111111111111111111111111111111111111111";
static const char TEST_PAYER[] = "0x2222222222222222222222222222222222222222";

typedef struct {
  char *data;
  size_t len;
  size_t cap;
} Buf;

typedef struct {
  int status;
  Buf body;
  Buf hdr_allow;
  Buf hdr_conn;
  Buf hdr_clen;
  Buf hdr_pay_req;
  Buf hdr_pay_resp;
  Buf hdr_cache;
  int has_allow;
  int has_conn;
  int has_clen;
  int has_pay_req;
  int has_pay_resp;
  int has_cache;
} HttpReply;

typedef struct {
  pid_t pid;
  int out_fd;
  int alive;
  X402Url url;
} ServeProc;

typedef struct {
  const char *pay_to;
  const char *facilitator;
  const char *network;
} ServeEnv;

static int buf_add(Buf *b, const char *p, size_t n) {
  size_t need = b->len + n;
  size_t cap = need >= b->cap ? need * 2 + 64 : b->cap;
  char *d = cap != b->cap ? realloc(b->data, cap) : b->data;
  if (d == NULL) return 0;
  b->data = d;
  b->cap = cap;
  if (n > 0) memcpy(d + b->len, p, n);
  b->len = need;
  b->data[b->len] = '\0';
  return 1;
}

static long long now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (long long)ts.tv_sec * 1000 + (long long)(ts.tv_nsec / 1000000);
}

static int json_str_is(const JsonValue *obj, const char *key, const char *want) {
  const char *s = json_get_string(json_member(obj, key));
  return s != NULL && strcmp(s, want) == 0;
}

static int json_num_is(const JsonValue *obj, const char *key, const char *want) {
  const JsonValue *v = json_member(obj, key);
  return v != NULL && v->kind == JSON_NUMBER && strcmp(v->text, want) == 0;
}

static int check_report(const char *suite, const char *name, int ok) {
  if (!ok) fprintf(stderr, "FAIL: %s: %s\n", suite, name);
  return ok ? 1 : 0;
}

static void http_reply_free(HttpReply *r) {
  free(r->body.data);
  free(r->hdr_allow.data);
  free(r->hdr_conn.data);
  free(r->hdr_clen.data);
  free(r->hdr_pay_req.data);
  free(r->hdr_pay_resp.data);
  free(r->hdr_cache.data);
  memset(r, 0, sizeof *r);
}

static int ascii_ieq_n(const char *a, size_t n, const char *lower) {
  if (strlen(lower) != n) return 0;
  for (size_t i = 0; i < n; i++) {
    char c = a[i] >= 'A' && a[i] <= 'Z' ? (char)(a[i] - 'A' + 'a') : a[i];
    if (c != lower[i]) return 0;
  }
  return 1;
}

static int store_hdr(Buf *dst, int *flag, const char *v, size_t vn) {
  dst->len = 0;
  *flag = 1;
  return buf_add(dst, v, vn);
}

static int parse_reply_header(const char *line, size_t line_len, HttpReply *out) {
  const char *colon = memchr(line, ':', line_len);
  if (colon == NULL) return 1;
  size_t nlen = (size_t)(colon - line);
  const char *v = colon + 1;
  size_t vn = line_len - nlen - 1;
  while (vn > 0 && (*v == ' ' || *v == '\t')) {
    v++;
    vn--;
  }
  while (vn > 0 && (v[vn - 1] == ' ' || v[vn - 1] == '\t')) vn--;
  if (ascii_ieq_n(line, nlen, "allow")) return store_hdr(&out->hdr_allow, &out->has_allow, v, vn);
  if (ascii_ieq_n(line, nlen, "connection")) return store_hdr(&out->hdr_conn, &out->has_conn, v, vn);
  if (ascii_ieq_n(line, nlen, "content-length")) return store_hdr(&out->hdr_clen, &out->has_clen, v, vn);
  if (ascii_ieq_n(line, nlen, "payment-required")) return store_hdr(&out->hdr_pay_req, &out->has_pay_req, v, vn);
  if (ascii_ieq_n(line, nlen, "payment-response")) return store_hdr(&out->hdr_pay_resp, &out->has_pay_resp, v, vn);
  if (ascii_ieq_n(line, nlen, "cache-control")) return store_hdr(&out->hdr_cache, &out->has_cache, v, vn);
  return 1;
}

static int parse_http_reply(const char *raw, size_t len, HttpReply *out) {
  size_t head_end = 0;
  size_t pos = 0;
  memset(out, 0, sizeof *out);
  for (size_t i = 0; i + 4 <= len; i++) {
    if (memcmp(raw + i, "\r\n\r\n", 4) == 0) {
      head_end = i + 4;
      break;
    }
  }
  if (head_end < 16 || (memcmp(raw, "HTTP/1.1 ", 9) != 0 && memcmp(raw, "HTTP/1.0 ", 9) != 0) ||
      raw[9] < '0' || raw[9] > '9' || raw[10] < '0' || raw[10] > '9' || raw[11] < '0' || raw[11] > '9' ||
      (raw[12] != ' ' && raw[12] != '\r')) {
    return 0;
  }
  out->status = (raw[9] - '0') * 100 + (raw[10] - '0') * 10 + (raw[11] - '0');
  while (pos + 2 <= head_end && !(raw[pos] == '\r' && raw[pos + 1] == '\n')) pos++;
  pos += 2;
  while (pos + 2 < head_end) {
    size_t line_end = pos;
    while (line_end + 2 <= head_end && !(raw[line_end] == '\r' && raw[line_end + 1] == '\n')) line_end++;
    if (!parse_reply_header(raw + pos, line_end - pos, out)) {
      http_reply_free(out);
      return 0;
    }
    pos = line_end + 2;
  }
  if (!buf_add(&out->body, raw + head_end, len - head_end)) {
    http_reply_free(out);
    return 0;
  }
  return 1;
}

static int tcp_write_step(int fd, const char *req, size_t req_len, size_t *off, int *writing) {
  ssize_t w = write(fd, req + *off, req_len - *off);
  if (w > 0) {
    *off += (size_t)w;
    if (*off == req_len) {
      *writing = 0;
      (void)shutdown(fd, SHUT_WR);
    }
    return 1;
  }
  if (w < 0 && errno != EINTR && errno != EAGAIN) *writing = 0;
  return 1;
}

static int tcp_read_step(int fd, Buf *raw, int *done, int *ok) {
  char chunk[4096];
  ssize_t r = read(fd, chunk, sizeof chunk);
  if (r > 0) {
    if (!buf_add(raw, chunk, (size_t)r)) *done = 1;
    return 1;
  }
  if (r < 0 && (errno == EINTR || errno == EAGAIN)) return 1;
  if (r == 0) *ok = 1;
  *done = 1;
  return 1;
}

static int http_raw_tcp_ms(const X402Url *url, const char *req, size_t req_len, HttpReply *rep, int timeout_ms) {
  struct addrinfo hints;
  struct addrinfo *res = NULL;
  Buf raw = {0};
  size_t off = 0;
  int writing = req_len > 0;
  int done = 0;
  int ok = 0;
  long long deadline = now_ms() + timeout_ms;
  memset(rep, 0, sizeof *rep);
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(url->host, url->port, &hints, &res) != 0 || res == NULL) return 0;
  int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (fd >= 0 && connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (fd < 0) return 0;
  int flags = fcntl(fd, F_GETFL);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
    close(fd);
    return 0;
  }
  while (!done) {
    long long left = deadline - now_ms();
    if (left <= 0) break;
    struct pollfd p = {fd, (short)(POLLIN | (writing ? POLLOUT : 0)), 0};
    int pr = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) break;
    if (writing && (p.revents & (POLLOUT | POLLERR | POLLHUP))) tcp_write_step(fd, req, req_len, &off, &writing);
    if (p.revents & (POLLIN | POLLHUP | POLLERR)) tcp_read_step(fd, &raw, &done, &ok);
  }
  close(fd);
  if (ok) ok = parse_http_reply(raw.data, raw.len, rep);
  free(raw.data);
  return ok;
}

static int http_get_tcp(const X402Url *url, const char *target, HttpReply *rep) {
  char req[512];
  memset(rep, 0, sizeof *rep);
  int n = snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s:%s\r\nConnection: close\r\n\r\n", target, url->host,
                   url->port);
  if (n <= 0 || (size_t)n >= sizeof req) return 0;
  return http_raw_tcp_ms(url, req, (size_t)n, rep, IO_TIMEOUT_MS);
}

static int socketpair_http(ServeConfig *cfg, const char *raw_req, size_t req_len, int *handled_out, HttpReply *rep) {
  int sv[2];
  size_t off = 0;
  Buf raw = {0};
  int ok = 1;
  memset(rep, 0, sizeof *rep);
  *handled_out = 0;
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) return 0;
  if (req_len > 4096) {
    int sz = 65536;
    (void)setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &sz, (socklen_t)sizeof sz);
    (void)setsockopt(sv[1], SOL_SOCKET, SO_RCVBUF, &sz, (socklen_t)sizeof sz);
  }
  while (off < req_len) {
    ssize_t w = write(sv[0], raw_req + off, req_len - off);
    if (w > 0) {
      off += (size_t)w;
      continue;
    }
    if (w < 0 && errno == EINTR) continue;
    ok = 0;
    break;
  }
  (void)shutdown(sv[0], SHUT_WR);
  if (ok) *handled_out = serve_handle_http(sv[1], cfg);
  close(sv[1]);
  for (;;) {
    char chunk[2048];
    ssize_t r = read(sv[0], chunk, sizeof chunk);
    if (r > 0) {
      ok = ok && buf_add(&raw, chunk, (size_t)r);
      continue;
    }
    if (r < 0 && errno == EINTR) continue;
    break;
  }
  close(sv[0]);
  if (ok && *handled_out != 0) ok = parse_http_reply(raw.data, raw.len, rep);
  free(raw.data);
  return ok;
}

static int error_body_is_valid(const HttpReply *rep) {
  Arena arena;
  Diag diag;
  JsonValue root;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = rep->body.data != NULL && json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) &&
           root.kind == JSON_OBJECT && root.count == 1 && json_get_string(json_member(&root, "error")) != NULL;
  arena_release(&arena);
  return ok;
}

/* ---- Unit check 1: strict RFC 4648 Base64 ---- */

static int unit_base64(void) {
  static const struct {
    const char *raw;
    const char *enc;
  } vectors[7] = {
    {"", ""}, {"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"},
    {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"},
  };
  static const struct {
    const char *text;
    size_t len;
  } rejects[14] = {
    {"Zg", 2}, {"Zg=", 3}, {"Zg=a", 4}, {"=Zg=", 4}, {"Z===", 4},
    {"====", 4}, {"Zm9vYg==A", 9}, {"Zm9vYg==Zm9v", 12}, {"Zm9v\n", 5}, {"Zh==", 4},
    {"Zm9=", 4}, {"Zm-_", 4}, {" Zg=", 4}, {"Zm\0v", 4},
  };
  unsigned char raw[304];
  unsigned char dec[304];
  char enc[512];
  size_t out_len = 0;
  for (size_t i = 0; i < 7; i++) {
    size_t rlen = strlen(vectors[i].raw);
    size_t elen = strlen(vectors[i].enc);
    if (b64_encoded_len(rlen) != elen || b64_decoded_max(elen) < rlen) return 0;
    if (!b64_encode((const unsigned char *)vectors[i].raw, rlen, enc, sizeof enc) ||
        strcmp(enc, vectors[i].enc) != 0) {
      return 0;
    }
    out_len = 99999;
    if (!b64_decode(vectors[i].enc, elen, dec, sizeof dec, &out_len) || out_len != rlen ||
        (rlen > 0 && memcmp(dec, vectors[i].raw, rlen) != 0)) {
      return 0;
    }
  }
  for (size_t i = 0; i <= 300; i++) {
    size_t elen = b64_encoded_len(i);
    for (size_t j = 0; j < i; j++) raw[j] = (unsigned char)((i * 37 + j) & 255);
    if (!b64_encode(raw, i, enc, sizeof enc) || strlen(enc) != elen) return 0;
    out_len = 99999;
    if (!b64_decode(enc, elen, dec, sizeof dec, &out_len) || out_len != i ||
        (i > 0 && memcmp(dec, raw, i) != 0)) {
      return 0;
    }
  }
  for (size_t i = 0; i < 14; i++) {
    out_len = 99999;
    if (b64_decode(rejects[i].text, rejects[i].len, dec, sizeof dec, &out_len) != 0 || out_len != 99999) return 0;
  }
  out_len = 777;
  if (b64_decode("Zm9v", 4, dec, 2, &out_len) != 0 || out_len != 777) return 0;
  if (b64_encode((const unsigned char *)"foo", 3, enc, 4) != 0) return 0;
  return 1;
}

/* ---- Unit check 2: JSON body normalizer ---- */

static int unit_json_normalizer(void) {
  char pretty[] = "{\n  \"jsonrpc\": \"2.0\",\r\n  \"id\": 7,\n  \"method\": \"ping\"\n}\n";
  char esc_q[] = "{\"a\":\"x\\\"y\"\n}";
  char esc_bs[] = "{\"a\":\"x\\\\\"\n}";
  char raw_lf[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"pi\nng\"}";
  char raw_cr[] = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"pi\rng\"}";
  char bs_lf[] = "{\"a\":\"x\\\n\"}";
  char blank[] = " \t\r\n ";
  char nul_body[8] = {'{', '"', 'a', '"', ':', '\0', '1', '}'};
  Arena arena;
  Diag diag;
  JsonValue root;
  if (!serve_normalize_json(pretty, sizeof pretty - 1) || memchr(pretty, '\n', sizeof pretty - 1) != NULL ||
      memchr(pretty, '\r', sizeof pretty - 1) != NULL) {
    return 0;
  }
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, pretty, sizeof pretty - 1, &root, &diag) && root.kind == JSON_OBJECT &&
           json_str_is(&root, "method", "ping") && json_num_is(&root, "id", "7");
  arena_release(&arena);
  if (!ok || !serve_normalize_json(esc_q, sizeof esc_q - 1) || !serve_normalize_json(esc_bs, sizeof esc_bs - 1)) {
    return 0;
  }
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, esc_q, sizeof esc_q - 1, &root, &diag) &&
       json_parse(&arena, esc_bs, sizeof esc_bs - 1, &root, &diag);
  arena_release(&arena);
  if (!ok) return 0;
  if (!serve_normalize_json(raw_lf, sizeof raw_lf - 1) || !serve_normalize_json(raw_cr, sizeof raw_cr - 1) ||
      !serve_normalize_json(bs_lf, sizeof bs_lf - 1) || memchr(raw_lf, '\x01', sizeof raw_lf - 1) == NULL ||
      memchr(raw_cr, '\x01', sizeof raw_cr - 1) == NULL || memchr(bs_lf, '\x01', sizeof bs_lf - 1) == NULL) {
    return 0;
  }
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = !json_parse(&arena, raw_lf, sizeof raw_lf - 1, &root, &diag) &&
       !json_parse(&arena, raw_cr, sizeof raw_cr - 1, &root, &diag) &&
       !json_parse(&arena, bs_lf, sizeof bs_lf - 1, &root, &diag);
  arena_release(&arena);
  if (!ok) return 0;
  if (serve_normalize_json(blank, 0) != 0 || serve_normalize_json(blank, sizeof blank - 1) != 0 ||
      serve_normalize_json(nul_body, sizeof nul_body) != 0) {
    return 0;
  }
  return 1;
}

/* ---- Unit check 3: HTTP parser, limits, replies, routes ---- */

static int unit_stub_tool(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  (void)tool;
  (void)args;
  (void)out;
  (void)err;
  return 0;
}

static void init_unit_cfg(ServeConfig *cfg) {
  memset(cfg, 0, sizeof *cfg);
  cfg->network = x402_network("base-sepolia");
  cfg->pay_to = TEST_PAY_TO;
  (void)x402_url_parse("http://127.0.0.1:1", &cfg->facilitator);
  cfg->public_url = "http://127.0.0.1:8080";
  cfg->io_timeout_ms = 2000;
  cfg->call_timeout_ms = 2000;
  cfg->run_tool = unit_stub_tool;
}

static int sp_expect_err(ServeConfig *cfg, const char *req, size_t req_len, int want_status) {
  HttpReply rep;
  int handled = 0;
  int ok = socketpair_http(cfg, req, req_len, &handled, &rep) && handled == 1 && rep.status == want_status &&
           rep.has_conn && strcmp(rep.hdr_conn.data, "close") == 0 && rep.has_clen && error_body_is_valid(&rep);
  http_reply_free(&rep);
  return ok;
}

static int unit_http_health_and_head(ServeConfig *cfg) {
  HttpReply rep;
  Buf big = {0};
  int handled = 0;
  int ok = 1;
  /* Empty close: serve_handle_http returns 0. */
  ok = ok && socketpair_http(cfg, "", 0, &handled, &rep) && handled == 0;
  http_reply_free(&rep);
  /* GET /health HTTP/1.1 and HTTP/1.0 -> 200 + JSON + Connection: close. */
  {
    static const char r1[] = "GET /health HTTP/1.1\r\nHost: x\r\n\r\n";
    static const char r2[] = "GET /health HTTP/1.0\r\n\r\n";
    static const char want[] = "{\"status\":\"ok\",\"version\":\"S18\"}";
    ok = ok && socketpair_http(cfg, r1, sizeof r1 - 1, &handled, &rep) && handled == 1 && rep.status == 200 &&
         rep.has_conn && strcmp(rep.hdr_conn.data, "close") == 0 && rep.has_clen &&
         strcmp(rep.body.data, want) == 0;
    http_reply_free(&rep);
    ok = ok && socketpair_http(cfg, r2, sizeof r2 - 1, &handled, &rep) && handled == 1 && rep.status == 200 &&
         strcmp(rep.body.data, want) == 0;
    http_reply_free(&rep);
  }
  /* Bad request lines, targets, versions -> 400 / 505 / 414. */
  ok = ok && sp_expect_err(cfg, "BADLINE\r\n\r\n", 11, 400);
  ok = ok && sp_expect_err(cfg, "GET /../health HTTP/1.1\r\n\r\n", 27, 400);
  ok = ok && sp_expect_err(cfg, "GET /health?a=1 HTTP/1.1\r\n\r\n", 28, 400);
  ok = ok && sp_expect_err(cfg, "GET health HTTP/1.1\r\n\r\n", 23, 400);
  ok = ok && sp_expect_err(cfg, "GET /h\x01 HTTP/1.1\r\n\r\n", 20, 400);
  ok = ok && sp_expect_err(cfg, "GET /health HTTP/2.0\r\n\r\n", 24, 505);
  ok = ok && buf_add(&big, "GET /", 5);
  for (int i = 0; ok && i < 2050; i++) ok = buf_add(&big, "a", 1);
  ok = ok && buf_add(&big, " HTTP/1.1\r\n\r\n", 13) && sp_expect_err(cfg, big.data, big.len, 414);
  big.len = 0;
  /* Obs-fold, duplicate Content-Length, duplicate PAYMENT-SIGNATURE -> 400. */
  {
    static const char r1[] = "GET /health HTTP/1.1\r\nX-A: 1\r\n fold\r\n\r\n";
    static const char r2[] = "POST /mcp HTTP/1.1\r\nContent-Length: 2\r\nContent-Length: 2\r\n"
                             "Content-Type: application/json\r\n\r\n{}";
    static const char r3[] = "POST /v1/tools/list-base HTTP/1.1\r\nContent-Length: 2\r\n"
                             "Content-Type: application/json\r\nPAYMENT-SIGNATURE: a\r\nPAYMENT-SIGNATURE: b\r\n\r\n{}";
    static const char te[] = "POST /mcp HTTP/1.1\r\nTransfer-Encoding: chunked\r\n"
                             "Content-Type: application/json\r\n\r\n";
    ok = ok && sp_expect_err(cfg, r1, sizeof r1 - 1, 400);
    ok = ok && sp_expect_err(cfg, r2, sizeof r2 - 1, 400);
    ok = ok && sp_expect_err(cfg, r3, sizeof r3 - 1, 400);
    ok = ok && sp_expect_err(cfg, te, sizeof te - 1, 501);
  }
  /* > 64 header lines and > 16384 head bytes -> 431. */
  ok = ok && buf_add(&big, "GET /health HTTP/1.1\r\n", 22);
  for (int i = 0; ok && i < 65; i++) ok = buf_add(&big, "X-H: 1\r\n", 8);
  ok = ok && buf_add(&big, "\r\n", 2) && sp_expect_err(cfg, big.data, big.len, 431);
  big.len = 0;
  ok = ok && buf_add(&big, "GET /health HTTP/1.1\r\n", 22);
  for (int i = 0; ok && i < 200; i++) {
    static const char pad[] = "X-Pad: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                              "aaaaaaaaaaaaaaaaaaaaaaaa\r\n";
    ok = buf_add(&big, pad, sizeof pad - 1);
  }
  ok = ok && sp_expect_err(cfg, big.data, big.len, 431);
  free(big.data);
  return ok;
}

static int unit_http_routes_and_body(ServeConfig *cfg) {
  HttpReply rep;
  int handled = 0;
  int ok = 1;
  /* Unknown paths, trailing slashes, and non-gavel tool routes -> 404. */
  ok = ok && sp_expect_err(cfg, "GET /nope HTTP/1.1\r\n\r\n", 22, 404);
  ok = ok && sp_expect_err(cfg, "GET /health/ HTTP/1.1\r\n\r\n", 25, 404);
  ok = ok && sp_expect_err(cfg, "POST /mcp/ HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}", 76, 404);
  ok = ok && sp_expect_err(cfg, "POST /v1/tools/check/ HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}", 87, 404);
  ok = ok && sp_expect_err(cfg, "POST /v1/tools/show-span HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}", 90, 404);
  ok = ok && sp_expect_err(cfg, "POST /v1/tools/drift HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}", 86, 404);
  /* Wrong methods -> 405 + Allow. */
  {
    static const char r1[] = "POST /health HTTP/1.1\r\nContent-Length: 0\r\n\r\n";
    static const char r2[] = "GET /mcp HTTP/1.1\r\n\r\n";
    static const char r3[] = "GET /v1/tools/check HTTP/1.1\r\n\r\n";
    ok = ok && socketpair_http(cfg, r1, sizeof r1 - 1, &handled, &rep) && handled == 1 && rep.status == 405 &&
         rep.has_allow && strcmp(rep.hdr_allow.data, "GET") == 0 && error_body_is_valid(&rep);
    http_reply_free(&rep);
    ok = ok && socketpair_http(cfg, r2, sizeof r2 - 1, &handled, &rep) && handled == 1 && rep.status == 405 &&
         rep.has_allow && strcmp(rep.hdr_allow.data, "POST") == 0 && error_body_is_valid(&rep);
    http_reply_free(&rep);
    ok = ok && socketpair_http(cfg, r3, sizeof r3 - 1, &handled, &rep) && handled == 1 && rep.status == 405 &&
         rep.has_allow && strcmp(rep.hdr_allow.data, "POST") == 0 && error_body_is_valid(&rep);
    http_reply_free(&rep);
  }
  /* 411, 415, Content-Type params accepted, 413, empty/blank/NUL body 400. */
  {
    static const char r411[] = "POST /mcp HTTP/1.1\r\nContent-Type: application/json\r\n\r\n{}";
    static const char r415[] = "POST /mcp HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: text/plain\r\n\r\n{}";
    static const char r415s[] = "POST /mcp HTTP/1.1\r\nContent-Length: 2\r\n"
                                "Content-Type: application/json garbage\r\n\r\n{}";
    static const char rct[] = "POST /mcp HTTP/1.1\r\nContent-Length: 2\r\n"
                              "Content-Type: APPLICATION/JSON \t; charset=utf-8\r\n\r\n{}";
    static const char r413a[] = "POST /mcp HTTP/1.1\r\nContent-Length: 1048577\r\n"
                                "Content-Type: application/json\r\n\r\n";
    static const char r413b[] = "POST /v1/tools/list-base HTTP/1.1\r\nContent-Length: 1048321\r\n"
                                "Content-Type: application/json\r\n\r\n";
    static const char r0[] = "POST /mcp HTTP/1.1\r\nContent-Length: 0\r\nContent-Type: application/json\r\n\r\n";
    static const char rbl[] = "POST /mcp HTTP/1.1\r\nContent-Length: 3\r\nContent-Type: application/json\r\n\r\n \r\n";
    static const char rnul[] = "POST /mcp HTTP/1.1\r\nContent-Length: 3\r\nContent-Type: application/json\r\n\r\n{\0}";
    ok = ok && sp_expect_err(cfg, r411, sizeof r411 - 1, 411);
    ok = ok && sp_expect_err(cfg, r415, sizeof r415 - 1, 415);
    ok = ok && sp_expect_err(cfg, r415s, sizeof r415s - 1, 415);
    /* The request passes the 415 check: /mcp answers the body `{}` with
       HTTP 200 and a JSON-RPC error. */
    HttpReply mrep;
    int mhandled = 0;
    memset(&mrep, 0, sizeof mrep);
    ok = ok && socketpair_http(cfg, rct, sizeof rct - 1, &mhandled, &mrep) && mrep.status == 200;
    http_reply_free(&mrep);
    ok = ok && sp_expect_err(cfg, r413a, sizeof r413a - 1, 413);
    ok = ok && sp_expect_err(cfg, r413b, sizeof r413b - 1, 413);
    ok = ok && sp_expect_err(cfg, r0, sizeof r0 - 1, 400);
    ok = ok && sp_expect_err(cfg, rbl, sizeof rbl - 1, 400);
    ok = ok && sp_expect_err(cfg, rnul, sizeof rnul - 1, 400);
  }
  /* All 5 gavel tool routes are wired in u3: bad args -> 400, valid unpaid -> 402. */
  {
    static const char *const bad_empty[3] = {"/v1/tools/check", "/v1/tools/fmt", "/v1/tools/explain"};
    static const char *const paid_empty[2] = {"/v1/tools/list-base", "/v1/tools/show-law"};
    static const char r_arr[] =
        "POST /v1/tools/check HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n[]";
    static const char r_path[] =
        "POST /v1/tools/check HTTP/1.1\r\nContent-Length: 17\r\nContent-Type: application/json\r\n\r\n"
        "{\"path\":\"a.lang\"}";
    static const char r_src[] =
        "POST /v1/tools/check HTTP/1.1\r\nContent-Length: 14\r\nContent-Type: application/json\r\n\r\n"
        "{\"source\":\"x\"}";
    static const char r_badsig[] =
        "POST /v1/tools/list-base HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n"
        "PAYMENT-SIGNATURE: !!!!\r\n\r\n{}";
    ok = ok && sp_expect_err(cfg, r_arr, sizeof r_arr - 1, 400);
    ok = ok && sp_expect_err(cfg, r_path, sizeof r_path - 1, 400);
    for (int i = 0; ok && i < 3; i++) {
      char req[256];
      int n = snprintf(req, sizeof req,
                       "POST %s HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}",
                       bad_empty[i]);
      ok = n > 0 && (size_t)n < sizeof req && sp_expect_err(cfg, req, (size_t)n, 400);
    }
    for (int i = 0; ok && i < 2; i++) {
      char req[256];
      char b64[8192];
      size_t blen = 0;
      int n = snprintf(req, sizeof req,
                       "POST %s HTTP/1.1\r\nContent-Length: 2\r\nContent-Type: application/json\r\n\r\n{}",
                       paid_empty[i]);
      ok = n > 0 && (size_t)n < sizeof req && socketpair_http(cfg, req, (size_t)n, &handled, &rep) && handled == 1 &&
           rep.status == 402 && rep.has_cache && strcmp(rep.hdr_cache.data, "no-store") == 0 && rep.has_pay_req &&
           x402_header_encode(rep.body.data, rep.body.len, b64, sizeof b64, &blen) &&
           rep.hdr_pay_req.len == blen && memcmp(rep.hdr_pay_req.data, b64, blen) == 0;
      http_reply_free(&rep);
    }
    ok = ok && socketpair_http(cfg, r_src, sizeof r_src - 1, &handled, &rep) && handled == 1 && rep.status == 402 &&
         rep.has_pay_req;
    http_reply_free(&rep);
    ok = ok && socketpair_http(cfg, r_badsig, sizeof r_badsig - 1, &handled, &rep) && handled == 1 &&
         rep.status == 402 && rep.body.data != NULL &&
         strstr(rep.body.data, "invalid PAYMENT-SIGNATURE header") != NULL;
    http_reply_free(&rep);
  }
  return ok;
}

static int unit_http_parser(void) {
  ServeConfig cfg;
  init_unit_cfg(&cfg);
  return unit_http_health_and_head(&cfg) && unit_http_routes_and_body(&cfg);
}

/* ---- Unit check 4: config validators (Q-S18-7, D-S18-3) ---- */

static int unit_config_checks(void) {
  X402Url u;
  char pub[SERVE_URL_MAX + 1];
  int ok = 1;
  ok = ok && x402_address_ok(TEST_PAY_TO) && x402_address_ok("0xAbCdEf0123456789abcdef0123456789ABCDEF01");
  ok = ok && !x402_address_ok(NULL) && !x402_address_ok("") && !x402_address_ok("0x1234") &&
       !x402_address_ok("111111111111111111111111111111111111111111") &&
       !x402_address_ok("0x111111111111111111111111111111111111111g");
  /* D-S18-3: loopback 127.0.0.1 or localhost only. */
  ok = ok && x402_url_parse("http://127.0.0.1:8402/v2/", &u) && strcmp(u.host, "127.0.0.1") == 0 &&
       strcmp(u.port, "8402") == 0 && strcmp(u.base, "/v2") == 0;
  ok = ok && x402_url_parse("http://localhost", &u) && strcmp(u.host, "localhost") == 0 &&
       strcmp(u.port, "80") == 0 && strcmp(u.base, "") == 0;
  ok = ok && x402_url_parse("http://127.0.0.1:8402/", &u) && strcmp(u.base, "") == 0;
  ok = ok && !x402_url_parse(NULL, &u);
  ok = ok && !x402_url_parse("https://127.0.0.1:8402", &u);
  ok = ok && !x402_url_parse("http://example.com:8402", &u);
  ok = ok && !x402_url_parse("http://127.0.0.2:8402", &u);
  ok = ok && !x402_url_parse("http://localhost.evil:8402", &u);
  ok = ok && !x402_url_parse("http://user@127.0.0.1:8402", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:8402?q=1", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:8402/v2?q=1", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:8402/v2#frag", &u);
  ok = ok && !x402_url_parse("http://[::1]:8402", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:0", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:08402", &u);
  ok = ok && !x402_url_parse("http://127.0.0.1:65536", &u);
  /* Networks: base, base-sepolia, and CAIP-2 ids. */
  ok = ok && x402_network("base") != NULL && strcmp(x402_network("base")->caip2, "eip155:8453") == 0;
  ok = ok && x402_network("eip155:8453") != NULL && strcmp(x402_network("eip155:8453")->caip2, "eip155:8453") == 0;
  ok = ok && x402_network("base-sepolia") != NULL && strcmp(x402_network("base-sepolia")->caip2, "eip155:84532") == 0;
  ok = ok && x402_network("eip155:84532") != NULL && strcmp(x402_network("eip155:84532")->caip2, "eip155:84532") == 0;
  ok = ok && x402_network(NULL) == NULL && x402_network("") == NULL && x402_network("mainnet") == NULL;
  /* Public URL validation. */
  ok = ok && serve_public_url_copy("https://api.example.test:8443/gavel/", pub) &&
       strcmp(pub, "https://api.example.test:8443/gavel") == 0;
  ok = ok && serve_public_url_copy("http://127.0.0.1:8080", pub) && strcmp(pub, "http://127.0.0.1:8080") == 0;
  ok = ok && !serve_public_url_copy("http://", pub);
  ok = ok && !serve_public_url_copy("https://example.test:65536/path", pub);
  ok = ok && !serve_public_url_copy("https://user@example.test", pub);
  ok = ok && !serve_public_url_copy("https://example.test/a?b=1", pub);
  return ok;
}

/* ---- Unit check 5: count log line format ---- */

static int unit_count_log(void) {
  static const char want[] = "1\tGET\t/health\t-\t200\tfree\t0\n2\tPOST\t/v1/tools/check\tcheck\t200\tsettled\t10000\n";
  char *buf = NULL;
  size_t len = 0;
  FILE *mem = open_memstream(&buf, &len);
  int ok = mem != NULL &&
           serve_count_line(mem, 1, "GET", "/health", "-", 200, "free", "0") &&
           serve_count_line(mem, 2, "POST", "/v1/tools/check", "check", 200, "settled", "10000");
  if (mem != NULL && fclose(mem) != 0) ok = 0;
  ok = ok && buf != NULL && len == sizeof want - 1 && memcmp(buf, want, len) == 0;
  free(buf);
  return ok;
}

/* ---- Unit check 6: x402 wire layer (D-S18-3, D-S18-5, Q-S18-5) ---- */

static int json_str_eq(const JsonValue *obj, const char *key, const char *want) {
  const char *s = json_get_string(json_member(obj, key));
  return s != NULL && strcmp(s, want) == 0;
}

static int json_num_eq(const JsonValue *obj, const char *key, const char *want) {
  const JsonValue *v = json_member(obj, key);
  return v != NULL && v->kind == JSON_NUMBER && strcmp(v->text, want) == 0;
}

static int unit_x402_tables(void) {
  static const char *const tools[5] = {"check", "fmt", "explain", "list-base", "show-law"};
  const X402Network *base = x402_network("base");
  const X402Network *sep = x402_network("base-sepolia");
  X402Url u;
  int ok = X402_TOOL_COUNT == 5 && X402_NETWORK_COUNT == 2;
  for (size_t i = 0; i < 5; i++) {
    const X402Price *p = x402_price_at(i);
    ok = ok && p != NULL && p == x402_price(tools[i]) && strcmp(p->tool, tools[i]) == 0 &&
         strcmp(p->usd, "$0.01") == 0 && strcmp(p->amount, "10000") == 0;
  }
  ok = ok && x402_price_at(5) == NULL && x402_price(NULL) == NULL && x402_price("nope") == NULL;
  ok = ok && base != NULL && base == x402_network_at(0) && base == x402_network("eip155:8453") &&
       strcmp(base->caip2, "eip155:8453") == 0 && strcmp(base->eip712_version, "2") == 0;
  ok = ok && sep != NULL && sep == x402_network_at(1) && sep == x402_network("eip155:84532") &&
       strcmp(sep->caip2, "eip155:84532") == 0 &&
       strcmp(sep->asset, "0x036CbD53842c5426634e7929541eC2318f3dCF7e") == 0 &&
       strcmp(sep->eip712_name, "USDC") == 0 && strcmp(sep->eip712_version, "2") == 0;
  ok = ok && x402_network_at(2) == NULL && x402_network(NULL) == NULL && x402_network("mainnet") == NULL;
  ok = ok && x402_address_ok(TEST_PAY_TO) && x402_address_ok("0xAbCdEf0123456789abcdef0123456789ABCDEF01");
  ok = ok && !x402_address_ok(NULL) && !x402_address_ok("") && !x402_address_ok("0x1234") &&
       !x402_address_ok("111111111111111111111111111111111111111111") &&
       !x402_address_ok("0x111111111111111111111111111111111111111g");
  ok = ok && x402_url_parse("http://127.0.0.1:8402/v2/", &u) && strcmp(u.host, "127.0.0.1") == 0 &&
       strcmp(u.port, "8402") == 0 && strcmp(u.base, "/v2") == 0;
  ok = ok && x402_url_parse("http://localhost", &u) && strcmp(u.host, "localhost") == 0 &&
       strcmp(u.port, "80") == 0 && strcmp(u.base, "") == 0;
  ok = ok && x402_url_parse("http://127.0.0.1:8402/", &u) && strcmp(u.base, "") == 0;
  ok = ok && !x402_url_parse(NULL, &u) && !x402_url_parse("https://127.0.0.1:8402", &u) &&
       !x402_url_parse("http://example.com:8402", &u) && !x402_url_parse("http://127.0.0.2:8402", &u) &&
       !x402_url_parse("http://localhost.evil:8402", &u) && !x402_url_parse("http://user@127.0.0.1:8402", &u) &&
       !x402_url_parse("http://127.0.0.1:8402?q=1", &u) && !x402_url_parse("http://127.0.0.1:8402/v2#f", &u) &&
       !x402_url_parse("http://[::1]:8402", &u) && !x402_url_parse("http://127.0.0.1:0", &u) &&
       !x402_url_parse("http://127.0.0.1:08402", &u) && !x402_url_parse("http://127.0.0.1:65536", &u);
  return ok;
}

static int unit_x402_required(void) {
  const X402Network *sep = x402_network("base-sepolia");
  const X402Price *price = x402_price("check");
  char buf[2048];
  size_t len = 0;
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *res;
  const JsonValue *acc;
  const JsonValue *item;
  const JsonValue *extra;
  int ok = sep != NULL && price != NULL &&
           x402_required_json(sep, TEST_PAY_TO, price, "http://127.0.0.1:8080/v1/tools/check", NULL, buf,
                              sizeof buf, &len) &&
           len > 0 && !x402_required_json(sep, TEST_PAY_TO, price, "http://127.0.0.1", NULL, buf, 16, &len) &&
           !x402_requirements_json(sep, TEST_PAY_TO, price, buf, 16, &len);
  if (!ok) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, buf, len, &root, &diag) && root.kind == JSON_OBJECT &&
       json_num_eq(&root, "x402Version", "2") && json_str_eq(&root, "error", "payment required");
  res = ok ? json_member(&root, "resource") : NULL;
  acc = ok ? json_member(&root, "accepts") : NULL;
  item = acc != NULL && acc->kind == JSON_ARRAY && acc->count == 1 ? acc->first : NULL;
  extra = item != NULL ? json_member(item, "extra") : NULL;
  ok = ok && res != NULL && res->kind == JSON_OBJECT &&
       json_str_eq(res, "url", "http://127.0.0.1:8080/v1/tools/check") &&
       json_str_eq(res, "description", "gavel-lang check tool") &&
       json_str_eq(res, "mimeType", "application/json") && item != NULL && item->kind == JSON_OBJECT &&
       json_str_eq(item, "scheme", "exact") && json_str_eq(item, "network", "eip155:84532") &&
       json_str_eq(item, "amount", "10000") && json_str_eq(item, "asset", sep->asset) &&
       json_str_eq(item, "payTo", TEST_PAY_TO) && json_num_eq(item, "maxTimeoutSeconds", "60") &&
       extra != NULL && extra->kind == JSON_OBJECT && json_str_eq(extra, "name", "USDC") &&
       json_str_eq(extra, "version", "2");
  arena_release(&arena);
  if (!ok) return 0;
  ok = x402_required_json(sep, TEST_PAY_TO, price, "http://127.0.0.1/v1/tools/check", "bad\x07\x01", buf,
                          sizeof buf, &len);
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = ok && json_parse(&arena, buf, len, &root, &diag) && json_str_eq(&root, "error", "bad??");
  arena_release(&arena);
  return ok;
}

static int decode_rejects_json(const char *json, size_t n, const X402Network *net, const char *pay_to,
                               const X402Price *price) {
  char hdr[4096];
  char out[4096];
  size_t hlen = 0;
  size_t olen = 0;
  return x402_header_encode(json, n, hdr, sizeof hdr, &hlen) &&
         !x402_payment_decode(hdr, hlen, net, pay_to, price, out, sizeof out, &olen);
}

static int unit_x402_payment(void) {
  static const char good[] =
      "{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\","
      "\"amount\":\"10000\",\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
      "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{\"signature\":\"0x00\"}}";
  static const char *const bad_cases[] = {
      "{",
      "[]",
      ("{\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":1,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":\"2\",\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":[]}"),
      "{\"x402Version\":2,\"payload\":{}}",
      "{\"x402Version\":2,\"accepted\":[],\"payload\":{}}",
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"upto\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:8453\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"9999\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":10000,"
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x833589fCD6eDb6E08f4c7C32D4f71b54bdA02913\","
       "\"payTo\":\"0x1111111111111111111111111111111111111111\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\","
       "\"payTo\":\"0x2222222222222222222222222222222222222222\"},\"payload\":{}}"),
      ("{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"10000\","
       "\"asset\":\"0x036CbD53842c5426634e7929541eC2318f3dCF7e\"},\"payload\":{}}"),
  };
  static const char with_nul[] = {'{', '\0', '}'};
  const X402Network *sep = x402_network("base-sepolia");
  const X402Price *price = x402_price("check");
  char hdr[4096];
  char out[4096];
  size_t hlen = 0;
  size_t olen = 0;
  char *big = malloc(X402_HEADER_MAX + 4);
  int ok = sep != NULL && price != NULL && big != NULL;
  if (!ok) {
    free(big);
    return 0;
  }
  memset(big, 'A', X402_HEADER_MAX + 4);
  ok = x402_header_encode(good, sizeof good - 1, hdr, sizeof hdr, &hlen) &&
       x402_payment_decode(hdr, hlen, sep, TEST_PAY_TO, price, out, sizeof out, &olen) &&
       olen == sizeof good - 1 && memcmp(out, good, olen) == 0 && out[olen] == '\0';
  ok = ok && !x402_payment_decode("", 0, sep, TEST_PAY_TO, price, out, sizeof out, &olen) &&
       !x402_payment_decode(big, X402_HEADER_MAX + 4, sep, TEST_PAY_TO, price, out, sizeof out, &olen) &&
       !x402_payment_decode("!!!!", 4, sep, TEST_PAY_TO, price, out, sizeof out, &olen) &&
       !x402_payment_decode("abc", 3, sep, TEST_PAY_TO, price, out, sizeof out, &olen) &&
       !x402_payment_decode(hdr, hlen, sep, TEST_PAY_TO, price, out, 8, &olen) &&
       decode_rejects_json(with_nul, sizeof with_nul, sep, TEST_PAY_TO, price);
  for (size_t i = 0; ok && i < sizeof bad_cases / sizeof bad_cases[0]; i++) {
    ok = decode_rejects_json(bad_cases[i], strlen(bad_cases[i]), sep, TEST_PAY_TO, price);
  }
  free(big);
  return ok;
}

static int unit_x402_wire(void) {
  return unit_x402_tables() && unit_x402_required() && unit_x402_payment();
}

/* ---- Unit check 7: mcp_handle allow_path 0 (Q-S18-4) ---- */

static int unit_mcp_calls = 0;

static int unit_mcp_counting_tool(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  (void)tool;
  (void)args;
  (void)err;
  unit_mcp_calls++;
  (void)fputs("ok", out);
  return 0;
}

static int run_mcp_once(const McpConfig *cfg, const char *req, char **out, size_t *out_len) {
  FILE *mem = open_memstream(out, out_len);
  int ok = mem != NULL && mcp_handle(cfg, req, strlen(req), unit_mcp_counting_tool, mem);
  if (mem != NULL && fclose(mem) != 0) ok = 0;
  return ok;
}

static int check_mcp_tools_schema(const char *json, size_t len, int expect_path) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *res;
  const JsonValue *tools;
  const JsonValue *item;
  int seen_prog = 0;
  int ok;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, json, len, &root, &diag);
  res = ok ? json_member(&root, "result") : NULL;
  tools = res != NULL ? json_member(res, "tools") : NULL;
  ok = ok && tools != NULL && tools->kind == JSON_ARRAY && tools->count == 5;
  for (item = ok ? tools->first : NULL; ok && item != NULL; item = item->next) {
    const char *name = json_get_string(json_member(item, "name"));
    const char *desc = json_get_string(json_member(item, "description"));
    const JsonValue *schema = json_member(item, "inputSchema");
    const JsonValue *props = schema != NULL ? json_member(schema, "properties") : NULL;
    const JsonValue *req = schema != NULL ? json_member(schema, "required") : NULL;
    if (name == NULL || (strcmp(name, "check") != 0 && strcmp(name, "fmt") != 0)) continue;
    seen_prog++;
    ok = ok && desc != NULL && props != NULL && json_member(props, "source") != NULL;
    ok = ok && ((json_member(props, "path") != NULL) == expect_path);
    ok = ok && ((strstr(desc, "path") != NULL) == expect_path);
    ok = ok && (expect_path ? (req == NULL) : (req != NULL && req->kind == JSON_ARRAY && req->count == 1 &&
                                               req->first != NULL && json_get_string(req->first) != NULL &&
                                               strcmp(json_get_string(req->first), "source") == 0));
  }
  arena_release(&arena);
  return ok && seen_prog == 2;
}

static int unit_mcp_allow_path(void) {
  static const McpConfig no_path = {0};
  static const McpConfig with_path = {1};
  static const char list_req[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}";
  static const char call_path_check[] =
      "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
      "\"params\":{\"name\":\"check\",\"arguments\":{\"path\":\"a.lang\"}}}";
  static const char call_path_fmt[] =
      "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
      "\"params\":{\"name\":\"fmt\",\"arguments\":{\"path\":\"a.lang\"}}}";
  static const char call_both[] =
      "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
      "\"params\":{\"name\":\"check\",\"arguments\":{\"path\":\"a.lang\",\"source\":\"x\"}}}";
  static const char call_src[] =
      "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
      "\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"x\"}}}";
  static const char notif[] = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}";
  char *out = NULL;
  size_t len = 0;
  int ok = 1;
  ok = ok && run_mcp_once(&no_path, list_req, &out, &len) && check_mcp_tools_schema(out, len, 0);
  free(out);
  out = NULL;
  ok = ok && run_mcp_once(&with_path, list_req, &out, &len) && check_mcp_tools_schema(out, len, 1);
  free(out);
  out = NULL;
  unit_mcp_calls = 0;
  ok = ok && run_mcp_once(&no_path, call_path_check, &out, &len) && unit_mcp_calls == 0 &&
       strstr(out, "\"code\":-32602") != NULL;
  free(out);
  out = NULL;
  ok = ok && run_mcp_once(&no_path, call_path_fmt, &out, &len) && unit_mcp_calls == 0 &&
       strstr(out, "\"code\":-32602") != NULL;
  free(out);
  out = NULL;
  ok = ok && run_mcp_once(&no_path, call_both, &out, &len) && unit_mcp_calls == 0 &&
       strstr(out, "\"code\":-32602") != NULL;
  free(out);
  out = NULL;
  ok = ok && run_mcp_once(&no_path, call_src, &out, &len) && unit_mcp_calls == 1 &&
       strstr(out, "\"isError\":false") != NULL;
  free(out);
  out = NULL;
  ok = ok && run_mcp_once(&no_path, notif, &out, &len) && len == 0;
  free(out);
  out = NULL;
  unit_mcp_calls = 0;
  ok = ok && run_mcp_once(&with_path, call_path_check, &out, &len) && unit_mcp_calls == 1 &&
       strstr(out, "\"isError\":false") != NULL;
  free(out);
  return ok;
}

static int run_unit(void) {
  int passed = check_report("serve unit", "base64", unit_base64());
  passed += check_report("serve unit", "json normalizer", unit_json_normalizer());
  passed += check_report("serve unit", "http parser", unit_http_parser());
  passed += check_report("serve unit", "config checks", unit_config_checks());
  passed += check_report("serve unit", "count log", unit_count_log());
  passed += check_report("serve unit", "x402 wire", unit_x402_wire());
  passed += check_report("serve unit", "mcp allow_path 0", unit_mcp_allow_path());
  printf("serve unit: %d passed\n", passed);
  return passed == UNIT_CHECKS ? 0 : 1;
}

/* ---- Subprocess helpers for --startup ---- */

static int reap_pid(pid_t pid, int *st) {
  pid_t r;
  do {
    r = waitpid(pid, st, 0);
  } while (r < 0 && errno == EINTR);
  return r == pid;
}

static void kill_proc(ServeProc *sp) {
  int st = 0;
  if (!sp->alive) return;
  kill(sp->pid, SIGKILL);
  (void)reap_pid(sp->pid, &st);
  if (sp->out_fd >= 0) {
    close(sp->out_fd);
    sp->out_fd = -1;
  }
  sp->alive = 0;
}

static int read_line_timeout(int fd, char *dst, size_t cap, int timeout_ms) {
  long long deadline = now_ms() + timeout_ms;
  size_t len = 0;
  while (len + 1 < cap) {
    long long left = deadline - now_ms();
    if (left <= 0) return 0;
    struct pollfd p = {fd, POLLIN, 0};
    int pr = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) return 0;
    ssize_t r = read(fd, dst + len, 1);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return 0;
    if (dst[len] == '\n') {
      dst[len] = '\0';
      return 1;
    }
    len++;
  }
  return 0;
}

static void apply_serve_env(const ServeEnv *env) {
  unsetenv("GAVEL_PAY_TO");
  unsetenv("GAVEL_FACILITATOR_URL");
  unsetenv("GAVEL_NETWORK");
  if (env == NULL) return;
  if (env->pay_to != NULL) setenv("GAVEL_PAY_TO", env->pay_to, 1);
  if (env->facilitator != NULL) setenv("GAVEL_FACILITATOR_URL", env->facilitator, 1);
  if (env->network != NULL) setenv("GAVEL_NETWORK", env->network, 1);
}

static void exec_serve_child(int pfd[2], char *const *argv, const ServeEnv *env) {
  apply_serve_env(env);
  close(pfd[0]);
  if (dup2(pfd[1], STDOUT_FILENO) < 0) _exit(127);
  close(pfd[1]);
  execv(argv[0], argv);
  _exit(127);
}

static int start_serve(ServeProc *sp, char *const *argv, const ServeEnv *env) {
  int pfd[2];
  char line[256];
  memset(sp, 0, sizeof *sp);
  sp->out_fd = -1;
  if (pipe(pfd) != 0) return 0;
  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return 0;
  }
  if (pid == 0) exec_serve_child(pfd, argv, env);
  close(pfd[1]);
  sp->pid = pid;
  sp->out_fd = pfd[0];
  sp->alive = 1;
  if (!read_line_timeout(sp->out_fd, line, sizeof line, IO_TIMEOUT_MS) || strncmp(line, "listening ", 10) != 0 ||
      !x402_url_parse(line + 10, &sp->url)) {
    kill_proc(sp);
    return 0;
  }
  return 1;
}

static int wait_proc_exit(ServeProc *sp, int timeout_ms, int *exit_code) {
  long long deadline = now_ms() + timeout_ms;
  char sink[64];
  int st = 0;
  for (;;) {
    long long left = deadline - now_ms();
    if (left <= 0) {
      kill_proc(sp);
      return 0;
    }
    struct pollfd p = {sp->out_fd, POLLIN, 0};
    int pr = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) {
      kill_proc(sp);
      return 0;
    }
    ssize_t r = read(sp->out_fd, sink, sizeof sink);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
  }
  close(sp->out_fd);
  sp->out_fd = -1;
  if (!reap_pid(sp->pid, &st)) {
    kill_proc(sp);
    return 0;
  }
  sp->alive = 0;
  if (!WIFEXITED(st)) return 0;
  *exit_code = WEXITSTATUS(st);
  return 1;
}

static void exec_cli_fail_child(int efd[2], int ofd[2], char *const *argv, const ServeEnv *env) {
  apply_serve_env(env);
  close(efd[0]);
  close(ofd[0]);
  if (dup2(ofd[1], STDOUT_FILENO) < 0 || dup2(efd[1], STDERR_FILENO) < 0) _exit(127);
  close(efd[1]);
  close(ofd[1]);
  execv(argv[0], argv);
  _exit(127);
}

static int run_serve_cli_fail(char *const *argv, const ServeEnv *env, int want_exit, const char *want_diag) {
  int efd[2];
  int ofd[2];
  Buf err = {0};
  long long deadline = now_ms() + IO_TIMEOUT_MS;
  int st = 0;
  if (pipe(efd) != 0) return 0;
  if (pipe(ofd) != 0) {
    close(efd[0]);
    close(efd[1]);
    return 0;
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(efd[0]);
    close(efd[1]);
    close(ofd[0]);
    close(ofd[1]);
    return 0;
  }
  if (pid == 0) exec_cli_fail_child(efd, ofd, argv, env);
  close(efd[1]);
  close(ofd[1]);
  close(ofd[0]);
  for (;;) {
    long long left = deadline - now_ms();
    if (left <= 0) {
      kill(pid, SIGKILL);
      break;
    }
    struct pollfd p = {efd[0], POLLIN, 0};
    int pr = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) {
      kill(pid, SIGKILL);
      break;
    }
    char chunk[256];
    ssize_t r = read(efd[0], chunk, sizeof chunk);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) break;
    (void)buf_add(&err, chunk, (size_t)r);
  }
  close(efd[0]);
  int ok = reap_pid(pid, &st) && WIFEXITED(st) && WEXITSTATUS(st) == want_exit && err.data != NULL &&
           strstr(err.data, want_diag) != NULL;
  free(err.data);
  return ok;
}

static int check_health_live(const X402Url *url) {
  HttpReply rep;
  int ok = http_get_tcp(url, "/health", &rep) && rep.status == 200 && rep.has_conn &&
           strcmp(rep.hdr_conn.data, "close") == 0 && rep.body.data != NULL &&
           strcmp(rep.body.data, "{\"status\":\"ok\",\"version\":\"S18\"}") == 0;
  http_reply_free(&rep);
  return ok;
}

static int startup_invalid_flags(void) {
  char *av_pay[] = {"build/langc", "serve", "--pay-to", "0x1234", "--facilitator", "http://127.0.0.1:8402",
                    "--network", "base-sepolia", "--port", "0", NULL};
  char *av_https[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                      "https://127.0.0.1:8402", "--network", "base-sepolia", "--port", "0", NULL};
  char *av_remote[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                       "http://example.com:8402", "--network", "base-sepolia", "--port", "0", NULL};
  char *av_query[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                      "http://127.0.0.1:8402/v1?x=1", "--network", "base-sepolia", "--port", "0", NULL};
  char *av_net[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                    "http://127.0.0.1:8402", "--network", "mainnet", "--port", "0", NULL};
  char *av_pub[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                    "http://127.0.0.1:8402", "--network", "base-sepolia", "--public-url", "http://", "--port", "0",
                    NULL};
  char *av_bind[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                     "http://127.0.0.1:8402", "--network", "base-sepolia", "--bind", "not-an-ip", "--port", "0", NULL};
  char *av_port[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                     "http://127.0.0.1:8402", "--network", "base-sepolia", "--port", "70000", NULL};
  char *av_dup[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--pay-to", (char *)TEST_PAY_TO,
                    "--facilitator", "http://127.0.0.1:8402", "--network", "base-sepolia", NULL};
  char *av_unk[] = {"build/langc", "serve", "--bogus", "1", NULL};
  char *av_kit[] = {"build/langc", "--kit", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                    "http://127.0.0.1:8402", "--network", "base-sepolia", "--port", "0", NULL};
  return run_serve_cli_fail(av_pay, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_https, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_remote, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_query, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_net, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_pub, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_bind, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_port, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_dup, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_unk, NULL, 2, "langc: USAGE: serve:") &&
         run_serve_cli_fail(av_kit, NULL, 2, "langc: USAGE: serve:");
}

static int startup_env_and_max_requests(void) {
  ServeProc sp;
  int code = -1;
  /* Env provides pay-to + network; flag overrides bad env facilitator. */
  ServeEnv env = {TEST_PAY_TO, "https://bad.example", "base-sepolia"};
  char *av[] = {"build/langc", "serve", "--facilitator", "http://localhost:8402", "--port", "0", "--max-requests", "1",
                NULL};
  if (!start_serve(&sp, av, &env)) return 0;
  int ok = check_health_live(&sp.url) && wait_proc_exit(&sp, IO_TIMEOUT_MS, &code) && code == 0;
  kill_proc(&sp);
  return ok;
}

static int startup_caip2_and_sigterm(void) {
  ServeProc sp;
  int code = -1;
  char *av[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator", "http://127.0.0.1:8402",
                "--network", "eip155:84532", "--port", "0", NULL};
  if (!start_serve(&sp, av, NULL)) return 0;
  int ok = check_health_live(&sp.url);
  kill(sp.pid, SIGTERM);
  ok = ok && wait_proc_exit(&sp, IO_TIMEOUT_MS, &code) && code == 0;
  kill_proc(&sp);
  return ok;
}

static int run_startup(void) {
  int passed = 0;
  char *av_no_pay[] = {"build/langc", "serve", "--facilitator", "http://127.0.0.1:8402", "--network", "base-sepolia",
                       "--port", "0", NULL};
  char *av_no_fac[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--network", "base-sepolia", "--port",
                       "0", NULL};
  char *av_no_net[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                       "http://127.0.0.1:8402", "--port", "0", NULL};
  char *av_bad_log[] = {"build/langc", "serve", "--pay-to", (char *)TEST_PAY_TO, "--facilitator",
                        "http://127.0.0.1:8402", "--network", "base-sepolia", "--port", "0", "--count-log",
                        "/dev/null/cannot-open.tsv", NULL};
  passed += check_report("serve startup", "missing pay-to",
                         run_serve_cli_fail(av_no_pay, NULL, 2, "langc: USAGE: serve:"));
  passed += check_report("serve startup", "missing facilitator",
                         run_serve_cli_fail(av_no_fac, NULL, 2, "langc: USAGE: serve:"));
  passed += check_report("serve startup", "missing network",
                         run_serve_cli_fail(av_no_net, NULL, 2, "langc: USAGE: serve:"));
  passed += check_report("serve startup", "invalid flags and --kit", startup_invalid_flags());
  passed += check_report("serve startup", "env fallback and max-requests", startup_env_and_max_requests());
  passed += check_report("serve startup", "caip2 network and sigterm", startup_caip2_and_sigterm());
  passed += check_report("serve startup", "count-log open fail",
                         run_serve_cli_fail(av_bad_log, NULL, 2, "langc: IO: serve:"));
  printf("serve startup: %d of %d\n", passed, STARTUP_CHECKS);
  return passed == STARTUP_CHECKS ? 0 : 1;
}

/* ---- Shared live HTTP, stub stats, payment and raw-responder helpers ---- */

typedef struct {
  unsigned long verify_calls;
  unsigned long settle_calls;
  unsigned long settled_nonces;
} StubStats;

static int http_req_tcp(const X402Url *url, const char *method, const char *target, const char *extra_hdrs,
                        const char *body, size_t body_len, HttpReply *rep) {
  Buf req = {0};
  char head[512];
  memset(rep, 0, sizeof *rep);
  int hn = body != NULL
               ? snprintf(head, sizeof head,
                          "%s %s HTTP/1.1\r\nHost: %s:%s\r\nContent-Type: application/json\r\n"
                          "Content-Length: %zu\r\nConnection: close\r\n",
                          method, target, url->host, url->port, body_len)
               : snprintf(head, sizeof head, "%s %s HTTP/1.1\r\nHost: %s:%s\r\nConnection: close\r\n", method, target,
                          url->host, url->port);
  int ok = hn > 0 && (size_t)hn < sizeof head && buf_add(&req, head, (size_t)hn);
  if (ok && extra_hdrs != NULL) ok = buf_add(&req, extra_hdrs, strlen(extra_hdrs));
  ok = ok && buf_add(&req, "\r\n", 2);
  if (ok && body != NULL && body_len > 0) ok = buf_add(&req, body, body_len);
  if (ok) ok = http_raw_tcp_ms(url, req.data, req.len, rep, IO_TIMEOUT_MS);
  free(req.data);
  return ok;
}

static int http_post_hdr_tcp(const X402Url *url, const char *target, const char *body, const char *extra_hdrs,
                             HttpReply *rep) {
  return http_req_tcp(url, "POST", target, extra_hdrs, body, strlen(body), rep);
}

static int http_post_tcp(const X402Url *url, const char *target, const char *body, const char *pay_sig,
                         HttpReply *rep) {
  Buf req = {0};
  char head[512];
  size_t blen = strlen(body);
  memset(rep, 0, sizeof *rep);
  int hn = snprintf(head, sizeof head,
                    "POST %s HTTP/1.1\r\nHost: %s:%s\r\nContent-Type: application/json\r\n"
                    "Content-Length: %zu\r\nConnection: close\r\n",
                    target, url->host, url->port, blen);
  int ok = hn > 0 && (size_t)hn < sizeof head && buf_add(&req, head, (size_t)hn);
  if (ok && pay_sig != NULL) {
    ok = buf_add(&req, "PAYMENT-SIGNATURE: ", 19) && buf_add(&req, pay_sig, strlen(pay_sig)) &&
         buf_add(&req, "\r\n", 2);
  }
  ok = ok && buf_add(&req, "\r\n", 2) && buf_add(&req, body, blen);
  if (ok) ok = http_raw_tcp_ms(url, req.data, req.len, rep, IO_TIMEOUT_MS);
  free(req.data);
  return ok;
}

static int json_ulong_member(const JsonValue *obj, const char *key, unsigned long *out) {
  const JsonValue *v = json_member(obj, key);
  char *end = NULL;
  if (v == NULL || v->kind != JSON_NUMBER) return 0;
  *out = strtoul(v->text, &end, 10);
  return end != NULL && *end == '\0';
}

static int stub_get_stats(const X402Url *stub_url, StubStats *st) {
  HttpReply rep;
  Arena arena;
  Diag diag;
  JsonValue root;
  memset(st, 0, sizeof *st);
  if (!http_get_tcp(stub_url, "/stats", &rep) || rep.status != 200 || rep.body.data == NULL) {
    http_reply_free(&rep);
    return 0;
  }
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, rep.body.data, rep.body.len, &root, &diag) && root.kind == JSON_OBJECT &&
           json_ulong_member(&root, "verify_calls", &st->verify_calls) &&
           json_ulong_member(&root, "settle_calls", &st->settle_calls) &&
           json_ulong_member(&root, "settled_nonces", &st->settled_nonces);
  arena_release(&arena);
  http_reply_free(&rep);
  return ok;
}

static int build_payment_json(const char *scheme, const char *caip2, const char *amount, const char *asset,
                              const char *pay_to, const char *sig, const char *nonce, const char *auth_val,
                              int version, char *dst, size_t cap, size_t *out_len) {
  int n = snprintf(dst, cap,
                   "{\"x402Version\":%d,\"accepted\":{\"scheme\":\"%s\",\"network\":\"%s\","
                   "\"amount\":\"%s\",\"asset\":\"%s\",\"payTo\":\"%s\"},"
                   "\"payload\":{\"signature\":\"%s\",\"authorization\":{\"from\":\"%s\","
                   "\"to\":\"%s\",\"value\":\"%s\",\"validAfter\":\"0\",\"validBefore\":\"9999999999\","
                   "\"nonce\":\"%s\"}}}",
                   version, scheme, caip2, amount, asset, pay_to, sig, TEST_PAYER, pay_to, auth_val, nonce);
  if (n <= 0 || (size_t)n >= cap) return 0;
  *out_len = (size_t)n;
  return 1;
}

static int build_payment_header(const X402Network *net, const char *pay_to, const char *amount, const char *sig,
                                const char *nonce, const char *auth_val, char *hdr, size_t cap) {
  char json[2048];
  size_t jlen = 0;
  size_t hlen = 0;
  return build_payment_json("exact", net->caip2, amount, net->asset, pay_to, sig, nonce, auth_val, 2, json,
                            sizeof json, &jlen) &&
         x402_header_encode(json, jlen, hdr, cap, &hlen);
}

static int check_402_challenge(const HttpReply *rep, const char *want_url, const char *want_err) {
  char b64[8192];
  size_t blen = 0;
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *res;
  const JsonValue *acc;
  const JsonValue *item;
  const X402Network *sep = x402_network("base-sepolia");
  int ok = sep != NULL && rep->status == 402 && rep->has_cache && strcmp(rep->hdr_cache.data, "no-store") == 0 &&
           rep->has_pay_req && rep->body.data != NULL &&
           x402_header_encode(rep->body.data, rep->body.len, b64, sizeof b64, &blen) &&
           rep->hdr_pay_req.len == blen && memcmp(rep->hdr_pay_req.data, b64, blen) == 0;
  if (!ok) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) && root.kind == JSON_OBJECT &&
       json_num_eq(&root, "x402Version", "2");
  if (ok && want_err != NULL) ok = json_str_eq(&root, "error", want_err);
  res = ok ? json_member(&root, "resource") : NULL;
  acc = ok ? json_member(&root, "accepts") : NULL;
  item = acc != NULL && acc->kind == JSON_ARRAY && acc->count == 1 ? acc->first : NULL;
  ok = ok && res != NULL && item != NULL && json_str_eq(item, "scheme", "exact") &&
       json_str_eq(item, "network", sep->caip2) && json_str_eq(item, "amount", "10000") &&
       json_str_eq(item, "asset", sep->asset) && json_str_eq(item, "payTo", TEST_PAY_TO);
  if (ok && want_url != NULL) ok = json_str_eq(res, "url", want_url);
  arena_release(&arena);
  return ok;
}

static int check_pay_resp_header(const HttpReply *rep) {
  Arena arena;
  Diag diag;
  JsonValue root;
  size_t dlen = 0;
  char *dec = NULL;
  const char *tx = NULL;
  int ok = rep->status == 200 && rep->has_pay_resp && rep->hdr_pay_resp.data != NULL && rep->body.data != NULL;
  if (ok) dec = malloc(X402_REPLY_MAX + 2);
  ok = ok && dec != NULL &&
       b64_decode(rep->hdr_pay_resp.data, rep->hdr_pay_resp.len, (unsigned char *)dec, X402_REPLY_MAX + 1, &dlen) &&
       dlen > 0;
  if (!ok) {
    free(dec);
    return 0;
  }
  dec[dlen] = '\0';
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, dec, dlen, &root, &diag) && root.kind == JSON_OBJECT &&
       json_member(&root, "success") != NULL && json_member(&root, "success")->kind == JSON_TRUE &&
       json_str_eq(&root, "network", "eip155:84532");
  tx = ok ? json_get_string(json_member(&root, "transaction")) : NULL;
  ok = ok && tx != NULL && strlen(tx) == 66 && tx[0] == '0' && tx[1] == 'x';
  arena_release(&arena);
  free(dec);
  return ok;
}

static int check_200_settled(const HttpReply *rep, int want_is_error, const char *want_substr) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *is_err = NULL;
  const JsonValue *content = NULL;
  if (!check_pay_resp_header(rep)) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) && root.kind == JSON_OBJECT;
  is_err = ok ? json_member(&root, "isError") : NULL;
  content = ok ? json_member(&root, "content") : NULL;
  ok = ok && is_err != NULL && is_err->kind == (want_is_error ? JSON_TRUE : JSON_FALSE) && content != NULL &&
       content->kind == JSON_ARRAY && content->count >= 1;
  arena_release(&arena);
  if (ok && want_substr != NULL) ok = strstr(rep->body.data, want_substr) != NULL;
  return ok;
}

static int check_mcp_200_settled(const HttpReply *rep, const char *want_str_id, int want_is_error,
                                 const char *want_substr) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *res = NULL;
  const JsonValue *is_err = NULL;
  const JsonValue *content = NULL;
  if (!check_pay_resp_header(rep)) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) && root.kind == JSON_OBJECT &&
           json_str_eq(&root, "jsonrpc", "2.0");
  if (ok && want_str_id != NULL) ok = json_str_eq(&root, "id", want_str_id);
  res = ok ? json_member(&root, "result") : NULL;
  is_err = res != NULL && res->kind == JSON_OBJECT ? json_member(res, "isError") : NULL;
  content = res != NULL && res->kind == JSON_OBJECT ? json_member(res, "content") : NULL;
  ok = ok && is_err != NULL && is_err->kind == (want_is_error ? JSON_TRUE : JSON_FALSE) && content != NULL &&
       content->kind == JSON_ARRAY && content->count >= 1;
  arena_release(&arena);
  if (ok && want_substr != NULL) ok = strstr(rep->body.data, want_substr) != NULL;
  return ok;
}

static int check_mcp_rpc_error(const HttpReply *rep, const char *want_code) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *err = NULL;
  if (rep->status != 200 || rep->has_pay_resp || rep->body.data == NULL) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) && root.kind == JSON_OBJECT &&
           json_str_eq(&root, "jsonrpc", "2.0");
  err = ok ? json_member(&root, "error") : NULL;
  ok = ok && err != NULL && err->kind == JSON_OBJECT && json_num_eq(err, "code", want_code);
  arena_release(&arena);
  return ok;
}

static int start_x402stub(ServeProc *sp) {
  char *av[] = {"build/x402stub", "--port", "0", NULL};
  return start_serve(sp, av, NULL);
}

static int start_langc_serve_log(ServeProc *sp, const X402Url *fac_url, const char *pub_url, const char *count_log) {
  char fac[128];
  char *av[20];
  int ac = 0;
  int n = snprintf(fac, sizeof fac, "http://%s:%s", fac_url->host, fac_url->port);
  if (n <= 0 || (size_t)n >= sizeof fac) return 0;
  av[ac++] = "build/langc";
  av[ac++] = "serve";
  av[ac++] = "--pay-to";
  av[ac++] = (char *)TEST_PAY_TO;
  av[ac++] = "--facilitator";
  av[ac++] = fac;
  av[ac++] = "--network";
  av[ac++] = "base-sepolia";
  av[ac++] = "--port";
  av[ac++] = "0";
  if (pub_url != NULL) {
    av[ac++] = "--public-url";
    av[ac++] = (char *)pub_url;
  }
  if (count_log != NULL) {
    av[ac++] = "--count-log";
    av[ac++] = (char *)count_log;
  }
  av[ac] = NULL;
  return start_serve(sp, av, NULL);
}

static int start_langc_serve(ServeProc *sp, const X402Url *fac_url, const char *pub_url) {
  return start_langc_serve_log(sp, fac_url, pub_url, NULL);
}

static void raw_responder_serve_one(int lfd, const char *rep, size_t len) {
  struct pollfd p = {lfd, POLLIN, 0};
  if (poll(&p, 1, 5000) <= 0) return;
  int cfd = accept(lfd, NULL, NULL);
  if (cfd < 0) return;
  char sink[4096];
  size_t off = 0;
  struct pollfd rp = {cfd, POLLIN, 0};
  if (poll(&rp, 1, 1000) > 0) (void)read(cfd, sink, sizeof sink);
  while (off < len) {
    ssize_t w = write(cfd, rep + off, len - off);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) break;
    off += (size_t)w;
  }
  close(cfd);
}

static int fork_raw_responder(const char *r1, size_t l1, const char *r2, size_t l2, ServeProc *sp) {
  struct sockaddr_in sa;
  socklen_t slen = sizeof sa;
  int opt = 1;
  memset(sp, 0, sizeof *sp);
  sp->out_fd = -1;
  int lfd = socket(AF_INET, SOCK_STREAM, 0);
  if (lfd < 0) return 0;
  (void)setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons(0);
  (void)inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
  if (bind(lfd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(lfd, 4) != 0 ||
      getsockname(lfd, (struct sockaddr *)&sa, &slen) != 0) {
    close(lfd);
    return 0;
  }
  snprintf(sp->url.host, sizeof sp->url.host, "127.0.0.1");
  snprintf(sp->url.port, sizeof sp->url.port, "%u", (unsigned)ntohs(sa.sin_port));
  sp->url.base[0] = '\0';
  pid_t pid = fork();
  if (pid < 0) {
    close(lfd);
    return 0;
  }
  if (pid == 0) {
    signal(SIGPIPE, SIG_IGN);
    raw_responder_serve_one(lfd, r1, l1);
    if (r2 != NULL) raw_responder_serve_one(lfd, r2, l2);
    close(lfd);
    _exit(0);
  }
  close(lfd);
  sp->pid = pid;
  sp->alive = 1;
  return 1;
}

static int alloc_dead_port(X402Url *out) {
  struct sockaddr_in sa;
  socklen_t slen = sizeof sa;
  memset(out, 0, sizeof *out);
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons(0);
  (void)inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);
  int ok = bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 &&
           getsockname(fd, (struct sockaddr *)&sa, &slen) == 0;
  close(fd);
  if (!ok) return 0;
  snprintf(out->host, sizeof out->host, "127.0.0.1");
  snprintf(out->port, sizeof out->port, "%u", (unsigned)ntohs(sa.sin_port));
  return 1;
}

/* ---- Mode: --stub ---- */

static int stub_health_and_cli(const X402Url *url) {
  HttpReply rep;
  StubStats st;
  char *av_bad[] = {"build/x402stub", "--bogus", NULL};
  int ok = http_get_tcp(url, "/health", &rep) && rep.status == 200 && rep.body.data != NULL &&
           strcmp(rep.body.data, "{\"status\":\"ok\",\"stub\":\"x402\"}") == 0;
  http_reply_free(&rep);
  ok = ok && stub_get_stats(url, &st) && st.verify_calls == 0 && st.settle_calls == 0 && st.settled_nonces == 0;
  ok = ok && http_get_tcp(url, "/nope", &rep) && rep.status == 404;
  http_reply_free(&rep);
  ok = ok && run_serve_cli_fail(av_bad, NULL, 2, "usage: x402stub");
  return ok;
}

static int build_stub_req(const X402Network *net, const char *sig, const char *nonce, const char *auth_val,
                          const char *req_amt, char *dst, size_t cap) {
  char pay[2048];
  char reqs[1024];
  size_t plen = 0;
  size_t rlen = 0;
  const X402Price *price = x402_price("check");
  if (price == NULL || !build_payment_json("exact", net->caip2, "10000", net->asset, TEST_PAY_TO, sig, nonce,
                                           auth_val, 2, pay, sizeof pay, &plen)) {
    return 0;
  }
  int ok = req_amt == NULL ? x402_requirements_json(net, TEST_PAY_TO, price, reqs, sizeof reqs, &rlen) : 1;
  if (req_amt != NULL) {
    int rn = snprintf(reqs, sizeof reqs,
                      "{\"scheme\":\"exact\",\"network\":\"%s\",\"amount\":\"%s\","
                      "\"asset\":\"%s\",\"payTo\":\"%s\",\"maxTimeoutSeconds\":60}",
                      net->caip2, req_amt, net->asset, TEST_PAY_TO);
    ok = rn > 0 && (size_t)rn < sizeof reqs;
  }
  int n = ok ? snprintf(dst, cap, "{\"x402Version\":2,\"paymentPayload\":%s,\"paymentRequirements\":%s}", pay, reqs) : -1;
  return n > 0 && (size_t)n < cap;
}

static int stub_verify_cases(const X402Url *url) {
  const X402Network *sep = x402_network("base-sepolia");
  char body[4096];
  HttpReply rep;
  static const char chunked[] =
      "POST /verify HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n0\r\n\r\n";
  int ok = sep != NULL && build_stub_req(sep, "0xok1", "n-ver-1", "10000", NULL, body, sizeof body) &&
           http_post_tcp(url, "/verify", body, NULL, &rep) && rep.status == 200 &&
           strstr(rep.body.data, "\"isValid\":true") != NULL;
  http_reply_free(&rep);
  ok = ok && build_stub_req(sep, "0xbad1", "n-ver-2", "10000", NULL, body, sizeof body) &&
       http_post_tcp(url, "/verify", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"isValid\":false") != NULL &&
       strstr(rep.body.data, "\"invalidReason\":\"invalid_signature\"") != NULL;
  http_reply_free(&rep);
  ok = ok && build_stub_req(sep, "0xok2", "n-ver-3", "9999", NULL, body, sizeof body) &&
       http_post_tcp(url, "/verify", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"invalidReason\":\"insufficient_funds\"") != NULL;
  http_reply_free(&rep);
  ok = ok && build_stub_req(sep, "0xok3", "n-ver-4", "10000", "20000", body, sizeof body) &&
       http_post_tcp(url, "/verify", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"invalidReason\":\"insufficient_funds\"") != NULL;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(url, "/verify", "{bad", NULL, &rep) && rep.status == 400;
  http_reply_free(&rep);
  ok = ok && http_raw_tcp_ms(url, chunked, sizeof chunked - 1, &rep, IO_TIMEOUT_MS) && rep.status == 400;
  http_reply_free(&rep);
  return ok;
}

static int stub_settle_and_replay(const X402Url *url) {
  const X402Network *sep = x402_network("base-sepolia");
  char body[4096];
  HttpReply rep;
  StubStats st;
  int ok = sep != NULL && build_stub_req(sep, "0xok4", "n-set-1", "10000", NULL, body, sizeof body) &&
           http_post_tcp(url, "/settle", body, NULL, &rep) && rep.status == 200 &&
           strstr(rep.body.data, "\"success\":true") != NULL &&
           strstr(rep.body.data, "\"network\":\"eip155:84532\"") != NULL &&
           strstr(rep.body.data, "\"transaction\":\"0x") != NULL;
  http_reply_free(&rep);
  ok = ok && stub_get_stats(url, &st) && st.settled_nonces == 1;
  ok = ok && http_post_tcp(url, "/verify", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"invalidReason\":\"replay\"") != NULL;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(url, "/settle", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"errorReason\":\"replay\"") != NULL &&
       strstr(rep.body.data, "\"network\":\"eip155:84532\"") != NULL;
  http_reply_free(&rep);
  ok = ok && build_stub_req(sep, "0xfailsettle1", "n-set-2", "10000", NULL, body, sizeof body) &&
       http_post_tcp(url, "/settle", body, NULL, &rep) && rep.status == 200 &&
       strstr(rep.body.data, "\"success\":false") != NULL &&
       strstr(rep.body.data, "\"errorReason\":\"settlement_failed\"") != NULL &&
       strstr(rep.body.data, "\"network\":\"eip155:84532\"") != NULL;
  http_reply_free(&rep);
  ok = ok && stub_get_stats(url, &st) && st.settled_nonces == 1;
  return ok;
}

static int stub_large_body(const X402Url *url) {
  const X402Network *sep = x402_network("base-sepolia");
  char body[4096];
  HttpReply rep;
  int ok = sep != NULL && build_stub_req(sep, "0xlarge", "n-large-1", "10000", NULL, body, sizeof body) &&
           http_post_tcp(url, "/settle", body, NULL, &rep) && rep.status == 200 && rep.body.len == 60000 &&
           strstr(rep.body.data, "\"success\":true") != NULL;
  http_reply_free(&rep);
  return ok;
}

static int stub_max_requests(void) {
  ServeProc sp;
  HttpReply rep;
  int code = -1;
  char *av[] = {"build/x402stub", "--port", "0", "--max-requests", "2", NULL};
  if (!start_serve(&sp, av, NULL)) return 0;
  int ok = http_get_tcp(&sp.url, "/health", &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && http_get_tcp(&sp.url, "/health", &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && wait_proc_exit(&sp, IO_TIMEOUT_MS, &code) && code == 0;
  kill_proc(&sp);
  return ok;
}

static int run_stub(void) {
  ServeProc sp;
  int passed = 0;
  if (!start_x402stub(&sp)) {
    fprintf(stderr, "FAIL: serve stub: cannot start x402stub\n");
    return 1;
  }
  passed += check_report("serve stub", "health, stats, 404, bad cli", stub_health_and_cli(&sp.url));
  passed += check_report("serve stub", "verify cases and 400", stub_verify_cases(&sp.url));
  passed += check_report("serve stub", "settle, replay, failsettle", stub_settle_and_replay(&sp.url));
  passed += check_report("serve stub", "large settle body 60000 B", stub_large_body(&sp.url));
  kill_proc(&sp);
  passed += check_report("serve stub", "max-requests exit 0", stub_max_requests());
  printf("serve stub: %d passed\n", passed);
  return passed == STUB_CHECKS ? 0 : 1;
}

/* ---- Mode: --routes ---- */

static int routes_unpaid_challenges(const X402Url *srv, const X402Url *stub) {
  static const struct {
    const char *route;
    const char *body;
  } rows[5] = {
      {"/v1/tools/check", "{\"source\":\"def one : Size := sz0\\n\"}"},
      {"/v1/tools/fmt", "{\"source\":\"def  one :  Size  :=  sz0\\n\"}"},
      {"/v1/tools/explain", "{\"code\":\"USAGE\"}"},
      {"/v1/tools/list-base", "{}"},
      {"/v1/tools/show-law", "{\"law\":\"P1\"}"},
  };
  StubStats before;
  StubStats after;
  int ok = check_health_live(srv) && stub_get_stats(stub, &before);
  for (int i = 0; ok && i < 5; i++) {
    HttpReply rep;
    char want_url[256];
    snprintf(want_url, sizeof want_url, "http://127.0.0.1:9999/api%s", rows[i].route);
    ok = http_post_tcp(srv, rows[i].route, rows[i].body, NULL, &rep) &&
         check_402_challenge(&rep, want_url, "payment required");
    http_reply_free(&rep);
  }
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int routes_bad_args_and_path(const X402Url *srv, const X402Url *stub) {
  static const struct {
    const char *route;
    const char *body;
  } rows[7] = {
      {"/v1/tools/check", "[]"},
      {"/v1/tools/check", "{}"},
      {"/v1/tools/fmt", "{}"},
      {"/v1/tools/explain", "{}"},
      {"/v1/tools/list-base", "{\"extra\":\"1\"}"},
      {"/v1/tools/check", "{\"path\":\"examples/auction.lang\"}"},
      {"/v1/tools/fmt", "{\"path\":\"examples/universes.lang\"}"},
  };
  StubStats before;
  StubStats after;
  int ok = stub_get_stats(stub, &before);
  for (int i = 0; ok && i < 7; i++) {
    HttpReply rep;
    ok = http_post_tcp(srv, rows[i].route, rows[i].body, NULL, &rep) && rep.status == 400 &&
         error_body_is_valid(&rep);
    http_reply_free(&rep);
  }
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int routes_paid_check_and_fmt(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  char h2[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa01", "rt-check-1", "10000", h1, sizeof h1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa02", "rt-fmt-1", "10000", h2, sizeof h2);
  ok = ok && http_post_tcp(srv, "/v1/tools/check", "{\"source\":\"def one : Size := sz0\\n\"}", h1, &rep) &&
       check_200_settled(&rep, 0, "\\\"diagnostics\\\":[]");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/fmt", "{\"source\":\"def  one :  Size  :=  sz0\\n\"}", h2, &rep) &&
       check_200_settled(&rep, 0, "def one : Size := sz0");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 2 &&
       after.settle_calls == before.settle_calls + 2;
  return ok;
}

static int routes_paid_meta_tools(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  char h2[4096];
  char h3[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa03", "rt-exp-1", "10000", h1, sizeof h1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa04", "rt-lb-1", "10000", h2, sizeof h2) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa05", "rt-law-1", "10000", h3, sizeof h3);
  ok = ok && http_post_tcp(srv, "/v1/tools/explain", "{\"code\":\"USAGE\"}", h1, &rep) &&
       check_200_settled(&rep, 0, "USAGE:");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", h2, &rep) && check_200_settled(&rep, 0, "AucID");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/show-law", "{\"law\":\"P1\"}", h3, &rep) &&
       check_200_settled(&rep, 0, "P1 |");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 3 &&
       after.settle_calls == before.settle_calls + 3;
  return ok;
}

static int routes_exit1_settled(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa06", "rt-exit1-1", "10000", hdr, sizeof hdr) &&
           http_post_tcp(srv, "/v1/tools/check", "{\"source\":\"def (\"}", hdr, &rep) &&
           check_200_settled(&rep, 1, "PARSE_EXPECT");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 1 &&
       after.settle_calls == before.settle_calls + 1;
  return ok;
}

static int routes_exit2_not_settled(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  char h2[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa07", "rt-exit2-1", "10000", h1, sizeof h1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa08", "rt-exit2-2", "10000", h2, sizeof h2);
  ok = ok && http_post_tcp(srv, "/v1/tools/explain", "{\"code\":\"NOPE\"}", h1, &rep) && rep.status == 500 &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/show-law", "{\"law\":\"ZZ\"}", h2, &rep) && rep.status == 500 &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 2 &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int routes_mcp_path_refused(const X402Url *srv, const X402Url *stub) {
  static const char pcheck[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
                               "\"params\":{\"name\":\"check\",\"arguments\":{\"path\":\"domain/domain.lang\"}}}";
  static const char pfmt[] = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
                             "\"params\":{\"name\":\"fmt\",\"arguments\":{\"path\":\"domain/domain.lang\"}}}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  ok = ok && http_post_tcp(srv, "/mcp", pcheck, NULL, &rep) && check_mcp_rpc_error(&rep, "-32602");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", pfmt, NULL, &rep) && check_mcp_rpc_error(&rep, "-32602");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int routes_mcp_unpaid_402(const X402Url *srv, const X402Url *stub) {
  static const char call[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
                             "\"params\":{\"name\":\"list-base\",\"arguments\":{}}}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  ok = ok && http_post_tcp(srv, "/mcp", call, NULL, &rep) &&
       check_402_challenge(&rep, "http://127.0.0.1:9999/api/mcp", NULL);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int routes_mcp_paid_200(const X402Url *srv, const X402Url *stub) {
  static const char call_lb[] = "{\"jsonrpc\":\"2.0\",\"id\":\"mcp-paid-1\",\"method\":\"tools/call\","
                                "\"params\":{\"name\":\"list-base\",\"arguments\":{}}}";
  static const char call_ck[] =
      "{\"jsonrpc\":\"2.0\",\"id\":\"mcp-paid-2\",\"method\":\"tools/call\","
      "\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"def one : Size := sz0\\n\"}}}";
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  char h2[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa09", "rt-mcp-1", "10000", h1, sizeof h1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa0a", "rt-mcp-2", "10000", h2, sizeof h2);
  ok = ok && http_post_tcp(srv, "/mcp", call_lb, h1, &rep) && check_mcp_200_settled(&rep, "mcp-paid-1", 0, "AucID");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", call_ck, h2, &rep) &&
       check_mcp_200_settled(&rep, "mcp-paid-2", 0, "\\\"diagnostics\\\":[]");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 2 &&
       after.settle_calls == before.settle_calls + 2 && after.settled_nonces == before.settled_nonces + 2;
  return ok;
}

static int routes_mcp_exit1_settled(const X402Url *srv, const X402Url *stub) {
  static const char call_bad[] =
      "{\"jsonrpc\":\"2.0\",\"id\":\"mcp-exit1\",\"method\":\"tools/call\","
      "\"params\":{\"name\":\"check\",\"arguments\":{\"source\":\"def (\"}}}";
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa0b", "rt-mcp-exit1", "10000", h1, sizeof h1);
  ok = ok && http_post_tcp(srv, "/mcp", call_bad, h1, &rep) &&
       check_mcp_200_settled(&rep, "mcp-exit1", 1, "PARSE_EXPECT");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 1 &&
       after.settle_calls == before.settle_calls + 1;
  return ok;
}

static int routes_mcp_exit2_not_settled(const X402Url *srv, const X402Url *stub) {
  static const char call_exp[] = "{\"jsonrpc\":\"2.0\",\"id\":\"mcp-exit2-1\",\"method\":\"tools/call\","
                                 "\"params\":{\"name\":\"explain\",\"arguments\":{\"code\":\"NOPE\"}}}";
  static const char call_law[] = "{\"jsonrpc\":\"2.0\",\"id\":\"mcp-exit2-2\",\"method\":\"tools/call\","
                                 "\"params\":{\"name\":\"show-law\",\"arguments\":{\"law\":\"ZZ\"}}}";
  const X402Network *sep = x402_network("base-sepolia");
  char h1[4096];
  char h2[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa0c", "rt-mcp-exit2-1", "10000", h1, sizeof h1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa0d", "rt-mcp-exit2-2", "10000", h2, sizeof h2);
  ok = ok && http_post_tcp(srv, "/mcp", call_exp, h1, &rep) && rep.status == 500 && !rep.has_pay_resp &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", call_law, h2, &rep) && rep.status == 500 && !rep.has_pay_resp &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 2 &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int run_routes(void) {
  ServeProc stub;
  ServeProc srv;
  int passed = 0;
  if (!start_x402stub(&stub)) {
    fprintf(stderr, "FAIL: serve routes: cannot start x402stub\n");
    return 1;
  }
  if (!start_langc_serve(&srv, &stub.url, "http://127.0.0.1:9999/api/")) {
    kill_proc(&stub);
    fprintf(stderr, "FAIL: serve routes: cannot start langc serve\n");
    return 1;
  }
  passed += check_report("serve routes", "health and unpaid 402 challenges", routes_unpaid_challenges(&srv.url, &stub.url));
  passed += check_report("serve routes", "bad args and path refused 400", routes_bad_args_and_path(&srv.url, &stub.url));
  passed += check_report("serve routes", "paid check and fmt 200", routes_paid_check_and_fmt(&srv.url, &stub.url));
  passed += check_report("serve routes", "paid explain, list-base, show-law", routes_paid_meta_tools(&srv.url, &stub.url));
  passed += check_report("serve routes", "exit-1 diagnostics still settled", routes_exit1_settled(&srv.url, &stub.url));
  passed += check_report("serve routes", "exit-2 tool error not settled", routes_exit2_not_settled(&srv.url, &stub.url));
  passed += check_report("serve routes", "mcp tools/call path refused -32602",
                         routes_mcp_path_refused(&srv.url, &stub.url));
  passed += check_report("serve routes", "mcp unpaid tools/call 402", routes_mcp_unpaid_402(&srv.url, &stub.url));
  passed += check_report("serve routes", "mcp paid tools/call 200", routes_mcp_paid_200(&srv.url, &stub.url));
  passed += check_report("serve routes", "mcp exit-1 tools/call settled",
                         routes_mcp_exit1_settled(&srv.url, &stub.url));
  passed += check_report("serve routes", "mcp exit-2 tools/call not settled",
                         routes_mcp_exit2_not_settled(&srv.url, &stub.url));
  kill_proc(&srv);
  kill_proc(&stub);
  printf("serve routes: %d of %d\n", passed, ROUTES_CHECKS);
  return passed == ROUTES_CHECKS ? 0 : 1;
}

/* ---- Mode: --http ---- */

static int check_mcp_init_reply(const HttpReply *rep) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *res = NULL;
  const JsonValue *info = NULL;
  if (rep->status != 200 || rep->has_pay_resp || rep->body.data == NULL) return 0;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, rep->body.data, rep->body.len, &root, &diag) && root.kind == JSON_OBJECT &&
           json_str_eq(&root, "jsonrpc", "2.0");
  res = ok ? json_member(&root, "result") : NULL;
  info = res != NULL && res->kind == JSON_OBJECT ? json_member(res, "serverInfo") : NULL;
  ok = ok && res != NULL && json_str_eq(res, "protocolVersion", MCP_PROTOCOL_VERSION) && info != NULL &&
       json_str_eq(info, "name", "gavel-lang");
  arena_release(&arena);
  return ok;
}

static int http_health_and_mcp_discovery(const X402Url *srv, const X402Url *stub) {
  static const char init_req[] =
      "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
      "\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"t\",\"version\":\"1\"}}}";
  static const char ping_req[] = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}";
  static const char list_req[] = "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/list\"}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before) && check_health_live(srv);
  ok = ok && http_post_tcp(srv, "/mcp", init_req, NULL, &rep) && check_mcp_init_reply(&rep);
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", ping_req, NULL, &rep) && rep.status == 200 && !rep.has_pay_resp &&
       rep.body.data != NULL && strstr(rep.body.data, "\"result\"") != NULL;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", list_req, NULL, &rep) && rep.status == 200 && !rep.has_pay_resp &&
       rep.body.data != NULL && check_mcp_tools_schema(rep.body.data, rep.body.len, 0);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int http_mcp_notifications_202(const X402Url *srv, const X402Url *stub) {
  static const char n_init[] = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}";
  static const char n_call[] = "{\"jsonrpc\":\"2.0\",\"method\":\"tools/call\","
                               "\"params\":{\"name\":\"list-base\",\"arguments\":{}}}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  ok = ok && http_post_tcp(srv, "/mcp", n_init, NULL, &rep) && rep.status == 202 && rep.body.len == 0;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", n_call, NULL, &rep) && rep.status == 202 && rep.body.len == 0;
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int http_mcp_proto_header(const X402Url *srv, const X402Url *stub) {
  static const char ping[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  ok = ok && http_post_hdr_tcp(srv, "/mcp", ping, "MCP-Protocol-Version: 2025-11-25\r\n", &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && http_post_hdr_tcp(srv, "/mcp", ping, "MCP-Protocol-Version: 2024-11-05\r\n", &rep) && rep.status == 400 &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok &&
       http_post_hdr_tcp(srv, "/mcp", ping,
                         "MCP-Protocol-Version: 2025-11-25\r\nMCP-Protocol-Version: 2025-11-25\r\n", &rep) &&
       rep.status == 400 && error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int http_mcp_origin_header(const X402Url *srv, const X402Url *stub) {
  static const char ping[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}";
  static const char *const good[] = {
      "Origin: http://127.0.0.1:3000\r\n",
      "Origin: http://localhost\r\n",
      "Origin: https://[::1]:8443\r\n",
      "Origin: https://gavel.example:8443\r\n",
      "Origin: https://GAVEL.EXAMPLE:8443\r\n",
  };
  static const char *const bad[] = {
      "Origin: https://evil.example\r\n",
      "Origin: null\r\n",
      "Origin: http://localhost\r\nOrigin: http://localhost\r\n",
  };
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  for (size_t i = 0; ok && i < sizeof good / sizeof good[0]; i++) {
    ok = http_post_hdr_tcp(srv, "/mcp", ping, good[i], &rep) && rep.status == 200;
    http_reply_free(&rep);
  }
  for (size_t i = 0; ok && i < sizeof bad / sizeof bad[0]; i++) {
    ok = http_post_hdr_tcp(srv, "/mcp", ping, bad[i], &rep) && rep.status == 403 && error_body_is_valid(&rep);
    http_reply_free(&rep);
  }
  ok = ok && http_req_tcp(srv, "GET", "/mcp", "Origin: https://evil.example\r\n", NULL, 0, &rep) && rep.status == 403 &&
       error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int http_mcp_method_405(const X402Url *srv) {
  HttpReply rep;
  memset(&rep, 0, sizeof rep);
  int ok = http_req_tcp(srv, "GET", "/mcp", NULL, NULL, 0, &rep) && rep.status == 405 && rep.has_allow &&
           strcmp(rep.hdr_allow.data, "POST") == 0 && error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && http_req_tcp(srv, "GET", "/v1/tools/check", NULL, NULL, 0, &rep) && rep.status == 405 && rep.has_allow &&
       strcmp(rep.hdr_allow.data, "POST") == 0 && error_body_is_valid(&rep);
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/health", "{}", NULL, &rep) && rep.status == 405 && rep.has_allow &&
       strcmp(rep.hdr_allow.data, "GET") == 0 && error_body_is_valid(&rep);
  http_reply_free(&rep);
  return ok;
}

static int http_padded_post(const X402Url *srv, const char *target, const char *prefix, size_t total_len,
                            int want_status) {
  size_t plen = strlen(prefix);
  if (total_len < plen) return 0;
  char *buf = malloc(total_len + 1);
  if (buf == NULL) return 0;
  memcpy(buf, prefix, plen);
  memset(buf + plen, ' ', total_len - plen);
  buf[total_len] = '\0';
  HttpReply rep;
  int ok = http_req_tcp(srv, "POST", target, NULL, buf, total_len, &rep) && rep.status == want_status;
  http_reply_free(&rep);
  free(buf);
  return ok;
}

static int http_pretty_and_body_bounds(const X402Url *srv, const X402Url *stub) {
  static const char pretty[] = "{\n  \"jsonrpc\": \"2.0\",\r\n  \"id\": 7,\n  \"method\": \"ping\"\n}";
  static const char ping[] = "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"ping\"}";
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = stub_get_stats(stub, &before);
  ok = ok && http_post_tcp(srv, "/mcp", pretty, NULL, &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && http_padded_post(srv, "/mcp", ping, SERVE_MCP_BODY_MAX, 200);
  ok = ok && http_padded_post(srv, "/mcp", ping, SERVE_MCP_BODY_MAX + 1, 413);
  ok = ok && http_padded_post(srv, "/v1/tools/list-base", "{}", SERVE_TOOL_BODY_MAX, 402);
  ok = ok && http_padded_post(srv, "/v1/tools/list-base", "{}", SERVE_TOOL_BODY_MAX + 1, 413);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int run_http(void) {
  ServeProc stub;
  ServeProc srv;
  int passed = 0;
  if (!start_x402stub(&stub)) {
    fprintf(stderr, "FAIL: serve http: cannot start x402stub\n");
    return 1;
  }
  if (!start_langc_serve(&srv, &stub.url, "https://gavel.example:8443/api/")) {
    kill_proc(&stub);
    fprintf(stderr, "FAIL: serve http: cannot start langc serve\n");
    return 1;
  }
  passed += check_report("serve http", "health and mcp discovery", http_health_and_mcp_discovery(&srv.url, &stub.url));
  passed += check_report("serve http", "mcp notifications 202 empty body",
                         http_mcp_notifications_202(&srv.url, &stub.url));
  passed += check_report("serve http", "mcp protocol version header", http_mcp_proto_header(&srv.url, &stub.url));
  passed += check_report("serve http", "mcp origin header", http_mcp_origin_header(&srv.url, &stub.url));
  passed += check_report("serve http", "mcp method 405 and allow", http_mcp_method_405(&srv.url));
  passed += check_report("serve http", "pretty json and body max bounds",
                         http_pretty_and_body_bounds(&srv.url, &stub.url));
  kill_proc(&srv);
  kill_proc(&stub);
  printf("serve http: %d passed\n", passed);
  return passed == HTTP_CHECKS ? 0 : 1;
}

/* ---- Mode: --x402 ---- */

static int x402_precheck_mismatches(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  const X402Network *base = x402_network("base");
  StubStats before;
  StubStats after;
  char json[2048];
  char hdr[4096];
  size_t jlen = 0;
  size_t hlen = 0;
  int ok = sep != NULL && base != NULL && stub_get_stats(stub, &before);
  for (int c = 0; ok && c < 6; c++) {
    HttpReply rep;
    const char *scheme = c == 0 ? "upto" : "exact";
    const char *caip2 = c == 1 ? base->caip2 : sep->caip2;
    const char *amt = c == 2 ? "9999" : "10000";
    const char *asset = c == 3 ? base->asset : sep->asset;
    const char *pay_to = c == 4 ? TEST_PAYER : TEST_PAY_TO;
    int ver = c == 5 ? 1 : 2;
    ok = build_payment_json(scheme, caip2, amt, asset, pay_to, "0xok", "pre-1", "10000", ver, json, sizeof json,
                            &jlen) &&
         x402_header_encode(json, jlen, hdr, sizeof hdr, &hlen) &&
         http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) &&
         check_402_challenge(&rep, NULL, "invalid PAYMENT-SIGNATURE header");
    http_reply_free(&rep);
  }
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int x402_verify_refusal(const X402Url *srv, const X402Url *stub, const char *sig, const char *nonce,
                               const char *auth_val, const char *want_err) {
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", sig, nonce, auth_val, hdr, sizeof hdr) &&
           http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) && check_402_challenge(&rep, NULL, want_err);
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 1 &&
       after.settle_calls == before.settle_calls;
  return ok;
}

static int x402_settle_refusal(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xfailsettle9", "x402-sfail-1", "10000", hdr, sizeof hdr) &&
           http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) &&
           check_402_challenge(&rep, NULL, "settlement_failed");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 1 &&
       after.settle_calls == before.settle_calls + 1 && after.settled_nonces == before.settled_nonces;
  return ok;
}

static int x402_replay_refused(const X402Url *srv, const X402Url *stub) {
  static const char mcp_call[] = "{\"jsonrpc\":\"2.0\",\"id\":\"rep-1\",\"method\":\"tools/call\","
                                 "\"params\":{\"name\":\"list-base\",\"arguments\":{}}}";
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  char hdr2[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  memset(&rep, 0, sizeof rep);
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xok99", "x402-replay-1", "10000", hdr, sizeof hdr) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xok9a", "x402-replay-2", "10000", hdr2, sizeof hdr2) &&
           http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) && check_200_settled(&rep, 0, "AucID");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) &&
       check_402_challenge(&rep, NULL, "replay");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", mcp_call, hdr, &rep) && check_402_challenge(&rep, NULL, "replay");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", mcp_call, hdr2, &rep) && check_mcp_200_settled(&rep, "rep-1", 0, "AucID");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", mcp_call, hdr2, &rep) && check_402_challenge(&rep, NULL, "replay");
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.verify_calls == before.verify_calls + 5 &&
       after.settle_calls == before.settle_calls + 2 && after.settled_nonces == before.settled_nonces + 2;
  return ok;
}

static int x402_large_settle_header(const X402Url *srv, const X402Url *stub) {
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  HttpReply rep;
  StubStats before;
  StubStats after;
  int ok = sep != NULL && stub_get_stats(stub, &before) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xlarge", "x402-large-1", "10000", hdr, sizeof hdr) &&
           http_post_tcp(srv, "/v1/tools/list-base", "{}", hdr, &rep) && check_200_settled(&rep, 0, "AucID") &&
           rep.hdr_pay_resp.len == 80000;
  http_reply_free(&rep);
  ok = ok && stub_get_stats(stub, &after) && after.settle_calls == before.settle_calls + 1;
  return ok;
}

static int x402_sanitized_reason(void) {
  static const char body[] =
      "{\"isValid\":false,\"invalidReason\":"
      "\"bad!@#reason_012345678901234567890123456789012345678901234567890123456789\"}";
  static const char want_reason[] = "bad___reason_01234567890123456789012345678901234567890123456789";
  char raw_reply[512];
  ServeProc fac;
  ServeConfig cfg;
  char hdr[4096];
  char req[4608];
  HttpReply rep;
  int handled = 0;
  int rlen = snprintf(raw_reply, sizeof raw_reply,
                      "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\n"
                      "Connection: close\r\n\r\n%s",
                      sizeof body - 1, body);
  if (rlen <= 0 || (size_t)rlen >= sizeof raw_reply || !fork_raw_responder(raw_reply, (size_t)rlen, NULL, 0, &fac)) {
    return 0;
  }
  init_unit_cfg(&cfg);
  cfg.facilitator = fac.url;
  int ok = build_payment_header(cfg.network, TEST_PAY_TO, "10000", "0xok", "x402-san-1", "10000", hdr, sizeof hdr);
  int rn = ok ? snprintf(req, sizeof req,
                         "POST /v1/tools/list-base HTTP/1.1\r\nContent-Type: application/json\r\n"
                         "Content-Length: 2\r\nPAYMENT-SIGNATURE: %s\r\n\r\n{}",
                         hdr)
              : -1;
  ok = ok && rn > 0 && (size_t)rn < sizeof req && socketpair_http(&cfg, req, (size_t)rn, &handled, &rep) &&
       handled == 1 && check_402_challenge(&rep, NULL, want_reason) && strlen(want_reason) == 63;
  http_reply_free(&rep);
  kill_proc(&fac);
  return ok;
}

static int run_x402(void) {
  ServeProc stub;
  ServeProc srv;
  int passed = 0;
  if (!start_x402stub(&stub)) {
    fprintf(stderr, "FAIL: serve x402: cannot start x402stub\n");
    return 1;
  }
  if (!start_langc_serve(&srv, &stub.url, NULL)) {
    kill_proc(&stub);
    fprintf(stderr, "FAIL: serve x402: cannot start langc serve\n");
    return 1;
  }
  passed += check_report("serve x402", "D-S18-5 pre-check mismatches (0 stub calls)",
                         x402_precheck_mismatches(&srv.url, &stub.url));
  passed += check_report("serve x402", "verify refusal invalid_signature",
                         x402_verify_refusal(&srv.url, &stub.url, "0xbad01", "x402-vref-1", "10000", "invalid_signature"));
  passed += check_report("serve x402", "verify refusal insufficient_funds",
                         x402_verify_refusal(&srv.url, &stub.url, "0xok01", "x402-vref-2", "9999", "insufficient_funds"));
  passed += check_report("serve x402", "settle refusal 402", x402_settle_refusal(&srv.url, &stub.url));
  passed += check_report("serve x402", "replay refused 402", x402_replay_refused(&srv.url, &stub.url));
  passed += check_report("serve x402", "large 60 KB settle header", x402_large_settle_header(&srv.url, &stub.url));
  kill_proc(&srv);
  kill_proc(&stub);
  passed += check_report("serve x402", "sanitized reason <= 63 bytes", x402_sanitized_reason());
  printf("serve x402: %d passed\n", passed);
  return passed == X402_CHECKS ? 0 : 1;
}

/* ---- Mode: --negatives ---- */

static int neg_tool_calls = 0;
static int neg_tool_rc = 0;

static int neg_counting_tool(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  (void)tool;
  (void)args;
  (void)err;
  neg_tool_calls++;
  (void)fputs("ran", out);
  return neg_tool_rc;
}

static int neg_raw_verify_502(const char *raw_reply, size_t len) {
  ServeProc fac;
  ServeConfig cfg;
  char hdr[4096];
  char req[4608];
  HttpReply rep;
  int handled = 0;
  if (!fork_raw_responder(raw_reply, len, NULL, 0, &fac)) return 0;
  init_unit_cfg(&cfg);
  cfg.facilitator = fac.url;
  cfg.run_tool = neg_counting_tool;
  neg_tool_calls = 0;
  neg_tool_rc = 0;
  int ok = build_payment_header(cfg.network, TEST_PAY_TO, "10000", "0xok", "neg-v-1", "10000", hdr, sizeof hdr);
  int rn = ok ? snprintf(req, sizeof req,
                         "POST /v1/tools/list-base HTTP/1.1\r\nContent-Type: application/json\r\n"
                         "Content-Length: 2\r\nPAYMENT-SIGNATURE: %s\r\n\r\n{}",
                         hdr)
              : -1;
  ok = ok && rn > 0 && (size_t)rn < sizeof req && socketpair_http(&cfg, req, (size_t)rn, &handled, &rep) &&
       handled == 1 && rep.status == 502 && error_body_is_valid(&rep) && neg_tool_calls == 0;
  http_reply_free(&rep);
  kill_proc(&fac);
  return ok;
}

static int neg_facilitator_unreachable(void) {
  X402Url dead;
  ServeProc srv;
  const X402Network *sep = x402_network("base-sepolia");
  char hdr[4096];
  HttpReply rep;
  if (sep == NULL || !alloc_dead_port(&dead) || !start_langc_serve(&srv, &dead, NULL)) return 0;
  int ok = build_payment_header(sep, TEST_PAY_TO, "10000", "0xok", "neg-dead-1", "10000", hdr, sizeof hdr) &&
           http_post_tcp(&srv.url, "/v1/tools/list-base", "{}", hdr, &rep) && rep.status == 502 &&
           error_body_is_valid(&rep);
  http_reply_free(&rep);
  kill_proc(&srv);
  return ok;
}

static int neg_settle_502(const char *settle_reply, size_t slen) {
  static const char ok_verify[] =
      "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 16\r\nConnection: close\r\n\r\n"
      "{\"isValid\":true}";
  ServeProc fac;
  ServeConfig cfg;
  char hdr[4096];
  char req[4608];
  HttpReply rep;
  int handled = 0;
  if (!fork_raw_responder(ok_verify, sizeof ok_verify - 1, settle_reply, slen, &fac)) return 0;
  init_unit_cfg(&cfg);
  cfg.facilitator = fac.url;
  cfg.run_tool = neg_counting_tool;
  neg_tool_calls = 0;
  neg_tool_rc = 0;
  int ok = build_payment_header(cfg.network, TEST_PAY_TO, "10000", "0xok", "neg-s-1", "10000", hdr, sizeof hdr);
  int rn = ok ? snprintf(req, sizeof req,
                         "POST /v1/tools/list-base HTTP/1.1\r\nContent-Type: application/json\r\n"
                         "Content-Length: 2\r\nPAYMENT-SIGNATURE: %s\r\n\r\n{}",
                         hdr)
              : -1;
  ok = ok && rn > 0 && (size_t)rn < sizeof req && socketpair_http(&cfg, req, (size_t)rn, &handled, &rep) &&
       handled == 1 && rep.status == 502 && error_body_is_valid(&rep) && neg_tool_calls == 1;
  http_reply_free(&rep);
  kill_proc(&fac);
  return ok;
}

static int neg_inproc_exit2_not_settled(void) {
  ServeProc stub;
  ServeConfig cfg;
  StubStats before;
  StubStats after;
  char hdr[4096];
  char req[4608];
  HttpReply rep;
  char *log_buf = NULL;
  size_t log_len = 0;
  int handled = 0;
  if (!start_x402stub(&stub)) return 0;
  init_unit_cfg(&cfg);
  cfg.facilitator = stub.url;
  cfg.run_tool = neg_counting_tool;
  cfg.count_log = open_memstream(&log_buf, &log_len);
  neg_tool_calls = 0;
  neg_tool_rc = 2;
  int ok = cfg.count_log != NULL && stub_get_stats(&stub.url, &before) &&
           build_payment_header(cfg.network, TEST_PAY_TO, "10000", "0xok", "neg-e2-1", "10000", hdr, sizeof hdr);
  int rn = ok ? snprintf(req, sizeof req,
                         "POST /v1/tools/list-base HTTP/1.1\r\nContent-Type: application/json\r\n"
                         "Content-Length: 2\r\nPAYMENT-SIGNATURE: %s\r\n\r\n{}",
                         hdr)
              : -1;
  ok = ok && rn > 0 && (size_t)rn < sizeof req && socketpair_http(&cfg, req, (size_t)rn, &handled, &rep) &&
       handled == 1 && rep.status == 500 && error_body_is_valid(&rep) && neg_tool_calls == 1;
  http_reply_free(&rep);
  if (cfg.count_log != NULL && fclose(cfg.count_log) != 0) ok = 0;
  ok = ok && stub_get_stats(&stub.url, &after) && after.verify_calls == before.verify_calls + 1 &&
       after.settle_calls == before.settle_calls && log_buf != NULL &&
       strcmp(log_buf, "1\tPOST\t/v1/tools/list-base\tlist-base\t500\tfree\t0\n") == 0;
  free(log_buf);
  kill_proc(&stub);
  return ok;
}

static int run_negatives(void) {
  static const char rep_500[] =
      "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}";
  static const char rep_chunked[] =
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
      "10\r\n{\"isValid\":true}\r\n0\r\n\r\n";
  static const char rep_badjson[] =
      "HTTP/1.1 200 OK\r\nContent-Length: 8\r\nConnection: close\r\n\r\nnot-json";
  static const char rep_contract[] =
      "HTTP/1.1 200 OK\r\nContent-Length: 11\r\nConnection: close\r\n\r\n{\"ok\":true}";
  static const char rep_notx[] =
      "HTTP/1.1 200 OK\r\nContent-Length: 16\r\nConnection: close\r\n\r\n{\"success\":true}";
  int passed = 0;
  passed += check_report("serve negatives", "facilitator unreachable -> 502", neg_facilitator_unreachable());
  passed += check_report("serve negatives", "facilitator HTTP 500 -> 502", neg_raw_verify_502(rep_500, sizeof rep_500 - 1));
  passed += check_report("serve negatives", "facilitator chunked TE -> 502",
                         neg_raw_verify_502(rep_chunked, sizeof rep_chunked - 1));
  passed += check_report("serve negatives", "facilitator bad JSON -> 502",
                         neg_raw_verify_502(rep_badjson, sizeof rep_badjson - 1));
  passed += check_report("serve negatives", "facilitator contract error -> 502",
                         neg_raw_verify_502(rep_contract, sizeof rep_contract - 1));
  passed += check_report("serve negatives", "facilitator empty EOF -> 502", neg_raw_verify_502("", 0));
  passed += check_report("serve negatives", "settle HTTP 500 and missing tx -> 502",
                         neg_settle_502(rep_500, sizeof rep_500 - 1) && neg_settle_502(rep_notx, sizeof rep_notx - 1));
  passed += check_report("serve negatives", "in-process exit 2 not settled", neg_inproc_exit2_not_settled());
  printf("serve negatives: %d of %d\n", passed, NEGATIVES_CHECKS);
  return passed == NEGATIVES_CHECKS ? 0 : 1;
}

/* ---- Mode: --count-log ---- */

static int read_file_all(const char *path, Buf *out) {
  char chunk[4096];
  size_t got = 0;
  FILE *f = fopen(path, "rb");
  memset(out, 0, sizeof *out);
  if (f == NULL) return 0;
  int ok = 1;
  while (ok && (got = fread(chunk, 1, sizeof chunk, f)) > 0) {
    ok = buf_add(out, chunk, got);
  }
  ok = ok && !ferror(f);
  if (fclose(f) != 0) ok = 0;
  return ok;
}

static int count_log_no_pii(const char *data, size_t len) {
  static const char *const banned[] = {"0x", "sig", "nonce", "payer", "jsonrpc", "eyJ", "PAYMENT", "badclog", "clog-"};
  if (memchr(data, '\0', len) != NULL || memchr(data, '\r', len) != NULL) return 0;
  for (size_t i = 0; i < sizeof banned / sizeof banned[0]; i++) {
    if (strstr(data, banned[i]) != NULL) return 0;
  }
  return 1;
}

static int count_log_line_ok(const char *line, size_t len, unsigned long want_seq, const char *want_rest) {
  size_t tabs = 0;
  char expected[256];
  for (size_t i = 0; i < len; i++) {
    if (line[i] == '\t') tabs++;
  }
  int n = snprintf(expected, sizeof expected, "%lu\t%s", want_seq, want_rest);
  return tabs == 6 && n > 0 && (size_t)n == len && memcmp(line, expected, len) == 0;
}

static int count_log_check_tsv(const char *data, size_t len) {
  static const char *const want[] = {
      "GET\t/health\t-\t200\tfree\t0",
      "POST\t/mcp\t-\t200\tfree\t0",
      "POST\t/mcp\t-\t202\tfree\t0",
      "POST\t/v1/tools/list-base\tlist-base\t402\tchallenge\t0",
      "POST\t/mcp\tlist-base\t402\tchallenge\t0",
      "POST\t/v1/tools/list-base\tlist-base\t402\tverify_fail\t0",
      "POST\t/v1/tools/list-base\tlist-base\t402\tsettle_fail\t0",
      "POST\t/v1/tools/list-base\tlist-base\t200\tsettled\t10000",
      "POST\t/mcp\tlist-base\t200\tsettled\t10000",
      "POST\t/v1/tools/list-base\tlist-base\t502\tupstream_err\t0",
  };
  size_t count = sizeof want / sizeof want[0];
  size_t pos = 0;
  if (data == NULL || len == 0 || !count_log_no_pii(data, len)) return 0;
  for (size_t i = 0; i < count; i++) {
    const char *nl = pos < len ? memchr(data + pos, '\n', len - pos) : NULL;
    if (nl == NULL) return 0;
    size_t l = (size_t)(nl - (data + pos));
    if (!count_log_line_ok(data + pos, l, (unsigned long)(i + 1), want[i])) return 0;
    pos += l + 1;
  }
  return pos == len;
}

static int count_log_drive(const X402Url *srv, ServeProc *stub) {
  static const char ping[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}";
  static const char notif[] = "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}";
  static const char mcp_call[] = "{\"jsonrpc\":\"2.0\",\"id\":\"cl-1\",\"method\":\"tools/call\","
                                 "\"params\":{\"name\":\"list-base\",\"arguments\":{}}}";
  const X402Network *sep = x402_network("base-sepolia");
  char h_bad[4096];
  char h_fs[4096];
  char h_ok1[4096];
  char h_ok2[4096];
  char h_up[4096];
  HttpReply rep;
  memset(&rep, 0, sizeof rep);
  int ok = sep != NULL &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xbadclog", "clog-bad", "10000", h_bad, sizeof h_bad) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xfailsettleclog", "clog-fs", "10000", h_fs, sizeof h_fs) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa71", "clog-1", "10000", h_ok1, sizeof h_ok1) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa72", "clog-2", "10000", h_ok2, sizeof h_ok2) &&
           build_payment_header(sep, TEST_PAY_TO, "10000", "0xaa73", "clog-3", "10000", h_up, sizeof h_up);
  ok = ok && http_get_tcp(srv, "/health", &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", ping, NULL, &rep) && rep.status == 200;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", notif, NULL, &rep) && rep.status == 202;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", NULL, &rep) && rep.status == 402;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", mcp_call, NULL, &rep) && rep.status == 402;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", h_bad, &rep) && rep.status == 402;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", h_fs, &rep) && rep.status == 402;
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", h_ok1, &rep) && check_200_settled(&rep, 0, "AucID");
  http_reply_free(&rep);
  ok = ok && http_post_tcp(srv, "/mcp", mcp_call, h_ok2, &rep) && check_mcp_200_settled(&rep, "cl-1", 0, "AucID");
  http_reply_free(&rep);
  kill_proc(stub);
  ok = ok && http_post_tcp(srv, "/v1/tools/list-base", "{}", h_up, &rep) && rep.status == 502;
  http_reply_free(&rep);
  return ok;
}

static int count_log_check(void) {
  char dir[] = "/tmp/gavel-clog.XXXXXX";
  char path[256];
  ServeProc stub;
  ServeProc srv;
  Buf file = {0};
  int ec = -1;
  if (mkdtemp(dir) == NULL) return 0;
  int pn = snprintf(path, sizeof path, "%s/count.tsv", dir);
  if (pn <= 0 || (size_t)pn >= sizeof path) {
    (void)rmdir(dir);
    return 0;
  }
  if (!start_x402stub(&stub)) {
    (void)rmdir(dir);
    return 0;
  }
  if (!start_langc_serve_log(&srv, &stub.url, "http://127.0.0.1:9999/api/", path)) {
    kill_proc(&stub);
    (void)unlink(path);
    (void)rmdir(dir);
    return 0;
  }
  int ok = count_log_drive(&srv.url, &stub);
  if (srv.alive) (void)kill(srv.pid, SIGTERM);
  ok = ok && wait_proc_exit(&srv, 5000, &ec) && ec == 0;
  kill_proc(&srv);
  kill_proc(&stub);
  ok = ok && read_file_all(path, &file) && count_log_check_tsv(file.data, file.len);
  free(file.data);
  (void)unlink(path);
  (void)rmdir(dir);
  return ok;
}

static int run_count_log(void) {
  int passed = check_report("serve count log", "all 6 states, 7-column TSV, monotonic seq, no PII", count_log_check());
  printf("serve count log: %d of %d\n", passed, COUNT_LOG_CHECKS);
  return passed == COUNT_LOG_CHECKS ? 0 : 1;
}

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  if (argc == 2 && strcmp(argv[1], "--unit") == 0) return run_unit();
  if (argc == 2 && strcmp(argv[1], "--startup") == 0) return run_startup();
  if (argc == 2 && strcmp(argv[1], "--stub") == 0) return run_stub();
  if (argc == 2 && strcmp(argv[1], "--routes") == 0) return run_routes();
  if (argc == 2 && strcmp(argv[1], "--http") == 0) return run_http();
  if (argc == 2 && strcmp(argv[1], "--x402") == 0) return run_x402();
  if (argc == 2 && strcmp(argv[1], "--count-log") == 0) return run_count_log();
  if (argc == 2 && strcmp(argv[1], "--negatives") == 0) return run_negatives();
  fprintf(stderr, "FAIL: serve: usage: servetool --unit|--startup|--stub|--routes|--http|--x402|--count-log|--negatives\n");
  return 2;
}
