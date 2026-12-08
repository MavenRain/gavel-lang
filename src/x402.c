/* The x402 v2 wire layer of `langc serve` (S18; a port of rampart-lang
   a14f8ef src/x402.c). See x402.h. */
#define _POSIX_C_SOURCE 200809L
#include "x402.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "b64.h"
#include "jsonin.h"

/* The memory limit of one JSON parse of a header or of a facilitator
   reply. */
#define X402_ARENA_BYTES ((size_t)8 << 20)

static const X402Network networks[X402_NETWORK_COUNT] = {
  {"base", "eip155:8453", "0x833589fCD6eDb6E08f4c7C32D4f71b54bdA02913", "USD Coin", "2"},
  {"base-sepolia", "eip155:84532", "0x036CbD53842c5426634e7929541eC2318f3dCF7e", "USDC", "2"},
};

/* The order is the order of the 5 MCP tools (docs/MCP.md). Each tool has
   the same price. */
static const X402Price prices[X402_TOOL_COUNT] = {
  {"check", "$0.01", "10000"},     {"fmt", "$0.01", "10000"},      {"explain", "$0.01", "10000"},
  {"list-base", "$0.01", "10000"}, {"show-law", "$0.01", "10000"},
};

const X402Network *x402_network_at(size_t i) {
  return i < X402_NETWORK_COUNT ? &networks[i] : NULL;
}

const X402Network *x402_network(const char *name) {
  size_t i;
  for (i = 0; name != NULL && i < X402_NETWORK_COUNT; i++) {
    if (strcmp(networks[i].name, name) == 0 || strcmp(networks[i].caip2, name) == 0) {
      return &networks[i];
    }
  }
  return NULL;
}

const X402Price *x402_price_at(size_t i) {
  return i < X402_TOOL_COUNT ? &prices[i] : NULL;
}

const X402Price *x402_price(const char *tool) {
  size_t i;
  for (i = 0; tool != NULL && i < X402_TOOL_COUNT; i++) {
    if (strcmp(prices[i].tool, tool) == 0) {
      return &prices[i];
    }
  }
  return NULL;
}

static int is_digit(char c) {
  return c >= '0' && c <= '9';
}

static int is_letter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int is_hex(char c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int x402_address_ok(const char *text) {
  size_t i;
  if (text == NULL || strlen(text) != 42 || text[0] != '0' || text[1] != 'x') {
    return 0;
  }
  for (i = 2; i < 42; i++) {
    if (!is_hex(text[i])) {
      return 0;
    }
  }
  return 1;
}

/* all_in returns 1 when each of the n bytes of p is a letter, a digit or a
   byte of extra. */
static int all_in(const char *p, size_t n, const char *extra) {
  size_t i;
  for (i = 0; i < n; i++) {
    if (!is_letter(p[i]) && !is_digit(p[i]) && (p[i] == '\0' || strchr(extra, p[i]) == NULL)) {
      return 0;
    }
  }
  return 1;
}

int x402_url_parse(const char *text, X402Url *out) {
  static const char scheme[] = "http://";
  const char *p;
  size_t n;
  memset(out, 0, sizeof *out);
  if (text == NULL || strncmp(text, scheme, sizeof scheme - 1) != 0) {
    return 0;
  }
  p = text + sizeof scheme - 1;
  n = strcspn(p, ":/");
  if (n == 0 || n >= sizeof out->host || !all_in(p, n, "-.")) {
    return 0;
  }
  memcpy(out->host, p, n);
  /* D-S18-3: the facilitator is on this machine only. */
  if (strcmp(out->host, "127.0.0.1") != 0 && strcmp(out->host, "localhost") != 0) {
    return 0;
  }
  p += n;
  memcpy(out->port, "80", 3);
  if (*p == ':') {
    p++;
    n = strspn(p, "0123456789");
    if (n == 0 || n > 5 || p[0] == '0' || atol(p) > 65535) {
      return 0;
    }
    memcpy(out->port, p, n);
    out->port[n] = '\0';
    p += n;
  }
  n = strlen(p);
  while (n > 0 && p[n - 1] == '/') {
    n--;
  }
  /* The rest is empty or a path. A path starts with '/'. */
  if (n >= sizeof out->base || (*p != '\0' && *p != '/') || !all_in(p, n, "-._~/")) {
    return 0;
  }
  memcpy(out->base, p, n);
  return 1;
}

/* A text writer on a buffer of a fixed size. OK becomes 0 when the text
   does not fit with its NUL. */
typedef struct {
  char *dst;
  size_t cap;
  size_t len;
  int ok;
} Wr;

static void wr_n(Wr *w, const char *p, size_t n) {
  if (!w->ok || w->cap - w->len <= n) {
    w->ok = 0;
    return;
  }
  memcpy(w->dst + w->len, p, n);
  w->len += n;
}

static void wr_s(Wr *w, const char *s) {
  wr_n(w, s, strlen(s));
}

/* wr_string writes s as a JSON string of printable ASCII. A different
   byte becomes '?'. */
static void wr_string(Wr *w, const char *s) {
  wr_n(w, "\"", 1);
  for (; *s != '\0'; s++) {
    char c = (*s < 0x20 || *s > 0x7e) ? '?' : *s;
    if (c == '"' || c == '\\') {
      wr_n(w, "\\", 1);
    }
    wr_n(w, &c, 1);
  }
  wr_n(w, "\"", 1);
}

/* wr_end adds the NUL and gives the length. It returns 0 when the text
   did not fit. */
static int wr_end(Wr *w, size_t *out_len) {
  if (!w->ok) {
    return 0;
  }
  w->dst[w->len] = '\0';
  *out_len = w->len;
  return 1;
}

static void wr_requirements(Wr *w, const X402Network *net, const char *pay_to, const X402Price *price) {
  char seconds[16];
  snprintf(seconds, sizeof seconds, "%d", X402_MAX_TIMEOUT_SECONDS);
  wr_s(w, "{\"scheme\":\"exact\",\"network\":");
  wr_string(w, net->caip2);
  wr_s(w, ",\"amount\":");
  wr_string(w, price->amount);
  wr_s(w, ",\"asset\":");
  wr_string(w, net->asset);
  wr_s(w, ",\"payTo\":");
  wr_string(w, pay_to);
  wr_s(w, ",\"maxTimeoutSeconds\":");
  wr_s(w, seconds);
  wr_s(w, ",\"extra\":{\"name\":");
  wr_string(w, net->eip712_name);
  wr_s(w, ",\"version\":");
  wr_string(w, net->eip712_version);
  wr_s(w, "}}");
}

int x402_requirements_json(const X402Network *net, const char *pay_to, const X402Price *price, char *dst, size_t cap,
                           size_t *out_len) {
  Wr w = {dst, cap, 0, 1};
  wr_requirements(&w, net, pay_to, price);
  return wr_end(&w, out_len);
}

int x402_required_json(const X402Network *net, const char *pay_to, const X402Price *price, const char *url,
                       const char *error, char *dst, size_t cap, size_t *out_len) {
  Wr w = {dst, cap, 0, 1};
  char version[16];
  snprintf(version, sizeof version, "%d", X402_VERSION);
  wr_s(&w, "{\"x402Version\":");
  wr_s(&w, version);
  wr_s(&w, ",\"error\":");
  wr_string(&w, error != NULL ? error : "payment required");
  wr_s(&w, ",\"resource\":{\"url\":");
  wr_string(&w, url);
  wr_s(&w, ",\"description\":\"gavel-lang ");
  wr_s(&w, price->tool);
  wr_s(&w, " tool\",\"mimeType\":\"application/json\"},\"accepts\":[");
  wr_requirements(&w, net, pay_to, price);
  wr_s(&w, "]}");
  return wr_end(&w, out_len);
}

int x402_header_encode(const char *json, size_t n, char *dst, size_t cap, size_t *out_len) {
  if (!b64_encode((const unsigned char *)json, n, dst, cap)) {
    return 0;
  }
  *out_len = b64_encoded_len(n);
  return 1;
}

static int is_kind(const JsonValue *v, JsonKind kind) {
  return v != NULL && v->kind == kind;
}

static int member_eq(const JsonValue *obj, const char *key, const char *want) {
  const char *got = json_get_string(json_member(obj, key));
  return got != NULL && strcmp(got, want) == 0;
}

static int accepted_ok(const JsonValue *accepted, const X402Network *net, const char *pay_to,
                       const X402Price *price) {
  return is_kind(accepted, JSON_OBJECT) && member_eq(accepted, "scheme", "exact") &&
         member_eq(accepted, "network", net->caip2) && member_eq(accepted, "amount", price->amount) &&
         member_eq(accepted, "asset", net->asset) && member_eq(accepted, "payTo", pay_to);
}

/* payment_shape_ok returns 1 when root has the 3 members that each x402
   v2 PaymentPayload must have and accepted agrees with the offer
   (D-S18-5). */
static int payment_shape_ok(const JsonValue *root, const X402Network *net, const char *pay_to,
                            const X402Price *price) {
  const JsonValue *version;
  if (root->kind != JSON_OBJECT) {
    return 0;
  }
  version = json_member(root, "x402Version");
  return is_kind(version, JSON_NUMBER) && strcmp(version->text, "2") == 0 &&
         accepted_ok(json_member(root, "accepted"), net, pay_to, price) &&
         is_kind(json_member(root, "payload"), JSON_OBJECT);
}

int x402_payment_decode(const char *header, size_t n, const X402Network *net, const char *pay_to,
                        const X402Price *price, char *dst, size_t cap, size_t *out_len) {
  Arena arena;
  Diag diag;
  JsonValue root;
  size_t len = 0;
  int ok;
  if (header == NULL || net == NULL || pay_to == NULL || price == NULL || dst == NULL || out_len == NULL) {
    return 0;
  }
  if (n == 0 || n > X402_HEADER_MAX || cap == 0) {
    return 0;
  }
  if (!b64_decode(header, n, (unsigned char *)dst, cap - 1, &len) || len == 0 ||
      memchr(dst, '\0', len) != NULL) {
    return 0;
  }
  dst[len] = '\0';
  arena_init(&arena, X402_ARENA_BYTES);
  diag_init(&diag);
  ok = json_parse(&arena, dst, len, &root, &diag) && payment_shape_ok(&root, net, pay_to, price);
  arena_release(&arena);
  if (ok) {
    *out_len = len;
  }
  return ok;
}

/* ---- The facilitator client ---- */

static long long now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    return 0;
  }
  return (long long)ts.tv_sec * 1000 + (long long)(ts.tv_nsec / 1000000);
}

/* try_again returns 1 when the error e of a socket call means: wait for
   the socket, then call again. */
static int try_again(int e) {
  return e == EAGAIN || e == EWOULDBLOCK || e == EINTR || e == EINPROGRESS;
}

/* wait_fd waits until fd has one of the events or the time is at the
   deadline. It returns 0 at the deadline or on a poll failure. */
static int wait_fd(int fd, short events, long long deadline) {
  for (;;) {
    struct pollfd p;
    long long left = deadline - now_ms();
    int n;
    if (left <= 0) {
      return 0;
    }
    p.fd = fd;
    p.events = events;
    p.revents = 0;
    n = poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left);
    if (n > 0) {
      return 1;
    }
    if (n == 0 || errno != EINTR) {
      return 0;
    }
  }
}

/* try_connect gives a connected socket that does not block, or -1. */
static int try_connect(const struct addrinfo *ai, long long deadline) {
  int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
  int flags;
  int err = 0;
  socklen_t len = (socklen_t)sizeof err;
  if (fd < 0) {
    return -1;
  }
  flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
    close(fd);
    return -1;
  }
  if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
    return fd;
  }
  if (!try_again(errno) || !wait_fd(fd, POLLOUT, deadline) ||
      getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

/* connect_to gives a socket to the facilitator, or -1 and the cause. The
   name lookup of getaddrinfo has no time limit of its own. */
static int connect_to(const X402Url *url, long long deadline, const char **why) {
  struct addrinfo hints;
  struct addrinfo *res = NULL;
  const struct addrinfo *ai;
  int fd = -1;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(url->host, url->port, &hints, &res) != 0) {
    *why = "resolve";
    return -1;
  }
  for (ai = res; ai != NULL && fd < 0; ai = ai->ai_next) {
    fd = try_connect(ai, deadline);
  }
  freeaddrinfo(res);
  if (fd < 0) {
    *why = now_ms() >= deadline ? "timeout" : "connect";
  }
  return fd;
}

/* write_all returns NULL when the n bytes of p are sent, else the cause. */
static const char *write_all(int fd, const char *p, size_t n, long long deadline) {
  size_t off = 0;
  while (off < n) {
    ssize_t w = write(fd, p + off, n - off);
    if (w > 0) {
      off += (size_t)w;
      continue;
    }
    if (w == 0 || !try_again(errno)) {
      return "io";
    }
    if (!wait_fd(fd, POLLOUT, deadline)) {
      return "timeout";
    }
  }
  return NULL;
}

/* The head of an HTTP reply. */
typedef struct {
  int status;
  size_t body_off;
  int has_length;
  size_t length; /* the Content-Length value when has_length is 1 */
} Head;

/* head_end gives the offset of the first byte after the empty line of
   the head, or 0 when the n bytes of buf do not have it. */
static size_t head_end(const char *buf, size_t n) {
  size_t i;
  for (i = 0; i + 4 <= n; i++) {
    if (memcmp(buf + i, "\r\n\r\n", 4) == 0) {
      return i + 4;
    }
  }
  return 0;
}

/* header_length reads the value of a Content-Length line: spaces, then 1
   to 6 digits, then spaces to the end of the line. */
static int header_length(const char *p, const char *end, size_t *out) {
  size_t value = 0;
  size_t digits = 0;
  while (p < end && (*p == ' ' || *p == '\t')) {
    p++;
  }
  for (; p < end && is_digit(*p) && digits < 7; p++, digits++) {
    value = value * 10 + (size_t)(*p - '0');
  }
  while (p < end && (*p == ' ' || *p == '\t')) {
    p++;
  }
  *out = value;
  return digits > 0 && digits < 7 && p == end;
}

/* parse_head reads the status line and the header lines of a reply that
   has its empty line. It returns 0 on a bad status line, a
   Transfer-Encoding header, or a bad or a second Content-Length. */
static int parse_head(const char *buf, size_t n, Head *h) {
  static const char cl[] = "content-length:";
  static const char te[] = "transfer-encoding:";
  const char *end;
  const char *line;
  memset(h, 0, sizeof *h);
  h->body_off = head_end(buf, n);
  if (h->body_off < 16) {
    return 0;
  }
  if ((memcmp(buf, "HTTP/1.1 ", 9) != 0 && memcmp(buf, "HTTP/1.0 ", 9) != 0) || !is_digit(buf[9]) ||
      !is_digit(buf[10]) || !is_digit(buf[11]) || (buf[12] != ' ' && buf[12] != '\r')) {
    return 0;
  }
  h->status = (buf[9] - '0') * 100 + (buf[10] - '0') * 10 + (buf[11] - '0');
  end = buf + h->body_off - 2;
  line = memchr(buf, '\n', h->body_off);
  if (line == NULL || line <= buf + 12 || line[-1] != '\r' || (buf[12] == '\r' && buf[13] != '\n')) {
    return 0;
  }
  while (line != NULL && line + 1 < end) {
    const char *next = memchr(line + 1, '\n', (size_t)(end - line - 1));
    const char *stop = next != NULL ? next - 1 : end;
    size_t len = (size_t)(stop - (line + 1));
    if (next != NULL && next[-1] != '\r') {
      return 0;
    }
    line++;
    if (len >= sizeof te - 1 && strncasecmp(line, te, sizeof te - 1) == 0) {
      return 0;
    }
    if (len >= sizeof cl - 1 && strncasecmp(line, cl, sizeof cl - 1) == 0) {
      if (h->has_length || !header_length(line + sizeof cl - 1, stop, &h->length)) {
        return 0;
      }
      h->has_length = 1;
    }
    line = next;
  }
  return 1;
}

/* read_reply reads the reply to buf until the body has its Content-Length
   bytes, or until the end of the stream. It returns NULL, or the cause. */
static const char *read_reply(int fd, char *buf, size_t cap, size_t *out_len, long long deadline) {
  size_t len = 0;
  for (;;) {
    Head h;
    ssize_t r;
    if (head_end(buf, len) != 0) {
      if (!parse_head(buf, len, &h)) {
        return "http";
      }
      if (h.body_off > X402_REPLY_MAX || (h.has_length && h.length > X402_REPLY_MAX - h.body_off)) {
        return "too_large";
      }
      if (h.has_length && len - h.body_off >= h.length) {
        break;
      }
    }
    if (len == cap) {
      return "too_large";
    }
    r = read(fd, buf + len, cap - len);
    if (r > 0) {
      len += (size_t)r;
      continue;
    }
    if (r == 0) {
      break;
    }
    if (!try_again(errno)) {
      return "io";
    }
    if (!wait_fd(fd, POLLIN, deadline)) {
      return "timeout";
    }
  }
  *out_len = len;
  return NULL;
}

/* exchange sends the n bytes of the request and reads the reply. It
   returns NULL, or the cause of the failure. */
static const char *exchange(const X402Url *url, const char *req, size_t n, char *buf, size_t cap, size_t *out_len,
                            int timeout_ms) {
  long long deadline = now_ms() + (timeout_ms > 0 ? timeout_ms : X402_CALL_TIMEOUT_MS);
  const char *why = NULL;
  int fd = connect_to(url, deadline, &why);
  if (fd < 0) {
    return why;
  }
  why = write_all(fd, req, n, deadline);
  if (why == NULL) {
    why = read_reply(fd, buf, cap, out_len, deadline);
  }
  close(fd);
  return why;
}

static X402Result set_reply(X402Reply *reply, X402Result result, const char *reason) {
  size_t i;
  reply->result = result;
  for (i = 0; reason[i] != '\0' && i < X402_REASON_MAX - 1; i++) {
    char c = reason[i];
    reply->reason[i] = (is_letter(c) || is_digit(c) || strchr("_.:- ", c) != NULL) ? c : '_';
  }
  reply->reason[i] = '\0';
  return result;
}

/* text_member gives the text of the string member key of object when it
   is not empty and has no NUL byte, else NULL. */
static const char *text_member(const JsonValue *object, const char *key) {
  const JsonValue *v = json_member(object, key);
  return is_kind(v, JSON_STRING) && v->len > 0 && strlen(v->text) == v->len ? v->text : NULL;
}

/* judge reads the JSON body of a facilitator reply. The flag member is
   isValid with the reason member invalidReason (/verify), or success with
   errorReason and the transaction of a good reply (/settle). */
static X402Result judge(const char *body, size_t len, int settle, X402Reply *reply) {
  Arena arena;
  Diag diag;
  JsonValue root;
  X402Result result;
  arena_init(&arena, X402_ARENA_BYTES);
  diag_init(&diag);
  if (!json_parse(&arena, body, len, &root, &diag) || root.kind != JSON_OBJECT) {
    result = set_reply(reply, X402_UPSTREAM, "bad_json");
  } else {
    const JsonValue *flag = json_member(&root, settle ? "success" : "isValid");
    const char *reason = text_member(&root, settle ? "errorReason" : "invalidReason");
    int yes = is_kind(flag, JSON_TRUE) && (!settle || text_member(&root, "transaction") != NULL);
    /* A refusal needs no reason: the reason members are optional in x402 v2. */
    const char *why = reason != NULL ? reason : "";
    int no = is_kind(flag, JSON_FALSE);
    if (yes) {
      result = set_reply(reply, X402_PAID, "");
    } else {
      result = set_reply(reply, no ? X402_REFUSED : X402_UPSTREAM, no ? why : "contract");
    }
  }
  arena_release(&arena);
  return result;
}

static X402Result call(const X402Url *url, int settle, const char *payment, const char *requirements, int timeout_ms,
                       X402Reply *reply) {
  static const char body_fmt[] = "{\"x402Version\":%d,\"paymentPayload\":%s,\"paymentRequirements\":%s}";
  static const char head_fmt[] = "POST %s/%s HTTP/1.1\r\nHost: %s:%s\r\nContent-Type: application/json\r\n"
                                 "Accept: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n";
  size_t body_cap = strlen(payment) + strlen(requirements) + sizeof body_fmt + 16;
  size_t req_cap = body_cap + sizeof head_fmt + sizeof url->host + sizeof url->base + 64;
  size_t raw_cap = X402_REPLY_MAX + 1;
  char *body = malloc(body_cap);
  char *req = malloc(req_cap);
  char *raw = malloc(raw_cap);
  struct sigaction ignore;
  struct sigaction old;
  const char *why = "memory";
  size_t raw_len = 0;
  X402Result result;
  Head h;
  memset(&h, 0, sizeof h);
  reply->body_len = 0;
  reply->body[0] = '\0';
  if (body != NULL && req != NULL && raw != NULL) {
    /* The 2 buffers have room for each text by their sizes above. */
    int body_len = snprintf(body, body_cap, body_fmt, X402_VERSION, payment, requirements);
    int head_len = snprintf(req, req_cap, head_fmt, url->base, settle ? "settle" : "verify", url->host, url->port,
                            (size_t)body_len);
    memcpy(req + head_len, body, (size_t)body_len);
    memset(&ignore, 0, sizeof ignore);
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    sigaction(SIGPIPE, &ignore, &old);
    why = exchange(url, req, (size_t)head_len + (size_t)body_len, raw, raw_cap, &raw_len, timeout_ms);
    sigaction(SIGPIPE, &old, NULL);
  }
  if (why == NULL && raw_len > X402_REPLY_MAX) {
    why = "too_large";
  }
  if (why == NULL && (!parse_head(raw, raw_len, &h) || (h.has_length && raw_len - h.body_off > h.length))) {
    why = "http";
  }
  if (why == NULL && h.has_length && raw_len - h.body_off < h.length) {
    why = "io";
  }
  if (why == NULL && h.status != 200) {
    why = "http_status";
  }
  if (why != NULL) {
    result = set_reply(reply, X402_UPSTREAM, why);
  } else {
    reply->body_len = raw_len - h.body_off;
    memcpy(reply->body, raw + h.body_off, reply->body_len);
    reply->body[reply->body_len] = '\0';
    result = judge(reply->body, reply->body_len, settle, reply);
  }
  free(body);
  free(req);
  free(raw);
  return result;
}

X402Result x402_verify(const X402Url *url, const char *payment, const char *requirements, int timeout_ms,
                       X402Reply *reply) {
  return call(url, 0, payment, requirements, timeout_ms, reply);
}

X402Result x402_settle(const X402Url *url, const char *payment, const char *requirements, int timeout_ms,
                       X402Reply *reply) {
  return call(url, 1, payment, requirements, timeout_ms, reply);
}
