/* The HTTP server of `langc serve` (S18, Q-S18-1..8 (a); port of
   rampart-lang a14f8ef src/serve.h): an HTTP/1.1 subset on a TCP socket,
   the route table, config checks and the count log. This file calls no
   function of main.c: main.c passes the tool callback. The server uses
   libc and POSIX only. */
#ifndef GAVEL_SERVE_H
#define GAVEL_SERVE_H

#include <stddef.h>
#include <stdio.h>

#include "mcp.h"
#include "x402.h"

/* The version text of `GET /health` (D-S18-8). */
#define SERVE_VERSION "S18"
/* The five paid authoring tool routes (Q-S18-2 (a)). */
#define SERVE_TOOL_COUNT X402_TOOL_COUNT
/* The longest request line, without the CRLF. A longer line gives 414. */
#define SERVE_LINE_MAX ((size_t)2048)
/* The largest head: the request line, the headers and the empty line. A
   larger head gives 431. */
#define SERVE_HEAD_MAX ((size_t)16384)
#define SERVE_HEADER_COUNT_MAX 64
/* The largest body of `POST /mcp` and of `POST /v1/tools/<tool>`. The
   second limit keeps the JSON-RPC line of the tool call in the first. */
#define SERVE_MCP_BODY_MAX MCP_LINE_MAX_BYTES
#define SERVE_TOOL_BODY_MAX (MCP_LINE_MAX_BYTES - 256)
/* The time limit to read one request and to write one reply. */
#define SERVE_IO_TIMEOUT_MS 10000
/* The default time limit of one facilitator call, in milliseconds (D-S18-6). */
#define SERVE_CALL_TIMEOUT_MS X402_CALL_TIMEOUT_MS
/* The longest public base URL. */
#define SERVE_URL_MAX ((size_t)512)

/* The state of one server. serve_main fills it; a unit test can fill it
   and call serve_handle_http on one end of a socketpair. */
typedef struct {
  const X402Network *network;
  const char *pay_to;     /* "0x" and 40 hex digits */
  X402Url facilitator;
  const char *public_url; /* the base of `resource.url`, no '/' at the end */
  int io_timeout_ms;
  int call_timeout_ms;    /* the time limit of one facilitator call */
  FILE *count_log;        /* NULL when the count log is off */
  unsigned long seq;      /* the count of the rows of the count log */
  McpRunTool run_tool;
} ServeConfig;

/* Copies an `http://` or `https://` public base URL to DST (SERVE_URL_MAX + 1
   bytes) without trailing '/' bytes. Returns 0 when invalid. */
int serve_public_url_copy(const char *s, char *dst);

/* Changes the N bytes of an HTTP body to one line in place. Each CR and LF
   out of a JSON string becomes a space. Each CR and LF in a JSON string
   becomes the byte 0x01, which the JSON reader refuses. Returns 0 when N
   is 0, the body has a NUL byte, or the body has only spaces, tabs, CR
   and LF. */
int serve_normalize_json(char *buf, size_t n);

/* Writes one row of the count log (Q-S18-8 (a)) and flushes OUT. The row
   has 7 fields with a tab between them and no data of the caller. Returns
   0 when the write fails. */
int serve_count_line(FILE *out, unsigned long seq, const char *method, const char *route, const char *tool,
                     int http_status, const char *x402_state, const char *amount);

/* Reads one HTTP request from the socket FD, writes one reply and adds one
   row to the count log. The caller closes FD. Returns 1 when a reply was
   written, 0 when the peer sent no complete request in the time limit. */
int serve_handle_http(int fd, ServeConfig *cfg);

/* Runs `langc serve`. ARGV[0] is "serve"; the options follow. Returns 0 on
   SIGTERM, SIGINT or the end of --max-requests, 2 on a bad option, a bind
   error or a count log that cannot be opened. */
int serve_main(int argc, char **argv, McpRunTool run_tool);

#endif
