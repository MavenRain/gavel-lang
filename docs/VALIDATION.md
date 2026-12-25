# Validation

M0 close record (S22, 2026-12-10). Host tree: `/Users/oobi/Documents/gavel-lang`
at `b253e4c` (S21) plus the S22 close edits. Slice detail lives in
`docs/PLAN.md` section 12; status lives in `docs/STATUS.md`.

## Toolchain

From `PIN`: TinyCC `0.9.28rc` (`2026-09-04`, `mob@0fb54300`, AArch64
Darwin), node `v23.10.0`, and `wasm-validate` and `wasm-objdump` `1.0.39`.
The host binaries `enginetool`, `gaveld`, `wrktool`, and `membertool` are
built with `$(CC) -O2`. `make check-clang` checks every C source with
`cc -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only`.

## The offline gate

`make check` is the M0 gate. It builds 19 binaries and runs
`test/gate.sh`, `test/review.sh`, `build/fronttool`, `build/pathtool`,
`build/metatool --unit`, and `check-clang`. It uses no external network
(loopback sockets only). The gate prints 97 kept result lines; the S21
close pinned them in the work record and every later run must match them
line for line.

Measured runs of `make -B check` (S21 and the S22 u6 close gate; all
under the 4 GiB fail-closed RSS guard):

| Run | Children CPU | Wall | Peak RSS | Note |
|---|---|---|---|---|
| S21 u4, quiet host | 1253.1 s | 1558.1 s | 1223728 KiB | CPU budget 1380 s |
| S21 u7, load about 20 | 1453.5 s | 1660.2 s | 1511808 KiB | Over budget under load; USER accepted |
| S22 u6, quiet host | 1225.3 s | 1325.5 s | 1348048 KiB | M0 close gate; CPU budget 1380 s |

## Offline targets outside the gate

- `make check-baseline` runs the 5 Python reference programs of the token
  baseline offline and compares their outputs with `langc eval` (`token
  outputs: 5 of 5`; `docs/TOKEN-BASELINE.md`). The 5 Rust reference
  programs are fixed text: they are counted but not run, and their outputs
  were last compared on 2026-12-11.
- `make check-member-full` runs the full loopback WRK member protocol.

## Excluded targets (network or USER key)

- `make check-testnet` needs 3 operator inputs and a live network. The
  live project run is withdrawn (`Q-S18b-8 (a)`); an operator can run it
  with the operator's own inputs (`docs/SERVE.md`).
- `make tokens` needs the USER API key and the network (`OI-50`). The
  committed baseline is the offline estimate of `build/tokcount`.

## S22 close verification

- S22 hand mutants (u4, copy tree outside R): `8 of 8` KILLED (M1..M4
  missing `llms.txt` links to `SPEC.md`, `probe/CAPABILITY.md`,
  `docs/STATUS.md`, `docs/VALIDATION.md`; M5 drop `"SPEC.md"` from
  `LLMS_CORE` in `test/metatool.c`; M6 corrupt `bad-llms-link`; M7 U+2014
  in `SPEC.md`; M8 drop `"2025-11-25"` from `llms.txt`).
- Final `make -B check` close gate (u6, quiet host, 4 GiB fail-closed
  RSS guard): rc 0, guard none, 0 B make stderr, 97 of 97 kept lines
  equal to the S21 pinned lines, 19 binaries (18 byte-equal to S21,
  `build/metatool` rebuilt to its S22 hash), 1225.3 s children CPU
  (946.7 s user and 278.6 s system, inside the 1380 s budget), 1325.5 s
  wall, 1348048 KiB peak tree RSS, `check-clang` 0 warnings.
- `make check-baseline`: rc 0, `token outputs: 10 of 10`, 0 warnings.

## Slice validation (S0 to S22)

One row for each slice of `docs/PLAN.md` section 12 (31 rows). Counts are
the counts that each section 12 row states at its close.

| Slice | Commit | Scope | Gate at close | Mutants |
|---|---|---|---|---|
| S0 | 310e708 | Seed from tcc-wasm, plan, README, AGENTS | gate EXIT 0 | n/a |
| S1 | d71bd96 | USER rulings Q-S1-1..10 recorded in plan | docs only | n/a |
| S2 | e0710d0 | Port ratify-lang Cubical TT kernel | 29 examples, 154 check refusals, 78 evals | 3/3 KILLED |
| S3 | 86c2f30 | R0 total arithmetic, REFUSE_PARTIAL, Wasm back | 30 examples, 33 Wasm, 998 diff cases | 4 KILLED, 2 equivalent |
| S4 | b2da56f | Amount, Bids, Rule, outcome; amount/bid limits | 32 examples, 35 Wasm, 998 diff cases | 5/5 KILLED |
| S5 | 3ba2f05 | Committee, Params, G1 to G3 laws | 34 examples, 37 Wasm, 89 evals | 7/7 KILLED |
| S6 | 1bc4437 | Sealed bids, certified release | 36 examples, 39 Wasm, 104 evals | 8/8 KILLED |
| S7 | ee71607 | Auction log, causal replay, amendments | 37 examples, 40 Wasm, 115 evals | 8/8 KILLED |
| S8 | 904d899 | Machine Word, Fr, Fp, C oracle, REFUSE_APPROX | 38 examples, 424 oracle rows, 1846 diff cases | 5/5 KILLED |
| S8a | ecae020 | Poseidon, keccak-256, Pt1, signed certificates | 501 oracle rows, 42 Wasm, 1910 diff cases | 9/9 KILLED |
| S8b | 3e6e011 | BN254 pairing, Groth16 verification | 537 oracle rows, 4 noir proofs, 192 refusals | 29/29 KILLED |
| S8c | b1f1478 | ChaCha20, seed input, MPC output check | 581 oracle rows, S8b counts otherwise | 7/8 KILLED (M4 unseen) |
| S9a | 179feb7 | Kernel lowered to Wasm, outcome T1 entry | 48 Wasm, 2747 diff cases, 5 golden T1 | 15/17 KILLED |
| S9b | c315d97 | Crypto kernels in Wasm, five T1 entries | gate GREEN, 941.6 s CPU | 40 KILLED, 3 survivors |
| S9c | 36b1bd6 | paramsAt and replay as T1 step entries | 51 Wasm, 4315 diff cases, 12 golden T1 | 11/11 KILLED |
| S10 | 3afbe9b | Wasm engine, gaveld replay mode, demo D1 to D8 | 51 Wasm, 4315 diff, 1568 wasmtime cases | 23/26 KILLED |
| S11 | 343e313 | T5 canonical JSON auction reports | 33 kept lines, 816.7 s CPU | 10/10 KILLED |
| S12 | ab468e6 | T2 Noir relation export | 38 kept lines, 853.2 s CPU | 36/37 testable KILLED |
| S13 | 23cf008 | T3 TFHE compare circuit, F1 depth bound | 43 kept lines, 832.8 s CPU | 30/30 KILLED |
| S14 | c622701 | T4 Bristol Fashion circuits for WRK | 47 kept lines, 771.8 s CPU | 34/35 KILLED |
| S14b | 77bf72c | WRK authenticated garbling | 50 kept lines, 1032.0 s CPU | 28/32 KILLED |
| S14c | 8f47bb4 | gaveld WRK member mode over TCP | 51 kept lines | 15/20 KILLED |
| S15 | 4bcf9a9 | A1 canonical forms, langc fmt | 56 kept lines | 17/17 KILLED |
| S16 | 5a840e3 | A2 langc check --json | 60 kept lines | 14/14 KILLED |
| S17 | 806ca5c | A4 langc mcp, authoring CLI verbs | 69 kept lines | 25/25 KILLED |
| S18 | 2ce08ac | Offline langc serve, x402 v2 routes | 76 kept lines | 12/12 KILLED |
| S18b | 765662c | Offline Base Sepolia test-network row | 84 kept lines | 20/25 KILLED |
| S19 | 1653aa4 | Discovery and funding metadata, metatool | 91 kept lines | 46/55 KILLED |
| S20 | 5b39af5 | Agent skill, skilltool, final README/AGENTS | 95 kept lines, 18 binaries | 39/55 KILLED |
| S21 | b253e4c | A6 token baseline, tokcount, check-baseline | 97 kept lines, 19 binaries | 41/57 KILLED |
| S22 | USER commit | Close: SPEC, CAPABILITY, VALIDATION, B3, final gate | 97 kept lines, 19 binaries, 1225.3 s CPU | 8/8 KILLED |

Notes on the table:

- S3 mutants M5 and M6 are equivalent and are not counted as killed.
- S12: 10/10 C and KAT mutants plus 26/27 Noir mutants; 2 are not
  testable.
- S14b: 28/32 after the rerun (4 expected survivors). The S14 CPU is the
  close gate.
- S9b and S14c to S22 state kept-line totals or CPU only, not example or
  Wasm counts.
