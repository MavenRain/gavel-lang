# gavel-lang

gavel-lang is a Cubical TT domain-specific language for off-chain ZK, FHE,
and MPC sealed-bid auctions under off-chain t-of-n self-amending
governance (`arXiv:2606.14939`). Every admitted program is total and free
of runtime errors: rejections are explicit `Verdict` values or static
refusal codes. The TinyCC compiler `langc` emits a total zero-import T1
Wasm module replayed by `gaveld` alongside T2 Noir Groth16, T3 TFHE
compare circuits, T4 Bristol Fashion / WRK member MPC, and T5 RFC 8785
JSONL reports. The language comes from `lang-template` with the `tcc-wasm`
host. The license is `MIT OR Apache-2.0`.

Status: S22 DONE (M0 closed). Implemented: the Cubical TT kernel (15 type
formers: 14 DONE, 1 PARTIAL F15), 31 base names (21 types and 10 operations), 31 law
rows (`10 DISCHARGED`, `13 ASSUMED`, `2 AT TARGET`, `6 EXTERNAL`), targets
T1 to T5, `gaveld` replay and WRK member modes, `langc fmt`, `langc check
--json`, `langc mcp`, `langc serve` x402 v2, discovery and funding
metadata, the agent skill `skills/gavel-lang/SKILL.md`, and the S21 token
baseline (`docs/TOKEN-BASELINE.md`). `make build` builds 19 binaries. S22
finalized `SPEC.md`, `probe/CAPABILITY.md`, and `docs/VALIDATION.md`, and
added the B3 candidate milestones M1 to M5 in `docs/PLAN.md` section 9.
See `docs/PLAN.md` and `docs/STATUS.md`.

## What an agent gets

- Static guarantees before bids. Ten of the 31 explicit law rows are
  `DISCHARGED` in `domain/domain.lang` (`P2`, `P3`, `G1` to `G5`, `A1`,
  `A2`, `A4`), with total zero-trap execution; invalid bids, late bids,
  bad proofs, and unauthorized amendments reduce to `Verdict` values or
  compile-time refusal codes.
- Machine-readable diagnostics. `langc check --json` prints one RFC 8785
  JCS line covering `71` coded diagnostics with fix hints
  (`src/front/codes.c`), `16` section-7 refusals, and progress counts
  (`parsed`, `typed`, and `10/13/2/6 = 31`).
- One canonical syntax. `langc fmt [--check]` defines one canonical form,
  idempotent across the 48-file corpus and `G1` to `G5`.
- Local stdio and paid HTTP agent interfaces. `langc mcp` serves 5
  authoring tools over stdio MCP `2025-11-25` with 0 network access
  (`docs/MCP.md`). `langc serve` exposes 7 HTTP/1.1 routes behind x402 v2
  at a flat `$0.01 USDC` on Base or Base Sepolia with 0 external
  dependencies (`docs/SERVE.md`).
- Five verified targets from one specification. T1 zero-import Wasm plus
  `gaveld`, T2 Noir Groth16 (`docs/NOIR-RELATIONS.md`), T3 TFHE Boolean
  compare circuits (`docs/TFHE-CIRCUIT.md`), T4 Bristol Fashion circuits
  and the WRK member protocol (`docs/BRISTOL-CIRCUIT.md`,
  `docs/WRK-PROTOCOL.md`), and T5 RFC 8785 JSONL closed-fact reports
  (`docs/REPORT-JSON.md`).
- Verified worked skill. `skills/gavel-lang/SKILL.md` provides a routing
  table, mode rules, refusal reference, and 5 guest-mode examples (`G1` to
  `G5`) verified byte-for-byte by `build/skilltool` in `make check`.
- Fewer tokens than Python or Rust. The S21 offline estimate for `G1` to
  `G5` is `2.40x` for Python and `3.57x` for Rust over the gavel-lang
  sources (`build/tokcount --estimate`, `docs/TOKEN-BASELINE.md`);
  `make check-baseline` reports `token outputs: 5 of 5` for the Python
  programs. The Rust files are fixed text: they are counted but not run,
  and their outputs were last compared on 2026-12-11.

## When to reach for gavel-lang

| Use gavel-lang when | Use something else when |
|---|---|
| You specify an off-chain sealed-bid auction with ZK eligibility, FHE/MPC clearing, and off-chain t-of-n governance. | The auction lives on-chain in an EVM contract (use `sealed-lang`). |
| You need first-price or second-price clearing with reserves, lowest-index tie-breaks, slashing, and zero runtime errors. | You only need threshold authority or governance without an auction (use `ratify-lang`). |
| You require exact integer arithmetic across FHE (`langc tfhe`), MPC (`langc bristol`), and ZK (`langc noir`). | You need approximate arithmetic (CKKS, floating-point); `gavel-lang` refuses `ckks`, `approx`, `approximate`, `float`, and `double` (`REFUSE_APPROX`). |
| You model protocol progression by deterministic log heights (`Height`), with deadlines ordered in `Params`. | You depend on wall-clock time or host ticks; `gavel-lang` refuses wall-clock names (`REFUSE_CLOCK`). |
| Explicit assumptions and limits are acceptable: outcome reveals winner and price (`OI-10`), WRK MPC has abort without guaranteed output (`OI-14`), and bundled Groth16 keys are test keys (`OI-39`). | You need hidden-winner clearing, guaranteed-output MPC, or audited production Groth16 ceremony keys today. |

## Demo

Compile the T1 Wasm module and replay all 8 offline demo fixtures
(`test/demo/D1.txt` to `D8.txt`, gated by `make check` as
`demo rows: 8 checked, 0 mismatches`):

```sh
build/langc --kit build domain/t1.lang -o /tmp/t1r.wasm
for row in test/demo/D1.txt test/demo/D2.txt test/demo/D3.txt test/demo/D4.txt test/demo/D5.txt test/demo/D6.txt test/demo/D7.txt test/demo/D8.txt; do
  build/gaveld /tmp/t1r.wasm "$row"
done
```

For the pure guest-mode walkthrough of the same scenario (admit, late bid,
bad proof, double-bid slash, authorized release and outcome, amendment to
`firstPrice`, and indexed log replay), see `examples/skill/g5-demo.lang`
and `skills/gavel-lang/SKILL.md`.

## Tools

| Tool | Function |
|---|---|
| `langc check [--json]` | Typechecks a program; `--json` emits one JCS line with diagnostics, fix hints, and `10/13/2/6 = 31` progress counts (`docs/CHECK-JSON.md`). |
| `langc fmt [--check]` | Prints canonical `.lang` syntax; `--check` verifies canonical form with exit 0 and 0 bytes stdout. |
| `langc explain CODE` | Prints the fix hint for any of the 71 diagnostic codes in `src/front/codes.c`. |
| `langc list-base` | Lists the 31 base types and operations with their `domain/domain.lang` line numbers. |
| `langc show-law [LAW]` | Prints all 31 law rows or one row with its proof declarations (`10 DISCHARGED`). |
| `langc eval`, `langc report` | Evaluates closed definitions (`eval`) and emits T5 RFC 8785 JSONL closed-fact reports (`docs/REPORT-JSON.md`). |
| `langc build`, `noir`, `tfhe`, `bristol` | Exports T1 zero-import Wasm, T2 Noir Groth16, T3 TFHE circuits, and T4 Bristol Fashion circuits. |
| `langc mcp` | Offline stdio JSON-RPC 2.0 MCP server (`2025-11-25`, 5 tools, `docs/MCP.md`). |
| `langc serve` | Stateless HTTP/1.1 x402 v2 server (7 routes, `$0.01 USDC`, guest mode with `source` only, `docs/SERVE.md`). |
| `gaveld` | Replays T1 Wasm traces (`gaveld MODULE TRACE`) and runs the T4 WRK member protocol (`gaveld member`, `docs/WRK-PROTOCOL.md`). |
| `build/skilltool` | Offline C99 verifier for `skills/gavel-lang/SKILL.md` quotes and command outputs (`test/skilltool.c`). |
| `build/metatool` | Offline C99 verifier for `server.json`, `openapi.yaml`, `llms.txt`, `funding.json`, and `.github/FUNDING.yml` (`test/metatool.c`). |
| `build/tokcount` | Offline C99 token estimator and table checker for the S21 baseline (`test/tokcount.c`, `docs/TOKEN-BASELINE.md`). |

## Files

| Path | What |
|---|---|
| `design/DESIGN.md`, `design/DIGEST-2606.14939.md` | Verbatim domain specification and paper digest (`arXiv:2606.14939`). |
| `docs/PLAN.md`, `docs/STATUS.md` | Slice plan, 31 base names, 31 law rows, rulings, open items, and status. |
| `AGENTS.md` | Concise operational notes for coding agents. |
| `SPEC.md`, `docs/VALIDATION.md` | Final M0 specification and validation record (S22). |
| `docs/TOKEN-BASELINE.md`, `test/baseline/` | S21 Python and Rust token baseline and its reference programs. |
| `formers/FORMERS.md`, `formers/tcc-wasm.md` | Type formers and their status on the `tcc-wasm` host. |
| `probe/CAPABILITY.md`, `docs/host/README.md` | Host capability probe and TinyCC Wasm host kit docs. |
| `domain/` | `domain.lang` (carriers, ops, laws), `t1.lang` (T1 entries), and `wrk.lang` (T4 WRK party). |
| `src/`, `host/`, `test/` | TinyCC compiler, `gaveld` engine/WRK host, and C/guest test suites. |
| `docs/CHECK-JSON.md`, `docs/MCP.md`, `docs/SERVE.md` | Authoring JSON schema, stdio MCP protocol, and HTTP x402 v2 server spec. |
| `docs/NOIR-RELATIONS.md`, `docs/TFHE-CIRCUIT.md`, `docs/BRISTOL-CIRCUIT.md`, `docs/WRK-PROTOCOL.md`, `docs/REPORT-JSON.md` | Target T2, T3, T4, WRK, and T5 specifications. |
| `skills/gavel-lang/SKILL.md`, `examples/skill/` | Agent skill and 5 verified guest-mode examples `G1` to `G5`. |
| `llms.txt`, `server.json`, `openapi.yaml` | Agent discovery index, MCP Registry manifest (`0.1.0`), and OpenAPI `3.1.0` contract. |
| `funding.json`, `.github/FUNDING.yml` | Funding manifest (`v1.1.1`) and GitHub Sponsors config. |

## Build and test

- `make build` builds all 19 binaries (TinyCC tools plus `$(CC) -O2` host
  binaries `enginetool`, `gaveld`, `wrktool`, and `membertool`).
- `make check` runs the offline gate (`test/gate.sh`, `test/review.sh`,
  `build/fronttool`, `build/pathtool`, `build/metatool --unit`, and
  `check-clang`).
- `make check-member-full` runs the full loopback WRK member check.
- `make check-baseline` runs the offline token baseline check
  (`token outputs: 5 of 5`; not part of `make check`).

`make check-testnet` is operator-only and not part of `make check`; live
project runs are withdrawn (`Q-S18b-8 (a)`).

## Funding

- GitHub Sponsors: `.github/FUNDING.yml` and `funding.json` (`v1.1.1`).
- Paid HTTP endpoints with x402 v2: `docs/SERVE.md` (`$0.01 USDC` on Base
  or Base Sepolia).
- Candidate milestones M1 to M5: `docs/PLAN.md` section 9
  (`Candidate milestones (B3)`). They are candidates only; the USER runs
  any campaign.

## License

MIT OR Apache-2.0. See `LICENSE-MIT` and `LICENSE-APACHE`.
