# AGENTS.md (DRAFT)

This file is for coding agents that work in this repo or meet gavel-lang
code. It is a DRAFT at S0. Slice S20 makes it final (`docs/PLAN.md`
section 12).

## State at S19

- S19 adds the discovery and funding metadata (A7, B2; `Q-S19-1..4 (a)`,
  `Q-S19-5a/b/c (a)`): `server.json`, `openapi.yaml`, `llms.txt`,
  `funding.json`, `.github/FUNDING.yml`, and the 17th binary
  `build/metatool` (`test/metatool.c`). `src/` is byte-equal to S18b.
  - `build/metatool --unit` (6 units), `--check` (the 5 files, the OI-5
    rule in each file) and 5 `--negative` kinds; `test/gate.sh` adds the
    S19 `meta` block (6 kept lines, 91 in total). Full u4 gate GREEN (91
    kept lines identical to `W/s19/gate-s19-u4-want.txt` `989f0713`).
  - Hand mutants (u5 and u5b): 46 of 55 KILLED, 9 SURVIVED (each
    wanted), 0 diagnostics with a raw 40-digit hex address.
  - After an edit of a metadata file, run `build/metatool --check`. A
    metadata file has no hex-prefix address other than a verified USDC
    contract (OI-5).
- `OI-2` and `OI-3` CLOSED; `OI-49` OPEN (`server.json` `packages` and
  `remotes` wait for a release artifact or a hosted endpoint).
- Next is S20 (final `AGENTS.md` and `README.md`). `docs/PLAN.md` section
  12 has rows S9b to S19. The rest of the state is as at S18b.

## State at S18b

- S18b adds the Base Sepolia test-network row, built and tested offline
  (`docs/SERVE.md` section `The public test-network row`,
  `Q-S18b-1..8 (a)`, `D-S18b-1..6`), ported from the `rampart-lang` S19
  row. `src/` is byte-equal to S18. The edits are in `test/servetool.c`,
  `Makefile`, `test/gate.sh` and the docs.
  - `build/servetool --testnet` and the fail-closed target
    `make check-testnet`: 4 checks on `POST /v1/tools/list-base`
    (`unpaid 402`, `verify refusal`, `paid call`, `replay refusal`) on
    `base-sepolia`/`eip155:84532` only, with the inputs `GAVEL_PAY_TO`,
    `GAVEL_FACILITATOR_URL` (a local TLS proxy on `127.0.0.1`) and the
    pre-signed `GAVEL_X402_PAYMENT`; spend cap `10000` atomic units; 20
    input checks P1..P20 before the first request (P10 and P12 with the
    exact letter case); stop rule; count-log checks; pass/fail rows only
    with no hex-prefix value in any output (`Q-S18b-5 (a)`).
  - `test/gate.sh` adds the S18b block (8 kept lines, 84 in total:
    `serve testnet selftest: 4 of 4`, `serve testnet stub stats: 1 of 1`,
    `serve testnet count log: 1 of 1`, `serve testnet stop rule: 1 of 1`,
    `serve testnet guards: 35 of 35`, `serve testnet redaction: 1 of 1`,
    `serve testnet absent input: 1 of 1`,
    `serve testnet negatives: 4 of 4`; solo S18b block CPU `0.09 s`, max
    RSS `10.0 MiB`). `build/x402stub` is the facilitator; the block makes
    no call to a public network.
  - Baseline gate on `2ce08ac`: 76 kept lines identical to
    `W/s18/gate-s18-u4-want.txt` (`1e570ed4`). Full u4 gate GREEN
    (`make -B check`): `rc 0`, `guard none`, 84 kept lines identical to
    `W/s18b/gate-s18b-u4-want.txt` (`7f87cb65`, 76 base lines
    byte-equal), 0 failures, `1208.6 s` children CPU, `1376496 KiB` peak
    tree RSS, `build/servetool` `47fddc2b` (15 of 16 binaries equal to
    the baseline).
  - S18b u5 hand mutants (`W/s18b/u5-mutants.md` `65f37ae1`,
    `W/s18b/u5-run.json` `1d5232e9`): 20 of 25 KILLED across the targets
    M1..M9 in `test/servetool.c`; 5 SURVIVED (3 equivalent: M1b, M4f,
    M6a; 2 at the limit of the test oracle: M4a, M9b).
- The live run is WITHDRAWN (`Q-S18b-8 (a)`, 2026-12-08, as
  `rampart-lang` `417d39f`): the project does no live run of the row and
  records none. An operator can run `make check-testnet` with the
  operator's own inputs. A session does not run it (`Rules for changes`).
- Next is S19 (`server.json`, `openapi.yaml`, `llms.txt`, `funding.json`,
  `.github/FUNDING.yml`). `docs/PLAN.md` section 12 has rows S9b to S18b.
  The rest of the state is as at S18.

## State at S18

- S18 adds offline `langc serve` (`docs/SERVE.md`, `Q-S18-1..12 (a)`,
  `Q-S18-8 (a)` 2026-12-08, `D-S18-1..10`), ported from `rampart-lang`
  `a14f8ef` with gavel-specific `/mcp` header checks (`D-S18-9`), `USAGE`/`IO`
  startup diagnostics (`D-S18-7`) and zero external dependencies (`Q-S18-1 (a)`,
  NO libcurl):
  - `src/b64.{h,c}` (strict RFC 4648 Base64); `src/x402.{h,c}` (x402 v2
    `exact` wire layer, `base`/`eip155:8453` and `base-sepolia`/`eip155:84532`,
    `$0.01` = `10000` atomic USDC for all 5 tools, local `D-S18-5` pre-check,
    plain HTTP/1.1 POSIX TCP facilitator client restricted to loopback
    `127.0.0.1`/`localhost` with 30 s call deadline and 64 KiB reply cap,
    63-byte sanitized refusal reasons); `src/mcp.{h,c}` (`McpConfig.allow_path`
    + exported `mcp_handle`, stdio `langc mcp` unchanged and byte-equal under
    `Q-S18-4 (a)`); `src/serve.{h,c}` (HTTP/1.1 subset, `GET /health` version
    `"S18"`, stateless `POST /mcp` with `Origin` 403 and `MCP-Protocol-Version`
    400 checks and HTTP 402 payment flow without `_meta`, `POST /v1/tools/*`,
    `--pay-to`/`GAVEL_PAY_TO`, `--facilitator`/`GAVEL_FACILITATOR_URL`,
    `--network`/`GAVEL_NETWORK` with no defaults, `--bind`, `--port`,
    `--public-url`, `--count-log` 7-column 6-state TSV with no PII,
    `--max-requests`); `CMD_SERVE` in `src/main.c` (`CHECK_GUEST`, `--kit serve`
    refused with `USAGE` exit 2); `Makefile` (`serve.c`, `x402.c`, `b64.c` in
    `SRC`, `build/x402stub` and `build/servetool` in `check` deps and
    `check-clang`).
  - `test/x402stub.c` and `test/servetool.c` (8 modes, loopback `127.0.0.1`
    port 0, no shell); `test/gate.sh` adds the S18 block (7 kept lines:
    `serve unit: 7 passed`, `serve startup: 7 of 7`, `serve routes: 11 of 11`,
    `serve http: 6 passed`, `serve x402: 7 passed`, `serve count log: 1 of 1`,
    `serve negatives: 8 of 8`; solo S18 block CPU `0.56 s`, `< 5 s` target).
- Baseline and mutation validation:
  - `806ca5c` baseline gate (`D-S17-9`): `EXIT 0`, `guard none`, `0 B` mkerr,
    69 kept lines identical to `W/s17/gate-s17-u4-want.txt` (`052fabca`),
    `1128.8 s` children CPU (`887.5 u + 241.3 s`, within `1320 s` budget),
    `1208.9 s` wall, `1578832 KiB` peak tree RSS (`4160` samples).
  - Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard):
    `EXIT 0`, `guard none`, `0 B` mkerr, 76 kept lines
    (`W/s18/gate-s18-u4-want.txt` `1e570ed4`; 69 non-serve lines byte-equal
    to `W/s17/gate-s17-u4-want.txt` `052fabca`, 7 serve lines in
    `W/s18/u4-gate-want.txt` `5896b212`), 0 failures, 0 warnings
    (`make check-clang` rc 0), `1070.3 s` children CPU (`859.0 u + 211.3 s`,
    within `1320 s` budget), `1102.6 s` wall, `1388608 KiB` (`1.32 GiB`)
    peak tree RSS (`3878` samples), `build/langc` `a670a8c5`,
    `build/servetool` `c739e933`, `build/x402stub` `d9e34377`
    (`W/s18/u4-bins.sha1`).
  - S18 u5 hand mutants (`W/s18/u5-mutants.md`, `W/s18/u5-run.json` `e9740ff1`,
    12 design mutants across 14 rows): `12/12` design mutants KILLED by a
    `serve ` kept line, all 14 reverts clean, clean pre/post controls; extra
    variant 4b (`src/serve.c:594`) survived (requires memstream `fclose`
    failure at `src/mcp.c:353`, not measured by fault injection).
- Open items: `OI-1` closed (x402 v2), `OI-12` closed for offline serve (no
  defaults, exit 2), `OI-19` scoped to S18b `make check-testnet`; `OI-39`,
  `OI-47`, `OI-48` and MCP `2026-07-28` remain OPEN. Open points recorded in
  `docs/SERVE.md`.
- Next is S18b: live Base Sepolia `make check-testnet` (fail-closed) and the
  offline `absent input` row (`Q-S18-10 (a)`, `Q-S18-11 (a)`). `docs/PLAN.md`
  section 12 has rows S9b to S18 and S18b. The rest of the state is as at S17,
  below.

## State at S17

- S17 adds A4 `langc [--kit] mcp` and authoring CLI verbs (`docs/MCP.md`,
  `docs/host/README.md`, `Q-S17-1..4 (a)`, `D-S17-5..9`):
  - `src/front/plantab.{h,c}` (31 verbatim PLAN section 6 law rows, curated
    proof declaration lists for the 10 DISCHARGED laws approved as written by
    the USER on 2026-12-07, 31 PLAN section 4.1 + 4.2 base names);
    `src/mcp.{h,c}` (`_POSIX_C_SOURCE 200809L` for `open_memstream`, NDJSON
    over stdio, protocol pin `2025-11-25`, `serverInfo` `gavel-lang`/`S17`,
    1 MiB line cap, 16 MiB request arena, 256 MiB reply arena, RFC 8785 JCS
    lines via `out_line`, stateless lifecycle, batch arrays and invalid ids
    refused with `-32600`, 5 tools `check`, `fmt`, `explain`, `list-base`,
    `show-law` with `additionalProperties: false` and `path` XOR `source`,
    `isError` + optional stderr content item 2); CLI verbs
    `langc [--kit] explain CODE`, `list-base`, `show-law [LAW]`, and `mcp`
    (`SIGPIPE` ignored, exit `0`/`2`) in `src/main.c`; `plantab.c` in `FRONT`,
    `mcp.c` in `SRC`, and `build/mcptool` in `Makefile`; `docs/MCP.md`
    (recording MCP `2026-07-28` as an open item).
  - `test/fronttool.c` adds `check_s17_plantab` (31 law rows + 31 base rows);
    `test/mcptool.c` checks 9 golden `test/mcp/*.{in,out}` exchanges (18 files)
    and `--write-errors` (0/2/2); `test/gate.sh` adds 9 kept lines
    (`mcp rows: 9 checked`, `mcp negatives: 4 checked`, `mcp tools: 5 checked`,
    `mcp long line: 2 checked`, `mcp arena line: 1 checked`,
    `mcp write errors: 3 checked`, `explain codes: 71 checked`,
    `law rows: 31 checked`, `base names: 31 checked`, plus 5 CLI usage
    refusals; solo S17 block on R: `2.037 s` CPU, `< 5 s` CPU target,
    `solo_fail=0`).
- Gate and mutation validation:
  - `5a840e3` baseline gate (`D-S17-9`): `EXIT 0`, `guard none`, `0 B` mkerr,
    60 kept lines identical to `W/s16/gate-s16-u4-want.txt` (`f40885d9`),
    `1178.1 s` children CPU (`913.2 u + 264.8 s`, within `1320 s` budget),
    `1309.8 s` wall, `1161056 KiB` peak tree RSS (`4392` samples).
  - Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard):
    `EXIT 0`, `guard none`, `0 B` mkerr, 69 kept lines
    (`W/s17/gate-s17-u4-want.txt` `052fabca`, diff vs baseline adds only the 9
    S17 lines), 0 failures, 0 warnings (`make check-clang` rc 0), `1107.5 s`
    children CPU (`873.4 u + 234.1 s`, within `1320 s` budget), `1170.5 s`
    wall, `1336992 KiB` (`1.28 GiB`) peak tree RSS (`4054` samples),
    `build/langc` `71d58f20`, `build/fronttool` `f03baeb0`, `build/mcptool`
    `4f8e1180` (`W/s17/u4-bins.sha1` `9e2a4c3c`).
  - S17 u5 copy-tree mutants (`W/s17/u5/u5-results.tsv` `d271b795`,
    `W/s17/u5-REPORT.md` `3570b503`, 25 single-site mutants `M01..M25` across
    `mcp.h`, `mcp.c`, `main.c`, `plantab.c`, 401 ps samples, 0 guard events,
    `78.0 s` children CPU): `25/25` KILLED, `0` LIVE, controls `m00` PASS and
    `m99` KILLED.
- Open items: `OI-39`, `OI-47`, `OI-48` kept OPEN; MCP `2026-07-28` recorded
  as an open item in `docs/MCP.md`; PLAN section 6 counts unchanged at
  `10/13/2/6 = 31`.
- Next is S18: `langc serve` (HTTP routes, `/mcp`, x402, stub facilitator,
  count log, test-network row). `docs/PLAN.md` section 12 has rows S9b to S17.
  The rest of the state is as at S16, below.

## State at S16

- S16 adds A2 `langc [--kit] check --json PROG` (`docs/CHECK-JSON.md`,
  `docs/host/README.md`, `Q-S16-1..6 (a)`):
  - `src/front/base.{h,c}` (`Span`, `span_make`, `Diag` span and
    `expected`/`found` fields, `diag_fail_at`, `diag_fail_expect`,
    `diag_clear_expect`; text `diag_print` unchanged); 71-row byte-sorted
    fix-hint table `src/front/codes.{h,c}` (all 70 emitted codes in `src/`
    plus `REFUSE_FORMER`, USER-approved texts in S16 s5); `Span def_span` in
    `src/front/core.h`; exact lex spans in `src/front/lexer.c` (all 6 sites);
    token spans and `expected`/`found` in `src/front/parser.c`; `def_span`
    propagation in `src/front/eval.c`; shared `GAVEL_LAWS_*` constants,
    `CheckProgress`, `check_program_progress`, `expect`/binder/`end_fail`
    `expected`/`found`, and `law_field` clearing in `src/front/check.{h,c}`
    (`src/front/report.c` reuses `GAVEL_LAWS_*`); RFC 8785 (JCS) writer
    `src/front/checkjson.{h,c}`; `check [--json] PROG` and `check PROG --json`
    in `src/main.c` (`-` path refused as `USAGE`, `SIGPIPE` ignored before
    `out_line` + `fflush`, exit `0`/`1`/`2`, empty stderr on JSON exit `1`);
    `codes.c` in `FRONT` and `checkjson.c` in `REPORT` in `Makefile`.
  - `test/fronttool.c` adds `check_s16_front` (all 71 codes sorted/unique/ASCII
    + unknown->NULL, lex spans, parse `expected`/`found`,
    `check_program_progress`, binder mismatch, `PATH_END`, `law_field` clear,
    failing-domain zero-laws); `test/reporttool.c` adds `--check-json` (0/2/2
    write errors); `test/json/` adds `expect.txt` + 18 golden `.json` files;
    `test/gate.sh` adds 4 kept lines (`json rows: 18 checked`, `json codes: 13
    of 13`, `json usage: 5 checked`, `check json write errors: 3 checked`;
    solo S16 block on R: `3.190 s` CPU, `< 5 s` CPU target, `solo fail: 0`).
- Gate and mutation validation:
  - `4bcf9a9` baseline gate (`Q-S16-6 (a)`): `EXIT 0`, `guard none`, `0 B`
    mkerr, 56 kept lines identical to `W/s15/gate-s15-u4-want.txt`
    (`31e64ea5`), `1161.3 s` children CPU (`895.5 u + 265.8 s`, within
    `1320 s` budget), `1238.3 s` wall, `1570048 KiB` peak tree RSS.
  - Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard):
    `EXIT 0`, `guard none`, `0 B` mkerr, 60 kept lines
    (`W/s16/gate-s16-u4-want.txt` `f40885d9`, diff vs baseline adds only the
    4 S16 lines), 0 failures, 0 warnings (`make check-clang` rc 0),
    `1091.8 s` children CPU (`873.8 u + 218.0 s`, within `1320 s` budget),
    `1157.8 s` wall, `1465968 KiB` (`1.40 GiB`) peak tree RSS (`4020`
    samples), `build/langc` `70c8b303`, `build/fronttool` `6767da54`,
    `build/reporttool` `feab15db` (`W/s16/u4-bins.sha1` `f63bc0c2`).
  - S16 u5 copy-tree mutants (`W/s16/u5/u5-results.tsv` `fb90b4d2`,
    `W/s16/u5-REPORT.md` `e6aac945`, 14 single-site mutants `M01..M14` across
    `base.c`, `codes.c`, `lexer.c`, `parser.c`, `check.c`, `checkjson.c`,
    `main.c`, 352 ps samples, 0 guard events, `78.0 s` children CPU):
    `14/14` KILLED, `0` LIVE, controls `m00` PASS and `m99` KILLED.
- Open items: `OI-39`, `OI-47`, `OI-48` kept OPEN; PLAN section 6 counts
  unchanged at `10/13/2/6 = 31`.
- Next is S17: A4 `langc mcp`. `docs/PLAN.md` section 12 has rows S9b to
  S16. The rest of the state is as at S15, below.

## State at S15

- S15 adds A1 canonical forms and `langc [--kit] fmt [--check] PROG`
  (`docs/host/README.md`, `Q-S15-1..5 (a)`, `Q-S15-6 (a1)`), ported from
  `pontoon-lang` `f9aeaf0` without `REFUSE_CKKS`:
  - `src/front/fmt.{h,c}` (minimal parentheses, split binder groups, merged
    `fun`, `Sigma (x : A) B`, decimal `Nat`, `0x` + 8 lowercase hex digits +
    `w` for `Word`, 100-byte break width, one blank line between declaration
    blocks and none before `and`, all `--` comments preserved, `fmt_validate`
    `FMT_SIZE` + reparse check); comment side table in
    `src/front/lexer.{h,c}`; `Decl.end_line`/`end_col` in `src/front/ast.h`
    and `src/front/parser.c`; `CMD_FMT`, `run_fmt`, `first_diff_line`, usage
    line, and `&& diag.set` in `src/main.c` (`fmt [--check] PROG` and
    `fmt PROG --check`, stdout only, exit `0`/`1`/`2`, `--kit` accepted with
    no effect, no `-`/`-w`/`-o`, no repo `.lang` file rewritten);
    `src/front/fmt.c` in `Makefile` (`FRONT`).
  - `test/fronttool.c` adds position-free AST dump checks (`fmt_dump`,
    `dump_differs`, 5 `fmt_limit` rows, `fmt_dumps` over all 48 files of F);
    `test/fmt/` adds 11 files (`check.lang`,
    `{and,comment,forms,width,word}.{lang,canon}`); `test/gate.sh` adds 5
    kept lines (`fmt idempotent: 48 checked`, `fmt texts: 5 checked`,
    `fmt not canonical: 1 checked`, `fmt usage: 1 checked`, `fmt same ir: 10
    checked` on the fixed 10-file non-empty IR list per `Q-S15-5 (a)`) plus
    a generated 1001-binder grouped Pi `PARSE_DEPTH` validate refusal check
    (`Q-S15-6 (a1)`). Solo S15 block on R: `3.760 s` CPU, `4.038 s` wall
    (`< 5 s` CPU target), `solo failures: 0`.
- Gate and mutation validation:
  - `8f47bb4` baseline gate (`Q-S15-4 (a)`): `EXIT 0`, `guard none`, `0 B`
    mkerr, 51 kept lines identical to `W/s14c/gate-s14c-u4-want.txt`
    (`72a9be77`), `1101.8 s` children CPU (`872.0 u + 229.7 s`, within
    `1320 s` budget), `1182.7 s` wall, `1370080 KiB` peak tree RSS.
  - Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard):
    `EXIT 0`, `guard none`, `0 B` mkerr, 56 kept lines
    (`W/s15/gate-s15-u4-want.txt` `31e64ea5`, diff vs baseline adds only the
    5 S15 lines), 0 failures, 0 warnings (`make check-clang` rc 0),
    `1144.9 s` children CPU (`898.8 u + 246.1 s`, within `1320 s` budget),
    `1216.4 s` wall, `1282096 KiB` (`1.22 GiB`) peak tree RSS, `build/langc`
    `aa8faeaf`, `build/fronttool` `ba190951`, `build/pathtool` `37bdfa78`.
  - S15 u5 copy-tree mutants (`W/s15/u5/u5-results.tsv` `c3462178`,
    `W/s15/u5-REPORT.md` `d89de94e`, 17 single-site mutants across `fmt.c`,
    `main.c`, `fronttool.c` after `Q-S15-6 (a1)`, 459 ps samples, 0 guard
    events): `17/17` KILLED, `0` LIVE, 2 controls (`m00`, `m99`) PASS.
- Open items: `OI-39`, `OI-47`, `OI-48` kept OPEN; PLAN section 6 counts
  unchanged at `10/13/2/6 = 31`.
- Next is S16: A2 `langc check --json`. `docs/PLAN.md` section 12 has rows
  S9b to S15. The rest of the state is as at S14c, below.

## State at S14c

- S14c adds `gaveld` member mode (`docs/WRK-PROTOCOL.md`, `docs/host/README.md`,
  Q-S14c-1 to Q-S14c-10, closing `OI-18` and `OI-41`):
  - Shared zero-crypto, macro-free `host/wrk_common.{h,c}` (extracted from
    `test/wrktool.c`, adding `wrk_zero`, LE helpers, exact hex parsers,
    `call_open_verify`, `wrk_coin_permute`) and `host/wrk_net.{h,c}` (isolated
    `_DARWIN_C_SOURCE`/`_POSIX_C_SOURCE`, `gaveld member` CLI, `getentropy(32)`
    fail-closed exit `1` + test-only `--seed` and `--baseot-fixture`, `i < j`
    TCP accept/dial with `127.0.0.1:0` + `--ready-file`, 40-byte LE `GVWK` v1
    framing for `HELLO` + 19 WRK message types, `word_count <= 131072`,
    `poll()` timeout `late = 1` path, `KOS_U -> KOS_CHI_SEED` and LA/Coin
    commit-before-open barriers, OI-18 output map, volatile `wrk_zero` on all
    exit paths).
  - 2-line `member` dispatch in `host/gaveld.c` (replay mode byte-identical
    across all 16 `test/gaveld/*` and 8 `test/demo/D1..D8` rows); refactored
    `test/wrktool.c` + `baseot-fixture` subcommand (kat/suite/run
    byte-identical); checked-in real Chou-Orlandi Base OT fixtures in
    `test/gaveld-member/`; C99 loopback harness `build/membertool`
    (`test/membertool.c`, `cc -std=c99 -O2 -Wall -Werror`, `make check-clang`
    0 warnings) plus `make check-member-full` for 4 real full 128-bit Base OT
    TCP runs (`n = 2, 3`, live `getentropy(32)`).
- Gate, standalone, and mutation validation:
  - `test/gate.sh` adds 1 S14c kept line (`gaveld member: 6 honest, 17 fault,
    0 mismatches`; 51 total kept lines, want `W/s14c/gate-s14c-u4-want.txt`
    `72a9be77`). Standalone u3 `make check-member-full`: `gaveld member full:
    4 honest, 0 mismatches` (`522.26 s` wall under load).
  - Full u4 gate GREEN (`make -B check`, `Q-S14c-5 (a)` `1320 s` budget):
    `EXIT 0`, `guard none`, 51 kept lines, 0 failures, 0 warnings, `1153.2 s`
    children CPU (`887.5 u + 265.7 s`, within `1320 s` budget), `1231.3 s`
    wall, `1313488 KiB` (`1.25 GiB`) peak tree RSS, all 7 checked binaries
    byte-identical to u3.
  - S14c u5 copy-tree mutants (20 single-site mutants across all 10 classes
    `(a)..(j)`, `W/s14c/u5/u5-results.tsv` `39b25dd2`, `CONTROL-PRE` /
    `CONTROL-POST` PASS, `0` INVALID): `15/20` KILLED (`host/wrk_net.c`
    `11/13`, `host/gaveld.c` `2/2`, `host/wrk_common.c` `2/5`), `5` SURVIVED
    (4 `UNOBSERVABLE`: `M11`, `M12`, `M17`, `M18`; 1 `GAP`: `M04`
    `check_hello_hdr` magic check accepted per `Q-S14c-10 (a)` since `M01`
    kills `validate_frame_hdr` magic check).
- Open items: `OI-18` and `OI-41` CLOSED; `OI-39`, `OI-47`, `OI-48` kept open;
  PLAN section 6 counts unchanged at `10/13/2/6 = 31` (`Q-S14c-7 (a)`).
- Next is S15: A1 canonical forms and `langc fmt`. `docs/PLAN.md` section 12
  has the rows S9b to S14c. The rest of the state is as at S14b, below.

## State at S14b

- S14b adds T4 part 2, the in-module WRK authenticated garbling party program
  (`docs/WRK-PROTOCOL.md`, Q-S14b-1 to Q-S14b-8; S14c `gaveld` member mode
  `OI-18` remains a separate slice):
  - WRK prelude and concrete share types (`WrkCode`, `Block128`, `PeerBlocks`,
    `PeerBits`, `ABit`, `ATriple`, `GarbledRow`, `GarbledGate`, `WrkWire`,
    `Word32`) appended to `domain/domain.lang` (lines 1967-2932, `Sealed`
    untouched for T1 replay, check-time loop gating `wrkGateBlk`/`wrkGateW32`,
    zero `src/wasm.c` changes).
  - Dedicated `domain/wrk.lang` module (`langc --kit build domain/wrk.lang`,
    `1,859,248 B`, 34 pure per-step exports, `0` Wasm imports, `44` functions,
    `2` Wasm pages, `build/notraptool` `0` traps; `domain/t1.lang` unchanged at
    `7,569,350 B`) covering Stage 0 init, Stage 1 Chou-Orlandi Base OT on BN254
    G1 (`ptMulC`, precomputed `a^2*G`, `keccakFC` `0x4b570001w`), Stage 2 KOS15
    COT (4-chunk `sdExpand` ChaCha20 PRG, `32x32` tiled transpose, `GF(2^128)`
    check), Stage 3 `LaAND`/`aAND` + coin-flip bucketing `B = 3`, and Stages
    4-5 TCCR garbling/evaluation/I/O decode.
  - `build/wrktool` (`test/wrktool.c`, `cc -std=c99 -O2 -Wall -Werror`,
    `make check-clang` 0 warnings, links `host/engine.c` + `host/wasmread.c`,
    zero crypto in C except test-only `gf128_mul_ref` in `kat`) provides
    `kat`, `run` (`--n`, `--bucket`, `--baseot full|sample`, `--seed`,
    `--timing`, `--in`), and `suite` (`--full-baseot`, `--dir`).
- Gate, standalone, and mutation validation:
  - `test/gate.sh` adds 3 S14b kept lines (`wrk build: 1 module, 0 traps`,
    `wrk kat: 36 checked, 0 mismatches`,
    `wrk suite: 9 honest, 22 tamper, 0 mismatches`; 50 total kept lines,
    post-s8 want `W/s14b/gate-s14b-s8-want.txt`) plus 2 malformed-circuit
    refusals; u2 solo S14b block (pre-s8, `19 tamper`): `34.09 s` CPU
    (`34.71 s` real, `262.8 MiB` RSS; s2b USER ruling `(a)` kept full suite);
    after s8 (`22 tamper`), standalone `kat` `4.65 u + 0.12 s` and `suite`
    `35.19 u + 0.49 s` (post-s8 solo block not measured).
  - Standalone verification (u3): full 128-bit Base OT (`--baseot full`,
    `B = 3`) PASS for `single-fp` (`n = 2`, `111.42 s` real / `17.9 MiB`),
    `small2-fp` (`n = 3`, `324.31 s` / `25.2 MiB`), `tally4` (`n = 4`,
    `673.81 s` / `32.3 MiB`, `~0.42 s/OT`); `tally7` (`n = 7`), `auction-fp`
    (`n = 2, 3`), custom seed, malformed refusals before Wasm load; 34 rows x
    5 engines 0 mismatches; `OI-48` `langc` RSS (`check-wrk` `188.0 MiB`,
    `build-wrk` `262.9 MiB`, `build-t1` `658.6 MiB`, `n = 256` tally
    `mem1..mem256` `0.47 s` CPU / `457.7 MiB`).
  - Full u4 gate GREEN (pre-s8 `19 tamper`, `make -B check` on `c622701`): 50
    kept lines, `EXIT 0`, `guard none`, 0 failures, 0 warnings, `1032.0 s`
    children CPU (within `1080 s` budget), `1068.8 s` wall, `1389008 KiB`
    (`1.32 GiB`) peak tree RSS, binaries unchanged. S14b u7 close gate (after
    s8 fixes and u6 docs): `EXIT 0`, `guard none`, `CMP rc 0` vs
    `W/s14b/gate-s14b-s8-want.txt` (`bb06209c`, 50 lines), 0 failures, 0
    warnings, `1042.9 s` children CPU (within `1080 s` budget), `1089.3 s`
    wall, `1394608 KiB` (`1.33 GiB`) peak tree RSS, all 12 `build/` binaries
    byte-identical.
  - S14b u5 copy-tree mutants (32 mutants, `0` KILLED_BUILD, `0` GUARD_FAIL,
    `0` TREE_DRIFT): s7 `23/32` KILLED (`W1..W6` 6/6, `D1..D14` 12/14,
    `H1..H8` 3/8, `G1..G4` 2/4, peak `272000 KiB`), then s8 ruling `(b)`
    closed all 5 real test gaps (`D3` slot-0 Base OT regression golden pin,
    `D7` pinned `wrkOpenVerify` gate rows, `H1` 2-output gate row refusal,
    `H3`/`H4` `preproc bad slot 0..2`), rerun `5/5` KILLED (`28/32` combined;
    the 4 remaining survivors `G3, G4, H7, H8` are expected; the other 27
    mutants were last run at s7).
- Open items: `OI-15` and `OI-31` CLOSED; `OI-41` updated (`wrktool`
  deterministic test seeds / S14c `gaveld` `getentropy(32)`); `OI-39`, `OI-47`,
  `OI-48` kept open (`OI-48` updated with S14b u3 RSS measurements); PLAN
  section 6 counts unchanged at `10/13/2/6` (`M1` stays `ASSUMED`,
  `Q-S14b-5 (a)`).
- Next is S14c: `gaveld` member mode (TCP links, OS seed `getentropy(32)`, WRK
  wire framing, `OI-18`, `OI-41`). `docs/PLAN.md` section 12 has the rows S9b
  to S14b. The rest of the state is as at S14, below.

## State at S14

- S14 adds T4, the Bristol Fashion Boolean circuit export for WRK
  (`docs/BRISTOL-CIRCUIT.md`, Q-S14-1 to Q-S14-6; S14b WRK party program
  `OI-15` and S14c `gaveld` member mode `OI-18` remain separate slices):
  - `langc [--kit] bristol PROG [--kind auction|tally] [--params NAME]
    [--bids M] [--bits W]` (`src/front/bristol.c`, `src/front/bristol.h`,
    `src/main.c`; defaults `--kind auction`, `M = 8` in `2..1024`, `W = 16`
    in `1..64`; `--bids`/`--bits` exit `2` with `--kind tally`) writes one
    KU Leuven Bristol Fashion `{AND, XOR, INV}` circuit to stdout, using a
    1-AND-per-bit Kolesnikov-Schneider comparator and Free-XOR mux for
    auction (T3 wire order and semantics, A4 tie-break, `secondPrice`
    reserve floor), an `(n - hw(n))`-AND column-compression popcount for
    tally (`sum >= ta`, `ta > n` single constant-0 gate), lazy
    `zero = XOR(0, 0)` tail output alignment, and `REFUSE_BRISTOL` (exit
    `1`, 0 stdout bytes) before writing stdout (`docs/PLAN.md` section 7
    updated with `REFUSE_DEPTH` and `REFUSE_BRISTOL` to 16 codes).
  - `build/bristoltool` (`test/bristoltool.c`, compiled with `$(TCC)`,
    checked by `make check-clang`, `Q-S14-4 (b)`) runs strict format and
    DAG verification on all circuits plus 64-way bit-parallel exhaustive
    clear Boolean simulation when `inputs <= 12` (16 goldens under
    `test/bristol/`: 7272 gates, 2829 ANDs, 11042 vectors, 150992 bytes,
    0 mismatches; no negative parser-test rows in `test/gate.sh`).
- Gate, standalone, and mutation validation:
  - `test/gate.sh` adds 4 S14 kept lines (`bristol rows: 16 checked`,
    `bristol refusals: 5 checked`, `bristol io: 1 checked`,
    `bristol sim: 16 circuits, 11042 vectors, 0 mismatches`, 47 total kept
    lines) and 11 `bristol` usage checks (exit `2`); solo S14 + usage
    block (u2): `2.51 s` CPU (`2.66 s` real, `175.6 MiB` RSS), 0 FAIL.
  - Standalone verification (u3): T3 vs T4 vs independent Python oracle
    `10880` exhaustive vectors, 0 mismatches; `M = 2, W = 64` 4 circuits
    structural pass; tally `--kit` scaling `n = 12` exhaustive (`4096`
    vectors), `n = 13` structural, `n = 256` (`0.633 s` CPU, `574.0 MiB`),
    `n = 512` and `n = 1024` exit `1` `langc: OOM: com: the arena limit is
    reached` (which allocation fills the arena: not measured); `ta = 0`
    unreachable under G1-G3.
  - Full u4 gate GREEN (`make -B check` on `23cf008`): 47 kept lines,
    `EXIT 0`, 0 failures, 0 warnings, `975.3 s` children CPU (within
    `1080 s` budget), `1080.2 s` wall, `1279824 KiB` (`1.22 GiB`) peak
    tree RSS, binaries unchanged. S14 u7 close gate: `EXIT 0`, `CMP rc 0`
    (47 kept lines), `771.8 s` children CPU, `799.0 s` wall, `1944528 KiB`
    (`1.85 GiB`) peak tree RSS, binaries byte-identical.
  - S14 u5 copy-tree mutants: `34/35` KILLED, `1` SURVIVED, `0` BUILD_FAIL,
    `0` GUARD_FAIL (`B1..B20` 20/20 incl. 16/16 live `bristoltool`
    semantic kills; `M1..M3` 3/3; `V1..V5, C1..C5` 9/10 with `V4` weakened
    `parse_gate_2in` DAG guard surviving per `Q-S14-4 (b)`, accepted by
    `Q-S14-7 (a)`; `G1..G2` 2/2).
- Open items: `OI-31` updated to "until S14b"; `OI-47` kept open
  (`Q-S14-5 (a)`); new `OI-48` committee arena limit (`Q-S14-8 (a)`); PLAN section 6 counts unchanged at `10/13/2/6` (`M1`
  stays `ASSUMED`, `Q-S14-6 (a)`).
- Next is S14b: T4 part 2, the WRK party program in the module (`OI-15`).
  `docs/PLAN.md` section 12 has the rows S9b to S14. The rest of the state
  is as at S13, below.

## State at S13

- S13 adds T3, the TFHE Boolean compare circuit export, static bootstrap
  depth bound (F1), pinned CGGI 128-bit parameters (`OI-16` closed), and
  threshold decryption share checks (`docs/TFHE-CIRCUIT.md`, Q-S13-1 to
  Q-S13-6 (a)):
  - `langc [--kit] tfhe PROG [--bids M] [--bits W]` (`src/front/tfhe.c`,
    `src/front/tfhe.h`, `src/main.c`; defaults `M = 8`, `W = 16`, ranges
    `2..1024`, `1..64`) writes RFC 8785 (JCS) JSON Lines (`program` with
    pinned CGGI `tfhe_params`, `circuit` per closed `Params` def), checks
    static F1 bound `B(rule, M, W)` (`NOT` cost 0, two-input gates cost 1),
    and refuses reserve overflow or `gate_count > 65536` with
    `REFUSE_DEPTH` before writing stdout.
  - Pinned CGGI parameters (`V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128`,
    `LWE_N = 918`, `Q = 2^64`, `B = 2^46`, keygen `EXTERNAL`) are also
    emitted as `TFHE_LWE_N/Q/B` in `src/front/noir.c` (`noir/gavel/src/lib.nr`)
    and range-checked by `tfhe_params_in_range` in `noir/share/src/main.nr`
    (38/38 offline `nargo 1.0.0` tests, 0 warnings, peak 234 MiB).
  - `build/tfhetool` (`test/tfhetool.c`) independently verifies JCS, schema,
    and F1 depth bound and runs 64-way bit-parallel clear Boolean
    simulation against an independent oracle (`8 circuits, 12564 vectors,
    0 mismatches` on `test/tfhe/{auction,zero,none,small2,small3}.jsonl`).
  - Decryption share checks: guest `DecShare`/`DecShares` (`DEC_SHARE_BOUND = 1024`
    in `src/front/check.c`, `test/check/dec-shares-bound.lang`), `dsHas`,
    `dsCountFrom`, `checkShares` (`test/crypto/share-check.lang`, 5 evals;
    OI-45 `crypto.lang` check `+0.01 s`), T1 `shareVrfT1` (`domain/t1.lang`,
    592 slot bytes `[64, 656)`, `test/ir/t1-rows.txt` +2 D / +1 E / +1 I),
    and `gaveld` `KIND_SHARE` (`host/gaveld.c`, standalone `share`,
    `test/gaveld/share.{txt,want}`).
- Gate and mutation validation:
  - `test/gate.sh` adds 5 S13 lines (`tfhe rows: 5`, `tfhe refusals: 2`,
    `tfhe io: 1`, `tfhe sim: 8 circuits, 12564 vectors, 0 mismatches`,
    `share checks: 5 checked, 0 mismatches`) and updates `check refusals`
    (194), `t1 rows` (51/13/9/8), `engine rows` (9), and `gaveld rows` (16);
    S13 block + usage solo `1.90 s` CPU (`180.8 MiB`).
  - u4c root-caused a 4 GiB tree RSS cap hit in `t1 rows` to Node `v23.10.0`
    Liftoff allocating `8.71 GiB` compiling `admitT1` (identical in HEAD
    and S13); USER ruled Option (b) switching `test/gate.sh` t1 node batches
    to `--no-liftoff` (0.85 GiB `t1a`, 1.38 GiB `t1r`, superseding S9b
    `D-u5-3`). Full u4 gate GREEN: 43 kept lines, `EXIT 0`, 0 warnings,
    `774.1 s` children CPU (within 1080 s budget), `801.1 s` wall,
    `1963536 kB` (`1.87 GiB`) peak tree RSS. u7 close gate GREEN:
    `EXIT 0`, `CMP rc 0` vs the u4 kept lines (`07cae934`), 0 warnings,
    `832.8 s` children CPU, `923.6 s` wall, `1865664 kB` (`1.78 GiB`)
    peak tree RSS.
  - S13 u5 copy-tree mutants: `30/30` KILLED, `0` SURVIVED (`T1..T12`
    12/12 incl. 6/6 live `tfhetool` kills; `S1..S5` 5/5; `D1..D5` 5/5;
    `G1..G3` 3/3; `N1..N5` 5/5 incl. 4/4 `nargo` kills).
- Next is S14: T4, the Bristol Fashion circuits for WRK (`OI-47` also
  remains open for S14). `docs/PLAN.md` section 12 has the rows S9b to
  S13. The rest of the state is as at S12, below.

## State at S12

- S12 adds T2, the Noir relation export (`docs/NOIR-RELATIONS.md`,
  Q-S12-1 to Q-S12-9 (a)): `langc [--kit] noir PROG` (`src/front/noir.c`,
  `src/front/noir.h`, `src/main.c`, sharing `report_params` in
  `src/front/report.{c,h}`) writes one Noir library module (`lib.nr`,
  ratify-lang `08cfe5d` S13 form) with `RULE_`/`RESERVE_`/`N_`/`T_`
  globals per closed `Params` definition and the three relations
  `r_elig`, `r_outcome` (`bids_cm` 4th public OI-47, `noSale = (0, 0)`
  OI-44) and `r_share` (centered noise `|e| <= bnd`, `k = wrap + 1`,
  `share_cm`, LWE test defaults OI-16). `REFUSE_NOIR` rejects name
  clashes and `u32` range overflow before writing. `gaveld` and the S8b
  Groth16 fixtures in `test/noir/{elig,elig2,outcome,share}` do not
  change.
- Four packages under `noir/`: `noir/gavel` (lib, `src/lib.nr` generated
  from `test/noir/auction.lang`) and `noir/{elig,outcome,share}` (bin,
  37 tests total: 7 + 14 + 16), with 6 KAT files (`Prover.toml` and
  `src/kat.nr` per bin package) generated by
  `build/cryptotool noirkat DIR` (`test/cryptotool.c`).
- `test/gate.sh` stays bytes-only offline (Q-S12-3 (a)): 5 S12 rows
  (`noir rows: 2`, `noir refusals: 1`, `noir package: 1`, `noir io: 1`,
  `noir kat: 6`), S12 block alone 1.29 s CPU, u4 full gate 853.2 s
  children CPU within the 1080 s budget (Q-S12-4 (a); u7 close gate
  `EXIT 0`, `CMP rc 0`, 1113.3 s CPU under two concurrent gates, cause
  not measured, USER accepted). Offline
  `nargo 1.0.0` validation (u3, outside gate): 13 steps rc 0, 0 warnings,
  36/36 tests, peak 248.2 MiB. S12 u5 mutants: C/KAT 10/10 testable
  KILLED + 2 NOT TESTABLE (`C11`, `C12`); Noir emitter 26/27 KILLED, 1
  SURVIVED (`D10` `assert(N <= 65536)` in `lib.nr`).
- Next is S13: T3, the FHE compare circuit, the static depth bound (F1)
  and the share checks (OI-16, OI-47). `docs/PLAN.md` section 12 has the
  rows S9b to S12. The rest of the state is as at S11, below.

## State at S11

- S11 adds T5, the JSON report (`docs/REPORT-JSON.md`, Q-S11-1 to Q-S11-8
  (a)): `langc [--kit] report PROG` (`src/front/report.c`,
  `src/front/report.h`, `src/main.c`) writes RFC 8785 (JCS) JSON Lines
  through `src/jsonout.{c,h}`, `host/jsonin.{c,h}` and `host/jcs.{c,h}`
  (ported from ratify-lang 08cfe5d). `gaveld` does not change.
- Line kinds: `program` (counts, section 6 law table 10/13/2/6 of 31,
  `"leaks":["OI-10","OI-14"]`), `params` (rule, reserve, committee, G1 to
  G3 margins, slot, deadlines), `outcome` (`sale` with `winner`/`price`,
  or `noSale`), `log` and `height` (`h = 0..length` with `paramsAt h`
  fields, plus `entry`, `verdict` from `replay` and `reason` on invalid
  for `h >= 1`).
- `build/reporttool` (`test/reporttool.c`, 3 write-error rows) and
  `build/jsontool` (`test/jsontool.c`, 5 escape rows) build with TinyCC.
  `test/gate.sh` checks 5 rows in `test/report/` (4 golden pairs plus
  `refused.lang`), `build/reporttool` and `build/jsontool`. Gate
  children-CPU budget is 1080 s (Q-S11-4 (a); u4 full gate 816.7 s). S11
  u5 mutants: 10 of 10 KILLED.
- Next is S12: T2, the ZK relation export and the TFHE share relation.
  `docs/PLAN.md` section 12 has the rows S9b to S11. The rest of the
  state is as at S10, below.

## State at S10

- S10 adds the own C99 Wasm engine (`host/engine.c`, `host/engine.h`,
  `host/wasmread.c`, `host/wasmread.h`, ported from ratify-lang 08cfe5d
  with `I64_AND`, `I64_XOR`, `I64_SHL`, `I64_SHR_U`, 8 MiB module bound
  and 16384-page memory bound) and `test/enginetool.c` (`build/enginetool`).
- `host/gaveld.c` (`build/gaveld`) runs the T1 module (`t1r.wasm`) in
  replay mode on hex text case files with sparse `B:H,...` groups across
  6 kinds (`params`, `amend`, `slash`, `admit`, `release`, `outcome`).
  Both `build/enginetool` and `build/gaveld` build with `$(CC) -O2`
  (Q-S10-9 (a)); `langc` stays built by TinyCC.
- `test/demo/D1` to `D8` hold the demo (2 bidders using the 2 golden Noir
  proofs, no C generator, Q-S10-19 (a)). `test/gate.sh` checks 4 engine
  load refusals, 8 engine rows, 15 `gaveld` rows and 8 demo rows.
- S9c (before S10) added the T1 step entries `paramsAtT1` and `replayT1`
  with slot images (`domain/t1.lang`, `docs/host/README.md`).
- Next is S11: T5, the JSON report (`docs/REPORT-JSON.md`). `docs/PLAN.md`
  section 12 has the rows S9b to S10. The rest of the state is as at S9b,
  below.

## State at S9b

- S9b makes `admit`, `slash`, `release`, `authorize` and `amendCheck` T1
  entries. The wrappers `admitT1`, `slashT1`, `releaseT1`, `authorizeT1`
  and `amendCheckT1` are in `domain/t1.lang`, with `outcomeT1` (S9a).
- The crypto prelude runs in Wasm as emitted kernels: `feMulC`, `keccakFC`,
  `poseidonPermC`, `ptMulC` and `pairCheckC`. `src/wasm.c` writes the
  kernel functions after the entries. The kernels use a fixed scratch
  area: 4096 bytes, or 65536 bytes in a module with the pairing kernel.
- A T1 entry of S9b has the fixed-slot form. It returns a status: 0 = ok,
  1 = a bound or tag guard, 2 = a law fails. The host reads an out list
  only on the status 0. `docs/host/README.md` gives the layout.
- The eval Amount limit is 256. A closed `Certificate` with more than 1024
  entries gives `REFUSE_BOUND`.
- Next is S9c: `paramsAt` and replay (the Log). `docs/PLAN.md` section 12
  has the rows S8a to S9a. The rest of the state is as at S8, below.

## State at S8

- S8 adds the machine `Word` (uint32, wraps) and its ops `wAdd`, `wSub`,
  `wMul`, `wMulHi`, `wAnd`, `wOr`, `wXor`, `wNot`, `wShl`, `wShr`, `wRotl`,
  `wRotr`, `wLt` and `wEq`, and the literals `0x1fw` and `31w`. A guest
  program that names them gives `REFUSE_WORD`. Only `domain/domain.lang`
  and `langc --kit` may.
- The old bag family `Word` is now `SwapWord`. Its constructors and fields
  keep their names.
- The field is in `domain/domain.lang`: `Fe` (8 Words, Montgomery inside,
  canonical at each boundary), `FeMod`, `frMod`, `fpMod`, the field ops,
  `Fr` and `Fp`. Eval cost: `feMul` 9182 steps, `frInv` 3713353 steps and
  303.4 MiB, under the fuel limit of 20M and the 1 GiB arena.
- The C oracle is `build/cryptotool`. `src/crypto` is a byte copy of
  quorum-lang 8d1a113. The gate evaluates its 424 rows: the Word rows in
  `examples/crypto.lang`, the field rows in `test/crypto/crypto.lang`
  (outside the Wasm set: the lowering refuses `frInv` with `EVAL_DEPTH`).
- `ckks`, `approx`, `approximate`, `float` and `double` are approximate
  words (`REFUSE_APPROX`, an exact name match). No def or binder can take
  them. Use `twice`, not `double`. `block` is a `REFUSE_CLOCK` word.
- A def that calls `feInv` on a concrete modulus costs about 3.3M steps and
  300 MiB at check time. The oracle helpers take the modulus as a binder.
- Next is S8a: Poseidon, keccak-256, `Pt1`, `schnorrCheck`. The rest of the
  state is as at S7, below.

## State at S7

- S7 adds the log to `domain/domain.lang`: `Ballot`, `Ballots`,
  `Amendment`, `authorize`, `amendCheck`, `Entry` (`enAmend`, `enSlash`,
  `enAdmit`), `Log` (`lgNil`, `lgCons`), `append`, `paramsAt`, `Machine`,
  `Verdicts`, `replay` and `slashedOf`.
- The S7 word is `amendCheck`, not `amend`. The DAO prelude has a word
  `amend`, and a domain word with that name gives `REFUSE_NAME`.
- G4 is `appendNilL`, `appendNilR` and `appendAssoc`. G5 is the type of the
  proof field `eaOk` of `enAmend`. An `eaOk` that does not check gives
  `REFUSE_FIXPOINT` (it was `REFUSE_REC`). A time word (now `deadline`,
  `timeout` and `expires` too) gives `REFUSE_CLOCK` (it was `REFUSE_TIME`):
  time is the log height, so use a `Height`. A closed `Ballots` list has at
  most 1024 ballots (`REFUSE_BOUND`).
- A guest program cannot apply `amSucc` to a value that is not a literal
  (`REFUSE_AMOUNT`). `examples/log.lang` uses literal Amounts.
- `Handles` for `admit` come from the Log through `replay`. A release is
  outside the Log. The Log has no bound.
- The rest of the state is as at S6, below.

## State at S6

- S6 adds the sealed bid to `domain/domain.lang`: `Slot`, `Height`, the
  deadline fields of `Params` (`prSlot`, `prStampEnd`, `prRelease` and the
  proof field `prOrder`), `AucID`, `Root`, `Handle`, `Commitment`,
  `Deposit`, `EligibilityProof`, `Sealed`, `SealedBid`, `Reason`,
  `Verdict`, `elgVrf`, `admit`, `slash`, `Opening` and `release`.
- P2 is the proof field `opOk` of `Opening`. P3 is the path law `p3Slash`.
  A guest def that elims, folds or projects a `Sealed` value gives
  `REFUSE_PEEK`, and so does an `opOk` field that does not check. A
  `prOrder` field that does not check gives `REFUSE_DEADLINE`. A closed
  `SealedBids` or `Handles` list has at most 1024 entries
  (`REFUSE_BOUND`).
- `elgVrf` is an ideal check until S8b. `Handles` is an input of `admit`
  until S7. The `Log` and `replay` are S7.
- The rest of the state is as at S5, below.

## State at S5

- S5 adds the committee to `domain/domain.lang`: `Hash`, `Party`,
  `Members`, `Committee`, `Certificate`, `Params`, `checkCert` and
  `outcomeOf`. A `Committee` holds the members, t and f. `Params` holds
  the rule, the reserve, the committee and the amend threshold ta.
- G1 to G3 are `Path` proof fields (`cmSafe`, `cmCensor`, `prFork`). A
  field that does not check gives `REFUSE_SAFETY` (G1: no repeated party
  and f < t), `REFUSE_CENSOR` (G2: t + f <= n) or `REFUSE_FORK` (G3:
  n + f < ta + ta). A closed committee has at most 1024 members
  (`REFUSE_BOUND`).
- `Party` is an abstract key and `checkCert` matches an entry on its
  signer and message, until S8 (the Schnorr check).
- The rest of the state is as at S4, below.

## State at S4

- The code is the Cubical TT kernel of ratify-lang a46d5df (S2) and R0
  from ratify-lang 71f2c22 (S3): `langc` (C99, TinyCC) and its domain in
  `domain/`. The Wasm writer `src/wasm.c` emits no trap form, and
  `test/notraptool.c` checks each built module.
- S4 adds the auction rule to `domain/domain.lang`: `Amount`, `Bids`,
  `Rule`, `Outcome`, `outcome` and the laws A1, A2 and A4. A program uses
  an `Amount` only through `amLe`, `amSelect`, `amMax` and `amMin`
  (`REFUSE_AMOUNT`), and a closed bid list has at most 1024 bids
  (`REFUSE_BOUND`). The kernel signature slot is `DaoOutcome`, not
  `Outcome`.
- At S4, the governance, sealed-bid and crypto layers, the targets and
  `gaveld` were a plan only (T1 and `gaveld` replay mode are now built
  at S10; T2 to T5 and `gaveld` member mode remain planned:
  `docs/PLAN.md` sections 4 to 8 and section 12).

## What gavel-lang is for

Off-chain sealed-bid auctions (first price or second price, a reserve, a
fixed tie-break) under an off-chain t-of-n threshold authority that amends
itself. The checker proves the rule facts before any bid. No program can
have a runtime error: a rejection is a `Verdict` value.

Use sealed-lang for on-chain auctions. Use ratify-lang for a threshold
authority with no auction.

## Build and test

- `make -C <repo> check` runs the gate. Run it serially.
- Tests are in C (host) and in gavel-lang (guest). Do not add a node,
  Python or shell harness.

## Programs

Four C entry points (`langc`, `langc mcp`, `langc serve` built by TinyCC;
`gaveld` built by `$(CC) -O2`, `docs/PLAN.md` section 8.3, Q-S10-9 (a),
Q-S17-1 (a), Q-S18-1 (a)):

- `langc`: the compiler (including `langc fmt`, S15; `langc check --json`,
  S16; `langc explain`, `list-base`, `show-law`, S17).
- `langc mcp`: the authoring MCP server over stdio, built into `build/langc`
  as a subcommand (`docs/MCP.md`, S17).
- `langc serve`: the same five tools over HTTP (`/v1/tools/<tool>`, `/mcp`,
  `/health`) behind x402 v2, built into `build/langc` as a subcommand with
  zero external dependencies (`docs/SERVE.md`, S18).
- `gaveld`: the T1/T4 host that runs a compiled module (replay mode built at
  S10; WRK member mode built at S14c).

## Rules for changes

- No em-dashes or en dashes in any file. The gate refuses them.
- `design/DESIGN.md` section 9 and `design/DIGEST-2606.14939.md` are
  verbatim. Do not edit them.
- Do not add a core type or a core operation that `design/DESIGN.md` does
  not give.
- Do not put a wallet address, a facilitator URL or a key in the repo.
  These are USER inputs.
- Do not run `make check-testnet`, and do not run
  `build/servetool --testnet` with the 3 inputs set. A session sends 0
  requests to a facilitator and 0 public requests (`Q-S18b-4 (a)`), and
  the project does no live run (`Q-S18b-8 (a)`).
- Do not put a hex-prefix wallet address, payment header, signature or
  transaction hash in a doc, a log or a work file (`Q-S18b-5 (a)`). The
  public contract metadata that `docs/SERVE.md` has now is the only
  exception.
