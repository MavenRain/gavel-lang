/* JSON-RPC 2.0 MCP server over stdio NDJSON (S17, Q-S17-1..4 (a)). */
#ifndef GAVEL_MCP_H
#define GAVEL_MCP_H

#include <stddef.h>
#include <stdio.h>

#define MCP_LINE_MAX_BYTES ((size_t)1 << 20)
#define MCP_ARENA_LIMIT_BYTES ((size_t)1 << 24)
#define MCP_REPLY_LIMIT_BYTES ((size_t)1 << 28)
#define MCP_PROTOCOL_VERSION "2025-11-25"

typedef enum {
  MCP_TOOL_CHECK,
  MCP_TOOL_FMT,
  MCP_TOOL_EXPLAIN,
  MCP_TOOL_LIST_BASE,
  MCP_TOOL_SHOW_LAW
} McpTool;

typedef struct {
  const char *path;
  const char *source;
  size_t source_len;
  const char *code;
  const char *law;
} McpArgs;

typedef int (*McpRunTool)(McpTool tool, const McpArgs *args, FILE *out, FILE *err);

int mcp_serve(FILE *in, FILE *out, McpRunTool run_tool);

#endif
