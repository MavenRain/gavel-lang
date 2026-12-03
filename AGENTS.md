# AGENTS.md (DRAFT)

This file is for coding agents that work in this repo or meet gavel-lang
code. It is a DRAFT at S0. Slice S20 makes it final (`docs/PLAN.md`
section 12).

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

Four C programs (`langc` built by TinyCC; `gaveld` built by `$(CC) -O2`,
`docs/PLAN.md` section 8.3, Q-S10-9 (a)):

- `langc`: the compiler.
- `langc mcp`: the authoring MCP server over stdio (planned, S17).
- `langc serve`: the same tools over HTTP behind x402 (planned, S18).
- `gaveld`: the T1 host that runs a compiled module (replay mode built at
  S10; member mode planned, S14c).

## Rules for changes

- No em-dashes or en dashes in any file. The gate refuses them.
- `design/DESIGN.md` section 9 and `design/DIGEST-2606.14939.md` are
  verbatim. Do not edit them.
- Do not add a core type or a core operation that `design/DESIGN.md` does
  not give.
- Do not put a wallet address, a facilitator URL or a key in the repo.
  These are USER inputs.
