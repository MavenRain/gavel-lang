# Noir relations (T2)

This file specifies the T2 target (`docs/PLAN.md` section 8.2, S12,
Q-S0-9 (a), Q-S0-10 (a), Q-S1-8 (a), Q-S12-1 to Q-S12-9 (a)).
`langc [--kit] noir PROG` checks `PROG`, collects closed `Params`
definitions and writes one Noir library module (`lib.nr`) to stdout,
following ratify-lang `08cfe5d` (S13). It does not lower `PROG`, does not
change `gaveld`, and leaves the S8b fixtures under
`test/noir/{elig,elig2,outcome,share}` untouched (Q-S12-1 (a)).

## Command and exit status

- Form: `build/langc [--kit] noir PROG` (`src/main.c`, `src/front/noir.c`,
  `src/front/noir.h`). `--kit` selects only the check mode; the emitted
  text is identical (the gate runs guest mode).
- `report_params` (`src/front/report.c`, `src/front/report.h`) collects
  top-level `ORIGIN_PROGRAM` definitions of type `Params` whose evaluated
  values decode as closed constructors, in definition order
  (`EVAL_FUEL_STEPS`). Other definitions and undecodable `Params` are
  skipped silently.
- Collect and validate before write: all `Params` definitions are checked
  before the first byte is written. `src/main.c` ignores `SIGPIPE` before
  calling `report_noir` (`IO` diagnostic on failure).
- Exit `0`: complete Noir module written and flushed to stdout.
- Exit `1`: check/eval refusal, `REFUSE_NOIR` (0 bytes on stdout), `OOM`,
  or a write/flush error (`IO`, `"cannot write the Noir text"`; output can
  be partial). Diagnostics go to stderr.
- Exit `2`: usage error (e.g. `langc noir` with no `PROG`) or unreadable
  input file.

## Refusals (REFUSE_NOIR)

`check_param` (`src/front/noir.c`) maps each `Params` name via `n_char`:
`a` to `z` become `A` to `Z`; `A` to `Z`, `0` to `9` and `_` stay
unchanged; all other characters become `_`. Checks run in definition
order; the first failure exits `1` with 0 stdout bytes, naming the later
`Params` definition:

- Name clash: two `Params` definitions share a Noir name:
  `"its Noir name is the Noir name of the Params def '%s'"` (`%s` is the
  earlier definition).
- Range guards: `n < 0 || n > UINT32_MAX`
  (`"its committee size is above the u32 range"`) and
  `t < 0 || t > UINT32_MAX` (`"its threshold is above the u32 range"`).
  Unreachable through unary `Size`, kept as defensive guards.

Gate refusal form: exit `1`, 0 stdout bytes, first stderr line
`langc: REFUSE_NOIR: ...`.

## Constants and Params globals

`NOIR_HEAD` imports `poseidon::poseidon::bn254::hash_2` (circomlib
Poseidon over BN254 `Fr`, OI-8) and defines:

- `hs_msg` domain tags (`Field`): `TAG_LEAF = 3`, `TAG_NODE = 4`,
  `TAG_HANDLE = 5`, `TAG_COMMIT = 6`, `TAG_SECRET = 7`, `TAG_BID = 8`,
  `TAG_SHARE = 10`, `TAG_KEY = 11`, `TAG_CT = 12`. Tag `9` is unused.
- Bounds and fast test profile: `DEPTH: u32 = 8`, `BIDS_M: u32 = 8`,
  `LWE_N: u32 = 8`, `LWE_Q: u128 = 4294967296` (2^32),
  `LWE_B: u64 = 1024` (2^10) (Q-S12-2 (a), Q-S12-7 (a), Q-S13-3 (a)).
- Production CGGI 128-bit TFHE parameters (S13, Q-S13-3 (a), OI-16 closed,
  `docs/TFHE-CIRCUIT.md`): `TFHE_LWE_N: u32 = 918`,
  `TFHE_LWE_Q: u128 = 18446744073709551616` (2^64),
  `TFHE_LWE_B: u64 = 70368744177664` (2^46; fits `n <= 1024` under
  `Delta/2 = 2^58`, keygen `EXTERNAL`).

For each closed `Params` definition `P` in definition order (Q-S12-8 (a)):
`pub global RULE_<P>: u8` (`0` for `firstPrice`, `1` for `secondPrice`),
`pub global RESERVE_<P>: u64`, `pub global N_<P>: u32` (committee size),
and `pub global T_<P>: u32` (threshold). `test/noir/auction.lang` emits
`FP` (`0, 3, 4, 3`) and `SP` (`1, 3, 4, 3`); `test/noir/none.lang` emits
no per-`Params` globals.

## Helpers

Library functions declare no `pub` parameters; each package `main` sets
the public inputs.

- `pub fn hs_msg(t: Field, x: Field, y: Field) -> Field`:
  `hash_2([t, hash_2([x, y])])` (circomlib Poseidon over BN254 `Fr`, OI-8).
- `pub fn merkle_root(leaf: Field, path: [Field; DEPTH], bits: [Field; DEPTH]) -> Field`:
  depth `DEPTH = 8`; asserts `b * (1 - b) == 0` (`0` = left child, `1` =
  right child) and folds `hs_msg(TAG_NODE, left, right)`.
- `pub fn chain<let N: u32>(t: Field, xs: [u64; N]) -> Field`: starts at
  `h = 0` and folds `h = hs_msg(t, h, xs[j] as Field)` for `j = 0..N`.

## Relations

### r_elig

`pub fn r_elig(root_s: Field, hu: Field, cm: Field, rho_u: Field, auc_id: Field, a_u: Field, path: [Field; DEPTH], bits: [Field; DEPTH], tx: Field)`

Publics in `noir/elig/src/main.nr`: `root_s`, `hu`, `cm`; `auc_id` is a
witness (OI-6, OI-37). Computes `c_u = hs_msg(TAG_SECRET, rho_u, 0)` and
`leaf = hs_msg(TAG_LEAF, a_u, c_u)`; asserts
`merkle_root(leaf, path, bits) == root_s`,
`hs_msg(TAG_HANDLE, rho_u, auc_id) == hu`, and
`hs_msg(TAG_COMMIT, tx, c_u) == cm`.

### r_outcome

`pub fn r_outcome<let M: u32>(rule: u8, reserve: u64, auc_id: Field, winner: Field, price: u64, bids_cm: Field, count: u32, handles: [Field; M], amounts: [u64; M])`

Publics in `noir/outcome/src/main.nr` (called with `RULE_FP`,
`RESERVE_FP`, `M = BIDS_M = 8`): `auc_id`, `winner`, `price`, `bids_cm`
(4 publics vs 3 in guest `outcomeVrf`, Q-S12-5 (a), OI-47). Asserts
`rule < 2` and `count <= M`. Over `i = 0..M` (`live = i < count`): lowest
index wins ties (`(i == 0) | (a > top)`); `sec` tracks the second highest
bid with multiplicity; `acc` starts at `auc_id`, folds live bids with
`acc = hs_msg(TAG_BID, acc, hs_msg(TAG_BID, handles[i], amounts[i] as Field))`
(tag 8), and asserts `acc == bids_cm`. Sets
`sale = (count != 0) & (top >= reserve)`, `second = max(sec, reserve)`,
`want = if rule == 0 { top } else { second }`. A sale must have a nonzero
winning handle or price so the pair `(0, 0)` is reserved for `noSale`.
The relation asserts
`winner == if sale { win } else { 0 }`, `price == if sale { want } else { 0 }`
(`noSale = (0, 0)`, Q-S12-6 (a), OI-44).

### r_share

`pub fn r_share<let N: u32>(q: u128, bnd: u64, auc_id: Field, idx: Field, share_cm: Field, a: [u64; N], b: u64, s: [u64; N], e: Field, k: Field, d: u64)`

Publics in `noir/share/src/main.nr` (`LWE_Q`, `LWE_B`, `N = LWE_N = 8`,
OI-16): `auc_id`, `idx`, `share_cm`. Asserts `N <= 65536`, `q >= 2`,
`q <= 2^64`, `bnd < q`, `a[j] < q`, `s[j] < q`, `b < q`, `d < q`.
Centered noise (`|e| <= bnd`): `eb = e + (bnd as Field)`,
`eb.assert_max_bit_size::<65>()`, `(eb as u128) <= 2 * (bnd as u128)`.
Linear equation (Q-S12-7 (a)): `acc = sum a[j] * s[j]`,
`k.assert_max_bit_size::<144>()`, and
`acc + e + (q as Field) == (d as Field) + k * (q as Field)`, where
`k = wrap + 1` so `k >= 0` for honest `e` (`acc < N * q^2 <= 2^144`,
`k * q < 2^208 < p`, and `bnd < q` keeps `acc + e + q > 0`). Commitment:
`key_cm = chain(TAG_KEY, s)` (tag 11),
`ct_cm = hs_msg(TAG_CT, chain(TAG_CT, a), b as Field)` (tag 12), and
`share_cm = hs_msg(TAG_SHARE, hs_msg(TAG_SHARE, auc_id, idx), hs_msg(TAG_SHARE, key_cm, hs_msg(TAG_SHARE, ct_cm, d as Field)))`
(tag 10).

## Packages and KAT files

Four packages under `noir/`, all with `compiler_version = ">=1.0.0"`:
`noir/gavel` (`type = "lib"`, depends on `poseidon` tag `v0.3.0`;
`src/lib.nr` = `langc noir test/noir/auction.lang`, no tests) and bin
packages `noir/elig`, `noir/outcome`, `noir/share` (depend only on
`gavel = { path = "../gavel" }`; hand-written `src/main.nr` plus
generated `src/kat.nr` and `Prover.toml`, 6 KAT files total). The 38
Noir tests are:

- `noir/elig` (7): `honest`, `honest2` (matches S8b `elig2`, `tx = 14`),
  `poseidon_kat`; `should_fail`: `root_bad`, `hu_bad`, `cm_bad`, `bit_2`.
- `noir/outcome` (14): `fp_tie`, `sp_tie`, `sp_second`, `sp_single`,
  `fp_at_reserve`, `no_sale_low`, `no_sale_empty`; `should_fail`:
  `sale_uses_no_sale_encoding`, `tie_late`, `price_bad`, `cm_bad`,
  `count_big`, `rule_2`, `low_as_sale`.
- `noir/share` (17): `share_pos`, `share_neg`, `share_edge`,
  `tfhe_params_in_range` (S13: checks `TFHE_LWE_N/Q/B` against `r_share`
  parameter guards); `should_fail`: `q_1`, `q_big`, `bnd_q`, `a_range`,
  `s_range`, `b_range`, `d_range`, `noise_neg`, `noise_hi`
  (`e = 2^128 - bnd`, isolating `eb.assert_max_bit_size::<65>()`),
  `noise_pos`, `k_wrap`, `eq_bad`, `idx_bad`.

## KAT generator (cryptotool noirkat)

`build/cryptotool noirkat DIR` (`test/cryptotool.c`) writes the 6 KAT
files under `DIR` (exit `0` ok, `1` write error, `2` empty `DIR`). Its
source of truth is the C BN254/Poseidon oracle in `test/cryptotool.c`,
not the S8b Prover files: `elig` builds the `EL_*` vectors and bad rows;
`outcome` builds `H0` to `H3 = hs_msg(5, rho_i, auc_id)` (`rho` 21 to 24,
`auc_id = 1`) and each `bids_cm`; `share` builds `k`, `d`, `key_cm`,
`ct_cm` and `share_cm` at `N = 8`, `q = 2^32`, `bnd = 1024` plus small-`q`
rows. `Field` values print as `0x` + 64 lowercase hex digits
(`fe_put_hex`); `u64`/`u128` print in decimal; every file carries a
do-not-edit header comment.

## Validation

- Offline bytes-only gate (Q-S12-3 (a)): `test/gate.sh` compares bytes
  only next to S8b `noir: 4 golden proofs passed`; local `nargo 1.0.0`
  runs outside the gate.
- Offline `nargo` validation (u3, `nargo 1.0.0`,
  `noirc 1.0.0+275d3ab1a5c916c6ea73e8d6b943f685f574500c`, dead proxies
  `http://127.0.0.1:9`, offline cached `poseidon` tag): 13 steps (`gavel`
  `check`; per bin package `check`, `test --test-threads 2`, `execute`,
  `info`), all exit `0`, 0 warnings, 36/36 tests, peak 248.2 MiB max RSS
  (`share` test), 16.458 s wall / 17.360 s nargo CPU.
- `nargo info` circuit sizes from u3 (expression width not printed by
  `nargo info` 1.0.0; not measured): `elig main` 7595 ACIR / 0 Brillig;
  `outcome main` 10226 ACIR / 17 Brillig; `share main` 13336 ACIR / 8
  Brillig.
- Review validation with the no-sale guard: all four packages pass
  `nargo check`, all 37 tests pass, and all three bin packages produce
  witnesses from their `Prover.toml` files.
- S13 offline `nargo 1.0.0` validation (u3, temp copy, dead proxy): 14/14
  checks exit `0`, 0 warnings, `38/38` tests (elig 7, outcome 14, share 17
  including `tfhe_params_in_range`), 3/3 `execute`, ACIR/Brillig `elig`
  7595/0, `outcome` 10241/17, `share` 13336/8, peak 234 MiB max RSS.
- S8b cross-check (u3): S8b `test/noir/elig/Prover.toml` = `honest`,
  `test/noir/elig2/Prover.toml` = `honest2`, and `noir/elig/Prover.toml`
  = `honest` (9 keys each, 0 mismatches).
- Gate timing (u4 and u7): S12 block alone (`test/gate.sh:682-751`) took
  1.35 s real, 1.29 s CPU (1.09 u + 0.20 s), 183 MB max RSS (< 10 s,
  Q-S12-4 (a)). Full u4 gate: 38 kept lines (`EXIT 0`, 0 failures),
  853.2 s children CPU (within 1080 s budget; S11 close 944.7 s), 948.4 s
  wall, 2109984 kB peak tree RSS, 0 warnings. Full u7 close gate (after
  u6 docs and Q-S12-9 (a)): `EXIT 0`, `CMP rc 0`, 0 warnings, 2831696 kB
  peak tree RSS, 1113.3 s children CPU / 1368.6 s wall (+33.3 s over
  1080 s while two other repo gates ran; cause not measured; USER accepted).

## Rows

`test/gate.sh` (`lines 682 to 751`) checks `build/langc noir` with no
`PROG` (exit `2`), retains S8b `noir: 4 golden proofs passed`, and emits
5 S12 lines:

- `noir rows: 2 checked`: `langc noir` on `test/noir/auction.lang` and
  `test/noir/none.lang` matches `test/noir/auction.nr` and
  `test/noir/none.nr`.
- `noir refusals: 1 checked`: `langc noir` refuses
  `test/noir/refuse/clash.lang` (`aucA`/`auca` -> `AUCA`) with
  `REFUSE_NOIR`, exit `1` and 0 stdout bytes.
- `noir package: 1 checked`: `noir/gavel/src/lib.nr` equals
  `langc noir test/noir/auction.lang`.
- `noir io: 1 checked`: `langc noir` with closed stdout exits `1` with an
  `IO` diagnostic.
- `noir kat: 6 checked`: `build/cryptotool noirkat DIR` matches all 6
  KAT files byte for byte.

## Mutants (S12)

Copy-tree run (u5; C/gate baseline 3.685 s wall, 2.343 s CPU, 176.0 MiB
peak tree RSS).

C and KAT mutants (10/10 testable KILLED, 0 SURVIVED, 2 NOT TESTABLE):
`C1` (`n_char` lower case), `C2` (drop clash check), `C3` (`RULE` 0/1
swap), `C4` (`RESERVE` prints `n`), `C5` (`N`/`T` swap), `C6` (head
before refusal loop), `C7` (ignore write result), `C8` (reverse def
order), `C9` (`noirkat` bid tag 8 to 9), `C10` (`noirkat` `cm` hex off by
one): all 10 KILLED by the S12 gate rows. `C11` (drop `SIGPIPE` block in
`CMD_NOIR`, racy pipe in gate) and `C12` (drop `n`/`t` `u32` bounds,
unary `Size` fits `u32`): NOT TESTABLE.

Noir emitter mutants (26/27 KILLED, 1 SURVIVED, 0 INVALID; real total 27,
recounted from 28 because `r_share` has 13 assert lines):

- Assertion drops `D01` to `D22`: 21 of 22 KILLED (`D01` by `bit_2`;
  `D02` to `D04` by `elig` bad tests; `D05` to `D09` by `outcome` bad
  tests, `D08` by `tie_late`; `D11` to `D22` by `share` bad tests, `D18`
  only by `noise_hi`, `D19` only by `noise_pos`, `D20` by `k_wrap`, `D21`
  by `eq_bad`, `D22` by `idx_bad`).
- Logic mutations `N1` to `N5`: 5 of 5 KILLED (`N1` `a >= top` by ties,
  `N2` `top > reserve` by `fp_at_reserve`, `N3` `second = sec` by
  `sp_single`, `N4` `other = a` by `sp_second`/`sp_single`, `N5` drop
  `+ (q as Field)` by `share_pos`/`share_neg`/`share_edge`).
- Survivor `D10` (`assert(N <= 65536)` in `noir/gavel/src/lib.nr`):
  SURVIVED because all `noir/share` tests use `LWE_N = 8` and no test
  uses `N = 65537`. Whether a `should_fail` test at `N = 65537` fits the
  4 GiB memory and time budget is not measured.

## Open items

- `OI-8`: circomlib Poseidon (width 3, alpha 5, R_F 8, R_P 57),
  `hs_msg(t, x, y) = poseidon2(t, poseidon2(x, y))`, depth 8; S8b tags
  3 to 7 extended at S12 with tags 8, 10, 11 and 12 (tag 9 unused).
- `OI-16`: CLOSED at S13 (`Q-S13-3 (a)`, `docs/TFHE-CIRCUIT.md`). Production
  CGGI 128-bit globals `TFHE_LWE_N = 918`, `TFHE_LWE_Q = 2^64`,
  `TFHE_LWE_B = 2^46` (keygen `EXTERNAL`) are emitted alongside the fast
  test profile `LWE_N = 8`, `LWE_Q = 2^32`, `LWE_B = 2^10`.
- `OI-39`: S8b Groth16 keys in `domain/domain.lang` and `test/noir/`
  stay test-only (fixed phase-2 entropy; stub outcome and share
  circuits); S12 adds the real T2 Noir relations in `noir/`.
- `OI-44`: no guest attestation message for `noSale`; `r_outcome`
  encodes `noSale` as `winner = 0, price = 0` (Q-S12-6 (a)).
- `OI-47` (renumbered from `OI-45` at S12 s7, Q-S12-9 (a)): `noir/outcome`
  exposes 4 publics (`auc_id`, `winner`, `price`, `bids_cm`) while guest
  `outcomeVrf` takes 3 (`auc_id`, `winner`, `price`); kept open for S14
  (S13 did not change guest `outcomeVrf`).
