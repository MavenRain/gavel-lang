# gavel-lang status

The build implements slices S0 to S21 of `docs/PLAN.md` (section 12): the
Cubical TT kernel of ratify-lang a46d5df (a port of permit-lang 3d47120)
with R0 from ratify-lang 71f2c22 and without the affine layer (S2, S3);
the auction domain (S4 to S7); the crypto prelude (S8 to S8c); T1, the
Wasm entries, `gaveld` and the demo (S9a to S10, S14c); T5, the JSON
report (S11); T2, the ZK and TFHE share relations (S12); T3, the FHE
compare circuit (S13); T4, the Bristol circuits and the WRK party program
(S14, S14b); the agent tools `langc fmt`, `langc check --json`, `langc
mcp` and `langc serve` behind x402 (S15 to S18b); the discovery and
funding metadata (S19); the agent skill `skills/gavel-lang/SKILL.md` with
the final `README.md` and `AGENTS.md` (S20); and the token comparison
against Python and Rust with `docs/TOKEN-BASELINE.md` (S21). The gate
builds 19 binaries and has 97 kept lines. S21 is DONE (u7 close gate
GREEN); the USER commit is pending. It does not complete M0. The next and last
slice is S22, the close.

## Implemented

- The front end in `src/front/`: lexer, parser, elaboration and type
  check, evaluation.
- Pi and Sigma types, and the universes up to the largest level. A
  universe above it gives `TYPE_UNIVERSE`.
- The interval, path types and path application `@`. The end check of a
  path gives `PATH_END` (or `PATH_UIP` when the ends are paths).
- Transport, hcomp, Glue and `ua`. The face check of glue gives
  `GLUE_BOUNDARY`.
- Families from `domain/domain.lang`, with indices (former F15), path
  constructors and `fold`.
- The kernel prelude in `domain/domain.lang` (`domain/README.md` lists
  the names). The gavel domain words start at S4.
- The auction rule in `domain/domain.lang` (S4): `Amount` (compare
  `amLe`, select `amSelect`, max `amMax`, second max `amMin`), `Bids`,
  `Rule`, `Outcome` and `outcome`, and the laws A1, A2 and A4 as `Path`
  terms. In a program, any other read of an `Amount` gives
  `REFUSE_AMOUNT`, and a closed bid list with more than 1024 bids gives
  `REFUSE_BOUND`.
- The committee in `domain/domain.lang` (S5): `Hash`, `Party`, `Members`,
  `Committee` (members, t, f), `Certificate`, `Params` (rule, reserve,
  committee, amend threshold ta), `checkCert` and `outcomeOf`, with the
  Size and Sum words `szLe`, `szLt`, `szEq`, `szAdd`, `sAnd`, `sOr`,
  `sNot`, `ptEq`, `hsEq`, `mbLen`, `mbHas` and `mbDistinct`. G1 to G3 are
  `Path` proof fields of `Committee` and `Params`, checked by the kernel
  as types. A field that does not check gives `REFUSE_SAFETY` (G1),
  `REFUSE_CENSOR` (G2) or `REFUSE_FORK` (G3). A closed committee with more
  than 1024 members gives `REFUSE_BOUND`. From S9b, a closed
  `Certificate` with more than 1024 entries gives `REFUSE_BOUND` too
  (Q-S9b-u4a-3, `test/check/bound-cert.lang`).
- The sealed bid in `domain/domain.lang` (S6): `Slot`, `Height`, the
  deadline fields of `Params` (`prSlot`, `prStampEnd`, `prRelease`, and the
  proof field `prOrder`), `AucID`, `Root`, `Handle`, `Commitment`,
  `Deposit`, `EligibilityProof`, `Sealed`, `SealedBid`, `Reason`,
  `Verdict`, `elgVrf`, `admit`, `slash`, `Opening` and `release`. P2 is the
  proof field `opOk` of `Opening`. P3 is the path law `p3Slash` on `slash`.
  A guest def that reads a `Sealed` value, or an `opOk` field that does
  not check, gives `REFUSE_PEEK`. A `prOrder` field that does not check
  gives `REFUSE_DEADLINE`. A closed `SealedBids` or `Handles` list with
  more than 1024 entries gives `REFUSE_BOUND`.
- The log in `domain/domain.lang` (S7): `Ballot`, `Ballots`, `Amendment`,
  `authorize`, `amendCheck`, `Entry` (`enAmend`, `enSlash`, `enAdmit`),
  `Log` (`lgNil`, `lgCons`), `append`, `paramsAt`, `Machine`, `Verdicts`,
  `replay` and `slashedOf`. G4 is `appendNilL`, `appendNilR` and
  `appendAssoc`. G5 is the type of the proof field `eaOk` of `enAmend`: an
  `eaOk` that does not check gives `REFUSE_FIXPOINT`. P3 on the log is
  `p3Replay`. A name from `now`, `block`, `timestamp`, `time`, `clock`,
  `epoch`, `deadline`, `timeout` and `expires` gives `REFUSE_CLOCK`: time
  is the log height. A closed `Ballots` list with more than 1024 ballots
  gives `REFUSE_BOUND`. The S7 word is `amendCheck`, not `amend`, because
  the DAO prelude has a word `amend`.
- The machine `Word` (S8): a uint32 value that wraps, with the ops `wAdd`,
  `wSub`, `wMul`, `wMulHi`, `wAnd`, `wOr`, `wXor`, `wNot`, `wShl`, `wShr`,
  `wRotl`, `wRotr`, `wLt` and `wEq`, and the literals `0x1fw` and `31w`
  (`LEX_WORD_RANGE` above 0xffffffff). A guest program that names the
  type, an op or a literal gives `REFUSE_WORD`; only `domain/domain.lang`
  and `langc --kit` may. The old bag family `Word` is now `SwapWord`.
  `Word` lowers to Wasm i32 ops (`examples/crypto.lang`).
- The field (S8): `Fe` (8 Words, Montgomery form inside, canonical at each
  boundary), `FeMod`, `frMod`, `fpMod`, `feAdd`, `feSub`, `feMul`,
  `feToMont`, `feFromMont`, `fePow`, `feInv`, `Fr` and `Fp`. The C oracle
  is `build/cryptotool` (`src/crypto` from quorum-lang 8d1a113). It prints
  581 rows (424 at S8, 501 at S8a, 537 at S8b), and `test/gate.sh` evaluates each one
  (`test/crypto/crypto.lang` holds the field rows and the S8a rows,
  outside the Wasm set). A declaration or a name `ckks`, `approx`,
  `approximate`, `float` or `double` gives `REFUSE_APPROX`.
- The crypto prelude part 1 (S8a, Q-S8a-1 (a) to Q-S8a-10 (a)):
  keccak-256 (`keccakF`, `kcChallenge`), Poseidon circomlib t=3 on Fr
  (`poseidon2`; the round constants and the MDS values are data in
  `domain/domain.lang`), the G1 curve `Pt1` (`ptMul`) and
  `schnorrCheck`. The C builtins `feMulC` and `ptMulC` compute the field
  multiply and the scalar multiply. The guest `feMul` and `ptMul` stay
  the spec, and Wasm runs the spec. `hsMsg t x y` is poseidon2(t,
  poseidon2(x, y)). `Hash` holds an Fe tag (`hsOf` makes one from a
  `Size`), `Party` holds a `Pt1` key, and each certificate entry holds a
  signature (`ctR`, `ctS`). `ctHas` runs `schnorrCheck` on the entries of
  the signer. `szPair` and `szTri` are out. The fixtures (`fxKey1` to
  `fxKey5` and the signed entries) come from `build/cryptotool fixtures`.
  The kernel adds the open `wEq` rule, the sealed defs `hsMsg` and
  `schnorrCheck`, and the memo of closed sealed applications
  (`docs/PLAN.md` section 8.1). The `build/cryptotool` self-check
  verifies the Schnorr rows with the C `sc_verify`.
- The crypto prelude part 2 (S8b, Q-S8b-1 (a) to Q-S8b-20 (a)): the BN254
  pairing and the Groth16 verifier. `pairCheckC` is the C pairing check
  (a kit builtin). It also checks that each point is on its curve and
  that each G2 point is in the subgroup. The guest tower, Miller loop and
  final exponentiation (`pairCheck`) are the spec.
  `test/crypto/pair-spec.lang` compares the spec with the C oracle (16
  rows). `g16Verify vk pubs a b c` is the Groth16 check (sealed): the
  canonical checks, the MSM of the publics with `ptMulC`, then one
  `pairCheckC` on 4 pairs. `EligibilityProof` is `elgProof (epA : Pt1)
  (epB : Pt2) (epC : Pt1)`, and `elgVrf` runs `g16Verify eligVk` on the
  root, the handle and the commitment. `outcomeVrf` and `shareVrf` do the
  same for `OutcomeProof` and `ShareProof` with `outcomeVk` and
  `shareVk`. The keys are domain data. `test/noir/` holds 4 golden proofs
  (`elig`, `elig2`, `outcome`, `share`) of Noir circuits: the eligibility
  circuit is Alg 2 of the paper, and the outcome and share circuits are
  stubs. The gate is offline: it does not run the generation tools.
  `build/cryptotool noir NAME DIR` checks a golden proof in C and prints
  its def lines, and `test/crypto/g16.lang` has 18 rows for the guest
  verifier. `examples/sealed.lang` and `examples/log.lang` use the golden
  statements. Each declaration has a fresh fuel of 40000000 steps.
- The state and history part of the kernel (`state`, `REFUSE_STATE`,
  `REFUSE_HISTORY_WRITE`), byte equal to a46d5df (Q-S2-4 (a)).
- R0 (`docs/PLAN.md` section 2): the Nat operations are total, and a
  partial kit word gives `REFUSE_PARTIAL`.
- The crypto prelude part 3 (S8c, Q-S8c-2 to Q-S8c-5): ChaCha20 of RFC
  8439 as guest defs over `Word` (`ccQr`, `ccBlock`, `ccBlockOf`), the
  family `Seed` (8 Words) and `sdExpand sd tag ix`: one block of 16 Words
  with the seed as the key, the block index as the counter and the nonce
  (tag, 0, 0). `ccGate` keeps a block stuck at check time while the first
  seed word is open. `test/crypto/chacha.lang` compares the defs with the
  C oracle (34 rows; the known answers are from RFC 8439). `outcomeAtt c a
  h p cs` is the MPC output check: the certificate must have a signature
  of each member of the committee on the outcome message of the auction,
  the winner handle and the price. `test/crypto/att.lang` has its 10 rows.
  It rejects noncanonical winner handles, so signatures cannot authorize
  a different handle with the same modular hash.
- The IR lowering (`src/front/lower.c`, `src/ir.h`) and the Wasm writer
  `src/wasm.c`. The writer emits no trap form; `test/notraptool.c` checks
  each built module. The entry sets a Flag argument above 1 to 1.
- S9a: the host form. The lowering makes `Amount` and `Size` words and
  lowers a run-time `elim`, a bounded walk, list parameters and out
  words. `domain/t1.lang` has the entry `outcomeT1`.
- S10: the own C99 Wasm engine (`host/engine.c`, `host/engine.h`,
  `host/wasmread.c`, `host/wasmread.h`, ported from ratify-lang 08cfe5d
  with the 4 i64 ops and 8 MiB / 16384-page bounds), `build/enginetool`,
  `build/gaveld` in replay mode (`host/gaveld.c`, sparse `B:H,...` hex
  records across 6 kinds `params`, `amend`, `slash`, `admit`, `release`
  and `outcome`) and the demo D1 to D8 in `test/demo/` (2 bidders using
  the 2 golden Noir proofs, Q-S10-1 to Q-S10-23).
- S11: T5, the JSON report (`docs/REPORT-JSON.md`, Q-S11-1 to Q-S11-8
  (a)): `langc [--kit] report PROG` (`src/front/report.c`,
  `src/front/report.h`) over the RFC 8785 (JCS) JSON layer
  (`src/jsonout.{c,h}`, `host/jsonin.{c,h}`, `host/jcs.{c,h}`, ported
  from ratify-lang 08cfe5d), with 5 rows in `test/report/` (4 golden
  files plus `refused.lang`), `build/reporttool` (`test/reporttool.c`, 3
  write-error rows) and `build/jsontool` (`test/jsontool.c`, 5 escape
  rows). Mutants (u5): 10 of 10 KILLED.
- S12: T2, the Noir relation export (`docs/NOIR-RELATIONS.md`, Q-S12-1 to
  Q-S12-9 (a)): `langc [--kit] noir PROG` (`src/front/noir.c`,
  `src/front/noir.h`, sharing `report_params` in `src/front/report.c`)
  writes one Noir library module (`lib.nr`, ratify-lang `08cfe5d` S13
  form) with `RULE_`/`RESERVE_`/`N_`/`T_` globals per closed `Params`
  definition and `r_elig`, `r_outcome` (`bids_cm` 4th public OI-47,
  `noSale = (0, 0)` OI-44) and `r_share` (LWE test defaults OI-16),
  `REFUSE_NOIR` on name clashes or `u32` range overflow, four packages
  under `noir/{gavel,elig,outcome,share}` (37 offline `nargo 1.0.0`
  tests, 0 warnings), `build/cryptotool noirkat DIR` (6 KAT files), and
  5 bytes-only gate rows (`test/noir/`). Mutants (u5): C/KAT 10/10
  testable KILLED + 2 NOT TESTABLE (`C11`, `C12`); Noir emitter 26/27
  KILLED, 1 SURVIVED (`D10` `assert(N <= 65536)` in `lib.nr`).
- S13: T3, the TFHE Boolean compare circuit export, static depth bound
  (F1), and threshold decryption share checks (`docs/TFHE-CIRCUIT.md`,
  Q-S13-1 to Q-S13-6 (a)): `langc [--kit] tfhe PROG [--bids M] [--bits W]`
  (`src/front/tfhe.c`, `src/front/tfhe.h`, `src/main.c`) emits RFC 8785
  JCS JSON Lines with pinned CGGI 128-bit parameters (`OI-16` closed,
  keygen `EXTERNAL`, also emitted as `TFHE_LWE_N/Q/B` in `src/front/noir.c`
  and checked by `tfhe_params_in_range` in `noir/share/src/main.nr`, 38
  offline `nargo 1.0.0` tests, 0 warnings), balanced tournament tree and
  prefix comparator, static depth bound `B(rule, M, W)`, and `REFUSE_DEPTH`
  on reserve overflow or `gate_count > 65536`; `build/tfhetool`
  (`test/tfhetool.c`) independently verifies JCS/schema/depth and runs
  64-way bit-parallel clear simulation (8 circuits, 12564 vectors, 0
  mismatches); guest `DecShare`/`DecShares` (`DEC_SHARE_BOUND = 1024` in
  `src/front/check.c`) and `checkShares` (`test/crypto/share-check.lang`,
  5 evals), T1 `shareVrfT1` (`domain/t1.lang`, 592 slot bytes `64..656`),
  and `gaveld` `KIND_SHARE` (`host/gaveld.c`, `test/gaveld/share.{txt,want}`).
  `test/gate.sh` t1 node batches switch from `--liftoff --no-wasm-tier-up`
  to `--no-liftoff` (u4c Option (b) ruling, superseding S9b D-u5-3).
  Mutants (u5): 30 of 30 KILLED, 0 SURVIVED.
- S14: T4, the Bristol Fashion Boolean circuit export for WRK
  (`docs/BRISTOL-CIRCUIT.md`, Q-S14-1 to Q-S14-6): `langc [--kit] bristol
  PROG [--kind auction|tally] [--params NAME] [--bids M] [--bits W]`
  (`src/front/bristol.c`, `src/front/bristol.h`, `src/main.c`) emits KU
  Leuven Bristol Fashion `{AND, XOR, INV}` circuits for auction
  winner-and-price (T3 semantics, 1-AND-per-bit Kolesnikov-Schneider
  comparator and Free-XOR mux, A4 tie-break, `secondPrice` reserve floor)
  and governance amendment tally (`(n - hw(n))`-AND column-compression
  popcount for `sum >= ta`, `ta > n` single constant-0 gate), with lazy
  `zero = XOR(0, 0)` tail alignment and `REFUSE_BRISTOL` before stdout;
  `build/bristoltool` (`test/bristoltool.c`) runs strict format/DAG
  verification on all circuits plus 64-way bit-parallel exhaustive clear
  simulation when `inputs <= 12` (`Q-S14-4 (b)`, 16 goldens under
  `test/bristol/`: 7272 gates, 2829 ANDs, 11042 vectors, 150992 bytes, 0
  mismatches; u3 T3 vs T4 vs Python oracle 10880 exhaustive vectors, 0
  mismatches). Mutants (u5): 34 of 35 KILLED, 1 SURVIVED (`V4` weakened
  `parse_gate_2in` DAG rejection guard, deliberate test gap under
  `Q-S14-4 (b)` no negative parser rows).
- S14b: T4 part 2, the in-module WRK authenticated garbling party program
  (`docs/WRK-PROTOCOL.md`, Q-S14b-1 to Q-S14b-8, closing `OI-15` and `OI-31`,
  updating `OI-41`): WRK prelude and concrete share types (`WrkCode`,
  `Block128`, `PeerBlocks`, `PeerBits`, `ABit`, `ATriple`, `GarbledRow`,
  `GarbledGate`, `WrkWire`, `Word32`) in `domain/domain.lang` (lines 1967-2932,
  `Sealed` untouched for T1 replay, check-time loop gating
  `wrkGateBlk`/`wrkGateW32`); dedicated `domain/wrk.lang` module (`1,859,248 B`,
  34 pure exports, `0` Wasm imports, `44` Wasm functions, `2` Wasm pages,
  `build/notraptool` `0` traps, `domain/t1.lang` unchanged at `7,569,350 B`)
  implementing Stage 0 init, Stage 1 Chou-Orlandi Base OT on BN254 G1 (`ptMulC`
  + `keccakFC`), Stage 2 KOS15 COT (4-chunk `sdExpand` ChaCha20 PRG, `32x32`
  tiled transpose, `GF(2^128)` check), Stage 3 `LaAND`/`aAND` + coin-flip
  bucketing `B = 3`, and Stages 4-5 TCCR garbling/eval/I/O decode;
  `build/wrktool` (`test/wrktool.c`, `cc -std=c99 -O2 -Wall -Werror`,
  `make check-clang` 0 warnings, zero crypto in C except test-only
  `gf128_mul_ref` in `kat`) with `kat`/`run`/`suite`. Standalone u3 PASS: full
  128-bit Base OT (`--baseot full`, `B = 3`) on `single-fp` (`n = 2`,
  `111.42 s`), `small2-fp` (`n = 3`, `324.31 s`), `tally4` (`n = 4`,
  `673.81 s`, `~0.42 s/OT`); `tally7` (`n = 7`), `auction-fp` (`n = 2, 3`),
  custom seed, malformed refusals before Wasm load; 34 rows x 5 engines 0
  mismatches. Mutants (u5, 32 mutants, `0` KILLED_BUILD, `0` GUARD_FAIL, `0`
  TREE_DRIFT): s7 `23/32` KILLED (`W1..W6` 6/6, `D1..D14` 12/14, `H1..H8` 3/8,
  `G1..G4` 2/4), then s8 ruling `(b)` closed all 5 real test gaps (`D3` slot-0
  Base OT key pin in `kat_base_ot`, which is a regression golden rather than an
  independent derivation; `D7` pinned `wrkOpenVerify` gate rows; `H1` 2-output
  gate row refusal; `H3`/`H4` `preproc bad slot 0..2` tamper cases -> `22
  tamper`), rerun `5/5` KILLED (`28/32` combined; the 4 remaining survivors
  `G3, G4, H7, H8` are expected; the other 27 mutants were last run at s7).
- S14c: `gaveld` member mode (`docs/WRK-PROTOCOL.md`, `docs/host/README.md`,
  Q-S14c-1 to Q-S14c-10, closing `OI-18` and `OI-41`, keeping section 6 counts
  at `10/13/2/6 = 31`): extracted zero-crypto macro-free
  `host/wrk_common.{h,c}` (plus `wrk_zero`, LE helpers, exact hex parsers,
  `call_open_verify`, `wrk_coin_permute`); added `host/wrk_net.{h,c}`
  (isolated `_DARWIN_C_SOURCE`/`_POSIX_C_SOURCE`, `gaveld member` CLI,
  `getentropy(32)` fail-closed exit `1`, test-only `--seed` and
  `--baseot-fixture`, `i < j` TCP accept/dial with `127.0.0.1:0` +
  `--ready-file`, 40-byte LE `GVWK` v1 framing for `HELLO` + 19 WRK messages,
  `word_count <= 131072`, `poll()` timeout `late = 1` path, `KOS_U ->
  KOS_CHI_SEED` and LA/Coin commit-before-open barriers, OI-18 output map,
  volatile `wrk_zero` on all exit paths); 2-line `member` dispatch in
  `host/gaveld.c` (replay byte-identical across 16 `test/gaveld/*` and 8
  `test/demo/D1..D8` rows); refactored `test/wrktool.c` + `baseot-fixture`
  subcommand (kat/suite/run byte-identical); checked-in real Chou-Orlandi Base
  OT fixtures `test/gaveld-member/baseot-n{2,3,4}-p*.bin` + `seeds.txt`; C99
  loopback harness `build/membertool` (`test/membertool.c`, `cc -std=c99 -O2
  -Wall -Werror`, `make check-clang` 0 warnings) with 6 honest rows
  (`n = 2, 3, 4`), 14 live-relay OI-18 fault rows (5 live `getentropy(32)` Base
  OT slot-0 + 9 frame/barrier/MAC/commit), 3 CLI/fixture refusals, and `--full`
  mode (`make check-member-full`: 4 honest full 128-bit Base OT TCP rows for
  `n = 2, 3`, `gaveld member full: 4 honest, 0 mismatches`, u3 `522.26 s` wall
  under load). Copy-tree mutants (u5, `W/s14c/u5/u5-results.tsv` `39b25dd2`,
  20 single-site mutants across all 10 classes `(a)..(j)`, `CONTROL-PRE` /
  `CONTROL-POST` PASS, `0` INVALID): `15/20` KILLED (`host/wrk_net.c` `11/13`,
  `host/gaveld.c` `2/2`, `host/wrk_common.c` `2/5`), `5` SURVIVED (4
  `UNOBSERVABLE`: `M11` `getentropy` error path, `M12` `wrk_zero`, `M17`
  symmetric `wrk_coin_permute`, `M18` `call_open_verify` bit under `late = 1`;
  1 `GAP`: `M04` `check_hello_hdr` magic check accepted per `Q-S14c-10 (a)`
  since `M01` kills `validate_frame_hdr` magic check).
- S15: A1 canonical forms and `langc [--kit] fmt [--check] PROG`
  (`docs/host/README.md`, `Q-S15-1..5 (a)`, `Q-S15-6 (a1)`, keeping `OI-39`,
  `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged):
  ported `src/front/fmt.{h,c}`, comment side table in `src/front/lexer.{h,c}`
  (without `REFUSE_CKKS`), `Decl.end_line`/`end_col` in `src/front/ast.h` and
  `src/front/parser.c`, `CMD_FMT` / `run_fmt` / `first_diff_line` / `&& diag.set`
  in `src/main.c`, and `src/front/fmt.c` in `Makefile` (`FRONT`) from
  `pontoon-lang` `f9aeaf0`. `fmt` lexes and parses only (no domain load, no
  type check), accepts `--kit` with no effect and both `fmt [--check] PROG`
  and `fmt PROG --check`, prints one canonical form (`Sigma (x : A) B`, split
  binder groups, merged `fun`, minimal parentheses, decimal `Nat`, `0x` + 8
  lowercase hex digits + `w` for `Word`, 100-byte break width, one blank line
  between declaration blocks and none before `and`, all `--` comments kept,
  `fmt_validate` `FMT_SIZE` + reparse check), and rewrites no repo `.lang`
  file. `test/fronttool.c` adds position-free AST dump checks (`fmt_dump`,
  `dump_differs`, 5 `fmt_limit` rows, `fmt_dumps` over all 48 files of F);
  `test/fmt/` adds 11 files (`check.lang`,
  `{and,comment,forms,width,word}.{lang,canon}`); `test/gate.sh` adds 5 kept
  lines (`fmt idempotent: 48 checked`, `fmt texts: 5 checked`, `fmt not
  canonical: 1 checked`, `fmt usage: 1 checked`, `fmt same ir: 10 checked` on
  the fixed 10-file non-empty IR list per `Q-S15-5 (a)`) plus a generated
  1001-binder grouped Pi `PARSE_DEPTH` validate refusal check (`Q-S15-6 (a1)`).
  Solo S15 block on R: `3.760 s` CPU, `4.038 s` wall (`< 5 s` CPU target),
  `solo failures: 0`. `8f47bb4` baseline gate (`Q-S15-4 (a)`): `EXIT 0`,
  `guard none`, `0 B` mkerr, 51 kept lines identical to
  `W/s14c/gate-s14c-u4-want.txt` (`72a9be77`), `1101.8 s` children CPU
  (`872.0 u + 229.7 s`, within `1320 s`), `1182.7 s` wall, `1370080 KiB` peak
  tree RSS. Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS
  guard): `EXIT 0`, `guard none`, `0 B` mkerr, 56 kept lines
  (`W/s15/gate-s15-u4-want.txt` `31e64ea5`, diff vs baseline adds only the 5
  S15 lines), 0 failures, 0 warnings (`make check-clang` rc 0), `1144.9 s`
  children CPU (`898.8 u + 246.1 s`, within `1320 s` budget), `1216.4 s` wall,
  `1282096 KiB` (`1.22 GiB`) peak tree RSS, `build/langc` `aa8faeaf`,
  `build/fronttool` `ba190951`, `build/pathtool` `37bdfa78`. Copy-tree mutants
  (u5, `W/s15/u5/u5-results.tsv` `c3462178`, `W/s15/u5-REPORT.md` `d89de94e`,
  17 single-site mutants across `fmt.c`, `main.c`, `fronttool.c` after
  `Q-S15-6 (a1)`, 459 ps samples, 0 guard events): `17/17` KILLED, `0` LIVE,
  2 controls (`m00`, `m99`) PASS.
- S16: A2 `langc [--kit] check --json PROG` (`docs/CHECK-JSON.md`,
  `docs/host/README.md`, `Q-S16-1..6 (a)`, keeping `OI-39`, `OI-47`, `OI-48`
  OPEN and section 6 counts `10/13/2/6 = 31` unchanged): adds `Span` and
  `diag_fail_at`/`diag_fail_expect`/`diag_clear_expect` in
  `src/front/base.{h,c}` (text `diag_print` unchanged); 71-row byte-sorted
  fix-hint table `src/front/codes.{h,c}` (all 70 emitted codes in `src/` plus
  `REFUSE_FORMER`, USER-approved texts in S16 s5); `Span def_span` in
  `src/front/core.h`; exact lex spans in `src/front/lexer.c`; token spans and
  `expected`/`found` in `src/front/parser.c`; `def_span` propagation in
  `src/front/eval.c`; shared `GAVEL_LAWS_*` constants, `CheckProgress`,
  `check_program_progress`, `expect`/binder/`end_fail` `expected`/`found`,
  and `law_field` clearing in `src/front/check.{h,c}` (`src/front/report.c`
  reuses `GAVEL_LAWS_*`); RFC 8785 (JCS) writer `src/front/checkjson.{h,c}`;
  CLI option parsing (`check --json PROG` and `check PROG --json`, rejecting
  `-` path as `USAGE`, ignoring `SIGPIPE` before `out_line` + `fflush`, exit
  `0`/`1`/`2`, empty stderr on JSON exit `1`) in `src/main.c`; and
  `codes.c`/`checkjson.c` in `Makefile`. `test/fronttool.c` adds
  `check_s16_front`; `test/reporttool.c` adds `--check-json` (0/2/2 write
  errors); `test/json/` adds `expect.txt` and 18 golden `.json` files;
  `test/gate.sh` adds 4 kept lines (`json rows: 18 checked`, `json codes: 13
  of 13`, `json usage: 5 checked`, `check json write errors: 3 checked`; solo
  S16 block on R: `3.190 s` CPU, `< 5 s` target, `solo fail: 0`). `4bcf9a9`
  baseline gate (`Q-S16-6 (a)`): `EXIT 0`, `guard none`, `0 B` mkerr, 56 kept
  lines identical to `W/s15/gate-s15-u4-want.txt` (`31e64ea5`), `1161.3 s`
  children CPU (`895.5 u + 265.8 s`, within `1320 s`), `1238.3 s` wall,
  `1570048 KiB` peak tree RSS. Full u4 gate GREEN (`make -B check` under 4 GiB
  fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, 60 kept lines
  (`W/s16/gate-s16-u4-want.txt` `f40885d9`, diff vs baseline adds only the 4
  S16 lines), 0 failures, 0 warnings (`make check-clang` rc 0), `1091.8 s`
  children CPU (`873.8 u + 218.0 s`, within `1320 s` budget), `1157.8 s` wall,
  `1465968 KiB` (`1.40 GiB`) peak tree RSS (`4020` samples), `build/langc`
  `70c8b303`, `build/fronttool` `6767da54`, `build/reporttool` `feab15db`
  (`W/s16/u4-bins.sha1` `f63bc0c2`). Copy-tree mutants (u5,
  `W/s16/u5/u5-results.tsv` `fb90b4d2`, `W/s16/u5-REPORT.md` `e6aac945`, 14
  single-site mutants `M01..M14` across `base.c`, `codes.c`, `lexer.c`,
  `parser.c`, `check.c`, `checkjson.c`, `main.c`, 352 ps samples, 0 guard
  events, `78.0 s` children CPU): `14/14` KILLED, `0` LIVE, controls `m00`
  PASS and `m99` KILLED.
- S17: A4 `langc [--kit] mcp` and authoring CLI verbs (`docs/MCP.md`,
  `docs/host/README.md`, `Q-S17-1..4 (a)`, `D-S17-5..9`, keeping `OI-39`,
  `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged):
  adds static PLAN tables `src/front/plantab.{h,c}` (31 verbatim section 6 law
  rows, 10 DISCHARGED proof declaration lists approved as written by the USER
  in S17 s5, 31 section 4 base names), stdio JSON-RPC 2.0 NDJSON server
  `src/mcp.{h,c}` (`_POSIX_C_SOURCE 200809L` for `open_memstream`, protocol pin
  `2025-11-25`, `serverInfo` `gavel-lang`/`S17`, 1 MiB line cap, 16 MiB request
  arena, 256 MiB reply arena, RFC 8785 JCS reply lines via `out_line`,
  stateless lifecycle, batch arrays and invalid ids refused with `-32600`, 5
  tools `check`, `fmt`, `explain`, `list-base`, `show-law` with
  `additionalProperties: false` and `path` XOR `source`, `isError` + optional
  stderr content item 2), and CLI verbs `langc [--kit] explain CODE`,
  `list-base`, `show-law [LAW]`, and `mcp` (`SIGPIPE` ignored, exit `0`/`2`) in
  `src/main.c`; wires `plantab.c` into `FRONT`, `mcp.c` into `SRC`, and
  `build/mcptool` into `Makefile`; records MCP `2026-07-28` as an open item in
  `docs/MCP.md`. `test/fronttool.c` adds `check_s17_plantab`; `test/mcptool.c`
  checks 9 golden `test/mcp/*.{in,out}` pairs (18 files) and `--write-errors`
  (0/2/2); `test/gate.sh` adds 9 kept lines (`mcp rows: 9 checked`,
  `mcp negatives: 4 checked`, `mcp tools: 5 checked`, `mcp long line: 2
  checked`, `mcp arena line: 1 checked`, `mcp write errors: 3 checked`,
  `explain codes: 71 checked`, `law rows: 31 checked`, `base names: 31
  checked`, plus 5 CLI usage refusals; solo S17 block on R: `2.037 s` CPU,
  `< 5 s` target, `solo_fail=0`). `5a840e3` baseline gate (`D-S17-9`):
  `EXIT 0`, `guard none`, `0 B` mkerr, 60 kept lines identical to
  `W/s16/gate-s16-u4-want.txt` (`f40885d9`), `1178.1 s` children CPU (`913.2 u
  + 264.8 s`, within `1320 s` budget), `1309.8 s` wall, `1161056 KiB` peak tree
  RSS (`4392` samples). Full u4 gate GREEN (`make -B check` under 4 GiB
  fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, 69 kept lines
  (`W/s17/gate-s17-u4-want.txt` `052fabca`, diff vs baseline adds only the 9
  S17 lines), 0 failures, 0 warnings (`make check-clang` rc 0), `1107.5 s`
  children CPU (`873.4 u + 234.1 s`, within `1320 s` budget), `1170.5 s` wall,
  `1336992 KiB` (`1.28 GiB`) peak tree RSS (`4054` samples), `build/langc`
  `71d58f20`, `build/fronttool` `f03baeb0`, `build/mcptool` `4f8e1180`
  (`W/s17/u4-bins.sha1` `9e2a4c3c`). Copy-tree mutants (u5,
  `W/s17/u5/u5-results.tsv` `d271b795`, `W/s17/u5-REPORT.md` `3570b503`, 25
  single-site mutants `M01..M25` across `mcp.h`, `mcp.c`, `main.c`,
  `plantab.c`, 401 ps samples, 0 guard events, `78.0 s` children CPU):
  `25/25` KILLED, `0` LIVE, controls `m00` PASS and `m99` KILLED.
- S18: offline `langc serve` (`docs/SERVE.md`, `docs/host/README.md`,
  `Q-S18-1..12 (a)`, `Q-S18-8 (a)` 2026-12-08, `D-S18-1..10`, ported from
  `rampart-lang` `a14f8ef`, closing `OI-1`, enforcing `OI-12`, scoping
  `OI-19` to S18b, keeping `OI-39`, `OI-47`, `OI-48` and MCP `2026-07-28`
  OPEN and section 6 counts `10/13/2/6 = 31` unchanged): adds Base64
  `src/b64.{h,c}`, x402 v2 wire layer and loopback plain HTTP/1.1 POSIX TCP
  facilitator client `src/x402.{h,c}` (zero external dependencies, NO
  libcurl, `$0.01` = `10000` atomic USDC on `base`/`eip155:8453` and
  `base-sepolia`/`eip155:84532`, local `D-S18-5` pre-check, 30 s deadline,
  64 KiB reply cap, 63-byte sanitized refusal reasons), `McpConfig.allow_path`
  and exported `mcp_handle` in `src/mcp.{h,c}` (stdio byte-equal), HTTP/1.1
  server and opt-in 7-column 6-state no-PII count log `src/serve.{h,c}`
  (`GET /health` `"S18"`, `POST /v1/tools/{check,fmt,explain,list-base,show-law}`,
  stateless `POST /mcp` pinned `2025-11-25` with `Origin` 403 and
  `MCP-Protocol-Version` 400 checks and HTTP 402 without `_meta`, required
  `--pay-to`/`GAVEL_PAY_TO`, `--facilitator`/`GAVEL_FACILITATOR_URL`,
  `--network`/`GAVEL_NETWORK` with `USAGE`/`IO` diags), and `CMD_SERVE` in
  `src/main.c` (`CHECK_GUEST`, `--kit serve` refused with `USAGE` exit 2);
  wires `build/x402stub` and `build/servetool` into `Makefile` (`check` and
  `check-clang`). `test/gate.sh` adds 7 kept lines (`serve unit: 7 passed`,
  `serve startup: 7 of 7`, `serve routes: 11 of 11`, `serve http: 6 passed`,
  `serve x402: 7 passed`, `serve count log: 1 of 1`,
  `serve negatives: 8 of 8`; solo S18 block CPU `0.56 s`, `< 5 s` target).
  `806ca5c` baseline gate (`D-S17-9`): `EXIT 0`, `guard none`, `0 B` mkerr,
  69 kept lines identical to `W/s17/gate-s17-u4-want.txt` (`052fabca`),
  `1128.8 s` children CPU, `1208.9 s` wall, `1578832 KiB` peak tree RSS
  (`4160` samples). Full u4 gate GREEN (`make -B check` under 4 GiB
  fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, 76 kept lines
  (`W/s18/gate-s18-u4-want.txt` `1e570ed4`, 69 non-serve lines byte-equal to
  `052fabca`, 7 serve lines in `W/s18/u4-gate-want.txt` `5896b212`), 0
  failures, 0 warnings (`make check-clang` rc 0), `1070.3 s` children CPU
  (`859.0 u + 211.3 s`, within `1320 s` budget), `1102.6 s` wall,
  `1388608 KiB` (`1.32 GiB`) peak tree RSS (`3878` samples), `build/langc`
  `a670a8c5`, `build/servetool` `c739e933`, `build/x402stub` `d9e34377`
  (`W/s18/u4-bins.sha1`). Hand mutants (u5, `W/s18/u5-mutants.md`,
  `W/s18/u5-run.json` `e9740ff1`, 12 design mutants across 14 rows):
  `12/12` design mutants KILLED by a `serve ` kept line, all 14 reverts
  clean, clean pre/post controls; extra variant 4b (`src/serve.c:594`)
  survived (requires memstream `fclose` failure at `src/mcp.c:353`, not
  measured by fault injection).
- S18b: the Base Sepolia test-network row, built and tested offline
  (`docs/SERVE.md` section `The public test-network row`,
  `Q-S18b-1..8 (a)`, `D-S18b-1..6`, ported from the `rampart-lang` S19
  row, `OI-19` updated). `build/servetool --testnet` and the fail-closed
  target `make check-testnet` do 4 checks on `POST /v1/tools/list-base`
  (`base-sepolia`/`eip155:84532` only; inputs `GAVEL_PAY_TO`,
  `GAVEL_FACILITATOR_URL` and the pre-signed `GAVEL_X402_PAYMENT`; spend
  cap `10000`; 20 input checks P1..P20 before the first request; stop
  rule; count-log checks; no hex-prefix value in any output,
  `Q-S18b-5 (a)`). `src/` is byte-equal to S18. `test/gate.sh` adds the
  S18b block (8 kept lines: `serve testnet selftest: 4 of 4`,
  `serve testnet stub stats: 1 of 1`, `serve testnet count log: 1 of 1`,
  `serve testnet stop rule: 1 of 1`, `serve testnet guards: 35 of 35`,
  `serve testnet redaction: 1 of 1`, `serve testnet absent input: 1 of 1`,
  `serve testnet negatives: 4 of 4`; solo S18b block CPU `0.09 s`, max
  RSS `10.0 MiB`). Baseline gate on `2ce08ac`: 76 kept lines identical
  to `W/s18/gate-s18-u4-want.txt` (`1e570ed4`). Full u4 gate GREEN
  (`make -B check`): `rc 0`, `guard none`, 84 kept lines identical to
  `W/s18b/gate-s18b-u4-want.txt` (`7f87cb65`, 76 base lines byte-equal),
  0 failures, `1208.6 s` children CPU, `1376496 KiB` peak tree RSS,
  `build/servetool` `47fddc2b` (15 of 16 binaries equal to the
  baseline). Hand mutants (u5, `W/s18b/u5-mutants.md` `65f37ae1`): 20 of
  25 KILLED across the targets M1..M9; 5 SURVIVED (3 equivalent: M1b,
  M4f, M6a; 2 at the limit of the test oracle: M4a, M9b). The live run
  is WITHDRAWN (`Q-S18b-8 (a)`, 2026-12-08): the project does no live
  run of the row and records none; an operator can run
  `make check-testnet` with the operator's own inputs.
- S19: the discovery and funding metadata (A7, B2; `Q-S19-1..4 (a)`,
  `Q-S19-5a/b/c (a)`, ported from `rampart-lang` `a14f8ef`): 5 new files
  `server.json`, `openapi.yaml`, `llms.txt`, `funding.json` and
  `.github/FUNDING.yml`; the 17th binary `build/metatool`
  (`test/metatool.c`: `--unit` with 6 units, `--check` of the 5 files,
  5 `--negative` kinds, the OI-5 rule in each file with diagnostics that
  give the byte offset only); `Makefile` wiring and `check-clang` line;
  `test/gate.sh` S19 `meta` block (6 kept lines: `meta unit: 6 passed`,
  `meta server: 1 of 1`, `meta openapi: 7 of 7`, `meta llms: 1 of 1`,
  `meta funding: 1 of 1`, `meta negatives: 5 of 5`). `src/` is byte-equal
  to S18b. Full u4 gate GREEN (`make -B check`): 91 kept lines identical
  to `W/s19/gate-s19-u4-want.txt` (`989f0713`), `check-clang` 0 warnings.
  Hand mutants (u5 and u5b, `W/s19/u5-mutants.md`): 46 of 55 KILLED
  across the targets M1..M9; 9 SURVIVED, each wanted; 0 oracle gaps; 0
  diagnostics with a raw 40-digit hex address. `OI-2` and `OI-3` CLOSED,
  `OI-49` OPEN (`server.json` `packages` and `remotes`). S19 is commit
  `1653aa4`.
- S20: the agent skill (A3, A5, B1 SKILL.md part, B4; `Q-S20-1..4 (a)`,
  `D-S20-s4-1`, `D-S20-s5-1`): `skills/gavel-lang/SKILL.md` with the 5
  standalone canonical guest-mode examples
  `examples/skill/g1-second-price.lang` to `g5-demo.lang` (quoted
  verbatim, `R = 24` checked output rows); the 18th binary
  `build/skilltool` (`test/skilltool.c`, a C99 port) with 3 negative
  fixtures in `test/skill/`; the final `README.md` ("What an agent gets"
  from measured S1..S19 facts, the "When to reach for gavel-lang" table)
  and `AGENTS.md`; `llms.txt` (18 links) and `test/metatool.c`
  (`LLMS_CORE`, `LLMS_DRAFTS`, `unit_llms`); `Makefile` wiring and
  `check-clang` line; `test/gate.sh` S20 `skill` block (4 kept lines:
  `skill checks: 5 of 5`, `skill quotes: 5 of 5`, `skill outputs: 24 of
  24`, `skill negatives: 3 of 3`; solo CPU `6.25 s`, budget `7.0 s`).
  `src/` is byte-equal to `1653aa4`. Baseline gate on `1653aa4`: 91 kept
  lines. Full u4 gate GREEN (`make -B check`): rc 0, 95 kept lines
  identical to `W/s20/gate-s20-u4-want.txt` (`77b96a85`), 18 binaries
  pinned, children CPU `1149.3 s`, peak RSS `1295232 KiB`. Hand mutants
  (u5, `W/s20/u5-mutants.md`): 55 of 55 as predicted, 39 KILLED across
  the targets M1..M5, 16 SURVIVED, each wanted (13 paired guard-necessity
  proofs, 3 at the limit of the 3-fixture oracle). The section 6 counts
  and the open items do not change. Close full gate (u7, `make -B check`)
  GREEN: rc 0, guard none, 0 B mkerr, 95 kept lines identical to
  `W/s20/gate-s20-u4-want.txt` (`77b96a85`), 18 of 18 binaries identical
  to `W/s20/u4-bins.sha1` (`f1c7f8b3`), children CPU `1145.9 s` (budget
  `1320 s`), peak RSS `1929104 KiB`, `check-clang` 0 warnings,
  `doc-check.pl` 0 problems.
- S21: the token comparison (A6; `Q-S21-1..5 (a)`, `D-S21-s4-1`): the 10
  `langc eval` rows of G1..G5 (G5 is the demo in guest mode) in Python
  (`test/baseline/g1-second-price.py` to `g5-demo.py`, stdlib only) and
  Rust (`test/baseline/rust/`, std only, 0 dependencies), byte-equal to
  `build/langc eval`; `make check-baseline` (not part of `make check`)
  prints `token outputs: 10 of 10`. `docs/TOKEN-BASELINE.md` gives the
  offline estimate `ceil(bytes / 4)` of the 15 counted files: `.lang`
  2156, Python 5172 (`2.40x`), Rust 7690 (`3.57x`). The baselines model
  the crypto symbolically (`Q-S21-5 (a)`). The 19th binary
  `build/tokcount` (`test/tokcount.c`, the test-only `test/sha256.c` and
  `test/sha256.h`) checks the report hashes and the estimate; the
  `test/gate.sh` S21 `tokens` block (2 kept lines: `token report hashes:
  15 of 15`, `token estimate: passed`; 97 in total) has 1 negative
  fixture `test/token/bad-hash.md`; `llms.txt` (19 links) and
  `test/metatool.c` (`LLMS_CORE` 11); `Makefile` wiring and `check-clang`
  line. `make tokens` (the API `count_tokens` route) fails closed without
  `ANTHROPIC_API_KEY` and is not run; the live run is `OI-50` (OPEN).
  `src/` is byte-equal to `5b39af5`; the section 6 counts do not change.
  Baseline gate on `5b39af5`: 95 kept lines, 18 binaries. Full u4 gate
  GREEN (`make -B check`): rc 0, guard none, 0 B mkerr, 97 kept lines
  identical to `W/s21/gate-s21-u4-want.txt` (`57f4266c`), 19 binaries
  pinned (`W/s21/u4-bins.sha1`, `66f468fa`), children CPU `1253.1 s`
  (budget `1380 s`), peak tree RSS `1223728 KiB`. Hand mutants (u5,
  `W/s21/u5-mutants.md`, 57 mutants across the targets M1..M6): 57 of 57
  as predicted, 41 KILLED, 16 SURVIVED, each wanted (14 paired
  guard-necessity proofs, 2 at the limit of the 1-fixture oracle). The
  u7 close gate (`make -B check`, host load 20) is GREEN: rc 0, guard
  none, 0 B mkerr, 97 kept lines and 19 of 19 binaries identical to u4,
  children CPU `1453.5 s` (over the quiet-host budget `1380 s` because of
  the host load, accepted by the USER), peak tree RSS `1511808 KiB`,
  `check-clang` 0 warnings.
- The gate (S18b, 84 kept lines, `W/s18b/gate-s18b-u4-want.txt` `7f87cb65`,
  u4 gate GREEN): 38 examples, 18 parse refusals, 194 check refusals, 10
  kit-only refusals, 1 time hint, 154 evals, 595 crypto oracle rows with 0
  mismatches, 4 golden Noir proofs, 3 amount eval rows, 1 build, 1 ir
  lowered, 10 ir refusals, 3 ir lowerings, 4 notrap modules, 7 notrap bad
  rows, 4 engine refusals, 10 spine evals, 51 Wasm modules valid, 4315
  differential cases with 0 mismatches, 1568 kernel wasmtime cases with 0
  mismatches, 51 differential and 13 golden T1 rows with 0 mismatches (9
  abi and 8 ir rows), 9 engine rows with 0 mismatches, 16 gaveld rows
  with 0 mismatches, 8 demo rows with 0 mismatches, 5 report rows, 3
  report write-error rows, 5 JSON escape rows, 2 noir rows, 1 noir
  refusal, 1 noir package row, 1 noir io row, 6 noir kat rows, 5 tfhe
  rows, 2 tfhe refusals, 1 tfhe io row, 8 tfhe sim circuits (12564 vectors,
  0 mismatches), 5 share checks with 0 mismatches, 16 bristol rows, 5
  bristol refusals, 1 bristol io row, 16 bristol sim circuits (11042
  vectors, 0 mismatches), 1 wrk module (0 traps), 36 wrk kat rows with 0
  mismatches, 9 honest and 22 tamper wrk suite cases with 0 mismatches,
  6 honest and 17 fault gaveld member cases with 0 mismatches, 48 fmt
  idempotent checks, 5 fmt golden texts, 1 fmt not-canonical check, 1 fmt
  usage check, 10 fmt same-ir checks, 18 json rows, 13 of 13 json refusal
  codes, 5 json usage rows, 3 check-json write-error rows, 9 mcp golden
  rows, 4 mcp negative checks, 5 mcp tools checks, 2 mcp long-line checks,
  1 mcp arena-line check, 3 mcp write-error rows, 71 explain codes, 31 law
  rows (plus 10 DISCHARGED proof checks), 31 base names, 7 serve unit
  checks, 7 serve startup checks, 11 serve route checks, 6 serve http
  checks, 7 serve x402 checks, 1 serve count-log check, 8 serve negative
  checks, 4 serve testnet self-test checks, 1 testnet stub stats check, 1
  testnet count-log check, 1 testnet stop-rule check, 35 testnet guard
  checks, 1 testnet redaction check, 1 testnet absent-input check, 4
  testnet negative checks, 47 differential and 7 golden slot rows with 0 mismatches (17 abi,
  6 ir and 2 locals rows); the review, domain and path regressions. Each
  differential module passes `build/notraptool`.

## Remaining M0 work

1. S22: B3 and the close (the final `SPEC.md`, `probe/CAPABILITY.md`
   and `docs/VALIDATION.md`), after the USER commit of S21. A6 is DONE in S21 (the live `make tokens` run is
   `OI-50`); A3, A5, B1 and B4 are DONE in S20; A7 and B2 are DONE in
   S19; registry submission is a USER step. The live run of
   `make check-testnet` is not in this list: it is withdrawn
   (`Q-S18b-8 (a)`).
   S9a lowers `outcome` with no crypto
   (Q-S9-5 (a)). S9b lowers `admitT1`, `slashT1`, `releaseT1`,
   `authorizeT1` and `amendCheckT1` with the crypto prelude as emitted
   Wasm kernels (Q-S9-4 (a)). S9c lowers `paramsAtT1` and `replayT1`, the
   steps of `paramsAt` and `replay`, with the image form
   (`docs/host/README.md`, Entries). S10 adds the own C99 Wasm engine,
   `build/enginetool`, `build/gaveld` in replay mode and the demo D1 to
   D8 (`docs/host/README.md`, gaveld). S11 adds T5, `langc report`, the
   RFC 8785 JSON/JCS layer and `docs/REPORT-JSON.md`. S12 adds T2,
   `langc noir`, the `noir/` packages, `cryptotool noirkat` and
   `docs/NOIR-RELATIONS.md`. S13 adds T3, `langc tfhe`, `build/tfhetool`,
   the pinned CGGI 128-bit parameters (`OI-16` closed), decryption share
   checks (`checkShares`, `shareVrfT1`, `gaveld` `share`) and
   `docs/TFHE-CIRCUIT.md`. S14 adds T4 circuit export, `langc bristol`,
   `build/bristoltool`, 16 goldens and `docs/BRISTOL-CIRCUIT.md`. S14b
   adds T4 part 2, `domain/wrk.lang`, `build/wrktool` and
   `docs/WRK-PROTOCOL.md` (closing `OI-15` and `OI-31`). S14c adds
   `gaveld` member mode (`host/wrk_common.{h,c}`, `host/wrk_net.{h,c}`,
   `build/membertool`, closing `OI-18` and `OI-41`). S15 adds A1 canonical
   forms and `langc fmt` (`src/front/fmt.{h,c}`, `test/fmt/`, 5 gate lines,
   `Q-S15-1..6`). S16 adds A2 `langc check --json` (`src/front/codes.{h,c}`,
   `src/front/checkjson.{h,c}`, `test/json/`, `docs/CHECK-JSON.md`, 4 gate
   lines, `Q-S16-1..6`). S17 adds A4 `langc mcp` and authoring CLI verbs
   (`src/front/plantab.{h,c}`, `src/mcp.{h,c}`, `test/mcptool.c`,
   `test/mcp/`, `docs/MCP.md`, 9 gate lines, `Q-S17-1..4`, `D-S17-5..9`).
   S18 adds offline `langc serve` (`src/b64.{h,c}`, `src/x402.{h,c}`,
   `src/serve.{h,c}`, `src/mcp.{h,c}` `allow_path` + `mcp_handle`,
   `test/x402stub.c`, `test/servetool.c`, `docs/SERVE.md`, 7 gate lines,
   `Q-S18-1..12`, `D-S18-1..10`). S18b adds the Base Sepolia
   test-network row offline (`build/servetool --testnet`,
   `make check-testnet`, 8 gate lines, `Q-S18b-1..8`, `D-S18b-1..6`); its
   live run is withdrawn. S19 adds the 5 discovery and funding metadata
   files and `build/metatool` (6 gate lines, `Q-S19-1..4`,
   `Q-S19-5a/b/c`). S20 adds `skills/gavel-lang/SKILL.md`, the 5
   `examples/skill/` files, `build/skilltool` and `test/skill/` (4 gate
   lines, `Q-S20-1..4`, `D-S20-s4-1`, `D-S20-s5-1`), and the final
   `README.md` and `AGENTS.md`. S21 adds `test/baseline/` (Python and
   Rust), `docs/TOKEN-BASELINE.md`, `build/tokcount`, `test/token/`,
   `make check-baseline` and `make tokens` (2 gate lines, `Q-S21-1..5`,
   `D-S21-s4-1`, `OI-50`). S22 comes next.

## Known limits

- The affine syntax (`-o`, `@0`, `@1`, `unpack`, `Budget`) is not in the
  language (Q-S0-14 (a), Q-S2-3 (a)). Four gate rows give a parse or
  check refusal for it (`LEX_CHAR`, `NAME_UNKNOWN`, `TYPE_MISMATCH`), not
  an affine code.
- `REFUSE_CELL` holds the CM and CC shape check inline in the kernel.
  The R1 slice renames it or adds `REFUSE_FORMER`.
- `Amount` is a unary family in the checker and the evaluator. The S9a
  lowering makes it one `i64` word. `amSucc` on a run-time Amount refuses
  (`REFUSE_LOWER`), because a word wraps at 2^64 and the unary spec does
  not. `langc eval` takes a kit Amount from 0 to 256 (`EVAL_AMOUNT_MAX` at
  `src/front/check.c:5533`; `docs/PLAN.md` Q-S9-11 and OI-21).
- An open bid list passes the check at any length. The S9a entry
  `outcomeT1` bounds it: a count above 1024 gives the status 1 (OI-22).
- An S9b slot entry with a list result writes the out list at byte
  64 + 8 * S of the host region (S = the slot words before the out-list
  slot): the count word, then the elements. The host reads the list only
  on the status 0. On the walk status 1 the element words are partly
  written.
- In an S9b slot entry, an enum or `Sum Unit Unit` slot word at or above
  its constructor count gives the status 1. The entry tests it before the
  body, so the status 0 means that the input decodes to a typed value.
- In an S9b slot entry, `szAdd` lowers to one `i64` add. The add wraps
  for a host `Size` word at or above 2^63. The host must keep each `Size`
  word below 2^63 (`src/front/lower.c:1452`, Q-S9b-u7-6 (a)).
- The value rows of `paramsAtT1` do not test two parts of the entry: the
  `amendCheck` guard of the flag 1 arm and the deadline order in the law
  of p. A differential row compares the Wasm module and `langc eval` of
  the same `domain/t1.lang`, thus a change of that file changes both
  sides. No golden row covers the two parts. Only the IR head row sees a
  change of them (S9c u6, the mutants P3 and P7).
- In S10 u6, 23 of 26 mutants are killed and 3 survive (documented only,
  Q-S10-23 (a)): `E5` (`load_word` byte 7 in `host/engine.c`; gavel
  `Word` limbs are 32-bit and no engine row loads a value at or above
  2^56), `G3` (`parse_group` upper span tail check in `host/gaveld.c`;
  `test/gaveld/m-span.txt` tests only `off < lo`), and `G6` (`step_amend`
  `p_img` update in `host/gaveld.c`; no post-amend admit reads `p_img`).
- `amendMsg` (`domain/domain.lang:1752`) hashes only tag 0 and does not
  bind `amTo a` or the ballots (S10 U3 O1, `docs/PLAN.md` OI-46).
- `gaveld` caps each case line at `LINE_CAP = 2 MiB` (2097152 bytes) and
  each case file at 4096 records. A release record at the full
  141325-word span with long hex words would exceed `LINE_CAP` and give
  `- invalid malformed` (D5 has 57355 words and fits).
- `gaveld` member mode (S14c, Q-S14c-1 to Q-S14c-10) speaks plaintext `GVWK`
  v1 over TCP and relies on an external TLS proxy per member for channel
  confidentiality and authentication (`M2`, Q-S1-9 (b)). In `test/gate.sh`, the
  fast S14c block binds ephemeral loopback sockets (`127.0.0.1:0`, outside
  sandbox) using checked-in real Base OT fixtures (`test/gaveld-member/`) plus
  5 live `getentropy(32)` Base OT slot-0 fault rows; full 128-bit Base OT over
  TCP runs under `make check-member-full`. The single u5 `GAP` survivor `M04`
  (`host/wrk_net.c:852` `check_hello_hdr` magic check; `M01` kills the
  identical check in `validate_frame_hdr`) is accepted per `Q-S14c-10 (a)`.
- The kernel signature slot is `DaoOutcome`, not `Outcome` (OI-23).
- `hsMsg`, `schnorrCheck` and `g16Verify` are sealed: on an open argument
  they do not unfold, so a law cannot look inside them (Q-S8a-9 (a)). The
  memo holds at most 256 rows; above that, a closed application is
  computed again.
- The Wasm path of `ptMulC` has no differential row. `test/ir/femul.lang`
  covers `feMulC` only.
- One gate run at S9a takes about 1050 s of CPU time (1048 s at u7a;
  about 420 to 630 s at S8b, 400 to 650 s at S8a, 116 s at S8). In one
  S8a run of 645 s,
  the Wasm and differential section (42 modules, 1910 cases) took 403 s,
  and the crypto oracle (501 rows) took 150 s. The cause of the increase
  is not known. Q-S11-4 (a) raises the gate children-CPU budget to 1080 s;
  the S11 u4 full gate took 816.7 s of children CPU (drop from S10
  1045.0 s cause not measured), and the S11 report block alone took
  0.98 s CPU (1.05 s real, 201 MiB max RSS). Q-S12-4 (a) keeps the
  1080 s budget; the S12 u4 full gate took 853.2 s of children CPU
  (948.4 s wall, 2109984 kB peak tree RSS), the S12 u7 close gate took
  1113.3 s of children CPU (1368.6 s wall, 2831696 kB peak tree RSS,
  +33.3 s over 1080 s while two other repo gates ran; cause not measured;
  USER accepted), and the S12 Noir block alone took 1.29 s CPU (1.35 s
  real, 183 MB max RSS). At S13, the S13 block + usage solo took 1.90 s
  CPU (2.69 s real, 180.8 MiB max RSS); u4c root-caused a 4 GiB tree RSS
  cap hit in `t1 rows` to Node `v23.10.0` Liftoff allocating 8.71 GiB
  compiling `admitT1` (identical in HEAD and S13), and USER ruled Option
  (b) switching `test/gate.sh` t1 node batches to `--no-liftoff` (0.85 GiB
  `t1a`, 1.38 GiB `t1r`); the S13 u4 full gate took 774.1 s of children
  CPU (801.1 s wall, 1963536 kB peak tree RSS, within 1080 s budget),
  and the S13 u7 close gate took 832.8 s of children CPU (923.6 s wall,
  1865664 kB peak tree RSS, CMP rc 0 against the u4 kept lines). At S14,
  the S14 block + usage solo took 2.51 s CPU (2.66 s real, 175.6 MiB peak
  RSS), and the S14 u4 full gate took 975.3 s of children CPU (1080.2 s
  wall, 1279824 KiB peak tree RSS, 47 kept lines, within 1080 s budget),
  and the S14 u7 close gate took 771.8 s of children CPU (799.0 s wall,
  1944528 kB peak tree RSS, CMP rc 0 against the u4 kept lines). At S14b,
  the u2 solo WRK block (pre-s8, `19 tamper`) took 34.09 s CPU (34.71 s real,
  262.8 MiB peak RSS; s2b USER ruling `(a)` kept all 9 honest cases, tamper
  checks, and Base OT checks in `test/gate.sh`), the u4 full gate (pre-s8,
  50 kept lines) took 1032.0 s of children CPU (1068.8 s wall, 1389008 KiB
  peak tree RSS, within 1080 s budget), and after the s8 test-gap additions
  (`22 tamper`) standalone `wrktool suite` took 35.19 s user + 0.49 s sys
  (`wrktool kat` 4.65 s user + 0.12 s sys; post-s8 solo block not measured),
  and the S14b u7 close gate took 1042.9 s of children CPU (831.9 s user +
  211.0 s sys, 1089.3 s wall, 1394608 KiB peak tree RSS, within 1080 s budget,
  CMP rc 0 against `W/s14b/gate-s14b-s8-want.txt` `bb06209c`, all 12 binaries
  byte-identical). At S14c, `Q-S14c-5 (a)` raises the full-gate children-CPU
  budget from 1080 s to 1320 s (`77bf72c` baseline measured 1246.6 s CPU,
  1420016 KiB peak tree RSS at launch load 6.78); the S14c u4 full gate (51
  kept lines, `W/s14c/gate-s14c-u4-want.txt` `72a9be77`) took 1153.2 s of
  children CPU (887.5 s user + 265.7 s sys, 1231.3 s wall, 1313488 KiB peak
  tree RSS, within 1320 s budget, all 7 checked binaries byte-identical to u3;
  standalone `build/membertool` took 24.23 s real / 29.15 s user + 1.62 s sys
  in u3 under host load 21.94, and `make check-member-full` took 522.26 s
  real / 1045.37 s user + 36.22 s sys under load 25.61 -> 16.40). At S15,
  the `8f47bb4` baseline gate (`W/s15/gate-s15-base-want.txt` `72a9be77`, 51
  kept lines) took 1101.8 s children CPU (872.0 s user + 229.7 s sys,
  1182.7 s wall, 1370080 KiB peak tree RSS, within 1320 s budget); the S15
  u4 full gate (`W/s15/gate-s15-u4-want.txt` `31e64ea5`, 56 kept lines) took
  1144.9 s children CPU (898.8 s user + 246.1 s sys, 1216.4 s wall,
  1282096 KiB peak tree RSS, within 1320 s budget); the S15 gate block alone
  took 3.760 s CPU (4.038 s wall) on R (`< 5 s` CPU target, using the fixed
  10-file non-empty IR list per `Q-S15-5 (a)`).
- `langc fmt` (S15, `Q-S15-1..2 (a)`) lexes and parses only: it does not
  load `domain/domain.lang` or run the checker, so a program that parses but
  fails type checking still has a canonical text. `fmt_validate` enforces
  `SOURCE_MAX_BYTES` (`FMT_SIZE`, exit 1) and reparses the formatted text
  (e.g. `PARSE_DEPTH`, exit 1, when canonical binder-group splitting exceeds
  parser depth). Repo `.lang` files are not rewritten (`Q-S15-1 (a)`).
- In S14 u3 tally scaling under `langc --kit bristol` (`t = 1, f = 0,
  ta = n / 2 + 1`, distinct `fe` keys), `n = 256` succeeded in 0.633 s CPU
  (574.0 MiB RSS, 1271 gates), while `n = 512` and `n = 1024` exited 1
  with `langc: OOM: com: the arena limit is reached` (which allocation
  fills the arena is not measured). In S14b u3 after appending the WRK
  prelude to `domain/domain.lang`, `check-wrk` took 0.22 s / 188.0 MiB RSS,
  `build-wrk` 0.45 s / 262.9 MiB, `build-t1` 1.36 s / 658.6 MiB (`7,569,350 B`
  unchanged), and `n = 256` tally (with members renamed `mem1..mem256` because
  `m31` is now a `Word32` field under rule R4) passed in 0.55 s real / 0.47 s
  CPU / 457.7 MiB max RSS (`1271` gates, `27079 B`). This limit is `OI-48`
  (Q-S14-8 (a)).
- An open committee passes the check at any size. The T1 entry bounds it
  (OI-26).
- G3 sets no upper law on ta. A ta above n - f stops the amendments by
  the honest members (OI-24).
- `elgVrf` is a Groth16 check from S8b (OI-28 is closed). The keys in
  `test/noir/` are for tests only: the setup entropy is fixed, and the
  outcome and share circuits are stubs that bind only their 3 publics
  (OI-39).
- AucID is a private witness of the eligibility circuit, so one deposit
  can get a second handle with a second AucID (OI-37).
- A full guest pairing does not fit the 1 GiB arena. The gate compares
  the spec with the C oracle on value rows and short chain rows, and
  `g16Verify` uses `pairCheckC` (OI-38). No gate row runs the pairing in
  Wasm (OI-17).
- `OI-31` is CLOSED at S14b (Q-S14b-5 (a)): `Sealed` stays untouched as the
  clear denotation for T1 replay (`release`, `REFUSE_PEEK`, `test/gaveld/*`,
  `test/demo/*`), while S13 adds the T3 TFHE compare circuit and decryption
  share checks, S14 adds the T4 Bristol Fashion circuits, and S14b adds the
  in-module WRK party program (`domain/wrk.lang`) and concrete WRK share types
  in `domain/domain.lang`.
- A release is outside the Log (OI-35). The Log and `Verdicts` have no
  bound; only `Ballots` has one. The T1 step entries take no log list,
  so no T1 entry bounds the log (OI-36).
- In a guest program, `amSucc` applies only to a literal Amount
  (`REFUSE_AMOUNT`). `examples/log.lang` uses literal Amounts.
- The static heap bound of an outcome entry grows with the square of the
  list bound (a walk inside a walk), and `langc eval` runs an outcome row
  only up to about 48 bids. The gate rows with 64 and 1024 bids are golden
  rows (`docs/host/CAPABILITY.md`, Limits).
- In a module with a host-form entry, an entry named `memory` refuses
  with `REFUSE_LOWER` (Q-S9-39 (a)).

## Internal boundaries

`src/front/lexer.c` and `src/front/parser.c` read text into terms
(`src/front/ast.h`). `src/front/check.c` elaborates terms to core terms
(`src/front/core.h`) and gives the refusal codes. `src/front/eval.c`
evaluates core terms. `src/front/front.c` loads the domain, then the
program. `src/front/lower.c` lowers a checked definition to the IR
(`src/ir.h`), and `src/wasm.c` writes a Wasm module from the IR.
`src/front/report.c` collects closed `Params`, `Outcome` and `Log` facts
and writes RFC 8785 (JCS) JSON Lines through `src/jsonout.c`,
`host/jsonin.c` and `host/jcs.c`. `src/front/noir.c` exports closed
`Params` globals, production `TFHE_LWE_*` globals and the T2 Noir
relations `r_elig`, `r_outcome` and `r_share` using `report_params` in
`src/front/report.c`. `src/front/tfhe.c` exports T3 TFHE Boolean compare
circuits with static F1 depth bounds and pinned CGGI parameters in RFC
8785 (JCS) JSON Lines. `src/front/bristol.c` exports T4 Free-XOR Bristol
Fashion auction and amendment-tally circuits. `src/main.c` holds the commands.

`gen/embed.c` copies `domain/domain.lang` into `build/domain.c` at build
time, so the domain is part of `build/langc`.

`test/gate.sh` runs the examples and the rows in `test/parse/`,
`test/check/` and `test/eval/` against their `expect.txt` files, the
IR, Wasm, differential, engine, `gaveld`, demo, `test/report/`,
`test/noir/`, `test/tfhe/`, `test/bristol/` and
`test/crypto/share-check.lang` rows, plus `build/reporttool`,
`build/jsontool`, `build/cryptotool noirkat`, `build/tfhetool` and
`build/bristoltool`. `build/notraptool` checks
each built Wasm module for a trap form.
`test/review.sh` runs the review regressions. `build/fronttool` runs the
domain regressions and `build/pathtool` the path regressions.
`make check` also compiles all sources with clang and `-Werror`.
