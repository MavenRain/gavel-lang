# MCP server and authoring CLI (A4)

This file gives the protocol, framing, schemas, error rules and CLI verbs of
`langc mcp` (`docs/PLAN.md` section 9 item A4, section 12 row S17, Q-S17-1 to
Q-S17-4 (a) and D-S17-5 to D-S17-9). `langc [--kit] mcp` serves JSON-RPC 2.0
over stdio in NDJSON form, built into `build/langc` by TinyCC (`src/mcp.h`,
`src/mcp.c`, `src/front/plantab.h`, `src/front/plantab.c`, `src/main.c`).

## Protocol pin and lifecycle

- Pinned protocol version: `"2025-11-25"` (`MCP_PROTOCOL_VERSION` in
  `src/mcp.h`, Q-S17-1 (a)).
- `initialize` requires an object `params` with a string
  `params.protocolVersion` containing no NUL byte. The server does not compare
  the client's `protocolVersion` against the pin; the `initialize` reply always
  returns `"protocolVersion":"2025-11-25"`. If `params` is missing, not an
  object, or `protocolVersion` is missing, not a string, or contains a NUL
  byte, the reply is `-32602` (`"Invalid params"`).
- `serverInfo` (D-S17-7): `{"name":"gavel-lang","version":"S17"}`.
- `capabilities`: an object with one key `tools` whose value is an empty
  object:

```json
{
  "capabilities": {
    "tools": {}
  },
  "protocolVersion": "2025-11-25",
  "serverInfo": {
    "name": "gavel-lang",
    "version": "S17"
  }
}
```

- Stateless lifecycle (Q-S17-1 (a)): the server keeps no lifecycle state. A
  request sent before `initialize` is served, and `initialize` may be sent more
  than once. `notifications/initialized` has no special handler; like every
  valid notification, it produces no reply.

## Framing and memory limits

- Transport: NDJSON over stdin and stdout (`langc [--kit] mcp`, `allow_path = 1`).
  One JSON-RPC message per input line, one reply line per request
  (notifications produce no output). `langc serve` (`docs/SERVE.md`, S18)
  reuses `mcp_handle` with `allow_path = 0` over stateless HTTP `POST /mcp`
  (omitting `path` from `tools/list` and refusing `path` with `-32602`).
- Canonical output (Q-S17-4 (a)): every reply line goes through `out_line`
  (`src/jsonout.c`), which re-parses the JSON text (`host/jsonin.c`), writes
  RFC 8785 (JCS) canonical JSON with sorted object keys (`host/jcs.c`), appends
  `\n`, and calls `fflush`.
- Line reading (`src/mcp.c`): bytes are read up to `\n`. A single trailing `\r`
  before `\n` is stripped only when the line ended in `\n` and did not exceed
  the line cap (the cap check sees the `\r` byte before stripping). An empty
  line or a bare `\r\n` is ignored with no reply. A final line without a
  trailing `\n` is served. A line containing only whitespace is not skipped;
  `json_parse` refuses it with `-32700`.
- Line cap: `MCP_LINE_MAX_BYTES` = `1048576` bytes (`1 MiB`, `src/mcp.h`).
  Lines up to `1048576` bytes are accepted. On byte `1048577`, the server
  drains and discards the rest of the line through `\n`, replies `-32700`
  (`"Parse error"`) with `"id":null`, and continues serving subsequent lines.
- Request arena: `MCP_ARENA_LIMIT_BYTES` = `16777216` bytes (`16 MiB`,
  `src/mcp.h`), one fresh arena per line. If parsing overflows the request
  arena (`OOM`), the server replies `-32603` (`"Internal error"`) with
  `"id":null` and continues serving subsequent lines.
- Reply arena: `MCP_REPLY_LIMIT_BYTES` = `268435456` bytes (`256 MiB`,
  `src/mcp.h`), one fresh arena per reply. The JCS buffer starts at `4096`
  bytes and doubles as needed. If building or canonicalizing a reply fails with
  a non-IO error (arena overflow), the server replies `-32603`
  (`"Internal error"`) with the request `id`. If writing fails with `IO`, the
  server stops and exits `2`.
- Tool call limits: each tool invocation runs in a fresh `1 GiB` arena
  (`ARENA_LIMIT_BYTES`). A `path` file is capped at `1048576` bytes (`1 MiB`,
  `SOURCE_MAX_BYTES`); larger files fail with `IO_SIZE`. Inline `source` is
  bounded by the `1 MiB` NDJSON line cap.
- POSIX dependency: `src/mcp.c` defines `#define _POSIX_C_SOURCE 200809L` for
  POSIX.1-2008 `open_memstream` (capturing tool stdout and stderr in memory).

## Methods, envelopes, notifications, batches and ids

Supported methods:

| Method | Behavior |
|---|---|
| `initialize` | Requires object `params` with string `protocolVersion` (no NUL). Replies with pinned `"2025-11-25"`, `capabilities` and `serverInfo`. |
| `ping` | Ignores `params`. Replies `{}`. |
| `tools/list` | Ignores `params`, no pagination. Replies with the 5 tools in fixed order. |
| `tools/call` | Requires object `params` with string `name` and optional object `arguments`. Runs one of the 5 tools. |

Envelope rules:

- A valid envelope is a JSON object with `"jsonrpc":"2.0"`, a string `method`,
  an `id` that is either absent or valid, and `params` that is absent, an
  object, or an array. Extra top-level members are ignored.
- Invalid envelopes reply `-32600` (`"Invalid Request"`). If the envelope
  carries a valid `id`, that `id` is echoed; otherwise `"id":null`.
- Notifications (valid envelope with no `id`): no reply is written and the
  method is not executed, even when `method` is unknown. An invalid envelope
  with no `id` still receives `-32600` with `"id":null`.
- Batches and non-objects: JSON-RPC batch arrays (`[...]` and `[]`) and bare
  JSON primitives (strings, numbers, booleans, `null`) are refused with
  `-32600` and `"id":null` (Q-S17-1 (a)).
- Request `id` rules (Q-S17-4 (a)): an `id` must be a JSON string (any valid
  UTF-8, including `\u0000`) or an integer with no `.`, `e`, or `E`, not `-0`,
  at most 16 digits, and magnitude at most `9007199254740991` (`2^53 - 1`,
  `MCP_ID_MAX`). `null`, booleans, floats (`1.0`, `1e0`), `-0`, and integers
  outside `[-9007199254740991, 9007199254740991]` fail envelope validation with
  `-32600` and `"id":null`. Valid integer ids are echoed verbatim; valid string
  ids are echoed as JCS strings.

## JSON-RPC error codes

Error replies have top-level keys `error` (`code`, `message`), `id`, and
`jsonrpc` (`"2.0"`).

| Code | Message | When | `id` |
|---|---|---|---|
| `-32700` | `Parse error` | Malformed JSON, duplicate object key, nesting past `JSON_DEPTH_MAX` (64), invalid UTF-8, lone surrogate, or line over `1048576` bytes | `null` |
| `-32600` | `Invalid Request` | Batch array, non-object JSON value, missing or wrong `jsonrpc`, missing or non-string `method`, invalid `params` type (not object or array), or invalid `id` | valid request `id`, else `null` |
| `-32601` | `Method not found` | Unknown `method` on a request with a valid `id` | request `id` |
| `-32602` | `Invalid params` | `initialize` without object `params` and NUL-free string `protocolVersion`; `tools/call` with non-object `params`, unknown or non-string `name`, non-object `arguments` (`null` or array), unknown argument key, non-string or NUL-containing argument value, missing `code` on `explain`, or both or neither of `path`/`source` on `check`/`fmt` | request `id` |
| `-32603` | `Internal error` | Request arena overflow (`OOM`) during parse (`id: null`); reply arena overflow or `open_memstream`/`fclose` failure (`id`: request `id`) | `null` (parse OOM) or request `id` |

## Tools and schemas

`tools/list` returns five tools in fixed order (`check`, `fmt`, `explain`,
`list-base`, `show-law`). Every tool schema sets `"additionalProperties":false`
and is enforced by a strict argument table (Q-S17-2 (a), Q-S17-4 (a)): unknown
keys, wrong types, or strings containing a NUL byte return `-32602` without
running any verb. The `check` and `fmt` schemas set both `minProperties` and
`maxProperties` to 1 to require a single argument. On the wire, all object
keys are JCS-sorted.

1. `check`
   - Description: `Check a .lang program and return the check --json line. Give path or source, not the two.`
   - `inputSchema`: object, `additionalProperties: false`, properties:
     - `path` (string): `Path to a .lang file`
     - `source` (string): `Inline .lang source text`
   - Exactly one of `path` or `source` must be given (both or neither returns
     `-32602`). With `source`, diagnostics report file `"<source>"`. Kit mode
     is controlled only by the server flag `langc --kit mcp`, not by tool
     arguments (Q-S17-2 (a)).
   - Output: `content[0].text` is the `langc check --json` JCS line + `\n` on
     accept (`isError: false`) or lex/parse/check refusal (`isError: true`, no
     second item). On `IO`, `IO_SIZE`, or `OOM`, `content[0].text` is `""`,
     `content[1].text` holds the diagnostic line, and `isError` is `true`.

2. `fmt`
   - Description: `Format a .lang program into canonical text. Give path or source, not the two.`
   - `inputSchema`: identical to `check` (`path` XOR `source`; no `--check`
     argument, D-S17-8).
   - Output: `content[0].text` is the canonical `.lang` text (`isError: false`).
     On lex/parse/validate/IO refusal, `content[0].text` is `""`,
     `content[1].text` holds the diagnostic line, and `isError` is `true`.

3. `explain`
   - Description: `Explain a diagnostic code from src/front/codes.c.`
   - `inputSchema`: object, `additionalProperties: false`, required `["code"]`,
     property:
     - `code` (string): `Diagnostic code name`
   - Output: `content[0].text` is `"CODE: FIX\n"` (`isError: false`). An
     unknown code returns `""` in `content[0].text`, the `USAGE` diagnostic in
     `content[1].text`, and `isError: true` (D-S17-5).

4. `list-base`
   - Description: `List the 31 base type and operation names from PLAN section 4.`
   - `inputSchema`: object, `additionalProperties: false`, empty `properties`
     (`arguments` may be omitted or `{}`; any key returns `-32602`).
   - Output: `content[0].text` holds 31 lines of
     `NAME SORT KIND domain/domain.lang:LINE\n`, extracted at run time from the
     embedded domain (`Q-S17-3 (a)`).

5. `show-law`
   - Description: `Show all 31 PLAN section 6 law rows or one row with its proof declarations.`
   - `inputSchema`: object, `additionalProperties: false`, optional property:
     - `law` (string): `Optional law row id`
   - Output: with no `law`, `content[0].text` holds all 31 rows
     `ID | STATEMENT | KIND | HOW\n` (D-S17-6). With a `law` id, it returns
     that row followed, for the 10 `DISCHARGED` rows, by each proof
     declaration formatted from the embedded domain (`-- NAME (domain/domain.lang:LINE)`
     plus `fmt_decl` text). The curated proof declaration list in
     `src/front/plantab.c` lines 6-15 was reviewed and approved as written by
     the USER on 2026-12-07 (`P2`: `Opening`, `release`; `P3`: `p3Slash`,
     `p3Replay`; `G1`: `Committee`; `G2`: `Committee`; `G3`: `Params`; `G4`:
     `appendNilL`, `appendNilR`, `appendAssoc`; `G5`: `Entry`, `paramsAt`;
     `A1`: `a1Bid`, `a1Price`, `a1Sale`; `A2`: `a2Second`, `a2Floor`, `a2Top`;
     `A4`: `a4`, `outcome`). An unknown or empty `law` returns `""` in
     `content[0].text`, a `USAGE` diagnostic in `content[1].text`, and
     `isError: true` (D-S17-5).

### Tool result shape

Every `tools/call` success or tool-level error returns a JSON-RPC `result`
object with keys `content` and `isError` (no `structuredContent`):

- `content[0]`: `{"text": STDOUT, "type": "text"}` (captured from the verb's
  stdout via `open_memstream`).
- `content[1]`: `{"text": STDERR, "type": "text"}`, present only when the
  verb's captured stderr is non-empty (the diagnostic line
  `langc: CODE: DEF: MSG\n`).
- `isError`: `false` when the verb exit status is `0`, `true` when non-zero
  (refused program, unknown code, unknown law, or unreadable file).

Example `explain` call (wire replies are single-line JCS without extra spaces):

```json
{
  "id": 1,
  "jsonrpc": "2.0",
  "result": {
    "content": [
      {
        "text": "USAGE: Correct the command line. The usage line shows the permitted forms.\n",
        "type": "text"
      }
    ],
    "isError": false
  }
}
```

Example `explain` unknown-code result (`isError: true` with content item 2):

```json
{
  "id": 4,
  "jsonrpc": "2.0",
  "result": {
    "content": [
      {
        "text": "",
        "type": "text"
      },
      {
        "text": "langc: USAGE: -: 'NOPE' is not a code of src/front/codes.c\n",
        "type": "text"
      }
    ],
    "isError": true
  }
}
```

## CLI verbs

S17 adds four CLI verbs to `build/langc` (Q-S17-1 (a), Q-S17-3 (a)):

```sh
build/langc [--kit] explain CODE
build/langc [--kit] list-base
build/langc [--kit] show-law [LAW]
build/langc [--kit] mcp
```

- `--kit` is accepted only as `argv[1]`. It enables kit mode for MCP
  `check` calls. The `fmt` tool and the `explain`, `list-base`, and
  `show-law` verbs produce the same output in both modes.
- `explain CODE`: exact case-sensitive binary search in `src/front/codes.c` (71
  codes). Prints `CODE: FIX\n` and exits `0`. Unknown code prints
  `langc: USAGE: -: 'CODE' is not a code of src/front/codes.c` to stderr and
  exits `2` (D-S17-5). Wrong arity exits `2` (`explain takes one code`) plus
  usage text.
- `list-base`: parses the embedded domain (`front_load_domain`, no typecheck)
  and prints the 31 `NAME SORT KIND domain/domain.lang:LINE` lines (`SORT` is
  `type` or `op`, `KIND` is the AST declaration kind such as `family`,
  `cofamily`, `def`), exit `0`. Extra arguments exit `2` (`list-base takes no
  arguments`). A missing domain declaration exits `2` with `INTERNAL`.
- `show-law [LAW]`: with no `LAW`, prints all 31 `ID | STATEMENT | KIND | HOW`
  rows matching `docs/PLAN.md` section 6, exit `0`. With `LAW` (exact
  `strcmp`), prints that row plus, for the 10 `DISCHARGED` rows, each proof
  declaration from the embedded domain (`-- NAME (domain/domain.lang:LINE)` and
  `fmt_decl` output), exit `0`. Unknown `LAW` prints
  `langc: USAGE: -: 'LAW' is not a law row of docs/PLAN.md section 6` to stderr
  and exits `2` (D-S17-5). Too many arguments exit `2` (`show-law takes at most
  one law id`).
- `mcp`: takes no arguments (extra arguments exit `2` with `mcp takes no
  arguments`). Reads NDJSON requests from stdin and writes JCS NDJSON replies
  to stdout.

## SIGPIPE and exit status

At the start of `langc mcp`, `run_mcp` sets `SIGPIPE` to `SIG_IGN` (Q-S17-1
(a)). Process exit behavior:

| Exit | stdout | stderr | When |
|---|---|---|---|
| `0` | JCS NDJSON reply lines | empty | stdin reached EOF cleanly (including after JSON-RPC error or `isError` replies) |
| `2` | empty or partial | `langc: IO: mcp: cannot ignore SIGPIPE` | `signal(SIGPIPE, SIG_IGN)` failed |
| `2` | partial | `langc: IO: mcp: cannot write the JSON line` | `out_line` write or `fflush` failed (including read-only stdout or closed pipe) |
| `2` | partial | `langc: IO: mcp: cannot read stdin` | `ferror(stdin)` after loop |
| `2` | empty | `langc: OOM: mcp: out of memory` | line-buffer allocation failed |
| `2` | empty | `langc: USAGE: -: mcp takes no arguments` + usage | CLI usage error |

Tool-level diagnostics (`check`, `fmt`, `explain`, `list-base`, `show-law`)
are captured into `content[1]` via `open_memstream` and never written to the
`langc mcp` process stderr. Standalone `explain`, `list-base`, and
`show-law` also ignore `SIGPIPE`. They report `IO` and exit `2` on write
failure, including when the stdout pipe is closed.

## Open item: MCP specification 2026-07-28

Checked against `modelcontextprotocol.io` on 2026-12-07:
`specification/latest/changelog` serves the same changelog text as
`specification/2026-07-28/changelog` (changes since `2025-11-25`). Changes in
`2026-07-28` that affect `langc mcp`:

- SEP-2575 removes `initialize`, `notifications/initialized`, and `ping`, adds
  mandatory `server/discover`, carries `io.modelcontextprotocol/protocolVersion`
  in `_meta` on each request, and uses `-32022` (`UnsupportedProtocolVersion`)
  on version mismatch.
- SEP-2322 adds a required `resultType` field on results (clients read a
  missing field from an earlier-protocol server as `"complete"`).
- SEP-2549 requires `ttlMs` and `cacheScope` on `tools/list` results.

Per rulings `Q-S17-1 (a)` and `Q-S18-3 (a)`, both S17 (`langc mcp`) and S18
(`langc serve` `POST /mcp`, `docs/SERVE.md`) keep the protocol pin at
`"2025-11-25"`. Moving to `2026-07-28` (or dual-version support) stays tracked
as an open item for a later slice (S19 or post-M0).

## Tests and gate (S17)

- `test/mcptool.c` (`build/mcptool`, compiled with `tcc`):
  - Row mode (`build/mcptool test/mcp/*.in`): runs `build/langc mcp` (or
    `build/langc --kit mcp` for `kit-*.in`) on each `.in` file, requiring exit
    `0`, empty stderr, and stdout byte-equal to the sibling `.out` file.
  - Write-error mode (`build/mcptool --write-errors build/langc`): runs 3
    single-`ping` cases with stdout `/dev/null` `O_WRONLY` (exit `0`),
    `/dev/null` `O_RDONLY` (exit `2`), and a closed pipe with parent
    `SIGPIPE=SIG_DFL` (exit `2`).
- `test/mcp/` (9 pairs, 18 files): `check`, `crlf`, `errors`, `explain`, `fmt`,
  `kit-check`, `lifecycle`, `list-base`, `show-law`.
- `test/fronttool.c` (`check_s17_plantab`): checks all 31 law rows (unique ids,
  ASCII, 10/13/2/6 kind counts, proofs on `DISCHARGED` only, unknown -> `NULL`)
  and all 31 base rows (21 types + 10 ops, unique names, ASCII).
- `test/gate.sh` S17 block (9 kept lines, solo CPU `2.037 s`, `< 5 s` target):
  1. `mcp rows: 9 checked`
  2. `mcp negatives: 4 checked` (modified `.out`, missing `.out`, no rows,
     non-empty stderr)
  3. `mcp tools: 5 checked` (exact 5 names in order from `tools/list`)
  4. `mcp long line: 2 checked` (`1048576`-byte line served, `1048577`-byte
     line `-32700` + `ping` served)
  5. `mcp arena line: 1 checked` (`300000` `[]` items = `900001` bytes ->
     `-32603` + `ping` served)
  6. `mcp write errors: 3 checked` (`build/mcptool --write-errors build/langc`)
  7. `explain codes: 71 checked` (all 71 `src/front/codes.c` codes + unknown
     `NO_SUCH_CODE` exit `2`)
  8. `law rows: 31 checked` (all 31 `show-law` lines match `docs/PLAN.md`
     section 6 + all 10 `DISCHARGED` proof declarations verified in
     `domain/domain.lang` + unknown `ZZ` exit `2`)
  9. `base names: 31 checked` (all 31 `list-base` rows match `docs/PLAN.md`
     4.1 + 4.2 and `domain/domain.lang` declaration lines)
  Plus 5 CLI usage refusals (`mcp extra`, `explain`, `explain A B`,
  `list-base X`, `show-law A B`).

## Mutants (S17)

Twenty-five single-site mutants (`M01` to `M25`) plus controls (`m00` PASS,
`m99` KILLED) ran in a copy tree against `build/fronttool` and the solo S17
gate block (u5, `25/25` KILLED, `0` LIVE, `78.0 s` children CPU, `401` ps
samples, `0` guard events):

| Mutant | Change | Result |
|---|---|---|
| M01 | `mcp.c` line cap `MCP_LINE_MAX_BYTES - 1` (rejects `1048576`) | KILLED (`mcp long line`) |
| M02 | `mcp.h` line cap `(1 << 20) + 1` (accepts `1048577`) | KILLED (`mcp long line`) |
| M03 | `mcp.c` CR strip disabled (`n -= 0`) | KILLED (`crlf.in`) |
| M04 | `mcp.c` batch array served instead of `-32600` | KILLED (`errors.in`) |
| M05 | `mcp.c` notification answered instead of silent | KILLED (`lifecycle.in`) |
| M06 | `mcp.c` float `id` accepted by `id_ok` | KILLED (`errors.in`) |
| M07 | `mcp.c` `null` `id` accepted by `id_ok` | KILLED (`errors.in`) |
| M08 | `mcp.c` `-0` `id` accepted by `id_int_ok` | KILLED (`errors.in`) |
| M09 | `mcp.c` `MCP_ID_MAX` raised from `2^53 - 1` to `2^53` | KILLED (`errors.in`) |
| M10 | `mcp.c` `RPC_PARSE_ERROR` `-32700` -> `-32600` | KILLED (`errors.in`) |
| M11 | `mcp.c` `RPC_BAD_REQUEST` `-32600` -> `-32700` | KILLED (`errors.in`) |
| M12 | `mcp.c` `RPC_NO_METHOD` `-32601` -> `-32602` | KILLED (`errors.in`) |
| M13 | `mcp.c` `RPC_BAD_PARAMS` `-32602` -> `-32601` | KILLED (`errors.in`) |
| M14 | `mcp.c` `RPC_INTERNAL` `-32603` -> `-32700` | KILLED (`mcp arena line`) |
| M15 | `mcp.c` `path` + `source` both accepted in `read_args` | KILLED (`errors.in`) |
| M16 | `mcp.c` unknown argument key ignored instead of refused | KILLED (`errors.in`) |
| M17 | `mcp.c` `isError` boolean inverted | KILLED (`check.in`) |
| M18 | `mcp.c` `put_err_item` drops stderr content item 2 | KILLED (`check.in`) |
| M19 | `main.c` `ignore_sigpipe` skipped in `run_mcp` | KILLED (`mcp write errors`) |
| M20 | `mcp.c` `protocolVersion` pin changed to `2025-03-26` | KILLED (`lifecycle.in`) |
| M21 | `mcp.c` `tools/list` order swapped (`show-law` before `list-base`) | KILLED (`lifecycle.in`, `mcp tools`) |
| M22 | `plantab.c` P1 law kind changed `ASSUMED` -> `EXTERNAL` | KILLED (`fronttool`, `show-law.in`, `law rows`) |
| M23 | `plantab.c` `PROOFS_G1` name `Committee` -> `BogusProof` | KILLED (`law rows`) |
| M24 | `plantab.c` `replay` row removed from `BASES` | KILLED (`fronttool`, `list-base.in`, `base names`) |
| M25 | `mcp.c` request arena limit raised 8x | KILLED (`mcp arena line`) |
