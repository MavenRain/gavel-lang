# gavel-lang notes for agents

Status: S22 DONE (M0 closed). The TinyCC compiler `build/langc`, the host
runner `build/gaveld`, and 17 verification tools (19 binaries total) are
built.
The domain pins 31 base names (21 types, 10 operations), 31 law rows
(`10 DISCHARGED`, `13 ASSUMED`, `2 AT TARGET`, `6 EXTERNAL`), 5 targets
(T1 Wasm, T2 Noir, T3 TFHE, T4 Bristol/WRK, T5 JSONL), authoring tools
(`check --json`, `fmt`, `explain`, `list-base`, `show-law`), `langc mcp`,
`langc serve` (x402 v2), discovery/funding metadata, and the agent skill.
Slice history is archived in `docs/PLAN.md` section 12 and `docs/STATUS.md`.
The final M0 records are `SPEC.md`, `probe/CAPABILITY.md`, and
`docs/VALIDATION.md`; the token baseline is `docs/TOKEN-BASELINE.md`.

## When to use it

Use gavel-lang for off-chain ZK, FHE, and MPC sealed-bid auctions under
off-chain t-of-n self-amending governance (`arXiv:2606.14939`) with total
zero-trap execution. See the routing table in `README.md` for when to use
`sealed-lang`, `ratify-lang`, or another stack instead, and start from
`skills/gavel-lang/SKILL.md` for guest vs kit mode, refusal repairs, and
the 5 verified guest-mode examples `G1` to `G5`.

## Build and test

- `make build` builds all 19 binaries.
- `make check` runs the full offline gate (`test/gate.sh`, `test/review.sh`,
  `build/fronttool`, `build/pathtool`, `build/metatool --unit`, and
  `check-clang`). Run it serially when recording gate logs.
- `make check-member-full` runs the full loopback WRK member protocol test.
- `make check-baseline` (offline, not in `make check`) checks the 5 Python
  programs (`token outputs: 5 of 5`). The Rust files are not compiled or run.
- `build/metatool --check` verifies `server.json`, `openapi.yaml`,
  `llms.txt`, `funding.json`, and `.github/FUNDING.yml` offline.
- `build/skilltool` verifies `skills/gavel-lang/SKILL.md` quotes and
  command outputs against `examples/skill/` with no shell or temp files.
- Do not run `make check-testnet` or live facilitator calls (`Q-S18b-4 (a)`,
  `Q-S18b-8 (a)`).
- Write tests in C (host) and gavel-lang (guest) only (`Q-S0-25 (b)`). Do
  not add a Node, Python, or shell test harness.

## Rules for changes

- Use pure ASCII. Do not use em dashes (U+2014), en dashes (U+2013), or
  doubled curly braces (`doc-check.pl` must report `0 problem(s)`).
- `design/DESIGN.md` section 9 and `design/DIGEST-2606.14939.md` are
  verbatim. Do not edit them.
- Do not add core types or operations outside `docs/PLAN.md` section 4
  without an explicit ruling.
- Never place a raw hex-prefix wallet address, facilitator URL, private
  key, payment header, signature, or transaction hash in docs, logs, or
  work files (`OI-5`, `Q-S18b-5 (a)`).
- Make 0 live network requests during build, check, or verification
  (`Q-S18b-4 (a)`, `Q-S18b-8 (a)`).
- Unruled design questions stay open in `docs/PLAN.md` section 13.
- C style: `-std=c99 -Wall -Wextra -Wswitch-enum -Werror`, no nested `if`,
  no `else if` chains of 3 or more, and no `switch` on `bool`.

## Tools for agents

- `build/langc check --json FILE`: one RFC 8785 JCS line with diagnostics,
  fix hints, and `10/13/2/6 = 31` law progress counts (`docs/CHECK-JSON.md`).
- `build/langc fmt [--check] FILE`: canonical formatter (one blank line
  between top-level defs; wraps long defs after `:=` with 2-space indent).
- `build/langc explain CODE`, `build/langc list-base`,
  `build/langc show-law [LAW]`: catalog queries (`71` codes, `31` base
  names, `31` law rows).
- `build/langc report`, `noir`, `tfhe`, `bristol`, `build`: targets T5,
  T2, T3, T4, and T1 (`docs/REPORT-JSON.md`, `docs/NOIR-RELATIONS.md`,
  `docs/TFHE-CIRCUIT.md`, `docs/BRISTOL-CIRCUIT.md`).
- `build/langc mcp`: offline stdio MCP server (`2025-11-25`, 5 tools,
  1 MiB line cap, `docs/MCP.md`).
- `build/langc serve`: HTTP/1.1 x402 v2 server (7 routes, flat `$0.01 USDC`
  on Base or Base Sepolia, guest mode with `source` only, `docs/SERVE.md`).
- `build/gaveld`: T1 Wasm trace replay (`gaveld MODULE TRACE`, verified on
  `test/demo/D1.txt` to `D8.txt`) and T4 WRK member mode (`gaveld member`,
  `docs/WRK-PROTOCOL.md`).
- `skills/gavel-lang/SKILL.md`: verified agent skill with `G1` to `G5`.

## Funding and discovery

- Funding: `.github/FUNDING.yml` and `funding.json` (`v1.1.1`).
- Discovery: `llms.txt`, `server.json` (`io.github.MavenRain/gavel-lang`,
  omits `packages` and `remotes` per `OI-49`), and `openapi.yaml` (`3.1.0`).
- MCP Registry submission and any funding campaign are USER-only steps.
