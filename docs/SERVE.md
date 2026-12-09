# HTTP server and x402

This file pins the HTTP/1.1 subset, the routes, the x402 v2 payment flow
and the count log of `langc serve` (S18). The server is in `src/serve.c`,
the x402 wire layer is in `src/x402.c` and the Base64 code is in
`src/b64.c`, ported from `rampart-lang` `a14f8ef` with gavel-specific
`/mcp` header checks (`D-S18-9`), `USAGE`/`IO` startup diagnostics
(`D-S18-7`) and config rules (`Q-S18-7 (a)`). `src/serve.c` calls no
function of `src/main.c`: `src/main.c` passes the tool callback of
`langc mcp` and sets `CHECK_GUEST` mode (`D-S18-2`). The rulings are
`Q-S18-1` to `Q-S18-12` (`docs/PLAN.md`).

## Usage

```sh
build/langc serve --pay-to ADDR --facilitator URL --network NAME [OPTIONS]
```

`langc --kit serve` is a usage error (exit 2): kit mode is the trusted
test scope, and `serve` always runs tools in guest mode (`CHECK_GUEST`,
`D-S18-2`). Each option is a flag and its value.

| Flag | Environment | Default | Value |
|---|---|---|---|
| `--pay-to` | `GAVEL_PAY_TO` | none | the address that gets the payment: `0x` and 40 hex digits |
| `--facilitator` | `GAVEL_FACILITATOR_URL` | none | the base URL of the facilitator: `http://127.0.0.1[:port][/path]` or `http://localhost[:port][/path]` |
| `--network` | `GAVEL_NETWORK` | none | `base`, `eip155:8453`, `base-sepolia` or `eip155:84532` |
| `--bind` | none | `127.0.0.1` | an IPv4 address |
| `--port` | none | `8080` | `0` to `65535`; with `0` the system selects the port |
| `--public-url` | none | `http://<bind>:<port>` | the base of `resource.url` in a 402 reply |
| `--count-log` | none | off | the path of the count log |
| `--max-requests` | none | `0` | exit 0 after this many replies; `0` is no limit; at most `999999999` |

- A flag has priority over its environment variable. There is no default
  for `--pay-to`, `--facilitator` or `--network`: when any of the three
  is missing or empty, `serve` exits 2 (`Q-S18-7 (a)`).
- The facilitator URL must use `http://` with host `127.0.0.1` or
  `localhost` only (`D-S18-3`). Other hosts, `https://`, user info, a
  query, a fragment, an IPv6 literal, a port outside 1 to 65535 or bytes
  outside letters, digits and `-._~/` are refused at start (exit 2).
- `--public-url` starts with `http://` or `https://`, has a host, has at
  most 512 bytes (`SERVE_URL_MAX`) and has only letters, digits and
  `-._~/:`. An explicit port is decimal and ranges from 1 to 65535. The
  server removes each trailing `/`.

When the socket listens, the server writes one flushed line on stdout:

```text
listening http://<bind>:<port>
```

The port in that line is the bound port in use, including for `--port 0`.

| Event | Exit code |
|---|---|
| `SIGTERM` or `SIGINT` | 0 |
| The end of `--max-requests` | 0 |
| `--kit serve` | 2 |
| An unknown flag, a flag given 2 times, a flag with no value or a bad value | 2 |
| Missing `--pay-to`, `--facilitator` or `--network` | 2 |
| The server cannot listen on the address or write the listen line | 2 |
| The count log cannot be opened or closed | 2 |

Startup and runtime I/O errors print one standard diagnostic line on
stderr using existing codes (`D-S18-7`): `langc: USAGE: serve: ...` or
`langc: IO: serve: ...`. The server installs `SIGTERM` and `SIGINT`
handlers before writing the `listening` line and finishes the current
request before stopping. `SIGPIPE` is ignored so a peer that closes its
socket does not stop the server.

## Routes

| Method and route | Payment | Function |
|---|---|---|
| `GET /health` | free | `{"status":"ok","version":"S18"}` |
| `POST /mcp` | free, except `tools/call` costs the tool price | one JSON-RPC message of `langc mcp` (`docs/MCP.md`) |
| `POST /v1/tools/check` | $0.01 (`10000`) | body is the `arguments` object of `check` |
| `POST /v1/tools/fmt` | $0.01 (`10000`) | body is the `arguments` object of `fmt` |
| `POST /v1/tools/explain` | $0.01 (`10000`) | body is the `arguments` object of `explain` |
| `POST /v1/tools/list-base` | $0.01 (`10000`) | body is the `arguments` object of `list-base` |
| `POST /v1/tools/show-law` | $0.01 (`10000`) | body is the `arguments` object of `show-law` |

Each price is fixed in `src/x402.c` as $0.01 (`10000` atomic units of
USDC, 6 decimals).

- `POST /mcp` is stateless and handles one JSON-RPC 2.0 message per
  request, pinned to MCP protocol version `2025-11-25` (`Q-S18-3 (a)`).
  There is no SSE stream and no session id. `initialize`, `ping`,
  `tools/list`, notifications and JSON-RPC error replies are free. A
  message with a reply returns 200 with the NDJSON line of `langc mcp`
  as the body. A notification returns 202 with an empty body (including
  a `tools/call` with no `id`: the tool does not run). A valid
  `tools/call` with an `id` goes to the payment flow.
- On `POST /mcp`, payment uses the HTTP 402 header flow (`PAYMENT-REQUIRED`
  on 402, `PAYMENT-SIGNATURE` on the request, `PAYMENT-RESPONSE` on 200),
  not the x402 MCP `_meta` transport (`Q-S18-8 (a)`, 2026-12-08). The
  x402 MCP `_meta` transport (`_meta["x402/payment"]`,
  `_meta["x402/payment-response"]` and tool result `isError: true` with
  `structuredContent`) is not served.
- A direct tool route wraps the request body in a `tools/call` message.
  The body must be one JSON object, else the reply is 400. Invalid
  arguments return 400 with `{"error":"Invalid params"}` and run no
  payment step. A paid call returns 200 with the tool result object of
  `docs/MCP.md`: `{"content":[...],"isError":false}` (or `true` when
  the tool exited 1 with diagnostics).
- Over HTTP, `McpConfig.allow_path` is 0 (`Q-S18-4 (a)`). `check` and
  `fmt` accept `source` only and `tools/list` omits `path` from their
  input schemas. Passing `path` returns `Invalid params` (-32602 in a
  200 JSON-RPC reply on `/mcp`, 400 on a tool route) before any payment
  step. Stdio `langc mcp` sets `allow_path` to 1 and stays byte-equal.
- `src/serve.c` does not duplicate argument checks from `src/mcp.c`.
  Pass 1 runs `mcp_handle` with a no-op callback that records the tool
  only for a valid `tools/call` with an `id`. Pass 2 runs the real
  `mcp_tool` callback only after `/verify` succeeds.

## HTTP subset and `/mcp` header checks

The server handles one connection at a time: it reads one request,
writes one reply and closes the connection. Every reply carries
`Content-Length` and `Connection: close`. Replies with a body carry
`Content-Type: application/json`. Error replies (other than 402) have
body `{"error":"TEXT"}`.

The I/O time limit is 10000 ms (`SERVE_IO_TIMEOUT_MS`) to read one
request (head and body) and 10000 ms to write one reply. A connection
that sends no complete request in time, or closes before sending a byte,
gets no reply and no count-log row.

The request line is `METHOD SP TARGET SP HTTP/1.0` or `HTTP/1.1`. Checks
run in this order:

| Status | Cause |
|---|---|
| 414 | Request line longer than 2048 bytes (`SERVE_LINE_MAX`). |
| 431 | Request head larger than 16384 bytes (`SERVE_HEAD_MAX`), or more than 64 header lines (`SERVE_HEADER_COUNT_MAX`). |
| 400 | Bad request line or header line (details below). |
| 505 | HTTP version is not `HTTP/1.0` or `HTTP/1.1`. A version with a space or control byte gives 400. |
| 501 | Request has a `Transfer-Encoding` header. |
| 404 | Target does not match a route exactly (a trailing `/` gives 404). |
| 403 | On `/mcp`, `Origin` is present and not permitted, or more than one `Origin` header is sent (`D-S18-9`). |
| 405 | Wrong HTTP method for the route. Reply includes `Allow: GET` or `Allow: POST`. |
| 400 | On `/mcp`, `MCP-Protocol-Version` is present and not `2025-11-25`, or sent more than once (`D-S18-9`). |
| 411 | `POST` request has no `Content-Length`. |
| 415 | `POST` `Content-Type` is not `application/json` (parameters after `;` are allowed). |
| 413 | Body larger than 1048576 bytes (`SERVE_MCP_BODY_MAX`) on `/mcp`, or 1048320 bytes (`SERVE_TOOL_BODY_MAX`) on a tool route. |
| 400 | Connection ends before `Content-Length` bytes arrive, or body is empty, whitespace-only or contains a NUL byte. |
| 400 | On a tool route, body is not one JSON object or fails argument validation. |
| 402 | Paid call has no `PAYMENT-SIGNATURE`, fails local pre-check, or is refused by `/verify` or `/settle`. |
| 502 | Facilitator transport, timeout, HTTP status or JSON contract error (`{"error":"facilitator error"}`). |
| 500 | Internal error, JSON-RPC `-32603` on a tool route, or tool exit 2. |

Request line and header rules:

- A request line is bad when the method is not 1 to 15 uppercase ASCII
  letters, or when the target does not start with `/`, has a control
  byte, has `?` or has `..`.
- A header line is bad when it has no `:`, its name is not an HTTP token
  (line folding is refused), its value has a control byte other than tab,
  `Content-Length` is not decimal digits, or a second `Content-Length`
  or second `PAYMENT-SIGNATURE` appears.
- `/mcp` `Origin` check (`D-S18-9`): zero `Origin` headers pass
  (non-browser clients send none); two or more return 403. One `Origin`
  passes only if it is an `http` or `https` loopback origin
  (`127.0.0.1`, `localhost` or `[::1]`, with an optional 1 to 5 digit
  port) or matches the scheme, host and explicit port of `--public-url`
  (ASCII case-insensitive, no default port added).
- `/mcp` `MCP-Protocol-Version` check (`D-S18-9`): zero headers pass
  (`initialize` sends none); two or more headers or any value other than
  `2025-11-25` return 400. `Accept` is not checked (MCP `2025-11-25`
  Streamable HTTP puts no server MUST on `Accept`).
- The tool route body cap (1048320 bytes) is 256 bytes below `/mcp`
  (1048576 bytes, `MCP_LINE_MAX_BYTES`) so the wrapped `tools/call` line
  fits within the MCP line limit.
- When replying before reading the full body, the server shuts down its
  write half and drains up to 4 MiB for at most 2 s (`DRAIN_MAX_BYTES`,
  `DRAIN_TIMEOUT_MS`) so the client reads the reply instead of a reset.
- Pretty-printed JSON bodies are normalized in place to one line before
  `mcp_handle`: CR and LF outside strings become spaces; CR and LF
  inside JSON strings become `0x01`, which the JSON parser rejects
  (-32700 on `/mcp`, 400 on a tool route).

## x402 payment flow

The server implements x402 v2 (`x402Version` 2) with scheme `exact`
(`Q-S18-5 (a)`). Clients send payment in the `PAYMENT-SIGNATURE` header
as strict RFC 4648 Base64 (`=` padded, `src/b64.h`) of a `PaymentPayload`
JSON object.

Order for one paid call (`Q-S18-6 (a)`):

1. Pre-flight (pass 1). Arguments must be valid for a `tools/call` with
   an `id`; bad arguments return 400 (tool route) or JSON-RPC `-32602`
   (`/mcp`) with no payment step.
2. No `PAYMENT-SIGNATURE` header: 402 (`challenge`).
3. Local pre-check (`D-S18-5`, `x402_payment_decode`): the header must
   be at most 16384 bytes (`X402_HEADER_MAX`), strict Base64, strict
   JSON with no NUL bytes, `x402Version` integer `2`, object `payload`,
   and object `accepted` agreeing with the server offer on `scheme`,
   `network`, `amount`, `asset` and `payTo`. Failure returns 402 with
   error `invalid PAYMENT-SIGNATURE header`, count-log state `challenge`
   and zero facilitator calls. (A header that pushes the request head
   over 16384 bytes returns 431 earlier.)
4. `POST <facilitator>/verify`. Refusal returns 402 (`verify_fail`) with
   the sanitized reason. Transport or contract failure returns 502
   (`upstream_err`).
5. Run the tool (pass 2). If the tool exits 2, fails to run or yields an
   internal error, the server returns 500 and does NOT call `/settle`.
6. `POST <facilitator>/settle`. Refusal returns 402 (`settle_fail`) with
   the sanitized reason and no tool result. Transport or contract failure
   returns 502 (`upstream_err`) and no tool result.
7. Return 200 (`settled`) with the tool result body and the
   `PAYMENT-RESPONSE` header (Base64 of the settle reply bytes).

A 402 reply includes `Cache-Control: no-store`, the `PAYMENT-REQUIRED`
header (Base64 of the exact response body bytes) and this JSON body
shape (pretty-printed here for readability; on the wire it is compact
JSON):

```json
{
  "x402Version": 2,
  "error": "payment required",
  "resource": {
    "url": "http://127.0.0.1:8080/v1/tools/check",
    "description": "gavel-lang check tool",
    "mimeType": "application/json"
  },
  "accepts": [
    {
      "scheme": "exact",
      "network": "eip155:84532",
      "amount": "10000",
      "asset": "0x036CbD53842c5426634e7929541eC2318f3dCF7e",
      "payTo": "0x...",
      "maxTimeoutSeconds": 60,
      "extra": {
        "name": "USDC",
        "version": "2"
      }
    }
  ]
}
```

`resource.url` is `--public-url` concatenated with the route (for
example `http://127.0.0.1:8080/mcp` or
`http://127.0.0.1:8080/v1/tools/check`).

| `--network` | CAIP-2 | USDC asset | `extra.name` | `extra.version` |
|---|---|---|---|---|
| `base` | `eip155:8453` | `0x833589fCD6eDb6E08f4c7C32D4f71b54bdA02913` | `USD Coin` | `2` |
| `base-sepolia` | `eip155:84532` | `0x036CbD53842c5426634e7929541eC2318f3dCF7e` | `USDC` | `2` |

Note on Base mainnet: the `base` (`eip155:8453`) contract address and
`extra.name` (`USD Coin`) are carried from `rampart-lang` `a14f8ef` and
have not been verified by an automated gavel test (S18 runs offline on
loopback; S18b targets `base-sepolia`).

Flow rules:

- The server always sends its own `paymentRequirements` object to the
  facilitator, never the client's `accepted` object.
- The server holds no local nonce store; replay rejection is the
  facilitator's responsibility (`D-S18-6`).
- Exit 0 and exit 1 (`isError: true`, e.g. a rejected program with
  diagnostics) are both settled paid answers. Exit 2 and internal errors
  are not settled.
- If `/settle` returns 502 after the tool ran, the client gets no result
  and cannot tell whether settlement landed upstream.
- `PAYMENT-RESPONSE` carries the complete Base64 settlement body (up to
  87384 bytes under the 65536-byte facilitator reply limit).

## Facilitator client

The client in `src/x402.c` uses plain HTTP/1.1 over POSIX TCP sockets
with zero external libraries (`Q-S18-1 (a)`). For an HTTPS facilitator,
run a local TLS proxy on `127.0.0.1` or `localhost` and pass its
`http://` base URL to `--facilitator` (`D-S18-3`). Plain HTTP to a
remote host is refused at startup so a network attacker cannot forge
`isValid: true`.

Each call opens one connection (`POST <base>/verify` or
`POST <base>/settle`, `Connection: close`) with body:

```text
{"x402Version":2,"paymentPayload":PAYLOAD,"paymentRequirements":REQUIREMENTS}
```

- One deadline of 30000 ms (`X402_CALL_TIMEOUT_MS`) covers connect,
  write and read together (`D-S18-6`).
- Replies must be HTTP 200 with a JSON object body, total size (head +
  body) at most 65536 bytes (`X402_REPLY_MAX`). Any `Transfer-Encoding`
  header fails immediately with 502.
- `/verify`: `isValid: true` passes; `isValid: false` refuses with
  `invalidReason`.
- `/settle`: `success: true` with a string `transaction` passes;
  `success: false` refuses with `errorReason`.
- An absent or empty refusal reason becomes `payment refused`. Refusal
  reasons are truncated to 63 bytes (`X402_REASON_MAX - 1`) and any byte
  outside `[A-Za-z0-9_.: -]` becomes `_`.
- All other failures return 502 with `{"error":"facilitator error"}`
  (`X402_UPSTREAM` causes: `memory`, `resolve`, `connect`, `timeout`,
  `io`, `too_large`, `http`, `http_status`, `bad_json`, `contract`).

## Count log

With `--count-log PATH`, `serve` appends and flushes one TSV line per
reply (`Q-S18-8 (a)`). Without the flag, no log is written. No data is
sent to any third party. Each line has 7 tab-separated fields:

```text
<seq>	<method>	<route>	<tool>	<http_status>	<x402_state>	<amount>
```

| Field | Value |
|---|---|
| `seq` | monotonic reply counter for this server process, starting at 1 |
| `method` | `GET`, `POST`, or `-` for another method or a bad head |
| `route` | one of the routes in the table, or `-` |
| `tool` | a tool name, or `-` |
| `http_status` | numeric HTTP reply status |
| `x402_state` | one of the 6 states below |
| `amount` | `10000` for `settled`, else `0` |

| State | Meaning |
|---|---|
| `free` | any reply without a payment step (free routes, pre-flight/head errors, exit-2 internal error) |
| `challenge` | 402 for missing or locally invalid `PAYMENT-SIGNATURE` |
| `verify_fail` | 402 for a `/verify` refusal |
| `settle_fail` | 402 for a `/settle` refusal |
| `settled` | 200 with `PAYMENT-RESPONSE` |
| `upstream_err` | 502 for a facilitator transport, timeout or contract failure |

Every string field is a fixed constant in `src/serve.c`, never caller
input. The log records no address, payer, header value, body byte or
timestamp. Connections that receive no reply write no line.

## Limits and security

- Default bind is `127.0.0.1` with no TLS. Place a TLS reverse proxy in
  front for public exposure and pass its external base URL to
  `--public-url`.
- Single-threaded, one connection at a time; a slow client can hold the
  server up to the I/O limits. A front reverse proxy should enforce
  client concurrency and rate limits.
- Zero external libraries in `src/serve.c`, `src/x402.c` and
  `src/b64.c` (libc + POSIX only, compiled by TinyCC).
- JSON parsing in `serve.c` and `x402.c` uses an 8 MiB arena limit; MCP
  handling applies the memory and reply limits of `docs/MCP.md`.
- `allow_path` is 0 over HTTP so callers cannot name server files.

## Open points

- `serverInfo.version` stays `"S17"` in `src/mcp.c` so stdio `langc mcp`
  and `test/mcp/lifecycle.out` stay byte-equal (`Q-S18-4 (a)`).
  `GET /health` reports `"version":"S18"`.
- `POST /mcp` accepts an absent `MCP-Protocol-Version` header without
  assuming protocol version `2025-03-26` (MCP `2025-11-25` Streamable
  HTTP uses SHOULD for that fallback).
- Sending a JSON-RPC response object to `POST /mcp` returns HTTP 200
  with JSON-RPC `-32600` (`Invalid Request`), matching `rampart-lang`
  `a14f8ef`, whereas MCP `2025-11-25` Streamable HTTP specifies HTTP 202
  or an HTTP error status.

## Tests and mutation check

`build/servetool` (`test/servetool.c`) and the loopback facilitator stub
`build/x402stub` (`test/x402stub.c`) exercise `langc serve` using `pipe`,
`fork`, `execv` and `poll` on `127.0.0.1` port 0 with no shell and no
external network calls (`Q-S18-9 (a)`).

| Command | Kept line / checks |
|---|---|
| `build/servetool --unit` | `serve unit: 7 passed` (Base64, JSON normalizer, HTTP parser, config checks, count log, x402 wire, `allow_path` 0) |
| `build/servetool --startup` | `serve startup: 7 of 7` (missing pay-to/facilitator/network, invalid flags and `--kit`, env fallback + `--max-requests`, CAIP-2 + `SIGTERM`, count-log open fail) |
| `build/servetool --routes` | `serve routes: 11 of 11` (health, unpaid 402, bad args/path 400, paid 5 tools, exit-1 settled, exit-2 not settled, `/mcp` path/402/paid/exit-1/exit-2) |
| `build/servetool --http` | `serve http: 6 passed` (health + discovery, notifications 202, `MCP-Protocol-Version`, `Origin`, 405 + `Allow`, pretty JSON and exact body max bounds) |
| `build/servetool --x402` | `serve x402: 7 passed` (`D-S18-5` pre-checks with 0 stub calls, verify refusals, settle refusal, replay refusal, 60 KB settle header, sanitized <= 63 byte reason) |
| `build/servetool --count-log` | `serve count log: 1 of 1` (all 6 states, 7-column TSV, monotonic seq, no PII) |
| `build/servetool --negatives` | `serve negatives: 8 of 8` (unreachable, HTTP 500, chunked TE, bad JSON, contract error, empty EOF, settle 500/missing tx, in-process exit 2 not settled) |
| `build/servetool --stub` | `serve stub: 5 passed` (standalone check of `build/x402stub`; not in `test/gate.sh`) |

The 7 gate rows run in the S18 block of `test/gate.sh` offline. The
Base Sepolia row has a separate fail-closed target `make check-testnet`
(`Q-S18-10 (a)`) and 8 more offline gate rows (S18b, section
`The public test-network row`).

Mutation check (S18 u5, 12 design mutants across 14 variant rows, each
built fresh and verified against all 7 gate modes with clean pre/post
controls and exact-hash reverts):

- 12 of 12 design mutants were KILLED by at least one `serve ` kept
  line: (1) no `/verify`, (2) no `/settle`, (3) settle before tool,
  (4a) settle on exit 2 (`src/serve.c:599`), (5) `path` accepted over
  HTTP, (6) wrong offer amount, (7) `PAYMENT-REQUIRED` mismatch,
  (8) wrong count-log state, (9a/9b) body limit off by -1 / +1,
  (10) free `tools/call` on `/mcp`, (11) start without pay-to,
  (12) facilitator transport error answered with 200.
- Every one of the 7 `serve ` kept lines killed at least 1 mutant;
  single-line kills were mutant 8 (`serve count log`), mutant 9a
  (`serve http`) and mutant 11 (`serve startup`).
- Extra variant 4b (calling `/settle` in the JSON-RPC error path at
  `src/serve.c:594` after the tool ran) SURVIVED: `src/mcp.c:218` uses
  the tool exit status only for `isError`, so reaching that branch after
  a tool run requires a memstream `fclose` failure at `src/mcp.c:353`,
  which no loopback test row can force (determined by reading source,
  not measured by fault injection).

Mutation check (S18b u5, 25 hand mutants across the 9 targets M1 to M9
in `test/servetool.c`):

- 20 of 25 mutants were KILLED. Each target has 1 or more kills. Each
  of the 8 `serve testnet` kept lines and the gate check for a hex
  prefix killed 1 or more mutants.
- 5 mutants SURVIVED. M1b, M4f and M6a are equivalent mutants (the
  other conditions at each site give the same result for all inputs).
  M4a and M9b are at the limit of the test oracle (M4a: `tn_buf_clean`
  runs only on clean buffers in the self-test; M9b: a negative kind
  that prints its expected line and exits with the code 1 without a
  call of the input checks).

## The public test-network row

`make check-testnet` runs
`build/servetool --testnet --count-log build/testnet-count.tsv` (S18b,
`Q-S18b-1..8 (a)`, `D-S18b-1..6`, ported from the `rampart-lang` S19
row). It is the only test command that can send requests to a public
facilitator and a public test network (`base-sepolia`,
`eip155:84532`). It is not a part of `make check`. It needs the
network, a local TLS proxy and 3 inputs from the environment. The
repository has no default for these inputs.

| Variable | Rule |
|---|---|
| `GAVEL_PAY_TO` | Necessary. The address that receives the payment. `langc serve` gets it as `--pay-to` |
| `GAVEL_FACILITATOR_URL` | Necessary. An `http://` base URL with the host `127.0.0.1`: the address of the local TLS proxy. `langc serve` gets it as `--facilitator` |
| `GAVEL_X402_PAYMENT` | Necessary. One pre-signed `PAYMENT-SIGNATURE` value (`Q-S18b-2 (a)`, see `The payment value`) |

Before the first request, the tool does 20 checks of the 3 inputs (P1
to P20, in a fixed sequence: P1 to P5 for the address and the URL, P6
to P20 for the payment value). If one check fails, the tool starts no
server, sends 0 requests, writes no count log, prints
`FAIL: serve testnet: TEXT` and `serve testnet: 0 of 4`, and exits with
the code 1. The checks refuse a payment that has a scheme other than
`exact`, a network other than `eip155:84532`, a different asset, an
amount that is not `10000`, a different receiver, a payer that is the
receiver, a start of validity in the future, or less than 60 s of
validity. P10 (the asset) and P12 (the `payTo` of the offer) compare
the text with the exact letter case, as `langc serve` does (`D-S18-5`).
Thus `GAVEL_PAY_TO` and the payment value must have the same EIP-55
letter case. No check prints a value.

### The 4 checks

The tool starts `build/langc serve` with `--network base-sepolia`,
`--port 0` and `--max-requests 4`. Then it sends 4 requests to
`POST /v1/tools/list-base` with the body `{}`.

| Check | Request | Pass condition | Spend |
|---|---|---|---|
| 1 `unpaid 402` | No `PAYMENT-SIGNATURE` header | HTTP 402 with one `accepts` item: `exact`, `eip155:84532`, the amount `10000`, the test USDC asset and the `payTo` of `GAVEL_PAY_TO` | 0 |
| 2 `verify refusal` | A payment with a correct format and a signature of a different signer | HTTP 402 with a refusal text that only the `/verify` call of the facilitator can give. This shows that the proxy, TLS and the `/verify` wire text are correct | 0 |
| 3 `paid call` | The payment of `GAVEL_X402_PAYMENT` | HTTP 200 with the `list-base` output and a `PAYMENT-RESPONSE` receipt: `success` true, the network `eip155:84532` and a transaction of 32 bytes | `10000` |
| 4 `replay refusal` | The same payment again | HTTP 402 and no tool output | 0 |

The spend cap for one run is `10000` atomic units of the test USDC
(0.01 USDC). The tool applies the cap 3 times: in the input checks (P11
and P16), in check 1 (the amount of the 402 offer) and in the count log
(the sum of the amounts must be `10000`). The first check that fails
stops the sequence, and each later check prints `not run`. The tool
sends check 3 only after checks 1 and 2 pass, thus an incorrect proxy,
an incorrect key or an absent network has a cost of 0. The tool sends
each check one time only.

The count log must have exactly 4 rows, one for each request, with the
states `challenge`, `verify_fail`, `settled`, and `verify_fail` or
`settle_fail`. The amounts must be 0, 0, `10000` and 0.

### The local TLS proxy

`src/x402.c` uses plain `http://` only (`Q-S18-1 (a)`, `D-S18-3`), thus
a proxy on the loopback address must make the HTTPS call to the
facilitator. The proxy is not a part of the repository
(`Q-S18b-7 (a)`). It must obey these rules:

1. It listens on `127.0.0.1` only and uses plain HTTP/1.1.
2. It sends only the `POST` requests for the `/verify` path and the
   `/settle` path of the base URL to the facilitator, with the same
   path.
3. It uses TLS and checks the certificate and the host name of the
   facilitator against the system trust store.
4. The upstream request has the `Host` of the facilitator and a fixed
   set of headers. The proxy sends no header of the client upstream.
5. It buffers the full reply and sends it with a `Content-Length`
   header and no `Transfer-Encoding` header. The reply body is at most
   60000 bytes.
6. It follows no redirect. A redirect reply becomes HTTP 502.
7. Its upstream deadline is less than the 30 s deadline of `src/x402.c`.
8. It starts only with an explicit choice: no authentication header, or
   one authentication header from the environment
   (`GAVEL_PROXY_AUTH_HEADER`).
9. Its log has no address, no header value, no signature and no
   transaction hash.

### The payment value

`GAVEL_X402_PAYMENT` is the Base64 text (RFC 4648, at most 16384 bytes)
of one x402 v2 payment object: `x402Version` 2, `accepted` (scheme
`exact`, network `eip155:84532`, the `base-sepolia` USDC asset, amount
`10000`, `payTo` equal to `GAVEL_PAY_TO`) and `payload` with an EIP-3009
`authorization` (`from`, `to`, `value` `10000`, `validAfter`,
`validBefore`, a nonce of 32 bytes) and a `signature` of 65 or more
bytes. The operator signs the value outside the repository and outside
a session (`Q-S18-11 (a)`). No key is in the repository or in a log. A
run that sends check 3 uses the nonce of the value, thus each run needs
a new signature.

### Output and exit codes

A run that passes prints these 6 lines on the standard output and
nothing on the standard error:

```
serve testnet check 1 unpaid 402: ok
serve testnet check 2 verify refusal: ok
serve testnet check 3 paid call: ok tx_format=ok amount=10000
serve testnet check 4 replay refusal: ok refused_at=verify
serve testnet count log: 1 of 1
serve testnet: 4 of 4
```

Check 4 prints `refused_at=verify` or `refused_at=settle`. A check that
fails prints `FAIL: serve testnet: NAME` on the standard error, with a
short refusal reason if the reason is safe to print.

Each output line goes through a redaction filter (`Q-S18b-5 (a)`,
`D-S18b-2`). A line that is 512 or more bytes long, or that has a hex
prefix or 16 or more hex digits in sequence, becomes
`FAIL: serve testnet: redaction`, and the run fails. The tool examines
the transaction of the receipt in memory and prints only
`tx_format=ok amount=10000`. The tool applies the same filter to the
count log. The count log has no address (`Count log`).

| Exit code | Condition |
|---|---|
| 0 | `serve testnet: 4 of 4` and `serve testnet count log: 1 of 1` |
| 1 | An input check, one of the 4 checks, the count-log check or the redaction filter failed |
| 2 | Usage error |

### The offline rows

`make check` makes no call to a public network. The S18b block of
`test/gate.sh` has 8 kept lines (`76 + 8 = 84`, `Q-S18b-6 (a)`):

| Command | Kept lines |
|---|---|
| `build/servetool --testnet-selftest --count-log PATH` | The 4 checks with `build/x402stub` as the facilitator: `serve testnet selftest: 4 of 4`, `serve testnet stub stats: 1 of 1`, `serve testnet count log: 1 of 1`, `serve testnet stop rule: 1 of 1`, `serve testnet guards: 35 of 35` (cases for the input checks, the 402 offer checks, the receipt checks, the count-log checks and the redaction functions) and `serve testnet redaction: 1 of 1` |
| `build/servetool --testnet --count-log PATH` with the 3 inputs not set | `serve testnet absent input: 1 of 1`: exit code 1, `FAIL: serve testnet: GAVEL_PAY_TO is necessary`, `serve testnet: 0 of 4` and no count log file |
| `build/servetool --testnet-negative KIND` | `serve testnet negatives: 4 of 4`: exit code 1 and `FAIL: serve negative KIND: ` for `testnet-mainnet`, `testnet-overcap`, `testnet-replay` and `testnet-leak` |

The block also fails if the output of one of these commands has a hex
prefix.

### The recorded run

No live run is recorded and none is planned (`Q-S18b-8 (a)`,
2026-12-08, as `rampart-lang` `417d39f`). The project does no live run
of the public test-network row and records none. The row stays built
and tested offline: `make check` does the 4 checks against
`build/x402stub` (`serve testnet selftest: 4 of 4`), the absent-input
row and the 4 negative kinds. An operator can do the run with the
operator's own inputs: the subsections above give the proxy, the
payment value, the output and the exit codes.
