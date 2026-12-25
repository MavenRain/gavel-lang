# gavel-lang specification

Status: M0 final (S22, 2026-12-10). Host: `tcc-wasm`. License: `MIT OR
Apache-2.0`.

## 1. Purpose

`gavel-lang` is a Cubical TT domain-specific language for off-chain ZK, FHE,
and MPC sealed-bid auctions under off-chain t-of-n self-amending governance,
grounded in "Censorship-Resistant Sealed-Bid Auctions on Blockchains"
(`arXiv:2606.14939`, verbatim specification in `design/DESIGN.md`, digest in
`design/DIGEST-2606.14939.md`). The paper runs on a blockchain; `gavel-lang`
maps its on-chain roles off chain (`design/DESIGN.md` section 2): the deposit
root, bid timestamp, and release become t-of-n `Certificate` values, slashing
becomes a certified `Log` entry, eligibility is a T2 ZK relation, clearing is
T3 FHE or T4 MPC, and governance is one `Params` record updated by t-of-n
`Amendment` entries.

Every admitted program is total and free of runtime errors (rule R0): a
rejection is an explicit `Verdict` value or a static refusal code. The
TinyCC compiler `build/langc` (on the `tcc-wasm` host kit) checks a program
and emits five targets: a zero-import T1 Wasm module replayed by
`build/gaveld`, T2 Noir Groth16 relations, T3 TFHE Boolean compare circuits,
T4 Bristol Fashion circuits with the WRK member protocol, and T5 RFC 8785
JSONL closed-fact reports. It also provides canonical formatting (`fmt`),
JSON diagnostics (`check --json`), inspection (`explain`, `list-base`,
`show-law`), stdio MCP (`langc mcp`), and HTTP x402 v2 (`langc serve`).

Its type formers are F1 to F15 of `formers/FORMERS.md`. Its core data types
(21) and core operations (10) are only the types and operations of
`design/DESIGN.md` (`docs/PLAN.md` section 4; `Word` belongs to the crypto
prelude only). Out of scope in v1: on-chain auctions (`sealed-lang`),
standalone governance (`ratify-lang`), approximate arithmetic (CKKS or
floating-point), and wall-clock time.

## 2. Programs

A program is a single file (at most 1 MiB, no import form;
`domain/domain.lang` is embedded in `build/langc` at build time) containing a
sequence of top-level definitions:

```
def NAME : TYPE := TERM
```

No fixed first definition is required by the domain. `langc` runs in guest
mode by default (core types and operations from `domain/domain.lang`; `Word`
is refused) or in `--kit` mode (allows `Word` and crypto-prelude words;
`langc serve` accepts guest mode only).

The compiler refuses these host forms in a program (`formers/tcc-wasm.md`,
`test/check/expect.txt`):

- R1: family or data declarations (`REFUSE_DATA`; only `domain/domain.lang`
  may declare a family).
- R2: `axiom` declarations (`REFUSE_AXIOM`).
- R3: `def rec` or any reference to the same or a later definition
  (`REFUSE_FIXPOINT`).
- R4: definitions that reuse a core name, a reserved name, or an earlier
  definition name (`REFUSE_NAME`).
- Host limits: a run-time tree fold (`REFUSE_RUNTIME_TREE`) and a run-time
  closure (`REFUSE_RUNTIME_CLOSURE`).

The compiler also enforces 16 domain check and export refusal codes
(`docs/PLAN.md` section 7), each with a `fix` hint in `src/front/codes.c`
among 71 coded diagnostics (`langc check --json`):

- `REFUSE_PARTIAL`: partial kit words (`head`, `tail`, `pred`, `div`, `rem`).
- `REFUSE_BOUND`: a closed `Bids`, `Members`, `SealedBids`, `Handles`,
  `Ballots`, `Certificate`, or `DecShares` value with more than 1024 entries.
- `REFUSE_AMOUNT`: an `Amount` operation other than compare, select, max,
  or second max.
- `REFUSE_FORMER`: a domain type constructor other than CM or CC.
- `REFUSE_FIXPOINT`: general recursion (R3) or a self-authorizing `enAmend`
  `eaOk` proof failure (G5).
- `REFUSE_CLOCK`: wall-clock names (`now`, `block`, `timestamp`, `time`,
  `clock`, `epoch`, `deadline`, `timeout`, `expires`); time is `Height`.
- `REFUSE_PEEK`: a guest `elim`, `fold`, or projection on `Sealed`, or an
  `Opening.opOk` proof failure (P1, P2).
- `REFUSE_SAFETY`: a `Committee.cmSafe` proof failure (G1: `t <= f` or a
  repeated party).
- `REFUSE_CENSOR`: a `Committee.cmCensor` proof failure (G2: `n - f < t`).
- `REFUSE_FORK`: a `Params.prFork` proof failure (G3: `2*ta - n <= f`).
- `REFUSE_DEADLINE`: a `Params.prOrder` proof failure (`prStampEnd` not
  before `prRelease`).
- `REFUSE_APPROX`: approximate arithmetic names (`ckks`, `approx`,
  `approximate`, `float`, `double`).
- `REFUSE_WORD`: guest use of `Word`, a `Word` op, or a `Word` literal.
- `REFUSE_NOIR`: duplicate Noir `Params` name or `n`/`t` outside `u32`.
- `REFUSE_DEPTH`: TFHE reserve outside `--bits W` or circuit above `65536`
  gates (`TFHE_GATE_MAX`).
- `REFUSE_BRISTOL`: zero or ambiguous closed `Params` (without `--params`),
  unknown `--params`, out-of-range reserve or committee size, or circuit
  above `65536` gates (`BRISTOL_GATE_MAX`).

Thus a program cannot add a data type, an unproved axiom, or general
recursion. Recursion comes only from `fold`, `unfold`, and `elim` (F6, F7).
The compiler writes the target; a program cannot.

## 3. Type formers

The type formers are F1 to F15 of `formers/FORMERS.md`. This language uses
the `tcc-wasm` column of the realization matrix (`formers/tcc-wasm.md`): 14
formers are DONE (F6 and F9 with HOST-LIMIT) and 1 former is PARTIAL (F15).
The table lists every former that is not plain DONE:

| ID | Status on tcc-wasm | Effect on this language | Open item |
|---|---|---|---|
| F6 | DONE over `Nat`, `List`, and domain families; HOST-LIMIT on a run-time tree | `fold` over a family with one recursive field lowers to a loop; constructors with two or more recursive fields at run time give `REFUSE_RUNTIME_TREE`; closed trees fold at compile time. | Host limit (`probe/CAPABILITY.md` sec 3; no PLAN OI) |
| F9 | DONE; HOST-LIMIT on a function value at run time | A lambda stays only as the direct function argument of an eliminator; a run-time function value gives `REFUSE_RUNTIME_CLOSURE`. | Host limit (`probe/CAPABILITY.md` sec 3; no PLAN OI) |
| F15 | PARTIAL: only `domain/domain.lang` declares an indexed family | Indices erase on Wasm while the checker keeps distinct indices apart (used by `Log : Params -> Params -> Type 0`); a program cannot declare a family (R1). Indexed fields are exercised by `Pos` in `examples/bagorbit.lang`. | Host limit (`probe/CAPABILITY.md` sec 7; no PLAN OI) |

Under rule R1 (`docs/PLAN.md` section 3), domain type constructors are
restricted to CM (cell monad: `Log`, `Bids`, `Sealed`) and CC (cocell
comonad: `Machine = Stream Params`), while ambient `Pi`, `Sigma`, `Path`,
`PathP`, `I`, `transp`, `hcomp`, `U`, `Glue`, and `ua` are unrestricted.
Other domain formers are refused with `REFUSE_FORMER`.

## 4. Structures

- **Monad (F5)**: `pure`, `map`, and `bind` on `Option`, `Sum E`, and `List`.
- **Algebra (F6, F7)**: `fold` on `Nat`, `List`, and single-recursive domain
  families (`Bids`, `Members`, `Certificate`, `SealedBids`, `Handles`,
  `Ballots`, `Verdicts`, and indexed `Log` in `domain/domain.lang`); `unfold`
  into `List` with a `Nat` step limit. `Machine` (`Stream Params`) is the CC
  dual of `Log`, constructed with `sCorec`.
- **Filterable (F8)**: `filter` on `Option` and `List`.
- **Host and domain limits**: the host does not support a run-time tree fold
  (F6 HOST-LIMIT, `REFUSE_RUNTIME_TREE`). Closed domain lists are bounded at
  1024 entries (`REFUSE_BOUND`), while indexed `Log` and `Verdicts` have no
  static bound (`OI-36`).

## 5. Core types

The 21 core types below are the domain types of `design/DESIGN.md` section 3
(`docs/PLAN.md` section 4.1). All families are declared in
`domain/domain.lang` (probe-forced by rule R1, `probe/CAPABILITY.md` sections
2 and 7). Booleans use `Sum Unit Unit` (`inr unit` is yes), and the design
argument `Message` reads as `Hash` (`Q-S5-3 (a)`). `Word` is listed last as a
crypto-prelude-only type (`Q-S1-7 (a)`).

| Type | Meaning (design section) | Definition |
|---|---|---|
| `AucID` | Name of one auction (sec 3) | `family AucID := aucId (auTag : Size)` |
| `Slot` | Deposit slot `s` (sec 3) | `family Slot := slot (soTag : Size)` |
| `Height` | Position in the log; only time (sec 3) | `family Height := height (htOf : Size)` |
| `Hash` | Abstract hash; Poseidon at T2 and in the crypto prelude (sec 3) | `family Hash := hash (hsTag : Fe)` |
| `Root` | Deposit Merkle root `root_s` (sec 3) | `family Root := root (rtHash : Hash)` |
| `Handle` | Per-auction bidder handle `hu = Hash(rho_u, AucID)` (sec 3) | `family Handle := handle (hdHash : Hash)` |
| `Commitment` | Sealed-bid commitment `cm = Hash(tx, C_u)` (sec 3) | `family Commitment := commitment (coHash : Hash)` |
| `Deposit` | Deposit leaf `(A_u, C_u)` (sec 3) | `family Deposit := deposit (dpOwner : Size) (dpSecret : Hash)` |
| `EligibilityProof` | Groth16 proof `pi^m` for `(root_s, hu, cm)` (sec 3) | `family EligibilityProof := elgProof (epA : Pt1) (epB : Pt2) (epC : Pt1)` |
| `Amount` | Bid or price, unary bounded family (`OI-21`, sec 3) | `family Amount := amZero \| amSucc (amPred : Amount)` |
| `SealedBid` | Bid carrying handle, commitment, proof, and sealed amount (sec 3) | `family SealedBid := sealedBid (sbHandle : Handle) (sbCommit : Commitment) (sbProof : EligibilityProof) (sbBid : Sealed Amount)` |
| `Party` | Committee member BN254 G1 key (sec 3) | `family Party := party (ptKey : Pt1)` |
| `Committee` | Members, threshold `t`, fault bound `f`, with G1 (`cmSafe`) and G2 (`cmCensor`) proof fields (sec 3) | `family Committee := committee (cmMembers : Members) (cmT : Size) (cmF : Size) (cmSafe : Path (Sum Unit Unit) (cmG1 cmMembers cmT cmF) (inr unit)) (cmCensor : Path (Sum Unit Unit) (cmG2 cmMembers cmT cmF) (inr unit))` |
| `Certificate` | List of Schnorr signatures `(signer, R, s)` on one message (sec 3) | `family Certificate := ctNil \| ctCons (ctSigner : Party) (ctR : Pt1) (ctS : Fe) (ctRest : Certificate)` |
| `Verdict` | Explicit acceptance or rejection result (sec 3) | `family Verdict := valid \| invalid (vdWhy : Reason)` |
| `Reason` | Rejection reasons (sec 3, `docs/PLAN.md` sec 2) | `family Reason := badCert \| badProof \| late \| early \| slashed \| notAccepted \| wrongHeight \| malformed` |
| `Outcome` | Winner index and clearing price, or `noSale` (sec 3) | `family Outcome := noSale \| sale (slWinner : Size) (slPrice : Amount)` |
| `Params` | Auction rule, reserve, committee, amend threshold `ta`, slot, deadlines, with G3 (`prFork`) and deadline-order (`prOrder`) proof fields (sec 3) | `family Params := params (prRule : Rule) (prReserve : Amount) (prCommittee : Committee) (prAmendT : Size) (prSlot : Slot) (prStampEnd : Height) (prRelease : Height) (prFork : Path (Sum Unit Unit) (prG3 prCommittee prAmendT) (inr unit)) (prOrder : Path (Sum Unit Unit) (htLt prStampEnd prRelease) (inr unit))` |
| `Amendment` | Governance change to `amTo` with ballots (sec 3) | `family Amendment := amendment (amTag : Size) (amTo : Params) (amBallots : Ballots)` |
| `Ballot` | Committee vote on a topic hash (sec 3) | `family Ballot := ballot (blVoter : Party) (blTopic : Hash) (blYes : Sum Unit Unit)` |
| `Log` | Ordered entries indexed by start and end `Params` (sec 3; probe-forced F15 domain-only indexed family, `probe/CAPABILITY.md` sec 7) | `family Log : Params -> Params -> Type 0 := lgNil (lgNilOf : Params) : Log lgNilOf lgNilOf \| lgCons (lgFrom : Params) (lgMid : Params) (lgTo : Params) (lgHead : Entry lgFrom lgMid) (lgTail : Log lgMid lgTo) : Log lgFrom lgTo` |
| `Word` | Wrapping 32-bit word; crypto prelude only, refused in guest mode by `REFUSE_WORD` (sec 3, sec 4) | Builtin kernel type (`src/front/core.h`); `Fe` and `Seed` wrap 8 `Word` fields |

Support families declared in `domain/domain.lang` (not core names): `Size`,
`Rule` (`firstPrice | secondPrice`), `Bids`, `Members`, `Sealed` (`sealed
family Sealed (A : Type 0) := seal (sealOf : A)`), `SealedBids`, `Handles`,
`Ballots`, `Verdicts`, `Opening` (carrying `opOk` for law P2), `OutcomeProof`,
`ShareProof`, `Entry`, `Fe`, `Pt1`, `Pt2`, and `Seed`.

## 6. Core operations

The 10 core operations below are the operations of `design/DESIGN.md` section
4 (`docs/PLAN.md` section 4.2). Every operation is total: failed checks
return `invalid Reason`, `inl unit`, or `noSale`. The design name `amend` is
spelled `amendCheck` because the host DAO prelude owns `amend` (rule R4).

| Operation | Type | Meaning (design section) |
|---|---|---|
| `checkCert` | `Committee -> Hash -> Certificate -> Sum Unit Unit` | Verifies at least `t` distinct committee members signed the message hash with Schnorr (sec 4) |
| `elgVrf` | `Root -> Handle -> Commitment -> EligibilityProof -> Sum Unit Unit` | Groth16 eligibility verification on `(root, handle, commitment)` (Alg 2, sec 4) |
| `admit` | `Params -> Handles -> Root -> SealedBid -> Height -> Certificate -> Verdict` | Checks stamp height `<= prStampEnd`, canonical commitment and timestamp certificate, unslashed handle, and `elgVrf` (sec 4) |
| `slash` | `Root -> Handle -> Commitment -> EligibilityProof -> Commitment -> EligibilityProof -> Verdict` | Two distinct commitments with valid eligibility proofs under one handle yield `valid` slash evidence (sec 4; `Root` arg in `OI-33`) |
| `release` | `Opening -> SealedBids -> Bids` | Unseals bids only with a certified `Opening` (`opOk` enforces law P2, sec 4) |
| `outcome` | `Rule -> Amount -> Bids -> Outcome` | First-price or second-price clearing with reserve and lowest-index tie-break, using only allowed `Amount` ops (sec 4) |
| `authorize` | `Params -> Hash -> Ballots -> Sum Unit Unit` | Counts distinct committee yes-ballots on a topic hash against `prAmendT` (`ta`, sec 4) |
| `amendCheck` | `Params -> Amendment -> Certificate -> Verdict` | Checks `authorize` on `amendMsg` and `checkCert` on the committee certificate (design word `amend`, sec 4) |
| `paramsAt` | `(P : Params) -> (Q : Params) -> Log P Q -> Height -> Params` | Returns the active `Params` at a log `Height` (sec 4; `G5`) |
| `replay` | `(P : Params) -> (Q : Params) -> Log P Q -> Verdicts` | Replays a `Log` left to right, threading slashed handles into later `admit` checks (sec 4) |

The crypto prelude in `domain/domain.lang` (terms over `Word`, `--kit` mode)
implements BN254 field and curve arithmetic, Poseidon, keccak-256, Schnorr,
BN254 pairing (`pairCheck` / C oracle `pairCheckC`, `OI-38`), Groth16
verification (`g16Verify`, `outcomeVrf`, `shareVrf`), MPC output attestation
(`outcomeAtt`), WRK party rounds (`domain/wrk.lang`), and ChaCha20
(`sdExpand`).

`docs/PLAN.md` section 6 pins 31 explicit law rows (`10 DISCHARGED`,
`13 ASSUMED`, `2 AT TARGET`, `6 EXTERNAL`), cross-checked against
`src/front/plantab.c` by `test/gate.sh`:

- `DISCHARGED` (10): `P2` (`Opening.opOk`), `P3` (`p3Slash`, `p3Replay`),
  `G1` (`Committee.cmSafe`), `G2` (`Committee.cmCensor`), `G3`
  (`Params.prFork`), `G4` (`appendNilL`, `appendNilR`, `appendAssoc`), `G5`
  (`paramsAt`), and `A1`, `A2`, `A4` (`outcome` laws in `domain/domain.lang`).
- `ASSUMED` (13): `P1`, `P4`, `P5`, `Z1`, `Z2`, `Z3`, `Z5`, `M1`, `M3`,
  `K1`, `K2`, `K3`, `K4`.
- `AT TARGET` (2): `F1` (TFHE bootstrap depth bound) and `Z4` (Noir circuit
  tests, `nargo 1.0.0`).
- `EXTERNAL` (6): `G6`, `A3`, `M2`, `K5`, `E1` (581-row crypto oracle, 0
  mismatches), `E2`.

## 7. Target and instance encoding

For T1 Wasm (`langc build PROG -o OUT`), an exported entry is a top-level
definition in one of three forms (`docs/host/README.md`):

- Scalar form: declared type `Nat`, `Flag`, or `Word`, or a first-order
  function from `Nat`, `Flag`, `Word`, and `Amount` arguments to a `Nat`,
  `Flag`, or `Word` result, each encoded as one `i64`.
- Host / slot form: a first-order function taking bounded lists or returning
  a family (`domain/t1.lang` entries `admitT1`, `slashT1`, `releaseT1`,
  `authorizeT1`, `amendCheckT1`, `outcomeT1`, `shareVrfT1`). Parameter slots
  start at byte 64 after 8 output words (`64 + 8 * S`). Status `0` is ok,
  `1` is a list above 1024 or a slot word out of range, and `2` is `inl unit`
  (law check failed).
- Image form: `paramsAtT1` (16393 words for `Params`) and `replayT1` (8195
  words for `Replayed`), writing the output slot image immediately after the
  input parameter slots so the host (`gaveld`) can feed state back across log
  steps.

For T2 to T5, `langc` subcommands inspect closed `Params` definitions or the
whole program.

Proof erasure: types, universes, `Path` proofs, and family indices erase on
Wasm (`formers/tcc-wasm.md`, `probe/CAPABILITY.md` sections 5, 7, 9). Every
emitted Wasm operation is total, memory is fixed (`min == max`), no
`unreachable` instruction is emitted, `div_u`/`rem_u` are guarded, `br_table`
has a default, and every runtime value is one word.

| Target | Encoding | Verification |
|---|---|---|
| T1 Wasm (primary) | Zero-import Wasm MVP module with exported entries and fixed linear memory; replayed step by step by `build/gaveld MODULE TRACE` (offline demo `D1` to `D8`) | `wasm-validate`, `wasm-objdump -x`, `build/notraptool`, differential vs `node` and `build/enginetool`, `build/gaveld` replay |
| T2 Noir | `langc [--kit] noir PROG` writes `noir/gavel/src/lib.nr` (`r_elig`, `r_outcome` with 4 publics including `bids_cm`, `r_share`, `RULE_`/`RESERVE_`/`N_`/`T_` globals, Merkle depth 8) | Golden files `test/noir/{auction,none}.nr`, 6 KATs via `build/cryptotool noirkat`, `nargo 1.0.0` (38/38 outside offline gate, `Z4`) |
| T3 TFHE | `langc [--kit] tfhe PROG [--bids M] [--bits W]` writes RFC 8785 JSONL balanced Boolean compare circuits per closed `Params` with CGGI 128-bit parameters (`OI-16` closed), gate cap `65536` | `build/tfhetool`, `REFUSE_DEPTH`, static depth bound `F1` |
| T4 Bristol / WRK | `langc [--kit] bristol PROG [--kind auction\|tally] [--params NAME] [--bids M] [--bits W]` writes KU Leuven Bristol Fashion circuits over `AND`/`XOR`/`INV`; `domain/wrk.lang` provides 34 pure WRK party entries across 5 stages, driven over TCP by `gaveld member` (TLS by proxy, `getentropy(32)`) | `build/bristoltool` (format, DAG, 64-way exhaustive up to 12 inputs), `build/wrktool`, `build/membertool`, `make check-member-full` |
| T5 JSONL | `langc [--kit] report PROG` writes RFC 8785 (JCS) JSON Lines carrying law counts, leak tags (`OI-10`, `OI-14`), closed `Params` margins (G1 to G3), `Outcome` facts, and `Log` heights | `build/reporttool`, `build/jsontool` |

Two agent interfaces sit on the same compiler front end:

- `langc [--kit] mcp` (`docs/MCP.md`): stateless NDJSON JSON-RPC 2.0 over
  stdio, protocol pin `2025-11-25`, 1 MiB line cap, RFC 8785 JCS lines, 5
  tools (`check`, `fmt`, `explain`, `list-base`, `show-law`), 0 network use.
- `langc serve` (`docs/SERVE.md`): stateless HTTP/1.1 with 0 external
  dependencies, 7 routes (`GET /health` free; `POST /mcp`; `POST
  /v1/tools/{check,fmt,explain,list-base,show-law}` behind x402 v2 at `$0.01
  USDC`, CAIP-2 `eip155:8453` or `eip155:84532`, loopback facilitator in
  tests, guest mode `source` only).

## 8. Host and target

- Host: `tcc-wasm` (TinyCC Wasm host kit, AArch64 Darwin).
- Pinned toolchain (`PIN`, kit validation green on 2026-10-08): TinyCC
  `0.9.28rc` (`2026-09-04`, `mob@0fb54300`), `node v23.10.0`,
  `wasm-validate 1.0.39`, and `wasm-objdump 1.0.39`. Host binaries
  (`gaveld`, `enginetool`, `wrktool`, `membertool`) build with `$(CC)
  -std=c99 -O2 -Wall -Werror`; `make check-clang` syntax-checks every C file
  with `cc -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only`.
  `make build` builds 19 binaries (`langc`, `gaveld`, and 17 verification
  tools).
- Probe facts from `probe/CAPABILITY.md` that set the design:
  - Single-file input up to 1 MiB with no import form; `domain/domain.lang`
    is embedded via `gen/embed.c` (section 2).
  - Totality by `fold`, `unfold`, and `elim` only, bounded by checker/eval
    depth 2000, parser nesting 1000, eval fuel 40000000, and 1 GiB arena;
    run-time trees and closures are refused (section 3).
  - `Nat` is u64 (`0 .. 18446744073709551615`), `natAdd` returns
    `Option Nat`, `natSub` saturates at 0, `natDiv`/`natMod` take
    `NonZero Nat`, and there is no `natMul` (section 4).
  - Direct Wasm section emission with fixed memory and zero-trap forms
    (section 5).
  - Parametric/indexed families live only in `domain/domain.lang` with
    erased Wasm indices (F15 PARTIAL, section 7).
  - Every `axiom` declaration is refused (`REFUSE_AXIOM`, section 10), so
    the axiom set of every accepted program is empty.
- Compiler output and gate checks: `make check` runs `test/gate.sh`,
  `test/review.sh`, `build/fronttool`, `build/pathtool` (Cubical path and
  HIT regressions), `build/metatool --unit`, and `make check-clang` offline
  (97 kept lines; see `docs/VALIDATION.md`). `make check-baseline` checks the
  S21 offline token baseline (`2.40x` Python, `3.57x` Rust over `G1` to `G5`,
  `token outputs: 5 of 5` for the Python programs, `docs/TOKEN-BASELINE.md`).
  The Rust files are fixed text; their outputs were last compared on
  2026-12-11.

## 9. Open items

Open items are numbered `OI-1` to `OI-50` in `docs/PLAN.md` section 13 (50
items total: 16 `CLOSED`, 4 enforced/measured/scoped/stated, and 30 open or
standing). All USER rulings (`Q-S0-*` through `Q-S22-6`) are recorded in
`docs/PLAN.md` section 1. No new open-item numbers are added here; the
unclosed items remain documented M0 limits:

- **Post-M0 milestone drivers**: `OI-50` (live `make tokens` API counts not
  run; offline `build/tokcount` estimate committed), `OI-39` (bundled
  Groth16 keys and stub circuits in `test/noir/` are test-only with fixed
  phase-2 entropy; production setup needed), `OI-47` (`noir/outcome` takes 4
  publics including `bids_cm` while guest `outcomeVrf` takes 3), `OI-46`
  (`amendMsg` hashes only `amTag`, not `amTo` or ballots), `OI-44` (no
  distinct `outcomeAtt` message for `noSale`), `OI-48` (Bristol tally hits
  the 1 GiB `langc` arena limit above `n = 256`; `n = 512` and `n = 1024`
  exit 1 OOM), `OI-19` (`make check` stays offline; live `make check-testnet`
  withdrawn by `Q-S18b-8 (a)` and left operator-only), and `OI-49`
  (`server.json` has no release `packages` or hosted `remotes`).
- **Protocol and model limits**: `OI-5` (eligibility relation has no deposit
  activity check), `OI-6` and `OI-37` (`AucID` is a private witness of
  `r_elig`), `OI-7` and `OI-33` (`slashUsr` takes no slot argument; `slash`
  takes `Root`), `OI-8` (leaf/node/Poseidon encoding pinned by S8/S8b),
  `OI-9` (committee loss freezes the system; recovery requires a clock),
  `OI-10` (outcome reveals winner and price; tagged in T5), `OI-11` (views
  up to indistinguishability), `OI-13` (TLS proxy and deployment are USER
  steps), `OI-14` (WRK MPC can abort; tagged in T5), `OI-24` (`ta > n - f`
  blocks honest amendments, stated at S7).
- **Kernel, domain, and tool limits**: `OI-12` (server request bounds
  enforced S18), `OI-17` (Wasm pairing cost measured in part S8b), `OI-21`
  (`Amount` is unary), `OI-22`, `OI-26`, and `OI-36` (`REFUSE_BOUND` checks
  closed lists only; `Log` and `Verdicts` have no static bound), `OI-23`
  (kernel slot `Outcome` renamed `DaoOutcome`), `OI-32` (slot root
  certificate is not an argument of `admit`), `OI-35` (release sits outside
  `Log`), `OI-38` (full guest pairing exceeds the 1 GiB eval arena;
  `g16Verify` calls `pairCheckC`), `OI-40` (`sdExpand` emits `Word` blocks
  only), `OI-42` (`outcomeAtt` requires all `n` signatures rather than `t`),
  `OI-43` (no gate row exercises the `ccGate` guard), and `OI-45` (closed
  `feToMont` hashing costs 47% more check CPU).
- **Host-kit and external protocol tracking (no PLAN OI number)**: F6
  run-time tree fold, F9 run-time closure, and F15 partial indexed families
  are host limits recorded in `probe/CAPABILITY.md`; MCP `2026-07-28` is
  tracked open in `docs/MCP.md`.

## 10. Milestones

| Milestone | Content |
|---|---|
| M0 | Slices S0 to S22: host probe (`probe/CAPABILITY.md`); Cubical TT kernel and R0/R1 checks; 21 core types, 10 core operations, and 31 law rows (10 discharged); crypto prelude; targets T1 to T5 and `gaveld` replay/member modes; `langc fmt`, `check --json`, `mcp`, and `serve` (x402 v2); discovery and funding metadata; `skills/gavel-lang/SKILL.md`; S21 offline token baseline (`docs/TOKEN-BASELINE.md`); S22 final records (`SPEC.md`, `probe/CAPABILITY.md`, `docs/VALIDATION.md`) and B3 candidate milestones. |

Status (2026-12-10): M0 DONE (S0 to S22; see `docs/VALIDATION.md` and
`docs/STATUS.md`).

Post-M0 work is defined as five candidate milestones in `docs/PLAN.md`
section 9 (`Candidate milestones (B3)`). They are candidates only (not
funded, not scheduled, and not part of `make check`; any AgentFund campaign
is USER-only):

- `M1`: Live API token counts (closes `OI-50`).
- `M2`: Production Groth16 setup and 4-public `outcomeVrf` (closes `OI-39`,
  `OI-47`).
- `M3`: Bind `amTo` in `amendMsg` and add a `noSale` attestation (closes
  `OI-46`, `OI-44`).
- `M4`: Bristol tally arena lift above `n = 256` (closes `OI-48`).
- `M5`: Live Base Sepolia x402 run, or MCP release `packages` and hosted
  `remotes` (exercises `OI-19` or closes `OI-49`).
