# Bristol Fashion Boolean circuits for WRK (T4)

This file specifies the T4 circuit export (`docs/PLAN.md` section 8.2, S14,
Q-S0-12 (b), Q-S1-1 (b), Q-S14-1 to Q-S14-6). `langc [--kit] bristol PROG
[--kind auction|tally] [--params NAME] [--bids M] [--bits W]` checks `PROG`,
selects one closed `Params` definition, builds a pure Free-XOR Boolean circuit
for either auction winner-and-price (`--kind auction`) or governance amendment
tally (`--kind tally`), and writes one KU Leuven Bristol Fashion text circuit
to stdout for the WRK authenticated garbling protocol (Wang, Ranellucci, Katz,
CCS 2017). S14 exports the circuits only; the in-module WRK party program
(`OI-15`, S14b) and `gaveld` member mode (`OI-18`, S14c) are separate slices.

## Command and exit status

- Form: `build/langc [--kit] bristol PROG [--kind auction|tally] [--params NAME]
  [--bids M] [--bits W]` (`src/main.c`, `src/front/bristol.c`,
  `src/front/bristol.h`). `--kit` selects only the check mode; the emitted
  circuit text is identical for programs valid in both modes (programs with
  `Word` literals, such as synthetic large-committee probes with distinct `fe`
  keys, require `--kit` because guest mode refuses `Word` with `REFUSE_WORD`).
- Options:
  - `--kind auction|tally`: circuit kind (default `auction`).
  - `--params NAME`: name of the closed `Params` definition in `PROG`.
    Omitting `--params` succeeds iff `PROG` defines exactly one closed `Params`
    definition; `0` or `>= 2` definitions refuse with `REFUSE_BRISTOL`.
  - `--bids M`: bid slot count `M` in `2..1024` (default `8`,
    `BRISTOL_BIDS_DEF`). Usage error (exit `2`) when `--kind tally`.
  - `--bits W`: bid bit width `W` in `1..64` (default `16`,
    `BRISTOL_BITS_DEF`). Usage error (exit `2`) when `--kind tally`.
  - Each option may appear at most once; `--bids` and `--bits` require a
    canonical positive decimal integer (no leading zero). Duplicate, missing,
    out-of-range, incompatible, or unknown flags exit `2`.
- `report_params` (`src/front/report.c`, `src/front/report.h`) collects
  top-level `ORIGIN_PROGRAM` definitions of type `Params` whose evaluated
  values decode as closed constructors, in definition order
  (`EVAL_FUEL_STEPS`).
- Build and validate before write: the circuit is counted, allocated, built,
  and checked for `REFUSE_BRISTOL` and wire-shape invariants before the first
  byte is written to stdout. `src/main.c` ignores `SIGPIPE` before calling
  `report_bristol` (`IO` diagnostic on failure).
- Exit `0`: complete Bristol Fashion text written and flushed to stdout.
- Exit `1`: check/eval refusal, `REFUSE_BRISTOL` (0 bytes on stdout), `OOM`,
  `INTERNAL`, or a write/flush error (`IO`; output can be partial). Diagnostics
  go to stderr.
- Exit `2`: usage error or unreadable input file.

## Refusals (REFUSE_BRISTOL)

Checked before writing stdout (exit `1`, 0 stdout bytes, first stderr line
`langc: REFUSE_BRISTOL: ...`):

- No closed `Params` definition when `--params` is omitted:
  `"no closed Params definition in program"`.
- Ambiguous `Params` definitions (`count > 1`) when `--params` is omitted:
  `"program defines %u Params; pass --params NAME"`.
- Unknown `--params NAME`: `"unknown closed Params '%s'"`.
- Auction reserve out of range: `reserve < 0` or `W < 64 && reserve >= 2^W`
  (`"reserve %lld does not fit in %u bid bits"`).
- Tally committee size out of range (guard): `n < 1` or `n > 1024`
  (`"committee size %lld out of range 1..1024"`).
- Tally threshold negative (guard): `ta < 0`
  (`"amend threshold %lld is negative"`).
- Gate cap exceeded: `gate_count > BRISTOL_GATE_MAX` (`65536`,
  `"circuit exceeds 65536 gates"`).

## Bristol Fashion format, gate set, and wire model

Standard KU Leuven Bristol Fashion text format (`Q-S14-2 (a)`):

- Line 1: `<num_gates> <num_wires>` (`1 <= num_gates <= 65536`,
  `num_wires = total_inputs + num_gates`).
- Line 2: `<niv> <n_0> ... <n_{niv-1}>` (input value count and bit widths).
- Line 3: `<nov> <o_0> ... <o_{nov-1}>` (output value count and bit widths).
- Line 4: blank line (`\n`).
- Lines `5 .. 4 + num_gates`: pure Free-XOR WRK gate set `{AND, XOR, INV}`
  only (no `EQ`, `EQW`, or `MAND`):
  - `2 1 <a> <b> <out> AND`
  - `2 1 <a> <b> <out> XOR`
  - `1 1 <a> <out> INV`
- Strict topological wire IDs: gate `g` (`0 .. num_gates - 1`) defines wire
  `total_inputs + g` and references only wires `< total_inputs + g`.
- Tail output alignment: the final `total_outputs` wires
  (`num_wires - total_outputs .. num_wires - 1`) carry the circuit outputs in
  order. When the raw output wires are not already at those exact tail IDs,
  `emit_tail_outputs` materializes a lazy constant-0 wire `z = XOR(0, 0)` (at
  most once) and places each output using free `XOR(w, z)`, `XOR(0, 0)`, or
  `INV(z)` gates (0 extra `AND` gates).
- Constant folding (`BRISTOL_K0`, `BRISTOL_K1` sentinels): `emit_inv`,
  `emit_xor`, `emit_and`, `emit_or` (`a ^ (b ^ (a & b))`, 1 AND), and
  `emit_mux1` (`y ^ (s & (x ^ y))`, at most 1 AND) fold compile-time constants
  before emitting gates.

## Auction circuit construction (`--kind auction`)

Matches T3 auction semantics and input/output wire order (`Q-S14-2 (a)`,
`Q-S14-3 (a)`), without modifying `src/front/tfhe.c`:

- Input header: `M` values of width `W + 1` (`total_inputs = M * (W + 1)`).
  Slot `s` (`0 .. M - 1`) starts at `base = s * (W + 1)`: wire `base` is
  `live[s]`, wires `base + 1 + k` (`k = 0 .. W - 1`) hold `bid[s]` LSB-first.
- Output header: `3 1 <clog2(M)> <W>`:
  - `sale` (1 bit): `1` iff at least one live bid satisfies `bid >= reserve`.
  - `winner` (`clog2(M)` bits, LSB-first): lowest winning slot index (law A4),
    or `0` when `sale == 0`.
  - `price` (`W` bits, LSB-first): `top` (`firstPrice`) or
    `max(sec, reserve)` (`secondPrice`), or `0` when `sale == 0`.
- Primitives:
  - 1-AND-per-bit Kolesnikov-Schneider comparator `emit_gt`:
    `c_{k+1} = a_k ^ ((a_k ^ c_k) & (b_k ^ c_k))`, `c_0 = 0` (`<= W` ANDs).
  - Constant threshold `emit_ge_const(a, w, k) = INV(emit_gt(k, a, w))` (folds
    to `K1` when `k == 0`, and trailing zero bits of `k` fold away).
  - Balanced tournament tree `emit_tree` splitting `[lo, lo + count)` at
    `count / 2`: strict `right.top > left.top` preserves lowest-index tie-break
    (A4); `secondPrice` merges candidate second-highest values via
    `emit_merge_second` and clamps against `reserve` via `emit_price_second`.

## Amendment tally circuit construction (`--kind tally`)

Implements guest `authorize` (`sum(votes) >= ta`) with zero count leakage:

- Input header: `n` values of width `1` (`vote[0 .. n - 1]`).
- Output header: `1 1` (single bit `accepted = (sum >= ta)`).
- Column-compression popcount (`compress_column`):
  - Free-XOR full adder `emit_fa` (1 AND, 3 XORs) reduces 3 wires to 1 sum bit
    and 1 carry bit for the next column.
  - Half adder `emit_ha` (1 AND, 1 XOR) reduces a remaining pair of 2 wires.
  - Across all `tally_bits(n) = floor(log2(n)) + 1` columns, the popcount uses
    exactly `n - hw(n)` AND gates (where `hw(n)` is the Hamming weight of `n`),
    followed by `emit_ge_const(sum, cnt_bits, ta)` (`<= tally_bits(n)` ANDs).
- Edge thresholds:
  - `ta > n` (frozen amendments, e.g. `test/bristol/frozen.lang` with `n = 4,
    ta = 5`): emits a single constant-0 gate `2 1 0 0 4 XOR`.
  - `ta == 0`: handled in `emit_tally_body` (`K1`), though unreachable for any
    valid guest `Params` because laws G1, G2, and G3 enforce `ta >= 1`
    (verified in u3: `n = 1, t = 1, f = 0, ta = 0` refuses with `REFUSE_FORK`).

## Verifier and simulator (build/bristoltool) and golden metrics

`build/bristoltool` (`test/bristoltool.c`, compiled with `$(TCC)` and checked
by `make check-clang`, `Q-S14-4 (b)`) parses any Bristol Fashion circuit file
against an explicit CLI spec (`auction firstPrice|secondPrice RESERVE M W FILE`
or `tally N TA FILE`):

- Strict structural and DAG checks on ALL circuits (regardless of input width):
  canonical non-negative decimal tokens, line 1 (`1 <= num_gates <= 65536`),
  line 2 (`niv` and every input bit width, `num_wires == inputs + num_gates`),
  line 3 (exact auction `3 1 clog2(M) W` or tally `1 1` output widths,
  `num_gates >= total_outputs`), blank line 4, exact gate arity (`2 1` for
  `AND`/`XOR`, `1 1` for `INV`), topological output ID `out == inputs + g` and
  operands `< out`, no NUL bytes, trailing newline, and no trailing data after
  gate `num_gates - 1`.
- 64-way bit-parallel exhaustive clear Boolean simulation ONLY when
  `inputs <= 12` (`BF_EXHAUST_MAX_IN = 12`, checking all `2^inputs` vectors
  against independent `clear_outcome` / `check_tally_lane` oracles). Circuits
  with `inputs > 12` run structural verification only (`vectors=0`, per
  `Q-S14-4 (b)`).

Golden files under `test/bristol/` (16 circuits; totals: `7272` gates, `2829`
ANDs, `11042` exhaustive vectors, `150992` bytes, `0` mismatches):

| Golden | Header in / out | Gates | Wires | ANDs | XORs | INVs | AND depth | Vectors | Bytes |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `auction-fp.txt` | `8 x 17` / `3 1 3 16` | 1013 | 1149 | 412 | 583 | 18 | 75 | 0 | 20352 |
| `auction-sp.txt` | `8 x 17` / `3 1 3 16` | 2338 | 2474 | 891 | 1421 | 26 | 92 | 0 | 50580 |
| `zero-fp.txt` | `8 x 17` / `3 1 3 16` | 999 | 1135 | 396 | 589 | 14 | 59 | 0 | 20043 |
| `zero-sp.txt` | `8 x 17` / `3 1 3 16` | 2249 | 2385 | 844 | 1391 | 14 | 76 | 0 | 48593 |
| `small2-fp.txt` | `2 5 5` / `3 1 1 4` | 57 | 67 | 28 | 23 | 6 | 13 | 1024 | 950 |
| `small2-sp.txt` | `2 5 5` / `3 1 1 4` | 120 | 130 | 51 | 55 | 14 | 18 | 1024 | 2062 |
| `small3-fp.txt` | `3 4 4 4` / `3 1 2 3` | 78 | 90 | 37 | 32 | 9 | 17 | 4096 | 1297 |
| `small3-sp.txt` | `3 4 4 4` / `3 1 2 3` | 159 | 171 | 66 | 76 | 17 | 21 | 4096 | 2821 |
| `small2z-fp.txt` | `2 4 4` / `3 1 1 3` | 42 | 50 | 19 | 21 | 2 | 8 | 256 | 701 |
| `small2z-sp.txt` | `2 4 4` / `3 1 1 3` | 70 | 78 | 31 | 37 | 2 | 12 | 256 | 1175 |
| `resmax-sp.txt` | `2 3 3` / `3 1 1 2` | 68 | 74 | 27 | 27 | 14 | 12 | 64 | 1097 |
| `single-fp.txt` | `2 3 3` / `3 1 1 2` | 31 | 37 | 16 | 11 | 4 | 9 | 64 | 506 |
| `tally4.txt` | `4 x 1` / `1 1` | 17 | 21 | 5 | 8 | 4 | 3 | 16 | 275 |
| `tally7.txt` | `7 x 1` / `1 1` | 28 | 35 | 6 | 18 | 4 | 3 | 128 | 470 |
| `tally1.txt` | `1 x 1` / `1 1` | 2 | 3 | 0 | 0 | 2 | 0 | 2 | 37 |
| `tally-frozen.txt` | `4 x 1` / `1 1` | 1 | 5 | 0 | 1 | 0 | 0 | 16 | 33 |

## Gate rows and validation

`test/gate.sh` adds 4 kept S14 lines (47 total kept lines) and 11 `bristol`
usage checks (exit `2`), with no negative parser-test rows (`Q-S14-4 (b)`):

- `bristol rows: 16 checked`: `langc bristol` matches all 16 `test/bristol/*.txt`
  goldens byte for byte.
- `bristol refusals: 5 checked`: `none`, `ambig`, `missing`, `resbig`, and
  `gatecap` exit `1` with 0 stdout bytes and `REFUSE_BRISTOL`.
- `bristol io: 1 checked`: `langc bristol test/bristol/single.lang` with closed
  stdout exits `1` with `IO`.
- `bristol sim: 16 circuits, 11042 vectors, 0 mismatches`: `build/bristoltool`
  on all 16 goldens (structural on all 16, exhaustive on the 12 circuits with
  `inputs <= 12`).

Validation records (S14):

- Solo S14 gate block + usage checks (u2): `0 FAIL`, `2.51 s` CPU (`1.73 s`
  user + `0.78 s` sys, `2.66 s` real, `< 10 s` target), `175.6 MiB` peak RSS;
  S13 solo regression check `0 FAIL`.
- Standalone verification (u3):
  - T3 (`langc tfhe`) vs T4 (`langc bristol`) vs independent Python oracle across
    8 exhaustive small-auction rows (`small2`, `small3`, `small2z`, `resmax`,
    `fp` and `sp`): `10880` vectors, `0` mismatches on all three pairs.
  - `M = 2, W = 64` boundary (4 circuits: `auction-fp/sp`, `zero-fp/sp`, header
    `2 65 65` / `3 1 1 64`): `777`/`1680`/`713`/`1351` gates, `build/bristoltool`
    structural pass rc `0`.
  - Tally `n` scaling under `langc --kit bristol` (`t = 1, f = 0, ta = n / 2 + 1`,
    distinct `fe` keys): `n = 12` exhaustive (`4096` vectors, `0` mismatches,
    `56` gates, `13` ANDs), `n = 13` structural only (`59` gates, `0` vectors),
    `n = 256` (`1271` gates, `263` ANDs, `0.633 s` CPU, `574.0 MiB` RSS,
    structural pass). At `n = 512` and `n = 1024`, checking the synthetic
    committee program fails with exit `1`, `langc: OOM: com: the arena limit is
    reached` (`641.7 MiB` and `698.1 MiB` RSS; which allocation fills the arena
    is not measured). This limit is `OI-48` (`docs/PLAN.md` section 13,
    Q-S14-8 (a)).
- Full u4 gate (`make -B check`): `EXIT 0`, 47 kept lines (s13 43 lines + 4
  bristol lines), `0` failures, `0` warnings, `975.3 s` children CPU (`715.2 s`
  user + `260.1 s` sys, within the `1080 s` budget), `1080.2 s` wall,
  `1279824 KiB` (`1.22 GiB`) peak tree RSS, binaries unchanged.
- Close gate (u7, `make -B check` after the u6 docs): `EXIT 0`, `CMP rc 0`
  against the u4 kept lines (47 lines), `0` failures, `0` warnings, `771.8 s`
  children CPU (`594.9 s` user + `177.0 s` sys, within the `1080 s` budget),
  `799.0 s` wall, `1944528 KiB` (`1.85 GiB`) peak tree RSS, all `build/` files
  byte-identical before and after `make -B`.
- Copy-tree mutation suite (u5): `34/35` KILLED, `1` SURVIVED, `0` BUILD_FAIL,
  `0` GUARD_FAIL (`150.97 s` wall, `123.81 s` children CPU, `182128 KiB` peak
  RSS):
  - `src/front/bristol.c` `B1..B20`: `20/20` KILLED (`16/16` circuit-semantics
    mutants also independently `SIM_KILLED` by unmutated `build/bristoltool`).
  - `src/main.c` `M1..M3`: `3/3` KILLED.
  - `test/bristoltool.c` `V1..V5`, `C1..C5`: `9/10` KILLED, `1` SURVIVED
    (`V4`, weakening `parse_gate_2in` wire-order/DAG rejection guard, which
    survives because `Q-S14-4 (b)` excludes negative parser-test rows from
    `test/gate.sh`).
  - `test/gate.sh` `G1..G2`: `2/2` KILLED.

## Open items

- `OI-15`: WRK party program (base OT, OT extension, authenticated
  preprocessing, garbling, evaluation) is deferred to S14b.
- `OI-18`: `gaveld` member mode (TCP links, OS seed, WRK rows) is deferred to
  S14c.
- `OI-31`: `Sealed` remains the clear guest denotation of the ciphertext and
  shares until S14b (S14 exports the T4 Bristol Fashion circuits; S14b adds the
  in-module WRK party program and share types).
- `OI-47`: `noir/outcome` 4 publics vs guest `outcomeVrf` 3 publics remains
  open after S14 (`Q-S14-5 (a)`).
- `M1`: remains `ASSUMED` (`docs/PLAN.md` section 6 claim counts stay at
  `10 DISCHARGED / 13 ASSUMED / 2 AT TARGET / 6 EXTERNAL = 31 total`,
  `Q-S14-6 (a)`).
