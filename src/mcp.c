#define _POSIX_C_SOURCE 200809L
/* JSON-RPC 2.0 MCP server over stdio NDJSON (S17, Q-S17-1..4 (a)).
   Every stdout line is written through JsonOut + out_line (RFC 8785 JCS). */
#include "mcp.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "front/base.h"
#include "jsonin.h"
#include "jsonout.h"

#define MCP_ID_MAX UINT64_C(9007199254740991)

enum {
  RPC_PARSE_ERROR = -32700,
  RPC_BAD_REQUEST = -32600,
  RPC_NO_METHOD = -32601,
  RPC_BAD_PARAMS = -32602,
  RPC_INTERNAL = -32603
};

typedef enum {
  KEY_PATH,
  KEY_SOURCE,
  KEY_CODE,
  KEY_LAW
} McpKey;

#define KEY_BIT(k) (1u << (unsigned)(k))
#define KEY_PROG (KEY_BIT(KEY_PATH) | KEY_BIT(KEY_SOURCE))

static const struct {
  const char *word;
  McpKey key;
} MCP_KEYS[] = {
  {"path", KEY_PATH},
  {"source", KEY_SOURCE},
  {"code", KEY_CODE},
  {"law", KEY_LAW}
};

typedef struct {
  const char *name;
  McpTool tool;
  unsigned accepts;
  unsigned needs;
} McpToolRow;

static const McpToolRow MCP_TOOL_ROWS[] = {
  {"check", MCP_TOOL_CHECK, KEY_PROG, 0u},
  {"fmt", MCP_TOOL_FMT, KEY_PROG, 0u},
  {"explain", MCP_TOOL_EXPLAIN, KEY_BIT(KEY_CODE), KEY_BIT(KEY_CODE)},
  {"list-base", MCP_TOOL_LIST_BASE, 0u, 0u},
  {"show-law", MCP_TOOL_SHOW_LAW, KEY_BIT(KEY_LAW), 0u}
};

#define MCP_SCHEMA_HEAD \
  "\"inputSchema\":{\"type\":\"object\",\"additionalProperties\":false,"
#define MCP_PROPS "\"properties\":{"
#define MCP_ONE_PROG_ARG "\"minProperties\":1,\"maxProperties\":1,"
#define MCP_PROG_PROPS \
  "\"path\":{\"type\":\"string\",\"description\":\"Path to a .lang file\"}," \
  "\"source\":{\"type\":\"string\",\"description\":\"Inline .lang source text\"}"
#define MCP_SOURCE_ONLY_PROPS \
  "\"source\":{\"type\":\"string\",\"description\":\"Inline .lang source text\"}"
#define MCP_ONE_INPUT " Give path or source, not the two."

static const char MCP_TOOLS_RESULT[] =
  "{\"tools\":["
  "{\"name\":\"check\","
   "\"description\":\"Check a .lang program and return the check --json line." MCP_ONE_INPUT "\","
   MCP_SCHEMA_HEAD MCP_ONE_PROG_ARG MCP_PROPS MCP_PROG_PROPS "}}},"
  "{\"name\":\"fmt\","
   "\"description\":\"Format a .lang program into canonical text." MCP_ONE_INPUT "\","
   MCP_SCHEMA_HEAD MCP_ONE_PROG_ARG MCP_PROPS MCP_PROG_PROPS "}}},"
  "{\"name\":\"explain\","
   "\"description\":\"Explain a diagnostic code from src/front/codes.c.\","
   MCP_SCHEMA_HEAD MCP_PROPS "\"code\":{\"type\":\"string\",\"description\":\"Diagnostic code name\"}},\"required\":[\"code\"]}},"
  "{\"name\":\"list-base\","
   "\"description\":\"List the 31 base type and operation names from PLAN section 4.\","
   MCP_SCHEMA_HEAD MCP_PROPS "}}},"
  "{\"name\":\"show-law\","
   "\"description\":\"Show all 31 PLAN section 6 law rows or one row with its proof declarations.\","
   MCP_SCHEMA_HEAD MCP_PROPS "\"law\":{\"type\":\"string\",\"description\":\"Optional law row id\"}}}}"
  "]}";

static const char MCP_TOOLS_RESULT_NO_PATH[] =
  "{\"tools\":["
  "{\"name\":\"check\","
   "\"description\":\"Check a .lang program and return the check --json line.\","
   MCP_SCHEMA_HEAD MCP_PROPS MCP_SOURCE_ONLY_PROPS "},\"required\":[\"source\"]}},"
  "{\"name\":\"fmt\","
   "\"description\":\"Format a .lang program into canonical text.\","
   MCP_SCHEMA_HEAD MCP_PROPS MCP_SOURCE_ONLY_PROPS "},\"required\":[\"source\"]}},"
  "{\"name\":\"explain\","
   "\"description\":\"Explain a diagnostic code from src/front/codes.c.\","
   MCP_SCHEMA_HEAD MCP_PROPS "\"code\":{\"type\":\"string\",\"description\":\"Diagnostic code name\"}},\"required\":[\"code\"]}},"
  "{\"name\":\"list-base\","
   "\"description\":\"List the 31 base type and operation names from PLAN section 4.\","
   MCP_SCHEMA_HEAD MCP_PROPS "}}},"
  "{\"name\":\"show-law\","
   "\"description\":\"Show all 31 PLAN section 6 law rows or one row with its proof declarations.\","
   MCP_SCHEMA_HEAD MCP_PROPS "\"law\":{\"type\":\"string\",\"description\":\"Optional law row id\"}}}}"
  "]}";

static const char MCP_INIT_RESULT[] =
  "{\"protocolVersion\":\"" MCP_PROTOCOL_VERSION "\","
  "\"capabilities\":{\"tools\":{}},"
  "\"serverInfo\":{\"name\":\"gavel-lang\",\"version\":\"S17\"}}";

static void json_out_init(JsonOut *j, Arena *arena, Diag *diag) {
  j->arena = arena;
  j->diag = diag;
  j->def = "mcp";
  j->data = NULL;
  j->len = 0;
  j->cap = 0;
}

static int put_jstr(JsonOut *j, const char *text, size_t len) {
  return out_text(j, "\"") && out_bytes(j, text, len) && out_text(j, "\"");
}

static int put_id(JsonOut *j, const JsonValue *id) {
  if (id == NULL)
    return out_text(j, "null");
  if (id->kind == JSON_STRING)
    return put_jstr(j, id->text, id->len);
  return out_put(j, id->text, id->len);
}

static int put_int(JsonOut *j, int n) {
  char buf[32];
  snprintf(buf, sizeof buf, "%d", n);
  return out_text(j, buf);
}

static int is_io_diag(const Diag *d) {
  return d->set && d->code != NULL && strcmp(d->code, "IO") == 0;
}

static int send_error_raw(FILE *out, const JsonValue *id, int code, const char *message, Diag *io_diag) {
  Arena rep;
  Diag rdiag;
  JsonOut j;
  int ok;
  arena_init(&rep, MCP_REPLY_LIMIT_BYTES);
  diag_init(&rdiag);
  json_out_init(&j, &rep, &rdiag);
  ok = out_text(&j, "{\"jsonrpc\":\"2.0\",\"id\":")
    && put_id(&j, id)
    && out_text(&j, ",\"error\":{\"code\":")
    && put_int(&j, code)
    && out_text(&j, ",\"message\":")
    && out_string(&j, message)
    && out_text(&j, "}}")
    && out_line(&j, out);
  if (!ok && rdiag.set)
    *io_diag = rdiag;
  if (!ok && !io_diag->set)
    diag_fail(io_diag, "IO", "mcp", "cannot write error reply");
  arena_release(&rep);
  return ok;
}

static int send_raw_result(FILE *out, const JsonValue *id, const char *result_json, Diag *io_diag) {
  Arena rep;
  Diag rdiag;
  JsonOut j;
  int ok;
  arena_init(&rep, MCP_REPLY_LIMIT_BYTES);
  diag_init(&rdiag);
  json_out_init(&j, &rep, &rdiag);
  ok = out_text(&j, "{\"jsonrpc\":\"2.0\",\"id\":")
    && put_id(&j, id)
    && out_text(&j, ",\"result\":")
    && out_text(&j, result_json)
    && out_text(&j, "}")
    && out_line(&j, out);
  arena_release(&rep);
  if (ok)
    return 1;
  if (is_io_diag(&rdiag)) {
    *io_diag = rdiag;
    return 0;
  }
  return send_error_raw(out, id, RPC_INTERNAL, "Internal error", io_diag);
}

static int put_err_item(JsonOut *j, const char *err_text, size_t err_len) {
  if (err_len == 0)
    return 1;
  return out_text(j, ",{\"type\":\"text\",\"text\":")
      && put_jstr(j, err_text, err_len)
      && out_text(j, "}");
}

static int send_call_result(FILE *out, const JsonValue *id,
                            const char *text, size_t len,
                            const char *err_text, size_t err_len,
                            int status, Diag *io_diag) {
  Arena rep;
  Diag rdiag;
  JsonOut j;
  int ok;
  arena_init(&rep, MCP_REPLY_LIMIT_BYTES);
  diag_init(&rdiag);
  json_out_init(&j, &rep, &rdiag);
  ok = out_text(&j, "{\"jsonrpc\":\"2.0\",\"id\":")
    && put_id(&j, id)
    && out_text(&j, ",\"result\":{\"content\":[{\"type\":\"text\",\"text\":")
    && put_jstr(&j, text != NULL ? text : "", len)
    && out_text(&j, "}")
    && put_err_item(&j, err_text != NULL ? err_text : "", err_len)
    && out_text(&j, "],\"isError\":")
    && out_text(&j, status != 0 ? "true" : "false")
    && out_text(&j, "}}")
    && out_line(&j, out);
  arena_release(&rep);
  if (ok)
    return 1;
  if (is_io_diag(&rdiag)) {
    *io_diag = rdiag;
    return 0;
  }
  return send_error_raw(out, id, RPC_INTERNAL, "Internal error", io_diag);
}

static int find_key(const char *key, size_t key_len, McpKey *out) {
  size_t i;
  size_t n = sizeof MCP_KEYS / sizeof MCP_KEYS[0];
  for (i = 0; i < n; i++) {
    size_t wlen = strlen(MCP_KEYS[i].word);
    if (wlen == key_len && memcmp(MCP_KEYS[i].word, key, key_len) == 0) {
      *out = MCP_KEYS[i].key;
      return 1;
    }
  }
  return 0;
}

static const McpToolRow *find_tool(const char *name) {
  size_t i;
  size_t n = sizeof MCP_TOOL_ROWS / sizeof MCP_TOOL_ROWS[0];
  for (i = 0; i < n; i++) {
    if (strcmp(MCP_TOOL_ROWS[i].name, name) == 0)
      return &MCP_TOOL_ROWS[i];
  }
  return NULL;
}

static void set_arg(McpKey key, const char *val, size_t len, McpArgs *args) {
  switch (key) {
    case KEY_PATH:
      args->path = val;
      break;
    case KEY_SOURCE:
      args->source = val;
      args->source_len = len;
      break;
    case KEY_CODE:
      args->code = val;
      break;
    case KEY_LAW:
      args->law = val;
      break;
  }
}

static int read_args(const McpConfig *cfg, const McpToolRow *row, const JsonValue *arguments, McpArgs *args) {
  const JsonValue *m;
  unsigned seen = 0u;
  unsigned prog;
  memset(args, 0, sizeof *args);
  if (arguments != NULL && arguments->kind != JSON_OBJECT)
    return 0;
  for (m = arguments != NULL ? arguments->first : NULL; m != NULL; m = m->next) {
    McpKey key;
    const char *val;
    if (!find_key(m->key, m->key_len, &key))
      return 0;
    if (key == KEY_PATH && !cfg->allow_path)
      return 0;
    if ((KEY_BIT(key) & row->accepts) == 0u)
      return 0;
    val = json_get_string(m);
    if (val == NULL)
      return 0;
    set_arg(key, val, m->len, args);
    seen |= KEY_BIT(key);
  }
  if ((seen & row->needs) != row->needs)
    return 0;
  prog = seen & KEY_PROG;
  if ((row->accepts & KEY_PROG) != 0u && prog != KEY_BIT(KEY_PATH) && prog != KEY_BIT(KEY_SOURCE))
    return 0;
  return 1;
}

static int mcp_initialize(const McpConfig *cfg, const JsonValue *id, const JsonValue *params,
                          McpRunTool run_tool, FILE *out, Diag *io_diag) {
  (void)cfg;
  (void)run_tool;
  if (json_get_string(json_member(params, "protocolVersion")) == NULL)
    return send_error_raw(out, id, RPC_BAD_PARAMS, "Invalid params", io_diag);
  return send_raw_result(out, id, MCP_INIT_RESULT, io_diag);
}

static int mcp_ping(const McpConfig *cfg, const JsonValue *id, const JsonValue *params,
                    McpRunTool run_tool, FILE *out, Diag *io_diag) {
  (void)cfg;
  (void)params;
  (void)run_tool;
  return send_raw_result(out, id, "{}", io_diag);
}

static int mcp_tools_list(const McpConfig *cfg, const JsonValue *id, const JsonValue *params,
                          McpRunTool run_tool, FILE *out, Diag *io_diag) {
  (void)params;
  (void)run_tool;
  return send_raw_result(out, id, cfg->allow_path ? MCP_TOOLS_RESULT : MCP_TOOLS_RESULT_NO_PATH, io_diag);
}

static int mcp_call(const McpConfig *cfg, const JsonValue *id, const JsonValue *params,
                    McpRunTool run_tool, FILE *out, Diag *io_diag) {
  const char *name;
  const McpToolRow *row;
  McpArgs args;
  char *text = NULL;
  size_t len = 0;
  char *err_text = NULL;
  size_t err_len = 0;
  FILE *capture;
  FILE *err_capture;
  int opened;
  int status;
  int closed;
  int ok;
  if (params == NULL || params->kind != JSON_OBJECT)
    return send_error_raw(out, id, RPC_BAD_PARAMS, "Invalid params", io_diag);
  name = json_get_string(json_member(params, "name"));
  row = name != NULL ? find_tool(name) : NULL;
  if (row == NULL || !read_args(cfg, row, json_member(params, "arguments"), &args))
    return send_error_raw(out, id, RPC_BAD_PARAMS, "Invalid params", io_diag);
  capture = open_memstream(&text, &len);
  err_capture = open_memstream(&err_text, &err_len);
  opened = capture != NULL && err_capture != NULL;
  status = opened ? run_tool(row->tool, &args, capture, err_capture) : 0;
  closed = capture == NULL || fclose(capture) == 0;
  closed = (err_capture == NULL || fclose(err_capture) == 0) && closed;
  if (!opened || !closed) {
    free(text);
    free(err_text);
    return send_error_raw(out, id, RPC_INTERNAL, "Internal error", io_diag);
  }
  ok = send_call_result(out, id, text, len, err_text, err_len, status, io_diag);
  free(text);
  free(err_text);
  return ok;
}

typedef int (*McpMethod)(const McpConfig *cfg, const JsonValue *id, const JsonValue *params,
                         McpRunTool run_tool, FILE *out, Diag *io_diag);

static const struct {
  const char *name;
  McpMethod fn;
} MCP_METHODS[] = {
  {"initialize", mcp_initialize},
  {"ping", mcp_ping},
  {"tools/list", mcp_tools_list},
  {"tools/call", mcp_call}
};

static int id_int_ok(const char *s, size_t len) {
  size_t i = 0;
  uint64_t val = 0;
  if (len == 0 || strpbrk(s, ".eE") != NULL || strcmp(s, "-0") == 0)
    return 0;
  if (s[0] == '-')
    i = 1;
  if (len - i == 0 || len - i > 16u)
    return 0;
  for (; i < len; i++) {
    if (s[i] < '0' || s[i] > '9')
      return 0;
    val = val * 10u + (uint64_t)(s[i] - '0');
  }
  return val <= MCP_ID_MAX;
}

static int id_ok(const JsonValue *id) {
  if (id == NULL || id->kind == JSON_STRING)
    return 1;
  return id->kind == JSON_NUMBER && id_int_ok(id->text, id->len);
}

static int mcp_message(const McpConfig *cfg, const char *line, size_t len, McpRunTool run_tool, FILE *out,
                       Diag *io_diag) {
  Arena req;
  Diag pdiag;
  JsonValue msg;
  const char *version;
  const JsonValue *method;
  const JsonValue *params;
  const JsonValue *id;
  int valid;
  size_t i;
  size_t n = sizeof MCP_METHODS / sizeof MCP_METHODS[0];
  int ok = 1;
  arena_init(&req, MCP_ARENA_LIMIT_BYTES);
  diag_init(&pdiag);
  if (!json_parse(&req, line, len, &msg, &pdiag)) {
    int oom = pdiag.set && pdiag.code != NULL && strcmp(pdiag.code, "OOM") == 0;
    arena_release(&req);
    return send_error_raw(out, NULL, oom ? RPC_INTERNAL : RPC_PARSE_ERROR,
                          oom ? "Internal error" : "Parse error", io_diag);
  }
  version = json_get_string(json_member(&msg, "jsonrpc"));
  method = json_member(&msg, "method");
  params = json_member(&msg, "params");
  id = json_member(&msg, "id");
  valid = msg.kind == JSON_OBJECT
       && version != NULL && strcmp(version, "2.0") == 0
       && method != NULL && method->kind == JSON_STRING
       && id_ok(id)
       && (params == NULL || params->kind == JSON_OBJECT || params->kind == JSON_ARRAY);
  if (!valid) {
    ok = send_error_raw(out, id_ok(id) ? id : NULL, RPC_BAD_REQUEST, "Invalid Request", io_diag);
    arena_release(&req);
    return ok;
  }
  if (id == NULL) {
    arena_release(&req);
    return 1;
  }
  for (i = 0; i < n; i++) {
    size_t mlen = strlen(MCP_METHODS[i].name);
    if (mlen == method->len && memcmp(MCP_METHODS[i].name, method->text, method->len) == 0) {
      ok = MCP_METHODS[i].fn(cfg, id, params, run_tool, out, io_diag);
      arena_release(&req);
      return ok;
    }
  }
  ok = send_error_raw(out, id, RPC_NO_METHOD, "Method not found", io_diag);
  arena_release(&req);
  return ok;
}

int mcp_handle(const McpConfig *cfg, const char *msg, size_t len, McpRunTool run_tool, FILE *out) {
  static const McpConfig default_cfg = {0};
  const McpConfig *use = cfg != NULL ? cfg : &default_cfg;
  Diag io_diag;
  int ok;
  diag_init(&io_diag);
  ok = mcp_message(use, msg, len, run_tool, out, &io_diag);
  if (!ok)
    diag_print(&io_diag, stderr);
  return ok;
}

static int read_line(FILE *in, char *buf, size_t *out_len, int *out_over) {
  size_t n = 0;
  int over = 0;
  int c = getc(in);
  if (c == EOF)
    return 0;
  for (; c != EOF && c != '\n'; c = getc(in)) {
    over |= n == MCP_LINE_MAX_BYTES;
    if (!over)
      buf[n++] = (char)c;
  }
  n -= !over && c == '\n' && n > 0 && buf[n - 1] == '\r';
  *out_len = n;
  *out_over = over;
  return 1;
}

int mcp_serve(FILE *in, FILE *out, McpRunTool run_tool) {
  static const McpConfig cfg = {1};
  Diag io_diag;
  char *line = malloc(MCP_LINE_MAX_BYTES);
  size_t len = 0;
  int over = 0;
  int ok = 1;
  diag_init(&io_diag);
  if (line == NULL) {
    diag_fail(&io_diag, "OOM", "mcp", "out of memory");
    diag_print(&io_diag, stderr);
    return 2;
  }
  while (ok && read_line(in, line, &len, &over)) {
    if (over) {
      ok = send_error_raw(out, NULL, RPC_PARSE_ERROR, "Parse error", &io_diag);
      continue;
    }
    if (len == 0)
      continue;
    ok = mcp_message(&cfg, line, len, run_tool, out, &io_diag);
  }
  free(line);
  if (ok && ferror(in)) {
    diag_fail(&io_diag, "IO", "mcp", "cannot read stdin");
    ok = 0;
  }
  if (!ok) {
    diag_print(&io_diag, stderr);
    return 2;
  }
  return 0;
}
