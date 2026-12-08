/* The x402 v2 wire layer of `langc serve` (S18; a port of rampart-lang
   a14f8ef src/x402.h): the network table, the price table, the
   PaymentRequired body, the PAYMENT-SIGNATURE header and the facilitator
   client. The client is plain HTTP/1.1 on a TCP socket and uses libc and
   POSIX only. */
#ifndef GAVEL_X402_H
#define GAVEL_X402_H

#include <stddef.h>

#define X402_VERSION 2
#define X402_NETWORK_COUNT 2
#define X402_TOOL_COUNT 5
#define X402_MAX_TIMEOUT_SECONDS 60
/* The largest PAYMENT-SIGNATURE header value, in bytes (16 KiB). */
#define X402_HEADER_MAX ((size_t)16384)
/* The largest facilitator reply, headers and body, in bytes (64 KiB). */
#define X402_REPLY_MAX ((size_t)65536)
/* Room for the Base64 encoding of any accepted settlement body. */
#define X402_RESPONSE_HEADER_MAX ((X402_REPLY_MAX + 2) / 3 * 4)
/* The default time limit of one facilitator call, in milliseconds. */
#define X402_CALL_TIMEOUT_MS 30000
#define X402_REASON_MAX 64

typedef struct {
  const char *name;           /* the --network word */
  const char *caip2;          /* the CAIP-2 chain id */
  const char *asset;          /* the address of the USDC contract */
  const char *eip712_name;    /* the EIP-712 domain name of the asset */
  const char *eip712_version; /* the EIP-712 domain version of the asset */
} X402Network;

typedef struct {
  const char *tool;   /* the MCP tool name */
  const char *usd;    /* the price in USD, for documents */
  const char *amount; /* the price in atomic USDC units (6 decimals) */
} X402Price;

/* Each lookup gives NULL when there is no such entry. x402_network accepts
   the short name or the CAIP-2 id (Q-S18-7 (a)). */
const X402Network *x402_network(const char *name);
const X402Network *x402_network_at(size_t i);
const X402Price *x402_price(const char *tool);
const X402Price *x402_price_at(size_t i);

/* Returns 1 when TEXT is "0x" and 40 hex digits. There is no default
   address (Q-S18-7 (a)). */
int x402_address_ok(const char *text);

/* The parts of a facilitator base URL. */
typedef struct {
  char host[256]; /* a host name or an IPv4 address */
  char port[8];   /* decimal, "80" when the URL has no port */
  char base[256]; /* the path prefix without the '/' at the end, or "" */
} X402Url;

/* Reads an `http://host[:port][/path]` base URL. The host is `127.0.0.1`
   or `localhost` only (D-S18-3). Returns 0 on a different scheme, a
   different host, user info, a query, a fragment, an IPv6 literal, a port
   that is not 1 to 65535, or a byte outside letters, digits and "-._~/". */
int x402_url_parse(const char *text, X402Url *out);

/* Writes the PaymentRequirements object (the item of `accepts`) of PRICE
   to DST with a NUL and sets *OUT_LEN. Returns 0 when CAP is too small. */
int x402_requirements_json(const X402Network *net, const char *pay_to, const X402Price *price, char *dst, size_t cap,
                           size_t *out_len);
/* Writes the PaymentRequired body of a 402 reply for the resource URL.
   ERROR is the `error` text, or NULL for "payment required". URL and ERROR
   can be untrusted: each byte that is not printable ASCII becomes '?'. */
int x402_required_json(const X402Network *net, const char *pay_to, const X402Price *price, const char *url,
                       const char *error, char *dst, size_t cap, size_t *out_len);
/* Writes the Base64 value of a PAYMENT-REQUIRED or PAYMENT-RESPONSE header
   for the N bytes of JSON to DST with a NUL and sets *OUT_LEN. */
int x402_header_encode(const char *json, size_t n, char *dst, size_t cap, size_t *out_len);
/* Decodes the N bytes of a PAYMENT-SIGNATURE header value to JSON text in
   DST with a NUL and sets *OUT_LEN. Returns 0 when N is 0 or more than
   X402_HEADER_MAX, the Base64 is bad, the text is not strict JSON, the
   JSON is not an object with the integer x402Version 2, an object
   `accepted` and an object `payload`, or `accepted` disagrees with NET,
   PAY_TO and PRICE on scheme, network, amount, asset or payTo (D-S18-5). */
int x402_payment_decode(const char *header, size_t n, const X402Network *net, const char *pay_to,
                        const X402Price *price, char *dst, size_t cap, size_t *out_len);

typedef enum {
  X402_PAID,    /* /verify: isValid true. /settle: success true. */
  X402_REFUSED, /* the facilitator said no; REASON is its reason, or "" */
  X402_UPSTREAM /* no valid facilitator reply; REASON is the cause */
} X402Result;

typedef struct {
  X402Result result;
  char reason[X402_REASON_MAX]; /* letters, digits and "_.:- " only */
  size_t body_len;
  char body[X402_REPLY_MAX + 1]; /* the JSON body of the reply when the result is not X402_UPSTREAM */
} X402Reply;

/* x402_verify sends `POST <base>/verify`, x402_settle sends `POST
   <base>/settle`. The body is {"x402Version":2,"paymentPayload":PAYMENT,
   "paymentRequirements":REQUIREMENTS}. PAYMENT is text from
   x402_payment_decode. The connect, the write and the read must all end
   in TIMEOUT_MS. SIGPIPE is ignored during the call. The causes of
   X402_UPSTREAM are: memory, resolve, connect, timeout, io, too_large,
   http, http_status, bad_json and contract. */
X402Result x402_verify(const X402Url *url, const char *payment, const char *requirements, int timeout_ms,
                       X402Reply *reply);
X402Result x402_settle(const X402Url *url, const char *payment, const char *requirements, int timeout_ms,
                       X402Reply *reply);

#endif
