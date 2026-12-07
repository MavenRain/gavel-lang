# WRK authenticated garbling party protocol (T4 part 2)

This file specifies the S14b WRK authenticated garbling party module
(`docs/PLAN.md` section 8.2, S14b, Q-S1-1 (b), Q-S1-2 (b), Q-S14b-1 to
Q-S14b-8). `domain/wrk.lang` compiles under `build/langc --kit build` to a
dedicated WebAssembly MVP module (`wrk.wasm`) with 34 pure per-step functional
exports covering all 5 stages of the Wang-Ranellucci-Katz (CCS 2017) dishonest-
majority maliciously secure multi-party protocol (`2 <= n <= 8`, up to `n - 1`
corrupt members, abort possible per `OI-14`) over S14 Bristol Fashion circuits
(`docs/BRISTOL-CIRCUIT.md`).

S14b closes `OI-15` (WRK cryptographic primitive selection) and `OI-31` (concrete
WRK share types, while keeping `Sealed` untouched for T1 replay per
`Q-S14b-5 (a)`). S14b executes the multi-party protocol over in-memory buffers
through `build/wrktool` (`test/wrktool.c`); S14c adds `gaveld` member mode over
TCP links (`host/wrk_common.{h,c}`, `host/wrk_net.{h,c}`, `host/gaveld.c`,
`test/membertool.c`, Q-S14c-1 to Q-S14c-10) with `getentropy(32)` seeds,
closing `OI-18` and `OI-41`.

## Architecture and R0 boundary

- Dedicated module (`Q-S14b-1 (a)`): `domain/wrk.lang` compiles independently
  via `build/langc --kit build domain/wrk.lang -o wrk.wasm`. `domain/t1.lang`
  and `t1r.wasm` (`7,569,350 B`) are untouched.
- Zero compiler changes: the WRK prelude lives in `domain/domain.lang` (lines
  1967-2932, appended after `checkShares`), reusing the existing BN254 G1
  scalar multiplication kernel (`ptMulC`), Keccak-f[1600] kernel (`keccakFC`),
  and ChaCha20 seed expansion (`sdExpand`).
- Check-time loop gating (`Q-S14b-7 (a)`): internal loops and expansions are
  gated behind 1-constructor `elim` binders (`wrkGateBlk`, `wrkGateW32`,
  `wkpSdExpandSeed`, `wkpSdExpandBlk`), keeping `langc --kit check` fast and
  eliminating beta-duplication in Wasm lowering.
- R0 no-trap verification (`docs/PLAN.md` section 2): `wrk.wasm` is
  `1,859,248 B` (`1.77 MiB`, well under the `8 MiB` `ENGINE_WASM_MAX` cap),
  declares `0` Wasm imports, `44` Wasm functions, `2` linear-memory pages
  (`128 KiB`, `min == max`), max `15,416` declared locals (`wrkBaseOtRecv`),
  and passes `build/notraptool` with `0` traps.
- Zero crypto in the host (`Q-S14b-3 (a)`, `Q-S14b-6 (a)`, `Q-S14c-4 (a)`):
  shared zero-crypto, macro-free `host/wrk_common.{h,c}` provides slot
  marshalling, Wasm wrappers, Bristol parsing, LE helpers, hex parsers,
  `wrk_coin_permute`, and `wrk_zero`; `host/wrk_net.{h,c}` implements single-
  member TCP transport (`gaveld member`) with zero crypto in C; and
  `test/wrktool.c` links `host/wrk_common.c`, `host/engine.c`, and
  `host/wasmread.c` for in-memory multi-party runs (keeping the isolated
  test-only `gf128_mul_ref` reference oracle strictly in `test/wrktool.c`).

## Domain types and WrkCode error surface

Concrete WRK share and output types in `domain/domain.lang` (lines 1967-1993)
are flat records sized for `2 <= n <= 8` (`PeerBlocks` and `PeerBits` hold 8
fixed peer slots, with slots `>= n` ignored and no nested lists):

- `WrkCode`: 7 explicit error constructors (entries return a non-zero code with
  a zeroed payload on any invalid parameter, round, point, MAC, commitment, or
  late flag; they never trap):
  - `0` (`wrkOk`): step succeeded.
  - `1` (`wrkBadParams`): invalid `n` (outside `2..8`), `me >= n`, `peer >= n`,
    `peer == me`, invalid bit (`>= 2`), or invalid index.
  - `2` (`wrkBadRound`): `phase` argument does not match the stage expected by
    the entry.
  - `3` (`wrkBadMessage`): malformed peer message (e.g. Base OT point at
    infinity `(0, 0)`, off-curve `Pt1`, or `peerB == A_me`).
  - `4` (`wrkBadMac`): MAC verification failure, KOS15 correlation check
    failure, non-zero `LaAND` `Phi` sum, or garbled row MAC failure.
  - `5` (`wrkBadCommit`): opening does not match the 256-bit Keccak commitment
    in `wrkLaVerify` or `wrkCoinCombine`.
  - `6` (`wrkLateMessage`): `late` flag non-zero.
- Share types (`OI-31` closed; `Sealed` remains unchanged for T1 replay):
  `Block128` (4 `Word`s), `PeerBlocks` (8 `Block128`s), `PeerBits` (8 `Word`s),
  `ABit` (`abBit`, `abMac : PeerBlocks`, `abKey : PeerBlocks`), `ATriple`
  (`atX`, `atY`, `atZ : ABit`), `GarbledRow` (`grBit`, `grMac0`, `grSlots`),
  `GarbledGate` (`gg00`, `gg01`, `gg10`, `gg11`), `WrkWire` (`wwMask`,
  `wwLabel0`, `wwHat`, `wwActive`), and `Word32` (`m00..m31` for `32x32` bit
  matrix transpose).

## Five-stage WRK protocol

1. **Stage 0: Init (`wrkInit`)**
   - Takes explicit `sd : Seed` (8 `Word`s = 32 B, zero Wasm imports),
     `sid : Block128`, `me : Word`, `n : Word`.
   - Derives the party's 128-bit global MAC key `Delta` (LSB forced to `1` for
     Free-XOR point-and-permute), sub-seeds `seedOt`, `seedPre`, `seedGarb`,
     and Chou-Orlandi Base OT sender keypair `(aSec, aPub = aSec * G,
     aaPub = aSec * aPub)` on BN254 G1 (precomputing `a^2 * G` once per run).
2. **Stage 1: Chou-Orlandi Base OT on BN254 G1 (`wrkBaseOtRecv`, `wrkBaseOtSend`)**
   - For each ordered peer pair `(sender, receiver)` and base-OT bit index
     `bitIdx in 0..127` (choice bit = bit `bitIdx` of receiver's `Delta`), the
     receiver validates `peerA` (on-curve, non-infinity), samples scalar `b`
     via wide 512-bit reduction mod `r` (`0 -> 1`, bias `< 2^-254`), sends
     `B = b * G + choiceBit * peerA`, and derives `keyC = H_ot(..., b * peerA)`.
   - The sender validates `peerB` (on-curve, non-infinity, `peerB != aPub`),
     computes `S0 = aSec * peerB` and `S1 = S0 - aaPub`, and derives
     `key0 = H_ot(..., S0)` and `key1 = H_ot(..., S1)`.
3. **Stage 2: KOS15 correlated OT extension**
   - Column PRG expansion (`wrkOtExtRecvCol`, `wrkOtExtSendCol`, and 4-chunk
     batched `wrkOtExtRecvCol4`, `wrkOtExtSendCol4`) expands each 128-bit Base
     OT seed through `sdExpand` (ChaCha20, 512 bits = 4 chunks per call).
   - Bit-matrix transposition uses `wrkTranspose32` (Hacker's Delight 5-pass
     `32x32` bit transpose; 16 tiled calls transpose a `128x128` block).
   - Correlation check (`wrkGf128Mul`, `wrkOtCheckStep`, `wrkOtCheckVerify`)
     runs over `GF(2^128)` with polynomial `x^128 + x^7 + x^2 + x + 1`
     (reduction constant `0x87w`, LSB-first words) in batches of 4. Data
     batches use the ChaCha20 challenge stream `chi`, drawn after the sender
     receives the OT extension columns. A separate 128-row block follows
     the data chunks and uses independent receiver padding for each sender.
     For those rows, `wrkOtCheckStep` takes `isPadding = 1` and batch indices
     `0..31`, using the polynomial basis so every bit of `xHat` is masked.
     Data batches use `isPadding = 0`.
4. **Stage 3: Authenticated triple preprocessing (`LaAND` / `aAND`, `B = 3`)**
   - `HaAND` (`wrkHaAndSend`, `wrkHaAndRecv`, `wrkHaAndCombine`) computes raw
     authenticated bits and masked cross-terms; public broadcast bits `e_i` are
     XORed into `e_all` and folded back inside Wasm via `wrkABitXorConst`.
   - `LaAND` consistency check (`wrkLaComputeL`, `wrkLaCheckSend`,
     `wrkLaCheckRecv`, `wrkLaCombinePhi`, `wrkCommit`, `wrkLaVerify`) checks
     256-bit Keccak commitments `H_com` and verifies `XOR_j Phi_j == 0`.
   - Commit-and-open coin flipping (`wrkCoinCombine`) derives the Fisher-Yates
     permutation seed `rho` for bucketing `num_ands * B` raw triples into
     buckets of size `B` (default `B = 3`).
   - `wrkBucketStep` verifies all opened `d_k` MACs across peers and combines
     each bucket into one authenticated Beaver triple `ATriple`.
   - `wrkOpenVerify` provides single-peer MAC opening verification (`MAC ==
     keyFromPeer xor bit * Delta`), and `wrkABitXor` / `wrkABitXorConst`
     perform local linear operations on `ABit` shares inside Wasm.
5. **Stages 4 and 5: TCCR garbling, evaluation, and I/O decode**
   - Wire linear ops: Free-XOR (`wrkWireXor`) and Free-INV (`wrkWireInv`,
     flipping the mask share by constant `1` while preserving labels and hat).
   - AND gate preprocessing (`wrkAndPrepare`): verifies opened Beaver mask
     differences `(d, e)` across peers and outputs the 4 authenticated row
     shares `(r00, r01, r10, r11)`.
   - Garbling (`wrkGarbleAnd`, garblers `me >= 1`): computes the 4 garbled rows
     using 1-permutation Keccak `H_garble` padding `grBit`, `grMac0`, and 7
     peer slots (`128.125 B < 136 B` rate).
   - Evaluation (`wrkEvalAnd`, evaluator `me == 0`): unmasks the active row
     selected by `(uHat, vHat)` across fixed parameters `row1..row7` (checking
     slots `1..n-1` and ignoring `>= n`), verifying all `n - 1` MACs and
     returning `wHat` and active wire labels.
   - Input and output opening: `wrkInputMask` (verifies peer mask MACs and
     computes masked wire value `xHat`), `wrkInputLabel` (`l0 xor xHat * Delta`),
     and `wrkOutputDecode` (evaluator verifies garbler output mask MACs and
     recovers clear output bit).
   - `wrkSampleBlock` exposes domain-separated ChaCha20 block sampling so the
     host draws local randomness strictly inside Wasm.

## Domain separation tags

Keccak-f[1600] sponge tags (`keccakFC kcRcs` in `domain/domain.lang`):

| Tag (`Word`) | Helper | Absorbed input | Output |
|---|---|---|---|
| `0x4b570001w` | `wkpHOt` | `tag, sid(4), sender, receiver, bitIdx, A(16), B(16), S(16)` (224 B, 2 blocks) | `Block128` |
| `0x4b570002w` | `wkpHHa` | `tag, sid(4), tripleIdx, sender, receiver, key(4)` (48 B, 1 block) | 1 bit |
| `0x4b570003w` | `wkpHLa` | `tag, sid(4), tripleIdx, sender, receiver, key(4)` (48 B, 1 block) | `Block128` |
| `0x4b570004w` | `wkpCommit` / `wkpLaVerify` / `wkpCoinCombine` | `tag, sid(4), kind, idx, party, val(4)` (48 B, 1 block) | `256` bits (`Block128 x 2`) |
| `0x4b570005w` | `wkpHGarbleState` | `tag, sid(4), garbler, andIdx, pq, lu(4), lv(4)` (64 B, 1 block) | `grBit` + `grMac0` + 7 slots |

ChaCha20 PRF tags (`sdExpand` in `domain/domain.lang` and via `wrkSampleBlock`
in `test/wrktool.c`):

| Tag (`Word`) | Caller | Purpose |
|---|---|---|
| `0x57524b01w` | `wkpInit` | `Delta` + `seedOt` (`ix = 0`), `seedPre` + `seedGarb` (`ix = 1`) |
| `0x57524b02w` | `wkpInit` | Base OT sender scalar `aSec` (`ix = 0`, wide 512-bit mod `r`) |
| `0x57524b03w` | `wkpBaseOtRecv` | Base OT receiver scalar `b` (`ix = peer * 256 + bitIdx`) |
| `0x57524b04w` | `wkpOtPrg`, `wkpOtExt*Col4` | KOS15 OT extension PRG (`tg = 0x57524b04w xor colIdx`) |
| `0x57524b05w` | `wkpOtCheckStep`, `wrktool` | KOS15 challenge stream `chi` (`ix = batchIdx`) and `chiSeed` draw |
| `0x57524b06w` | `wrktool` via `wrkSampleBlock` | Local choice bits `x_i` (`seedPre`) and garbler zero labels `L_{w,0}^i` (`seedGarb`) |
| `0x57524b07w` | `wrktool` via `wrkSampleBlock` | Coin-flip share `rho_i` (`ix = 0`) and Fisher-Yates bucket permutation randomness |
| `0x57524b0aw` | `wrktool` via `wrkSampleBlock` | Receiver padding choices for the KOS15 check (`ix = sender`) |
| `0x57524b10w ^ j` | `wrktool` (`--baseot sample` only) | Deterministic test pair seeds for non-sampled Base OT columns (`Q-S14b-6 (a)`) |

## Module exports (`domain/wrk.lang`, 34 entries)

All 34 pure top-level `def` exports of `domain/wrk.lang`:

- Stage 0: `wrkInit`.
- Stage 1: `wrkBaseOtRecv`, `wrkBaseOtSend`.
- Stage 2: `wrkOtExtRecvCol`, `wrkOtExtSendCol`, `wrkOtExtRecvCol4`,
  `wrkOtExtSendCol4`, `wrkTranspose32`, `wrkGf128Mul`, `wrkOtCheckStep`,
  `wrkOtCheckVerify`.
- Stage 3: `wrkOpenVerify`, `wrkHaAndSend`, `wrkHaAndRecv`, `wrkHaAndCombine`,
  `wrkLaComputeL`, `wrkLaCheckSend`, `wrkLaCheckRecv`, `wrkLaCombinePhi`,
  `wrkCommit`, `wrkLaVerify`, `wrkCoinCombine`, `wrkBucketStep`, `wrkABitXor`,
  `wrkABitXorConst`.
- Stages 4 and 5: `wrkWireXor`, `wrkWireInv`, `wrkAndPrepare`, `wrkGarbleAnd`,
  `wrkEvalAnd`, `wrkInputMask`, `wrkInputLabel`, `wrkOutputDecode`.
- RNG helper: `wrkSampleBlock`.

## Host verifier (`build/wrktool`)

`test/wrktool.c` (2842 lines) compiles to `build/wrktool` with
`cc -std=c99 -O2 -Wall -Werror -Isrc -Ihost` (same flags as `build/enginetool`
and `build/gaveld`, checked by `make check-clang`), linking `host/engine.c` and
`host/wasmread.c`.

Subcommands:

- `build/wrktool kat WRK_WASM`:
  Runs 31 checks (`wrk kat: 31 checked, 0 mismatches`): `wrkGf128Mul` against
  the test-only `gf128_mul_ref` oracle (commutativity, distributivity, exact
  vectors), `wrkTranspose32` (involution and bit-exact transposition), and
  `kat_base_ot` (8 real Chou-Orlandi Base OTs on slots
  `0, 1, 2, 3, 63, 64, 126, 127` with slot 0 keys `k0`, `k1` pinned as a
  regression golden, plus 3 `wrkBadMessage` refusals for infinity `(0, 0)`,
  off-curve `peerA`, and `peerB == A_me`), plus a check of all 128 OT
  padding coefficients and a checked allocation-size test.
- `build/wrktool run WRK_WASM CIRCUIT --n N [--bucket B] [--baseot full|sample] [--seed HEX] [--timing] --in BITSTR`:
  Validates the S14 Bristol Fashion `{AND, XOR, INV}` circuit (strict header,
  single-output gate rows `nout == 1`, topological DAG, no trailing tokens)
  and `--in` bitstring before loading `WRK_WASM` (malformed input exits `1`
  with `malformed circuit` on stderr). Runs `N` isolated `Engine` instances
  (default `--bucket 3`, `--baseot sample`, deterministic base seed XORed with
  `0x57524b00 + i` per party, or 64-hex-char `--seed HEX`), prints the decoded
  output bitstring, and verifies it against clear Bristol simulation.
  - `--baseot full` executes all `N * (N - 1) * 128` real Chou-Orlandi Base
    OTs.
  - `--baseot sample` executes 2 real Base OTs for pairs `(0, 1)` and `(1, 0)`
    at slot `0` and fills the remaining slots via `wrkSampleBlock` for fast
    gate runs (`Q-S14b-6 (a)`).
- `build/wrktool suite WRK_WASM [--full-baseot] [--dir DIR]`:
  Prints `wrk suite: 9 honest, 22 tamper, 0 mismatches` and exits `0` on full
  pass (`1` otherwise):
  - 9 honest cases (`B = 3`, `n = 2, 3, 4`) across `test/bristol/tally4.txt`
    (2 cases), `tally-frozen.txt` (0-AND circuit), `single-fp.txt`,
    `small2-fp.txt` (`noSale`, `firstPrice`, A4 tie-break), and `small2-sp.txt`
    (reserve floor and second-bid pricing), verified against clear auction and
    tally semantics.
  - 22 tamper/error cases verifying exact `WrkCode` aborts with 0 traps:
    `wrkInit` (`n = 1`, `me = n`), Base OT (infinity, off-curve, wrong phase,
    late, `B == A`, sender off-curve), KOS15 (flipped `uCol`, forged `tHat`),
    `LaAND` (flipped `dBit`, bad commit, forged `Phi`), `aAND` bucketing
    (tampered `d_k` MAC plus 1 passing control and 3 per-slot `preproc bad slot
    0..2` checks through `run_preproc_triples_ex`), Beaver `wrkAndPrepare` (bad
    `d` MAC), `wrkEvalAnd` (flipped `grMac0`, flipped `grBit`), `wrkInputMask`
    (bad MAC), and `wrkOutputDecode` (bad MAC).

Note on `wrkOpenVerify`: `test/wrktool.c` resolves `wrkOpenVerify` into
`f->open_verify` and does not call it directly (multi-party openings run inside
`wkpBucketStep`, `wkpAndPrepare`, `wkpInputMask`, `wkpOutputDecode`); direct
`wrkOpenVerify` pinning lives in the `test/gate.sh` differential kat rows
(`0 0` = `wrkOk` for `MAC = K xor b*Delta`, `0 4` = `wrkBadMac` for a changed
MAC word).

## Gate integration and validation records (S14b)

`test/gate.sh` adds one S14b block (lines 944-1032) emitting 3 new kept lines
(`47 + 3 = 50` total kept lines; post-s8 want `W/s14b/gate-s14b-s8-want.txt`):

- `wrk build: 1 module, 0 traps`: builds `domain/wrk.lang` with `--kit` and
  checks R0 via `build/notraptool`.
- `wrk kat: 36 checked, 0 mismatches`: 31 checks from `build/wrktool kat` plus
  5 differential `langc --kit eval` vs `build/enginetool` rows (`wrkGf128Mul`,
  2 pinned `wrkOpenVerify` rows, `wrkCommit`, `wrkTranspose32`).
- `wrk suite: 9 honest, 22 tamper, 0 mismatches`: runs `build/wrktool suite`
  and verifies 2 malformed-circuit refusals (`test/bristol/single.lang` header
  refusal before Wasm load, plus `test/bristol/single-fp.txt` rewritten with a
  2-output gate row refused with exit `1` and `malformed circuit`).

Measured validation records:

- **u2 solo S14b block (pre-s8, `19 tamper`)**: `34.71 s` real, `34.09 s` CPU
  (`33.44 s` user + `0.65 s` sys), `262.8 MiB` max RSS, `0` failures. Per s2b
  USER ruling `(a)`, all 9 honest cases (`B = 3`, `n = 2, 3, 4`), the tamper
  suite, and the real Base OT checks stay in `test/gate.sh` under the `1080 s`
  full-gate CPU budget. After the s8 test-gap additions (`22 tamper`), standalone
  `wrktool kat` took `4.65 s` user + `0.12 s` sys and `wrktool suite` took
  `35.19 s` user + `0.49 s` sys (about `+6 s` CPU over u2; solo block after the
  s8 edits: not measured).
- **u3 standalone verification (`W/s14b/u3-REPORT.md`, PASS)**:
  - Full 128-bit Base OT (`--baseot full`, `B = 3`):
    - `single-fp` (`n = 2`, 256 Base OTs): PASS, `111.42 s` real (`109.63 s`
      CPU), `17.9 MiB` max RSS (`0.424 s/OT`).
    - `small2-fp` (`n = 3`, 768 Base OTs): PASS, `324.31 s` real (`320.35 s`
      CPU), `25.2 MiB` max RSS (`0.413 s/OT`).
    - `tally4` (`n = 4`, 1536 Base OTs): PASS, `673.81 s` real (`644.88 s`
      CPU), `32.3 MiB` max RSS (`0.418 s/OT`).
  - Large party/circuit (`--baseot sample`, `B = 3`): `tally7` (`n = 7`, 3
    cases ~`10 s` each), `auction-fp` (`n = 2` and `n = 3`, 1013 gates / 412
    ANDs, 6 cases vs clear Python oracle), `small2-sp` (`n = 4`) custom
    64-hex seed, and malformed circuit/flag refusals before Wasm load.
  - 5-engine differential check: 34 rows x 5 runs (`langc --kit eval`,
    `enginetool` per-row, `enginetool` batch, `node --no-liftoff` batch,
    `wasmtime 48.0.1` per-row WAT drivers), `0` mismatches, `0` semantic
    failures.
  - `OI-48` `langc` RSS and size audit: `check-wrk` `0.22 s` / `188.0 MiB`,
    `build-wrk` `0.45 s` / `262.9 MiB`, `build-t1` `1.36 s` / `658.6 MiB`,
    `t1.wasm` = `7,569,350 B` (0-byte delta), `n = 256` tally baseline
    (`mem1..mem256`, renamed from S14 `m1..m256` because `m31` is now a
    `Word32` field under rule R4) `0.55 s` real / `0.47 s` CPU / `457.7 MiB`
    max RSS (`1271` gates, `263` ANDs, `27079 B`, 0 mismatches).
- **u4 full gate (pre-s8, `19 tamper`, `W/s14b/u4-REPORT.md`, PASS)**:
  `make -B check` rc `0`, `guard none`, 50 kept lines
  (`W/s14b/gate-s14b-u4-want.txt`), `1032.0 s` children CPU (`827.0 s` user +
  `204.9 s` sys, within the `1080 s` budget), `1068.8 s` wall, `1389008 KiB`
  (`1.32 GiB`) peak tree RSS, `0` FAIL, `0` warnings, binaries byte-identical.
- **u5 copy-tree mutation suite (s7 + s8, `W/s14b/u5-REPORT.md`)**:
  - s7 baseline run (32 mutants, `0` KILLED_BUILD, `0` GUARD_FAIL, `0`
    TREE_DRIFT, sum mutant wall `1750.4 s`, peak tree RSS `272000 KiB` /
    `265.6 MiB`): `23/32` KILLED (`domain/wrk.lang` `W1..W6` 6/6,
    `domain/domain.lang` `D1..D14` 12/14, `test/wrktool.c` `H1..H8` 3/8,
    `test/gate.sh` `G1..G4` 2/4), `9` SURVIVED (5 real test gaps `D3, D7, H1,
    H3, H4` plus 4 expected/equivalent survivors `G3, G4, H7, H8`).
  - s8 rerun after USER ruling `(b)` closed all 5 real test gaps (`D3` slot-0
    Base OT key pin in `kat_base_ot`, `D7` `wrkOpenVerify` output pins in
    `test/gate.sh`, `H1` 2-output Bristol gate row refusal in `test/gate.sh`,
    `H3` + `H4` 3 `preproc bad slot` tamper cases + 1 control via
    `run_preproc_triples_ex`): `5/5` KILLED (`H1` solo, `H3` suite, `H4` suite,
    `D3` kat, `D7` solo; control PASS, `0` guard_fail, `0` tree_drift, peak
    `270672 KiB`), bringing the combined verdict to `28/32` KILLED (the other
    27 mutants were last run at s7 against the s7 tree).
  - Honest survivor and pin disclosures:
    - The `D3` slot-0 Base OT key pin (`k0 = 197465b1 a56dbfc2 311c58d1
      697cf49e`, `k1 = 6cddf77b 0b318e3b a91aa7a0 20d54c16`) is a regression
      golden of the module (deterministic over 2 runs), not an independent
      reference derivation.
    - The 4 remaining survivors are expected: `G3` and `G4` are gate-weakening
      mutants invisible on passing code by design; `H7` (`c.num_in < n` vs
      `!= n`) is equivalent on the fixed tally fixtures; `H8` (`n < 1` vs
      `n < 2` in `wrk_run_protocol`) is masked by `cmd_run` and Wasm
      `wrkValidN` (killed live by `D14`).
- **u7 close gate (`make -B check` after s8 fixes and u6 docs, PASS)**:
  `EXIT 0`, `guard none`, `CMP rc 0` against `W/s14b/gate-s14b-s8-want.txt`
  (50 lines, sha1 `bb06209c`), `0` FAIL, `0` warnings, `0` `mkerr` lines,
  `1042.9 s` children CPU (`831.9 s` user + `211.0 s` sys, within the `1080 s`
  budget), `1089.3 s` wall, `1394608 KiB` (`1.33 GiB`) peak tree RSS (`3844`
  samples, `make maxrss_kb 1392224`), `0` `noir/*/target` leftovers, all 12
  `build/` binaries byte-identical before and after `make -B`.

## S14c `gaveld` member mode and wire protocol

S14c (`Q-S14c-1` to `Q-S14c-10`) adds `gaveld member` (`host/gaveld.c`,
`host/wrk_common.{h,c}`, `host/wrk_net.{h,c}`) driving `wrk.wasm` over TCP
links (TLS supplied by an external proxy per `M2` / `Q-S1-9 (b)`):

- **CLI and topology (`Q-S14c-1 (a)`)**: `build/gaveld member WRK_WASM CIRCUIT
  --me ID --n N --sid HEX --peers LIST --in BITS [--listen HOST:PORT]
  [--bucket B] [--timeout MS]
  [--ready-file PATH] [--seed HEX] [--baseot-fixture FILE]`. Replay mode
  (`argv[1] != "member"`) is byte-identical. For each pair `i < j`, party `i`
  accepts and party `j` dials. Members with `ID < N - 1` must set
  `--listen HOST:PORT`. Using `--listen 127.0.0.1:0` with `--ready-file`
  writes the ephemeral bound address.
- **Entropy (`Q-S14c-3 (a)`, `OI-41`, `M3`)**: default 32-byte OS seed from
  `getentropy(32)` per run; fails closed (stderr + exit `1`, no fallback) on
  error. `--seed HEX` and `--baseot-fixture FILE` (checked-in real Chou-Orlandi
  `BOTF` v1 fixtures in `test/gaveld-member/` verified on `(me, n, sid, delta)`)
  are test-only; production defaults to full real 128-bit Base OT over TCP.
- **Framing and barriers (`Q-S14c-2 (a)`)**: 40-byte LE `GVWK` v1 header
  (`magic = "GVWK"`, `version = 1`, `msg_type` in `HELLO` + 19 WRK types,
  `16 B` `sid`, `phase`, `sender`, `receiver`, `flags = 0`, `seq`,
  `word_count <= 131072`) + flat LE `u64` slot words (upper 32 bits zero).
  Exchanges run under non-blocking `poll()`, enforcing `KOS_U -> KOS_CHI_SEED`
  and LA/Coin commit-before-open barriers; timeout invokes `wrk.wasm` with
  `late = 1`. Secret buffers are cleared by volatile `wrk_zero` on every exit
  path. Platform feature macros (`_DARWIN_C_SOURCE`, `_POSIX_C_SOURCE`) are
  isolated solely to `host/wrk_net.c`.
- **OI-18 output and exit contract (`Q-S14c-1 (a)`, `Q-S14c-2 (a)`)**:
  `ok <BITS>` (party `0`) / `ok` (party `> 0`) exit `0`; `invalid malformed
  lost_link`, `invalid late timeout`, and `invalid malformed <detail>`
  (`bad_frame`, `bad_hello`, `bad_params`, `bad_round`, `bad_message`,
  `bad_mac`, `bad_commit`) exit `0`; local/engine/fixture/entropy fault exits
  `1` (stderr); CLI usage exits `2` (stderr).
- **S14c validation (u3, u4, u5)**:
  - `build/membertool` (`test/membertool.c`, `Q-S14c-8 (a)`): `test/gate.sh`
    adds 1 kept line (`gaveld member: 6 honest, 17 fault, 0 mismatches`; 51
    total kept lines, want `W/s14c/gate-s14c-u4-want.txt` `72a9be77`): 6 honest
    loopback cases (`n = 2, 3, 4`), 14 live-relay OI-18 faults (5 live
    `getentropy(32)` Base OT slot-0 + 9 frame/barrier/MAC/commit), and 3
    CLI/fixture refusals.
  - `make check-member-full` (u3): 4 full 128-bit Base OT TCP runs with live
    `getentropy(32)` (`n = 2` `small2-fp`, `auction-fp`; `n = 3` `small2-fp`,
    `tally-frozen`), `gaveld member full: 4 honest, 0 mismatches` (`522.26 s`
    wall under load).
  - Full u4 gate GREEN (`make -B check`, `Q-S14c-5 (a)` `1320 s` budget):
    `EXIT 0`, `guard none`, 51 kept lines, `1153.2 s` children CPU (`887.5 u +
    265.7 s`, within `1320 s` budget), `1231.3 s` wall, `1313488 KiB`
    (`1.25 GiB`) peak tree RSS, all 7 binary pins byte-identical to u3.
  - Copy-tree mutants (u5, `W/s14c/u5/u5-results.tsv` `39b25dd2`, 20 mutants
    across classes `(a)..(j)`, `CONTROL-PRE`/`CONTROL-POST` PASS, `0` INVALID):
    `15/20` KILLED (`host/wrk_net.c` `11/13`, `host/gaveld.c` `2/2`,
    `host/wrk_common.c` `2/5`), `5` SURVIVED (4 `UNOBSERVABLE`: `M11`
    `getentropy` error path, `M12` `wrk_zero`, `M17` symmetric
    `wrk_coin_permute`, `M18` `call_open_verify` bit under `late = 1`; 1 `GAP`:
    `M04` `check_hello_hdr` magic check accepted per `Q-S14c-10 (a)` since
    `M01` kills `validate_frame_hdr` magic check).

## Open items

- `OI-15`: CLOSED at S14b (Base OT, KOS15 COT, Keccak-256 garbling/TCCR/commit,
  ChaCha20 PRF pinned above).
- `OI-31`: CLOSED at S14b (concrete WRK share types added in
  `domain/domain.lang` and `domain/wrk.lang`; `Sealed` remains untouched for T1
  replay per `Q-S14b-5 (a)`).
- `OI-18`: CLOSED at S14c (`gaveld member` OI-18 output map and exit contract
  pinned above, Q-S14c-1 (a), Q-S14c-2 (a)).
- `OI-41`: CLOSED at S14c (`gaveld member` reads 32-byte OS seed from
  `getentropy(32)` per run and fails closed on error, Q-S14c-3 (a), M3).
- `OI-39`, `OI-47`, `OI-48`: remain open (`OI-48` updated with S14b u3 `langc`
  RSS and `n = 256` tally measurements).
- `M1`, `M3`: remain `ASSUMED`; `M2`: remains `EXTERNAL` (`docs/PLAN.md`
  section 6 counts stay at `10 DISCHARGED / 13 ASSUMED / 2 AT TARGET / 6
  EXTERNAL = 31 total`, `Q-S14c-7 (a)`).
