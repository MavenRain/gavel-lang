/* The HTTP server of `langc serve` (S18 u3/u4, Q-S18-1..8 (a); port of
   rampart-lang a14f8ef src/serve.c). See serve.h. The server handles one
   connection at a time: it reads one request, writes one reply and closes
   the connection. Paid tool routes and `/mcp` `tools/call` use x402 v2. */
#define _POSIX_C_SOURCE 200809L
#include "serve.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "front/base.h"
#include "jsonin.h"
#include "jsonout.h"

/* The length of "/v1/tools/": the tool name of a tool route starts there. */
#define TOOL_PREFIX_LEN 10
/* The memory limit for one JSON parse in serve.c. */
#define SERVE_ARENA_BYTES ((size_t)8 << 20)
/* The time limit and the byte limit to drop a body that was not read. */
#define DRAIN_TIMEOUT_MS 2000
#define DRAIN_MAX_BYTES ((size_t)4 << 20)

static const char HEALTH_BODY[] = "{\"status\":\"ok\",\"version\":\"" SERVE_VERSION "\"}";
static const char ROUTE_HEALTH[] = "/health";
static const char ROUTE_MCP[] = "/mcp";
static const char *const TOOL_ROUTES[SERVE_TOOL_COUNT] = {
  "/v1/tools/check", "/v1/tools/fmt", "/v1/tools/explain", "/v1/tools/list-base", "/v1/tools/show-law"};

static const char STATE_FREE[] = "free";
static const char STATE_CHALLENGE[] = "challenge";
static const char STATE_VERIFY_FAIL[] = "verify_fail";
static const char STATE_SETTLE_FAIL[] = "settle_fail";
static const char STATE_SETTLED[] = "settled";
static const char STATE_UPSTREAM[] = "upstream_err";

/* One request. The text fields are the fields of the count log row: each
   is a constant of this file, never text of the caller. */
typedef struct {
  int fd;
  ServeConfig *cfg;
  const char *method; /* "GET", "POST" or "-" */
  const char *route;  /* a route of the table or "-" */
  const char *tool;   /* a tool name or "-" */
  const char *state;  /* the x402 state */
  const char *amount; /* the price in atomic units, or "0" */
  int status;         /* the HTTP status of the reply, 0 before the reply */
  int unread;         /* 1 while a part of the request can be unread */
  const char *sig;    /* the PAYMENT-SIGNATURE value, or NULL */
  size_t sig_len;
  long long read_deadline; /* the absolute time limit to read the request */
} Req;

/* The parts of a request head that the server uses. */
typedef struct {
  char method[16];
  char target[SERVE_LINE_MAX + 1];
  int has_len;
  int has_te;
  size_t content_len;
  const char *type; /* the first Content-Type value, or NULL */
  size_t type_len;
  const char *sig;
  size_t sig_len;
  const char *proto; /* the first MCP-Protocol-Version value, or NULL */
  size_t proto_len;
  int proto_count;
  const char *origin; /* the first Origin value, or NULL */
  size_t origin_len;
  int origin_count;
} Head;

static int is_digit(char c) {
  return c >= '0' && c <= '9';
}

static int is_letter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int all_in(const char *p, size_t n, const char *extra) {
  for (size_t i = 0; i < n; i++) {
    if (!is_letter(p[i]) && !is_digit(p[i]) && (p[i] == '\0' || strchr(extra, p[i]) == NULL)) {
      return 0;
    }
  }
  return 1;
}

static int public_url_port_ok(const char *port) {
  if (*port != ':') return 1;
  port++;
  if (*port < '1' || *port > '9') return 0;
  char *end = NULL;
  unsigned long value = strtoul(port, &end, 10);
  return value > 0 && value <= 65535 && (*end == '\0' || *end == '/');
}

int serve_public_url_copy(const char *s, char *dst) {
  if (s == NULL) return 0;
  size_t n = strlen(s);
  size_t hstart = strncmp(s, "https://", 8) == 0 ? 8 : 7;
  if (n > SERVE_URL_MAX || (strncmp(s, "http://", 7) != 0 && strncmp(s, "https://", 8) != 0)) return 0;
  if (!all_in(s + hstart, n - hstart, "-._~/:")) return 0;
  while (n > hstart && s[n - 1] == '/') n--;
  memcpy(dst, s, n);
  dst[n] = '\0';
  const char *host = dst + hstart;
  size_t host_len = strcspn(host, ":/");
  if (host_len == 0 || !public_url_port_ok(host + host_len)) return 0;
  return 1;
}

static long long now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Waits until FD is ready for EVENTS. Returns 0 at the time DEADLINE. */
static int wait_fd(int fd, short events, long long deadline) {
  for (;;) {
    long long left = deadline - now_ms();
    if (left <= 0) return 0;
    struct pollfd p = {fd, events, 0};
    int rc = poll(&p, 1, (int)left);
    if (rc > 0) return 1;
    if (rc < 0 && errno != EINTR) return 0;
  }
}

/* Reads at most CAP bytes. Returns the count, 0 at the end of the stream,
   or -1 on an error or at the time DEADLINE. */
static long read_some(int fd, char *dst, size_t cap, long long deadline) {
  for (;;) {
    if (!wait_fd(fd, POLLIN, deadline)) return -1;
    ssize_t n = read(fd, dst, cap);
    if (n >= 0) return (long)n;
    if (errno != EINTR && errno != EAGAIN) return -1;
  }
}

static int write_all(int fd, const char *p, size_t n, long long deadline) {
  while (n > 0) {
    if (!wait_fd(fd, POLLOUT, deadline)) return 0;
    ssize_t w = write(fd, p, n);
    if (w < 0 && errno != EINTR && errno != EAGAIN) return 0;
    if (w > 0) {
      p += w;
      n -= (size_t)w;
    }
  }
  return 1;
}

static const char *reason_of(int status) {
  switch (status) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 402: return "Payment Required";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 414: return "URI Too Long";
    case 415: return "Unsupported Media Type";
    case 431: return "Request Header Fields Too Large";
    case 501: return "Not Implemented";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    case 505: return "HTTP Version Not Supported";
    default: return "Internal Server Error";
  }
}

/* Writes one reply. EXTRA is NULL or complete header lines, each with its
   CRLF. A body is always JSON. Returns 0 always, so that a caller can
   write `return reply(...)`. */
static int reply(Req *rq, int status, const char *extra, const char *body, size_t n) {
  char head[256];
  long long deadline = now_ms() + rq->cfg->io_timeout_ms;
  int hn = snprintf(head, sizeof head, "HTTP/1.1 %d %s\r\n%sContent-Length: %lu\r\nConnection: close\r\n", status,
                    reason_of(status), n > 0 ? "Content-Type: application/json\r\n" : "", (unsigned long)n);
  rq->status = status;
  if (hn <= 0 || (size_t)hn >= sizeof head) return 0;
  if (!write_all(rq->fd, head, (size_t)hn, deadline)) return 0;
  if (extra != NULL && !write_all(rq->fd, extra, strlen(extra), deadline)) return 0;
  if (!write_all(rq->fd, "\r\n", 2, deadline)) return 0;
  (void)write_all(rq->fd, body, n, deadline);
  return 0;
}

/* Writes the reply {"error":MSG}. MSG can be text of a tool: the JSON
   writer escapes it. Returns 0 always. */
static int reply_error(Req *rq, int status, const char *extra, const char *msg) {
  char *body = NULL;
  size_t n = 0;
  FILE *mem = open_memstream(&body, &n);
  if (mem != NULL) {
    fputs("{\"error\":", mem);
    json_string_n(msg, strlen(msg), mem);
    fputc('}', mem);
  }
  if (mem == NULL || fclose(mem) != 0) n = 0;
  reply(rq, n > 0 ? status : 500, extra, body, n);
  free(body);
  return 0;
}

int serve_normalize_json(char *buf, size_t n) {
  int in_string = 0;
  int escaped = 0;
  int blank = 1;
  for (size_t i = 0; i < n; i++) {
    char c = buf[i];
    int eol = c == '\r' || c == '\n';
    if (c == '\0') return 0;
    if (eol) buf[i] = in_string ? '\x01' : ' ';
    if (c != ' ' && c != '\t' && !eol) blank = 0;
    if (!in_string) {
      in_string = c == '"';
      continue;
    }
    if (escaped) {
      escaped = 0;
      continue;
    }
    escaped = c == '\\';
    if (c == '"') in_string = 0;
  }
  return !blank;
}

int serve_count_line(FILE *out, unsigned long seq, const char *method, const char *route, const char *tool,
                     int http_status, const char *x402_state, const char *amount) {
  int n = fprintf(out, "%lu\t%s\t%s\t%s\t%d\t%s\t%s\n", seq, method, route, tool, http_status, x402_state, amount);
  return fflush(out) == 0 && n > 0;
}

/* Returns the offset of the first CRLF in the N bytes at P, or N. */
static size_t find_crlf(const char *p, size_t n) {
  for (size_t i = 0; i + 2 <= n; i++) {
    if (p[i] == '\r' && p[i + 1] == '\n') return i;
  }
  return n;
}

/* Reads the head to BUF (SERVE_HEAD_MAX bytes). Sets *LEN to the count of
   the bytes read and *HEAD_LEN to the length of the head with its empty
   line. Returns 0, the HTTP status of the error, or -1 for no reply. */
static int read_head(int fd, char *buf, size_t *len, size_t *head_len, long long deadline) {
  size_t n = 0;
  for (;;) {
    size_t line = find_crlf(buf, n);
    size_t end = 0;
    for (size_t i = line; end == 0 && i + 4 <= n; i++) {
      if (memcmp(buf + i, "\r\n\r\n", 4) == 0) end = i + 4;
    }
    *len = n;
    *head_len = end;
    /* A first line of SERVE_LINE_MAX bytes can wait for its LF. */
    if (line > SERVE_LINE_MAX && (line < n || n > SERVE_LINE_MAX + 1)) return 414;
    if (end > 0) return line > 0 ? 0 : 400;
    if (n == SERVE_HEAD_MAX) return 431;
    long got = read_some(fd, buf + n, SERVE_HEAD_MAX - n, deadline);
    if (got < 0) return -1;
    if (got == 0) return n > 0 ? 400 : -1;
    n += (size_t)got;
  }
}

static int ascii_ieq(const char *a, size_t n, const char *lower) {
  if (strlen(lower) != n) return 0;
  for (size_t i = 0; i < n; i++) {
    char c = a[i] >= 'A' && a[i] <= 'Z' ? (char)(a[i] - 'A' + 'a') : a[i];
    if (c != lower[i]) return 0;
  }
  return 1;
}

static int is_ctl(char c) {
  return (unsigned char)c < 0x20 || c == 0x7f;
}

/* Returns 1 for a byte of an RFC 9110 token (a header name). */
static int is_tchar(char c) {
  if (is_letter(c) || is_digit(c)) return 1;
  return c != '\0' && strchr("!#$%&'*+-.^_`|~", c) != NULL;
}

/* Reads `METHOD SP TARGET SP HTTP/1.x`. Returns 0 or the HTTP status. */
static int parse_request_line(const char *p, size_t n, Head *h) {
  const char *end = p + n;
  const char *sp1 = memchr(p, ' ', n);
  const char *sp2 = sp1 != NULL ? memchr(sp1 + 1, ' ', (size_t)(end - sp1 - 1)) : NULL;
  if (sp2 == NULL) return 400;
  size_t mlen = (size_t)(sp1 - p);
  size_t tlen = (size_t)(sp2 - sp1 - 1);
  size_t vlen = (size_t)(end - sp2 - 1);
  if (mlen == 0 || mlen >= sizeof h->method) return 400;
  for (size_t i = 0; i < mlen; i++) {
    if (p[i] < 'A' || p[i] > 'Z') return 400;
  }
  if (vlen < 5 || memcmp(sp2 + 1, "HTTP/", 5) != 0) return 400;
  /* A space or a control byte (a bare LF) is not a part of a version. */
  for (size_t i = 0; i < vlen; i++) {
    if (is_ctl(sp2[1 + i]) || sp2[1 + i] == ' ') return 400;
  }
  if (vlen != 8 || (memcmp(sp2 + 1, "HTTP/1.1", 8) != 0 && memcmp(sp2 + 1, "HTTP/1.0", 8) != 0)) return 505;
  if (tlen == 0 || sp1[1] != '/') return 400;
  for (size_t i = 0; i < tlen; i++) {
    char c = sp1[1 + i];
    if (is_ctl(c) || c == '?' || (c == '.' && i + 1 < tlen && sp1[2 + i] == '.')) return 400;
  }
  memcpy(h->method, p, mlen);
  h->method[mlen] = '\0';
  memcpy(h->target, sp1 + 1, tlen);
  h->target[tlen] = '\0';
  return 0;
}

/* Reads the digits of a Content-Length. A value above 100000000 stays
   above it, so each body limit refuses it. */
static int parse_length(const char *v, size_t n, size_t *out) {
  size_t x = 0;
  if (n == 0) return 0;
  for (size_t i = 0; i < n; i++) {
    if (!is_digit(v[i])) return 0;
    if (x <= 100000000) x = x * 10 + (size_t)(v[i] - '0');
  }
  *out = x;
  return 1;
}

static int store_content_length(const char *v, size_t vn, Head *h) {
  if (h->has_len || !parse_length(v, vn, &h->content_len)) return 400;
  h->has_len = 1;
  return 0;
}

static int store_payment_sig(const char *v, size_t vn, Head *h) {
  if (h->sig != NULL) return 400;
  h->sig = v;
  h->sig_len = vn;
  return 0;
}

/* Reads one header line of N bytes. Returns 0 or the HTTP status. */
static int parse_header(const char *p, size_t n, Head *h) {
  const char *colon = memchr(p, ':', n);
  if (colon == NULL || colon == p) return 400;
  size_t name_len = (size_t)(colon - p);
  /* The space or the tab at the start of an obs-fold is not a name byte. */
  for (size_t i = 0; i < name_len; i++) {
    if (!is_tchar(p[i])) return 400;
  }
  const char *v = colon + 1;
  size_t vn = n - name_len - 1;
  size_t lead = 0;
  while (lead < vn && (v[lead] == ' ' || v[lead] == '\t')) lead++;
  v += lead;
  vn -= lead;
  while (vn > 0 && (v[vn - 1] == ' ' || v[vn - 1] == '\t')) vn--;
  for (size_t i = 0; i < vn; i++) {
    if (is_ctl(v[i]) && v[i] != '\t') return 400;
  }
  if (ascii_ieq(p, name_len, "transfer-encoding")) h->has_te = 1;
  if (ascii_ieq(p, name_len, "content-length")) return store_content_length(v, vn, h);
  if (ascii_ieq(p, name_len, "content-type") && h->type == NULL) {
    h->type = v;
    h->type_len = vn;
  }
  if (ascii_ieq(p, name_len, "mcp-protocol-version") && h->proto_count++ == 0) {
    h->proto = v;
    h->proto_len = vn;
  }
  if (ascii_ieq(p, name_len, "origin") && h->origin_count++ == 0) {
    h->origin = v;
    h->origin_len = vn;
  }
  if (ascii_ieq(p, name_len, "payment-signature")) return store_payment_sig(v, vn, h);
  return 0;
}

/* Reads the head of HEAD_LEN bytes. Returns 0 or the HTTP status. */
static int parse_head(const char *buf, size_t head_len, Head *h) {
  size_t line = find_crlf(buf, head_len);
  size_t count = 0;
  int st = parse_request_line(buf, line, h);
  const char *p = buf + line + 2;
  const char *stop = buf + head_len - 2;
  while (st == 0 && p < stop) {
    size_t n = find_crlf(p, (size_t)(stop - p) + 2);
    st = ++count > SERVE_HEADER_COUNT_MAX ? 431 : parse_header(p, n, h);
    p += n + 2;
  }
  return st;
}

static int type_is_json(const Head *h) {
  static const char want[] = "application/json";
  size_t wn = sizeof want - 1;
  if (h->type == NULL || h->type_len < wn || !ascii_ieq(h->type, wn, want)) return 0;
  while (wn < h->type_len && (h->type[wn] == ' ' || h->type[wn] == '\t')) wn++;
  return wn == h->type_len || h->type[wn] == ';';
}

static char *read_body(Req *rq, const Head *h, const char *rest, size_t rest_len, int *st) {
  size_t n = h->content_len;
  size_t have = rest_len < n ? rest_len : n;
  long long deadline = rq->read_deadline;
  char *body = malloc(n + 2);
  *st = 500;
  if (body == NULL) return NULL;
  memcpy(body, rest, have);
  while (have < n) {
    long got = read_some(rq->fd, body + have, n - have, deadline);
    if (got <= 0) {
      *st = got == 0 ? 400 : -1;
      free(body);
      return NULL;
    }
    have += (size_t)got;
  }
  return body;
}

/* ---- Two-pass paid routes (Q-S18-2, Q-S18-4..6, D-S18-5..6) ---- */

static McpTool probe_tool;
static int probe_calls;

static int probe_run(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  (void)args;
  (void)out;
  (void)err;
  probe_tool = tool;
  probe_calls++;
  return 0;
}

static McpRunTool active_run_tool;
static int active_exit_status;
static int active_ran_tool;

static int exec_run(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  active_ran_tool = 1;
  active_exit_status = active_run_tool(tool, args, out, err);
  return active_exit_status;
}

static const char *tool_name(McpTool tool) {
  switch (tool) {
    case MCP_TOOL_CHECK: return "check";
    case MCP_TOOL_FMT: return "fmt";
    case MCP_TOOL_EXPLAIN: return "explain";
    case MCP_TOOL_LIST_BASE: return "list-base";
    case MCP_TOOL_SHOW_LAW: return "show-law";
  }
  return NULL;
}

static int run_mcp_once(const char *msg, size_t len, McpRunTool run_tool, char **out, size_t *out_len) {
  static const McpConfig http_cfg = {0};
  FILE *mem = open_memstream(out, out_len);
  if (mem == NULL) return 0;
  int ok = mcp_handle(&http_cfg, msg, len, run_tool, mem) && !ferror(mem);
  if (fclose(mem) != 0) ok = 0;
  return ok;
}

/* Under RFC 8785 JCS emitted by mcp.c, every error line starts with
   {"error": and every id=1 result line starts with
   {"id":1,"jsonrpc":"2.0","result": and ends with }\n. */
static int rpc_is_error(const char *out, size_t out_len) {
  static const char err_prefix[] = "{\"error\":";
  return out_len >= sizeof err_prefix - 1 && memcmp(out, err_prefix, sizeof err_prefix - 1) == 0;
}

static int rpc_result_slice(const char *out, size_t out_len, size_t *off, size_t *len) {
  static const char res_prefix[] = "{\"id\":1,\"jsonrpc\":\"2.0\",\"result\":";
  size_t plen = sizeof res_prefix - 1;
  if (out_len <= plen + 2 || memcmp(out, res_prefix, plen) != 0 || out[out_len - 2] != '}' ||
      out[out_len - 1] != '\n') {
    return 0;
  }
  *off = plen;
  *len = out_len - plen - 2;
  return 1;
}

static int reply_rpc_error(Req *rq, const char *out, size_t out_len) {
  Arena arena;
  Diag diag;
  JsonValue root;
  const JsonValue *err = NULL;
  const JsonValue *code = NULL;
  const char *msg = NULL;
  int status = 500;
  const char *text = "internal error";
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  if (json_parse(&arena, out, out_len, &root, &diag)) err = json_member(&root, "error");
  if (err != NULL) code = json_member(err, "code");
  if (err != NULL) msg = json_get_string(json_member(err, "message"));
  if (code != NULL && code->kind == JSON_NUMBER && msg != NULL) {
    status = strcmp(code->text, "-32603") == 0 ? 500 : 400;
    text = msg;
  }
  reply_error(rq, status, NULL, text);
  arena_release(&arena);
  return 0;
}

static const char *refusal_text(const X402Reply *fac) {
  return fac->reason[0] != '\0' ? fac->reason : "payment refused";
}

static int reply_402(Req *rq, const X402Price *price, const char *error, const char *state) {
  static const char hdr_prefix[] = "Cache-Control: no-store\r\nPAYMENT-REQUIRED: ";
  static char body[4096];
  static char extra[8192];
  char url[SERVE_URL_MAX + 64];
  size_t bn = 0;
  size_t en = 0;
  size_t at = sizeof hdr_prefix - 1;
  if (rq->cfg->network == NULL || rq->cfg->pay_to == NULL || rq->cfg->public_url == NULL) {
    return reply_error(rq, 500, NULL, "internal error");
  }
  int un = snprintf(url, sizeof url, "%s%s", rq->cfg->public_url, rq->route);
  if (un <= 0 || (size_t)un >= sizeof url) return reply_error(rq, 500, NULL, "internal error");
  if (!x402_required_json(rq->cfg->network, rq->cfg->pay_to, price, url, error, body, sizeof body, &bn)) {
    return reply_error(rq, 500, NULL, "internal error");
  }
  memcpy(extra, hdr_prefix, at);
  if (!x402_header_encode(body, bn, extra + at, sizeof extra - at - 3, &en)) {
    return reply_error(rq, 500, NULL, "internal error");
  }
  memcpy(extra + at + en, "\r\n", 3);
  rq->state = state;
  return reply(rq, 402, extra, body, bn);
}

static int reply_upstream(Req *rq) {
  rq->state = STATE_UPSTREAM;
  return reply_error(rq, 502, NULL, "facilitator error");
}

static int paid_call(Req *rq, McpTool tool, const char *rpc, size_t rpc_len, int direct) {
  static const char resp_prefix[] = "PAYMENT-RESPONSE: ";
  static char payment[X402_HEADER_MAX + 1];
  static char extra[sizeof resp_prefix + X402_RESPONSE_HEADER_MAX + 3];
  static X402Reply fac;
  char reqs[2048];
  const char *name = tool_name(tool);
  const X402Price *price = x402_price(name);
  size_t len = 0;
  size_t at = sizeof resp_prefix - 1;
  rq->tool = name != NULL ? name : "-";
  if (price == NULL || rq->cfg->network == NULL || rq->cfg->pay_to == NULL || rq->cfg->run_tool == NULL ||
      !x402_requirements_json(rq->cfg->network, rq->cfg->pay_to, price, reqs, sizeof reqs, &len)) {
    return reply_error(rq, 500, NULL, "internal error");
  }
  if (rq->sig == NULL) return reply_402(rq, price, NULL, STATE_CHALLENGE);
  if (!x402_payment_decode(rq->sig, rq->sig_len, rq->cfg->network, rq->cfg->pay_to, price, payment,
                           sizeof payment, &len)) {
    return reply_402(rq, price, "invalid PAYMENT-SIGNATURE header", STATE_CHALLENGE);
  }
  memset(&fac, 0, sizeof fac);
  X402Result vr = x402_verify(&rq->cfg->facilitator, payment, reqs, rq->cfg->call_timeout_ms, &fac);
  if (vr == X402_UPSTREAM) return reply_upstream(rq);
  if (vr == X402_REFUSED) return reply_402(rq, price, refusal_text(&fac), STATE_VERIFY_FAIL);
  char *out = NULL;
  size_t out_len = 0;
  active_run_tool = rq->cfg->run_tool;
  active_exit_status = 2;
  active_ran_tool = 0;
  int ran = run_mcp_once(rpc, rpc_len, exec_run, &out, &out_len);
  if (!ran || out_len < 2) {
    free(out);
    return reply_error(rq, 500, NULL, "internal error");
  }
  if (rpc_is_error(out, out_len)) {
    int rc = direct ? reply_rpc_error(rq, out, out_len) : reply(rq, 200, NULL, out, out_len - 1);
    free(out);
    return rc;
  }
  if (!active_ran_tool || (active_exit_status != 0 && active_exit_status != 1)) {
    free(out);
    return reply_error(rq, 500, NULL, "internal error");
  }
  size_t body_off = 0;
  size_t body_len = out_len - 1;
  if (direct && !rpc_result_slice(out, out_len, &body_off, &body_len)) {
    free(out);
    return reply_error(rq, 500, NULL, "internal error");
  }
  memset(&fac, 0, sizeof fac);
  X402Result sr = x402_settle(&rq->cfg->facilitator, payment, reqs, rq->cfg->call_timeout_ms, &fac);
  int enc = sr == X402_PAID &&
            x402_header_encode(fac.body, fac.body_len, extra + at, X402_RESPONSE_HEADER_MAX + 1, &len);
  if (sr == X402_REFUSED) {
    free(out);
    return reply_402(rq, price, refusal_text(&fac), STATE_SETTLE_FAIL);
  }
  if (!enc) {
    free(out);
    return reply_upstream(rq);
  }
  memcpy(extra, resp_prefix, at);
  memcpy(extra + at + len, "\r\n", 3);
  rq->state = STATE_SETTLED;
  rq->amount = price->amount;
  reply(rq, 200, extra, out + body_off, body_len);
  free(out);
  return 0;
}

static int body_is_object(const char *body, size_t n) {
  Arena arena;
  Diag diag;
  JsonValue root;
  arena_init(&arena, SERVE_ARENA_BYTES);
  diag_init(&diag);
  int ok = json_parse(&arena, body, n, &root, &diag) && root.kind == JSON_OBJECT;
  arena_release(&arena);
  return ok;
}

static int route_tool(Req *rq, int tool_idx, const char *body, size_t n) {
  static const char head_fmt[] =
      "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":";
  const char *name = TOOL_ROUTES[tool_idx] + TOOL_PREFIX_LEN;
  char head[128];
  if (!body_is_object(body, n)) return reply_error(rq, 400, NULL, "the body must be one JSON object");
  int hn = snprintf(head, sizeof head, head_fmt, name);
  if (hn <= 0 || (size_t)hn >= sizeof head) return reply_error(rq, 500, NULL, "internal error");
  size_t rpc_len = (size_t)hn + n + 2;
  char *rpc = malloc(rpc_len + 1);
  if (rpc == NULL) return reply_error(rq, 500, NULL, "internal error");
  memcpy(rpc, head, (size_t)hn);
  memcpy(rpc + hn, body, n);
  memcpy(rpc + hn + n, "}}", 3);
  char *out = NULL;
  size_t out_len = 0;
  probe_calls = 0;
  int ran = run_mcp_once(rpc, rpc_len, probe_run, &out, &out_len);
  if (!ran) {
    free(out);
    free(rpc);
    return reply_error(rq, 500, NULL, "internal error");
  }
  if (probe_calls != 1) {
    int rc = reply_rpc_error(rq, out, out_len);
    free(out);
    free(rpc);
    return rc;
  }
  free(out);
  int rc = paid_call(rq, probe_tool, rpc, rpc_len, 1);
  free(rpc);
  return rc;
}

/* POST /mcp: one JSON-RPC message for each request, no session. Pass 1 runs
   the message with a tool that does nothing. A message that calls no tool
   is free: a notification gets 202 with no body, each other message gets
   200 with the JSON-RPC reply. A `tools/call` goes to the payment flow. */
static int route_mcp(Req *rq, const char *body, size_t n) {
  char *out = NULL;
  size_t out_len = 0;
  probe_calls = 0;
  int ran = run_mcp_once(body, n, probe_run, &out, &out_len);
  int calls = probe_calls;
  if (!ran || calls > 1) {
    free(out);
    return reply_error(rq, 500, NULL, "internal error");
  }
  if (calls == 1) {
    free(out);
    return paid_call(rq, probe_tool, body, n, 0);
  }
  int rc = out_len == 0 ? reply(rq, 202, NULL, NULL, 0) : reply(rq, 200, NULL, out, out_len - 1);
  free(out);
  return rc;
}

/* Returns 1 when the N bytes at V are an http or https origin of the
   loopback host, with or without a port. */
static int origin_is_loopback(const char *v, size_t n) {
  static const char *const bases[] = {"http://127.0.0.1",  "http://localhost",  "http://[::1]",
                                      "https://127.0.0.1", "https://localhost", "https://[::1]"};
  for (size_t i = 0; i < sizeof bases / sizeof bases[0]; i++) {
    size_t bn = strlen(bases[i]);
    if (n < bn || !ascii_ieq(v, bn, bases[i])) continue;
    if (n == bn) return 1;
    size_t digits = 0;
    while (bn + 1 + digits < n && is_digit(v[bn + 1 + digits])) digits++;
    if (v[bn] == ':' && digits >= 1 && digits <= 5 && bn + 1 + digits == n) return 1;
  }
  return 0;
}

/* Returns 1 when the N bytes at V are the origin (scheme, host and port)
   of the public URL. The compare ignores ASCII case and does not add a
   default port. */
static int origin_is_public(const ServeConfig *cfg, const char *v, size_t n) {
  const char *u = cfg->public_url;
  if (u == NULL) return 0;
  size_t hstart = strncmp(u, "https://", 8) == 0 ? 8 : 7;
  size_t on = strlen(u) < hstart ? 0 : hstart + strcspn(u + hstart, "/");
  if (on == 0 || on != n) return 0;
  for (size_t i = 0; i < n; i++) {
    char a = v[i] >= 'A' && v[i] <= 'Z' ? (char)(v[i] - 'A' + 'a') : v[i];
    char b = u[i] >= 'A' && u[i] <= 'Z' ? (char)(u[i] - 'A' + 'a') : u[i];
    if (a != b) return 0;
  }
  return 1;
}

/* The /mcp head rules of MCP 2025-11-25 (D-S18-9). No Origin header is
   permitted: a client that is not a browser sends none. More than one
   Origin header is not permitted. */
static int mcp_origin_ok(const Req *rq, const Head *h) {
  if (h->origin_count == 0) return 1;
  if (h->origin_count > 1) return 0;
  return origin_is_loopback(h->origin, h->origin_len) || origin_is_public(rq->cfg, h->origin, h->origin_len);
}

/* No MCP-Protocol-Version header is permitted (the `initialize` request has
   none). A header that is present must be the one pinned version. */
static int mcp_proto_ok(const Head *h) {
  static const char want[] = MCP_PROTOCOL_VERSION;
  if (h->proto_count == 0) return 1;
  return h->proto_count == 1 && h->proto_len == sizeof want - 1 && memcmp(h->proto, want, sizeof want - 1) == 0;
}

/* Finds the route of TARGET. Returns 0 when there is no such route. Sets
   *TOOL to the index of the tool route, or to -1. */
static int find_route(const char *target, const char **route, int *tool) {
  *tool = -1;
  *route = strcmp(target, ROUTE_HEALTH) == 0 ? ROUTE_HEALTH : NULL;
  if (strcmp(target, ROUTE_MCP) == 0) *route = ROUTE_MCP;
  for (int i = 0; i < SERVE_TOOL_COUNT && *route == NULL; i++) {
    if (strcmp(target, TOOL_ROUTES[i]) != 0) continue;
    *route = TOOL_ROUTES[i];
    *tool = i;
  }
  return *route != NULL;
}

/* Checks the head in the order of the contract, reads the body and calls
   the route. */
static int dispatch(Req *rq, const Head *h, const char *rest, size_t rest_len) {
  int tool = -1;
  int st = 0;
  const char *route = NULL;
  if (strcmp(h->method, "GET") == 0) rq->method = "GET";
  if (strcmp(h->method, "POST") == 0) rq->method = "POST";
  /* A request that is not a GET can have a body with no length: the drain
     keeps a connection reset away from its error reply. */
  rq->unread = h->has_te || (h->has_len ? h->content_len > 0 : rq->method[0] != 'G');
  if (h->has_te) return reply_error(rq, 501, NULL, "Transfer-Encoding is not supported");
  if (!find_route(h->target, &route, &tool)) return reply_error(rq, 404, NULL, "no such route");
  rq->route = route;
  if (tool >= 0) rq->tool = route + TOOL_PREFIX_LEN;
  if (route == ROUTE_MCP && !mcp_origin_ok(rq, h)) return reply_error(rq, 403, NULL, "Origin is not permitted");
  if (route == ROUTE_HEALTH && rq->method[0] != 'G') return reply_error(rq, 405, "Allow: GET\r\n", "use GET");
  if (route != ROUTE_HEALTH && rq->method[0] != 'P') return reply_error(rq, 405, "Allow: POST\r\n", "use POST");
  if (route == ROUTE_HEALTH) return reply(rq, 200, NULL, HEALTH_BODY, sizeof HEALTH_BODY - 1);
  if (route == ROUTE_MCP && !mcp_proto_ok(h)) {
    return reply_error(rq, 400, NULL, "MCP-Protocol-Version is not supported");
  }
  if (!h->has_len) return reply_error(rq, 411, NULL, "Content-Length is necessary");
  if (!type_is_json(h)) return reply_error(rq, 415, NULL, "Content-Type must be application/json");
  if (h->content_len > (tool < 0 ? SERVE_MCP_BODY_MAX : SERVE_TOOL_BODY_MAX)) {
    return reply_error(rq, 413, NULL, "the body is too large");
  }
  char *body = read_body(rq, h, rest, rest_len, &st);
  if (body == NULL && st < 0) return 0;
  if (body == NULL) return reply_error(rq, st, NULL, st == 400 ? "the body is short" : "internal error");
  rq->unread = 0;
  rq->sig = h->sig;
  rq->sig_len = h->sig_len;
  if (!serve_normalize_json(body, h->content_len)) {
    free(body);
    return reply_error(rq, 400, NULL, "the body is empty or has a NUL byte");
  }
  int rc = tool >= 0 ? route_tool(rq, tool, body, h->content_len) : route_mcp(rq, body, h->content_len);
  free(body);
  return rc;
}

/* Drops the part of the request that was not read, so that the peer gets
   the reply and not a connection reset. */
static void drain(int fd) {
  char buf[4096];
  size_t total = 0;
  long long deadline = now_ms() + DRAIN_TIMEOUT_MS;
  long got = 1;
  (void)shutdown(fd, SHUT_WR);
  while (got > 0 && total < DRAIN_MAX_BYTES) {
    got = read_some(fd, buf, sizeof buf, deadline);
    total += got > 0 ? (size_t)got : 0;
  }
}

int serve_handle_http(int fd, ServeConfig *cfg) {
  static char buf[SERVE_HEAD_MAX];
  Req rq = {fd, cfg, "-", "-", "-", STATE_FREE, "0", 0, 1, NULL, 0, 0};
  Head h;
  size_t len = 0;
  size_t head_len = 0;
  int flags = fcntl(fd, F_GETFL);
  memset(&h, 0, sizeof h);
  if (flags >= 0) (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  /* One time limit applies to the head and the body together. */
  rq.read_deadline = now_ms() + cfg->io_timeout_ms;
  int st = read_head(fd, buf, &len, &head_len, rq.read_deadline);
  if (st < 0) return 0;
  if (st == 0) st = parse_head(buf, head_len, &h);
  if (st != 0) reply_error(&rq, st, NULL, "bad request head");
  if (st == 0) dispatch(&rq, &h, buf + head_len, len - head_len);
  if (rq.status == 0) return 0;
  if (rq.unread) drain(fd);
  if (cfg->count_log != NULL) {
    cfg->seq++;
    (void)serve_count_line(cfg->count_log, cfg->seq, rq.method, rq.route, rq.tool, rq.status, rq.state, rq.amount);
  }
  return 1;
}

static volatile sig_atomic_t stop_flag = 0;

static void on_stop(int sig) {
  (void)sig;
  stop_flag = 1;
}

static int serve_fail(const char *code, const char *what, const char *value) {
  Diag d;
  diag_init(&d);
  if (value != NULL) {
    (void)diag_fail(&d, code, "serve", "%s: %s", what, value);
  } else {
    (void)diag_fail(&d, code, "serve", "%s", what);
  }
  diag_print(&d, stderr);
  return 2;
}

/* Reads decimal digits with a value of at most MAX_V. */
static int parse_ulong(const char *s, unsigned long max_v, unsigned long *out) {
  unsigned long v = 0;
  size_t n = strlen(s);
  if (n == 0 || n > 9) return 0;
  for (size_t i = 0; i < n; i++) {
    if (!is_digit(s[i])) return 0;
    v = v * 10 + (unsigned long)(s[i] - '0');
  }
  *out = v;
  return v <= max_v;
}

enum {
  OPT_PAY_TO,
  OPT_FACILITATOR,
  OPT_BIND,
  OPT_PORT,
  OPT_NETWORK,
  OPT_PUBLIC_URL,
  OPT_COUNT_LOG,
  OPT_MAX,
  OPT_COUNT
};

static const char *const OPT_NAMES[OPT_COUNT] = {"--pay-to", "--facilitator", "--bind",      "--port",
                                                 "--network", "--public-url",  "--count-log", "--max-requests"};

/* Reads the options: each is a flag and its value. Returns 0 on an
   unknown flag, a flag given 2 times or a flag with no value. */
static int parse_serve_args(int argc, char **argv, const char **val) {
  for (int i = 1; i < argc; i += 2) {
    int k = 0;
    while (k < OPT_COUNT && strcmp(argv[i], OPT_NAMES[k]) != 0) k++;
    if (k == OPT_COUNT || i + 1 >= argc || val[k] != NULL) return 0;
    val[k] = argv[i + 1];
  }
  return 1;
}

/* Opens the listen socket on BIND_IP and *PORT, and sets *PORT to the
   port in use. Returns -1 on an error. */
static int open_listener(const char *bind_ip, unsigned long *port) {
  struct sockaddr_in addr;
  socklen_t alen = sizeof addr;
  int one = 1;
  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  addr.sin_port = htons((unsigned short)*port);
  if (inet_pton(AF_INET, bind_ip, &addr.sin_addr) != 1) return -1;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  int flags = fcntl(fd, F_GETFL);
  int ok = setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) == 0 && flags >= 0 &&
           fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0 && bind(fd, (struct sockaddr *)&addr, sizeof addr) == 0 &&
           listen(fd, 16) == 0 && getsockname(fd, (struct sockaddr *)&addr, &alen) == 0;
  if (!ok) {
    close(fd);
    return -1;
  }
  *port = ntohs(addr.sin_port);
  return fd;
}

static FILE *open_count_log(const char *path) {
  int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) return NULL;
  FILE *f = fdopen(fd, "a");
  if (f == NULL) close(fd);
  return f;
}

static void close_serve_handles(int lfd, FILE *count_log) {
  close(lfd);
  if (count_log != NULL) (void)fclose(count_log);
}

static int serve_loop(int lfd, ServeConfig *cfg, unsigned long max_requests) {
  unsigned long served = 0;
  while (!stop_flag && (max_requests == 0 || served < max_requests)) {
    struct pollfd p = {lfd, POLLIN, 0};
    int rc = poll(&p, 1, 200);
    if (rc < 0 && errno != EINTR) return serve_fail("IO", "poll failed on listen socket", NULL);
    if (rc <= 0) continue;
    int fd = accept(lfd, NULL, NULL);
    if (fd < 0) continue;
    served += (unsigned long)serve_handle_http(fd, cfg);
    close(fd);
  }
  return 0;
}

int serve_main(int argc, char **argv, McpRunTool run_tool) {
  static char public_url[SERVE_URL_MAX + 1];
  const char *val[OPT_COUNT] = {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL};
  ServeConfig cfg;
  struct sigaction sa;
  unsigned long port = 8080;
  unsigned long max_requests = 0;
  memset(&cfg, 0, sizeof cfg);
  if (!parse_serve_args(argc, argv, val)) {
    return serve_fail("USAGE",
                      "usage: langc serve --pay-to ADDR --facilitator URL --network NAME [--bind IP] [--port PORT] "
                      "[--public-url URL] [--count-log PATH] [--max-requests N]",
                      NULL);
  }
  const char *pay_to = val[OPT_PAY_TO] != NULL ? val[OPT_PAY_TO] : getenv("GAVEL_PAY_TO");
  const char *fac = val[OPT_FACILITATOR] != NULL ? val[OPT_FACILITATOR] : getenv("GAVEL_FACILITATOR_URL");
  const char *net_arg = val[OPT_NETWORK] != NULL ? val[OPT_NETWORK] : getenv("GAVEL_NETWORK");
  const char *bind_ip = val[OPT_BIND] != NULL ? val[OPT_BIND] : "127.0.0.1";
  struct in_addr probe;
  if (pay_to == NULL || pay_to[0] == '\0') return serve_fail("USAGE", "--pay-to or GAVEL_PAY_TO is necessary", NULL);
  if (!x402_address_ok(pay_to)) return serve_fail("USAGE", "the pay-to address must be 0x and 40 hex digits", pay_to);
  if (fac == NULL || fac[0] == '\0') return serve_fail("USAGE", "--facilitator or GAVEL_FACILITATOR_URL is necessary", NULL);
  if (!x402_url_parse(fac, &cfg.facilitator)) {
    return serve_fail("USAGE", "the facilitator must be an http://127.0.0.1 or http://localhost base URL", fac);
  }
  if (net_arg == NULL || net_arg[0] == '\0') return serve_fail("USAGE", "--network or GAVEL_NETWORK is necessary", NULL);
  cfg.network = x402_network(net_arg);
  if (cfg.network == NULL) return serve_fail("USAGE", "unknown network", net_arg);
  if (inet_pton(AF_INET, bind_ip, &probe) != 1) return serve_fail("USAGE", "--bind must be an IPv4 address", bind_ip);
  if (val[OPT_PORT] != NULL && !parse_ulong(val[OPT_PORT], 65535, &port)) {
    return serve_fail("USAGE", "--port must be 0 to 65535", val[OPT_PORT]);
  }
  if (val[OPT_MAX] != NULL && !parse_ulong(val[OPT_MAX], 999999999UL, &max_requests)) {
    return serve_fail("USAGE", "--max-requests must be a decimal count", val[OPT_MAX]);
  }
  if (val[OPT_PUBLIC_URL] != NULL && !serve_public_url_copy(val[OPT_PUBLIC_URL], public_url)) {
    return serve_fail("USAGE", "--public-url must be an http:// or https:// base URL", val[OPT_PUBLIC_URL]);
  }
  if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) return serve_fail("IO", "cannot ignore SIGPIPE", NULL);
  int lfd = open_listener(bind_ip, &port);
  if (lfd < 0) return serve_fail("IO", "cannot listen on the address", bind_ip);
  if (val[OPT_PUBLIC_URL] == NULL) snprintf(public_url, sizeof public_url, "http://%s:%lu", bind_ip, port);
  cfg.count_log = val[OPT_COUNT_LOG] != NULL ? open_count_log(val[OPT_COUNT_LOG]) : NULL;
  if (val[OPT_COUNT_LOG] != NULL && cfg.count_log == NULL) {
    close(lfd);
    return serve_fail("IO", "cannot open the count log", val[OPT_COUNT_LOG]);
  }
  stop_flag = 0;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_stop;
  sigemptyset(&sa.sa_mask);
  if (sigaction(SIGTERM, &sa, NULL) != 0 || sigaction(SIGINT, &sa, NULL) != 0) {
    close_serve_handles(lfd, cfg.count_log);
    return serve_fail("IO", "cannot install signal handlers", NULL);
  }
  cfg.pay_to = pay_to;
  cfg.public_url = public_url;
  cfg.io_timeout_ms = SERVE_IO_TIMEOUT_MS;
  cfg.call_timeout_ms = SERVE_CALL_TIMEOUT_MS;
  cfg.run_tool = run_tool;
  int printed = printf("listening http://%s:%lu\n", bind_ip, port) > 0 && fflush(stdout) == 0;
  int status = printed ? serve_loop(lfd, &cfg, max_requests) : serve_fail("IO", "cannot write listen line", NULL);
  close(lfd);
  if (cfg.count_log != NULL && fclose(cfg.count_log) != 0) {
    status = serve_fail("IO", "cannot close the count log", val[OPT_COUNT_LOG]);
  }
  return status;
}
