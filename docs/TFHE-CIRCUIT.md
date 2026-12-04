# TFHE compare circuit (T3)

This file specifies the T3 target (`docs/PLAN.md` section 8.3, S13,
Q-S0-11 (a), Q-S1-4 (b), Q-S13-1 to Q-S13-6 (a)). `langc [--kit] tfhe PROG
[--bids M] [--bits W]` checks `PROG`, collects closed `Params` definitions,
builds a balanced Boolean compare circuit for each one, checks the static
bootstrap depth bound (F1), and writes RFC 8785 (JCS) JSON Lines to stdout.
S13 also fixes the production CGGI 128-bit TFHE parameters (`OI-16` closed)
and wires threshold decryption share checks end to end across guest, T1
Wasm (`shareVrfT1`), and `gaveld` (`share`).

## Command and exit status

- Form: `build/langc [--kit] tfhe PROG [--bids M] [--bits W]` (`src/main.c`,
  `src/front/tfhe.c`, `src/front/tfhe.h`). `--kit` selects only the check
  mode; the emitted text is identical (the gate runs guest mode).
- Options:
  - `--bids M`: bid slot count `M` in `2..1024` (default `8`, `TFHE_BIDS_DEF`).
  - `--bits W`: bid bit width `W` in `1..64` (default `16`, `TFHE_BITS_DEF`).
  - Each option may appear at most once with a positive decimal integer (no
    leading zero). Duplicate, missing, out-of-range, or unknown flags exit `2`.
- `report_params` (`src/front/report.c`, `src/front/report.h`) collects
  top-level `ORIGIN_PROGRAM` definitions of type `Params` whose evaluated
  values decode as closed constructors, in definition order
  (`EVAL_FUEL_STEPS`). Other definitions and undecodable `Params` are
  skipped silently.
- Build and validate before write: all circuits are built and checked for
  `REFUSE_DEPTH`, wire shape, and F1 depth before the first byte is written.
  `src/main.c` ignores `SIGPIPE` before calling `report_tfhe` (`IO`
  diagnostic on failure).
- Exit `0`: complete JCS JSON Lines stream written and flushed to stdout.
- Exit `1`: check/eval refusal, `REFUSE_DEPTH` (0 bytes on stdout), `OOM`,
  `INTERNAL`, or a write/flush error (`IO`; output can be partial).
  Diagnostics go to stderr.
- Exit `2`: usage error or unreadable input file.

## Refusals (REFUSE_DEPTH)

Checked for every collected `Params` definition before writing stdout
(exit `1`, 0 stdout bytes, first stderr line `langc: REFUSE_DEPTH: ...`):

- Reserve out of range: `reserve < 0` or `W < 64 && reserve >= 2^W`
  (`"reserve %lld does not fit in %u bid bits"`).
- Gate cap exceeded: `gate_count > TFHE_GATE_MAX` (`65536`,
  `"circuit exceeds 65536 gates"`).

## Gate set, wire model, and constant folding

- Gate ops (`TfheOp`): `AND`, `OR`, `XOR`, `NAND`, `NOR`, `XNOR`, `NOT`.
  Each gate record is `["OP", a, b]` (unary `NOT` repeats its input wire
  `["NOT", a, a]`).
- Input wires (`0 .. inputs - 1`, `inputs = M * (W + 1)`):
  - Slot `s` (`0 .. M - 1`) starts at `base = s * (W + 1)`.
  - Wire `base` is `live[s]` (`1` = slot holds a bid, `0` = absent).
  - Wires `base + 1 + k` (`k = 0 .. W - 1`) hold `bid[s]` LSB-first.
- Gate wires: gate `g` (`0 .. gate_count - 1`) defines wire `inputs + g`
  and may reference only wires `< inputs + g` (strict topological DAG).
- Output wires:
  - `sale`: 1 wire (`1` iff at least one live bid satisfies `bid >= reserve`).
  - `winner`: `idx_bits = clog2(M)` wires LSB-first (`0` on no sale, else
    lowest-index winning slot `0 .. M - 1`).
  - `price`: `W` wires LSB-first (`0` on no sale; `top` for `firstPrice`;
    `max(second_highest, reserve)` for `secondPrice`).
- Constant folding: internal sentinel wires `TFHE_K0` (`0xFFFFFFFE`) and
  `TFHE_K1` (`0xFFFFFFFF`) are folded by `emit_not`, `emit_and`, `emit_or`,
  `emit_xnor`, `emit_mux1`, and `emit_gt_bit` so no sentinel wire appears in
  any emitted gate or output. Because `emit_leaf` masks every payload wire
  with `live[s]`, `c->sale`, `c->winner[k]`, and `c->price[k]` never fold to
  a raw constant sentinel when `M >= 2`.

## Compare circuit construction

- Leaf (`emit_leaf`, slot `s`): `has = live[s]`, `top[k] = AND(live[s],
  bid[s][k])`, `win[k] = bit k of s` (constant folded), `sec[k] = 0`
  (`secondPrice` only).
- Prefix comparator (`emit_gt`, `len` bits): recursive split at
  `mid = len / 2`. Leaf `len = 1`: `gt = AND(a, NOT(b))`,
  `eq = XNOR(a, b)` when needed. Merge: `gt = OR(gt_h, AND(eq_h, gt_l))`,
  `eq = AND(eq_h, eq_l)`.
- Constant comparison (`emit_ge_const`, `a >= k`): returns `1` when `k = 0`,
  else `NOT(emit_gt(k, a))`.
- Balanced tournament tree (`emit_tree`, `count` slots): splits at
  `left_n = count / 2`. Computes `gt = emit_gt(right.top, left.top)` (strict
  `>`, so lower slot index wins ties). `r_wins = AND(right.has,
  OR(NOT(left.has), gt))`, `has = OR(left.has, right.has)`, and 2:1 muxes
  select `top` and `win`. For `secondPrice`, `emit_merge_second` forms
  `cand1 = mux(r_wins, left.top, left.sec)` and `cand2 = mux(r_wins,
  right.sec, right.top)` and takes `sec = max(cand1, cand2)` via `emit_gt`
  and a mux.
- Final stage (`emit_circuit_body`): `ge_res = emit_ge_const(root.top,
  reserve)`, `sale = AND(root.has, ge_res)`, `winner[k] = AND(sale,
  root.win[k])`. For `firstPrice`, `price[k] = AND(sale, root.top[k])`.
  For `secondPrice`, `ge_sr = emit_ge_const(root.sec, reserve)`,
  `p_raw[k] = mux(ge_sr, root.sec[k], bit k of reserve)`, and
  `price[k] = AND(sale, p_raw[k])`.

## Static depth bound proof (F1, Q-S13-2 (a))

In TFHE, `NOT` is an affine negation on a ciphertext with zero noise growth
(bootstrap cost `0`), while every two-input gate (`AND`, `OR`, `XOR`,
`NAND`, `NOR`, `XNOR`) performs one programmable bootstrap (cost `1`). For
wire `w`, `d(w) = 0` for inputs, `d(w) = d(a)` for `NOT(a)`, and
`d(w) = max(d(a), d(b)) + 1` for two-input gates.

Define:

```text
clog2(x) = ceil(log2(x)) for x >= 1, clog2(0) = 0
C(W)     = 1 + 2 * clog2(W)
H        = clog2(M)
d_top(h) = 1 + h * (C(W) + 4)

B(firstPrice, M, W)  = d_top(H) + C(W) + 2
B(secondPrice, M, W) = d_top(H) + 2 * C(W) + 5
```

Proof sketch (also recorded in `src/front/tfhe.h`):

1. `emit_gt` on `len` bits increases depth by at most `C(len)`: base
   `len = 1` adds `1` (`AND`; `NOT` costs `0`, `XNOR` adds `1`); each
   recursive merge adds `2` (`AND` then `OR`) over at most `clog2(len)`
   levels, giving `1 + 2 * clog2(len) = C(len)`.
2. Leaf (`h = 0`): `d(has) = 0`, `d(top) = 1 = d_top(0)`, `d(win) = 0`,
   `d(sec) = 0`.
3. Tournament merge at height `h >= 1` with children of height `<= h - 1`:
   - `d(gt) <= d_top(h - 1) + C(W)`.
   - `d(has) <= h <= d_top(h)`.
   - `d(r_wins) <= max(h - 1, d_top(h - 1) + C(W) + 1) + 1 = d_top(h - 1) + C(W) + 2`.
   - `d(top), d(win) <= d(r_wins) + 2 = d_top(h)` (a 2:1 mux adds depth `2`).
   - For `secondPrice`: by induction `d(child.sec) <= d(r_wins)` (at `h = 1`,
     `0 <= C(W) + 3`; at `h >= 2`, `d_top(h - 1) + C(W) + 2 = d(r_wins)`).
     Hence `d(cand1), d(cand2) <= d_top(h)`, `d(c1_gt) <= d_top(h) + C(W)`,
     and `d(sec) <= d_top(h) + C(W) + 2`.
4. Final stage at root height `H >= 1`:
   - `d(ge_res) <= d_top(H) + C(W)`, `d(sale) <= d_top(H) + C(W) + 1`,
     `d(winner) <= d_top(H) + C(W) + 2`.
   - `firstPrice`: `d(price) <= d(sale) + 1 = d_top(H) + C(W) + 2 = B(firstPrice, M, W)`.
   - `secondPrice`: `d(ge_sr) <= d(root.sec) + C(W) <= d_top(H) + 2 * C(W) + 2`,
     `d(p_raw) <= d(ge_sr) + 2 <= d_top(H) + 2 * C(W) + 4`,
     `d(price) <= d(p_raw) + 1 <= d_top(H) + 2 * C(W) + 5 = B(secondPrice, M, W)`.
5. Constant folding only preserves or lowers wire depth. `check_and_depth`
   verifies the exact DAG depth `c->depth <= c->bound` after construction
   (returning `INTERNAL` if violated), and `build/tfhetool` independently
   recomputes `depth` and `bound`.

## RFC 8785 (JCS) JSON Lines schema

Every line is canonical RFC 8785 JCS JSON (verified by `host/jcs.c` in
`build/tfhetool`) followed by `\n`.

Line 1 (`kind: "program"`, shown indented for readability; emitted as one
canonical JCS line with no whitespace):

```json
{
  "gavel": 1,
  "kind": "program",
  "bids": 8,
  "bid_bits": 16,
  "circuits": 2,
  "gate_max": 65536,
  "tfhe_params": {
    "set": "V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128",
    "keygen": "EXTERNAL",
    "lwe_n": 918,
    "glwe_k": 1,
    "poly_n": 2048,
    "q": "18446744073709551616",
    "q_bits": 64,
    "ks_base_log": 4,
    "ks_level": 4,
    "pbs_base_log": 23,
    "pbs_level": 1,
    "security_bits": 128,
    "share_noise_bound": 70368744177664,
    "share_noise_bound_bits": 46
  }
}
```

Pinned CGGI 128-bit TFHE parameters (`Q-S13-3 (a)`, closes `OI-16`):

- Set: `V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128` over `Z / 2^64`
  (`lwe_n = 918`, `glwe_k = 1`, `poly_n = 2048`, `q = 2^64`,
  `ks_base_log = 4`, `ks_level = 4`, `pbs_base_log = 23`, `pbs_level = 1`,
  `security_bits = 128`).
- Threshold decryption share noise bound: `share_noise_bound = 2^46`
  (`70368744177664`, `share_noise_bound_bits = 46`), leaving headroom for
  up to `n <= 1024` summed shares under `Delta / 2 = 2^58` (`1024 * 2^46 = 2^56 < 2^58`)
  and fitting `r_share`'s `u64` bound.
- Threshold key generation: `EXTERNAL`.
- Also emitted as `TFHE_LWE_N`, `TFHE_LWE_Q`, and `TFHE_LWE_B` in
  `src/front/noir.c` (`noir/gavel/src/lib.nr`) and range-checked by
  `tfhe_params_in_range` in `noir/share/src/main.nr`.

Lines `2 .. circuits + 1` (`kind: "circuit"`), one per closed `Params` def:
`gavel` (`1`), `kind` (`"circuit"`), `name`, `rule` (`"firstPrice"` or
`"secondPrice"`), `reserve`, `bids`, `bid_bits`, `inputs`, `gate_count`,
`nots`, `depth`, `bound`, `sale`, `winner` (array of `clog2(bids)` wire ids),
`price` (array of `bid_bits` wire ids), `gates` (array of `["OP", a, b]`).

## Decryption share checks (Q-S13-4 (a))

- Guest (`domain/domain.lang`, `src/front/check.c`):
  - `DecShare := decShare (dsIdx : Size) (dsCommit : Commitment) (dsProof : ShareProof)`.
  - `DecShares := dsNil | dsCons (dssHead : DecShare) (dssTail : DecShares)`
    with closed-list bound `DEC_SHARE_BOUND = 1024` (`REFUSE_BOUND`, tested
    by `test/check/dec-shares-bound.lang`).
  - `dsHas a idx ds` checks whether `ds` contains an entry with `dsIdx = idx`
    that passes `shareVrf a idx (dsCommit s) (dsProof s)`.
  - `dsCountFrom a members sz0 ds` walks committee indices `0 .. n - 1`,
    counting each distinct valid committee member at most once (out-of-range
    indices and duplicate valid shares cannot inflate the count).
  - `checkShares p a ds` returns `valid` iff `count >= cmT (prCommittee p)`,
    else `invalid badProof`.
  - Five eval rows in `test/crypto/share-check.lang` (`shOk`, `shBadIdx`,
    `shOutRange`, `shEmpty`, `shDup`).
- T1 Wasm (`domain/t1.lang`, `test/ir/t1-rows.txt`):
  - `shareVrfT1 : AucID -> Size -> Commitment -> ShareProof -> Verdict`
    wraps `shareVrf` as a slot entry (`out 2, 592 slot bytes, 45748 locals,
    9868 heap words`, args in `[64, 656)`).
  - Two differential rows, 1 ABI row, 1 IR row, and 1 `enginetool` row.
- Host (`host/gaveld.c`):
  - Adds `KIND_SHARE` (`"share"`, `KIND_COUNT = 7`, span `SH_LO = 64` to
    `SH_END = 656`, standalone record with no state change), calling
    `shareVrfT1` and printing `N share valid` or `N share invalid REASON`.
  - Golden replay case `test/gaveld/share.{txt,want}`.

## Simulator (build/tfhetool) and golden metrics

`build/tfhetool` (`test/tfhetool.c`, compiled with `$(TCC)`) reads one or
more `.jsonl` files, parses each line with `host/jsonin.c`, verifies
canonical RFC 8785 JCS via `host/jcs.c`, checks program and circuit schemas
plus independent depth and F1 bound verification, and evaluates every circuit
in 64-way bit-parallel clear Boolean simulation against an independent
`clear_outcome` oracle:

- Exhaustive over all `2^inputs` bit vectors when `inputs <= 12` (`small2`:
  `1024` vectors per circuit; `small3`: `4096` vectors per circuit).
- Structured edge vectors (empty, all-absent nonzero payloads, single live
  bids around reserve, ties, second-price boundary values, alternating masks)
  plus 512 deterministic xorshift64 random vectors when `inputs > 12`.

Golden files under `test/tfhe/`:

| File | M | W | Circuits | Gate count / NOTs | Depth <= Bound | Sim vectors |
|---|---:|---:|---|---|---|---|
| `auction.jsonl` | 8 | 16 | `fp` (res 3), `sp` (res 3) | `fp` 1180 / 143; `sp` 2607 / 280 | `fp` 47 <= 51; `sp` 59 <= 63 | 581 each |
| `zero.jsonl` | 8 | 16 | `fp` (res 0), `sp` (res 0) | `fp` 1146 / 126; `sp` 2521 / 245 | `fp` 41 <= 51; `sp` 52 <= 63 | 581 each |
| `none.jsonl` | 8 | 16 | none (0) | - | - | 0 |
| `small2.jsonl` | 2 | 4 | `fp` (res 3), `sp` (res 3) | `fp` 58 / 11; `sp` 113 / 22 | `fp` 15 <= 17; `sp` 22 <= 25 | 1024 each (exhaustive) |
| `small3.jsonl` | 3 | 3 | `fp` (res 3), `sp` (res 3) | `fp` 79 / 14; `sp` 157 / 27 | `fp` 22 <= 26; `sp` 29 <= 34 | 4096 each (exhaustive) |

Total simulated in gate: `tfhe sim: 8 circuits, 12564 vectors, 0 mismatches`.

## Gate rows and validation

`test/gate.sh` adds 5 kept S13 lines and 6 `tfhe` usage checks, plus updates
`check refusals` (`193 -> 194`), `t1 rows` (`49/13/8/7 -> 51/13/9/8`),
`engine rows` (`8 -> 9`), and `gaveld rows` (`15 -> 16`):

- `tfhe rows: 5 checked`: `langc tfhe` matches `test/tfhe/{auction,zero,none,small2,small3}.jsonl`.
- `tfhe refusals: 2 checked`: `test/tfhe/refuse/resbig.lang --bits 2` and
  `test/tfhe/auction.lang --bids 1024 --bits 64` exit `1` with 0 stdout bytes
  and `REFUSE_DEPTH`.
- `tfhe io: 1 checked`: `langc tfhe` with closed stdout exits `1` with `IO`.
- `tfhe sim: 8 circuits, 12564 vectors, 0 mismatches`: `build/tfhetool` on
  all 5 goldens.
- `share checks: 5 checked, 0 mismatches`: `langc --kit eval` on
  `test/crypto/share-check.lang`.

Validation records (S13):

- S13 gate block + usage solo (u2): 0 FAIL, `1.90 s` CPU (`2.69 s` real,
  `180.8 MiB` max RSS, well under the 10 s target).
- `OI-45` check-time delta on `test/crypto/crypto.lang` (u2): `0.13 s -> 0.14 s`
  CPU (`+0.01 s`, `192.0 MiB` RSS).
- Offline `nargo 1.0.0` validation (u3, temp copy, dead proxy): 14/14 checks
  exit `0`, 0 warnings, `38/38` tests (elig 7, outcome 14, share 17 including
  `tfhe_params_in_range`), peak `234 MiB`; standalone `build/tfhetool` took
  `0.057 s` CPU (`69.8 MiB`).
- Full u4 gate (`make -B check`, u4c ruling Option (b) switching `test/gate.sh`
  t1 node batches from `--liftoff --no-wasm-tier-up` to `--no-liftoff` because
  Node v23 Liftoff allocates 8.71 GiB compiling `admitT1`): `EXIT 0`, 43 kept
  lines, 0 warnings, `774.1 s` children CPU (within 1080 s budget), `801.1 s`
  wall, `1963536 kB` (`1.87 GiB`) peak tree RSS.
- Full u7 close gate (same `make -B check`, after the u6 docs): `EXIT 0`,
  `CMP rc 0` against the u4 kept lines (`07cae934`, 43 lines), 0 warnings,
  `832.8 s` children CPU (within 1080 s budget), `923.6 s` wall, `1865664 kB`
  (`1.78 GiB`) peak tree RSS.
- Copy-tree mutation suite (u5): `30/30` KILLED, `0` SURVIVED, `0` INVALID
  (`T1..T12` TFHE builder/comparator/depth/refusals/CLI 12/12, with `T3..T8`
  6/6 also independently killed by live `build/tfhetool` simulation; `S1..S5`
  simulator/depth verifier 5/5; `D1..D5` `DEC_SHARE_BOUND`/`checkShares` 5/5;
  `G1..G3` `gaveld` `KIND_SHARE` 3/3; `N1..N5` `noir.c` `TFHE_LWE_*` 5/5,
  with 4/4 out-of-range values also killing `nargo test` `tfhe_params_in_range`).

## Open items

- `OI-16`: CLOSED at S13 (`V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128`,
  `LWE_N = 918`, `Q = 2^64`, `B = 2^46`, keygen `EXTERNAL`).
- `OI-31`: `Sealed` remains the clear guest denotation of the ciphertext and
  shares until S14; S13 adds the T3 TFHE compare circuit and decryption share
  checks.
- `OI-39`: S8b Groth16 keys in `domain/domain.lang` and `test/noir/` remain
  test-only; `shareVrf` / `shareVrfT1` verify against the S8b test `shareVk`.
- `OI-47`: `noir/outcome` 4 publics vs guest `outcomeVrf` 3 publics remains
  open for S14 (S13 did not modify guest `outcomeVrf`).
