---
name: gavel-lang
description: Write, check, format, evaluate and report gavel-lang programs for off-chain ZK, FHE and MPC sealed-bid auctions under t-of-n self-amending governance using langc, langc mcp and langc serve.
---

# gavel-lang

## Routing rule

Use gavel-lang when you specify or verify an off-chain ZK, FHE and MPC
sealed-bid auction under off-chain t-of-n self-amending governance
(`arXiv:2606.14939`). Every admitted program is total and free of runtime
errors: rejections are explicit `Verdict` values or static refusal codes,
and one specification drives T1 zero-import Wasm (`gaveld`), T2 Noir
Groth16, T3 TFHE compare circuits, T4 Bristol Fashion / WRK member MPC,
and T5 RFC 8785 JSONL reports.

| Use gavel-lang when | Use something else when |
|---|---|
| You specify an off-chain sealed-bid auction with ZK eligibility, FHE/MPC clearing, and off-chain t-of-n governance. | The auction lives on-chain in an EVM contract (use `sealed-lang`). |
| You need first-price or second-price clearing with reserves, lowest-index tie-breaks, slashing, and zero runtime errors. | You only need threshold authority or governance without an auction (use `ratify-lang`). |
| You require exact integer arithmetic across FHE (`langc tfhe`), MPC (`langc bristol`), and ZK (`langc noir`). | You need approximate arithmetic (CKKS, floating-point); `gavel-lang` refuses `ckks`, `approx`, `approximate`, `float`, and `double` (`REFUSE_APPROX`). |
| You model protocol progression by deterministic log heights (`Height`), with deadlines ordered in `Params`. | You depend on wall-clock time or host ticks; `gavel-lang` refuses wall-clock names (`REFUSE_CLOCK`). |
| Explicit assumptions and limits are acceptable: outcome reveals winner and price (`OI-10`), WRK MPC has abort without guaranteed output (`OI-14`), and bundled Groth16 keys are test keys (`OI-39`). | You need hidden-winner clearing, guaranteed-output MPC, or audited production Groth16 ceremony keys today. |

Start with examples `G1` to `G5` below, and see `README.md`,
`docs/MCP.md`, and `docs/SERVE.md` for full details.

## Guest mode and kit mode

`build/langc` has two check modes:

- Guest mode (`build/langc check PROG`, `build/langc mcp`, and
  `build/langc serve`, which is always guest mode and refuses `--kit`
  with exit 2): admits the domain carriers, operations, golden fixtures,
  and proved laws of `domain/domain.lang` (`Amount`, `Bids`, `Rule`,
  `Outcome`, `Party`, `Members`, `Committee`, `Params`, `Sealed`,
  `SealedBid`, `SealedBids`, `Opening`, `EligibilityProof`,
  `Certificate`, `Ballot`, `Ballots`, `Amendment`, `Entry`, `Log`,
  `Verdict`, `Verdicts`, `Height`, `Slot`, `Size`, `Hash`, `Root`,
  `Handle`, `Commitment`, `AucID`, `Path`, `Unit`, `Sum`, `FreeMon`).
  Guest mode refuses kit-only items (`REFUSE_KIT`), cons-list or cell
  names outside `FreeMon` (`REFUSE_CELL`), and the `Word` type, `Word`
  operations, or `Word` literals (`REFUSE_WORD`).
- Kit mode (`build/langc --kit check PROG`, `build/langc --kit mcp`):
  admits `Word`, `Nat`, `Flag`, `List`, and trusted kit primitives used
  by `domain/t1.lang`, `domain/wrk.lang`, and the kit gate tests. All
  five examples `G1` to `G5` in `examples/skill/` run in pure guest mode
  without `--kit`.

## The loop

Run all commands from the repository root after `make build`.

1. Inspect the 31 base names and 31 law rows with `build/langc list-base`
   and `build/langc show-law [LAW]` (or MCP `list-base` and `show-law`).
2. Write `PROG.lang` in guest mode using admitted domain carriers and
   total combinators. Do not use wall-clock names, approximate arithmetic
   words, `Word`, new `family` or `cofamily` declarations, `axiom`, or
   recursion.
3. Check the program with `build/langc check --json PROG.lang` (or MCP
   `check`). Wire output is one RFC 8785 JCS line without extra spaces;
   on `examples/skill/g1-second-price.lang` it carries `diagnostics` and
   `progress` (`parsed`, `typed`, and the `10/13/2/6 = 31` law counts):

```json
{
  "diagnostics": [],
  "progress": {
    "laws_assumed": 13,
    "laws_at_target": 2,
    "laws_discharged": 10,
    "laws_external": 6,
    "laws_total": 31,
    "parsed": 8,
    "typed": 8
  }
}
```

4. When a program is refused (exit 1), run `build/langc explain CODE`
   (or MCP `explain`) on the diagnostic `code` and apply the fix hint.
5. Format into canonical form with `build/langc fmt PROG.lang` and check
   idempotence with `build/langc fmt --check PROG.lang` (exit 0, 0 bytes
   output; canonical form places one blank line between top-level defs
   and wraps long defs after `:=` with a 2-space indent).
6. Evaluate closed witnesses with `build/langc eval PROG.lang NAME`,
   emit the T5 RFC 8785 JSONL closed-fact report with
   `build/langc report PROG.lang`, or export targets (`build`, `noir`,
   `tfhe`, `bristol`).

An agent can drive steps 1 to 5 offline over stdio JSON-RPC 2.0 NDJSON
(MCP `2025-11-25`) via `build/langc mcp` (5 tools: `check`, `fmt`,
`explain`, `list-base`, `show-law`; 0 network, `docs/MCP.md`), or over
HTTP via `build/langc serve` (7 routes: `GET /health`, `POST /mcp`, and
five `POST /v1/tools/*` routes behind x402 v2 at flat `$0.01 USDC` on
Base or Base Sepolia; always guest mode with inline `source` only,
`docs/SERVE.md`).

## Verbs

```text
usage: langc [--kit] check [--json] PROG
       langc [--kit] eval PROG NAME [ARGS...]
       langc [--kit] ir PROG
       langc [--kit] abi PROG [--text]
       langc [--kit] build PROG -o OUT [--runtime]
       langc [--kit] report PROG
       langc [--kit] noir PROG
       langc [--kit] tfhe PROG [--bids M] [--bits W]
       langc [--kit] bristol PROG [--kind auction|tally] [--params NAME] [--bids M] [--bits W]
       langc [--kit] fmt [--check] PROG
       langc [--kit] explain CODE
       langc [--kit] list-base
       langc [--kit] show-law [LAW]
       langc [--kit] mcp
       langc serve --pay-to ADDR --facilitator URL --network NAME [--bind IP] [--port PORT] [--public-url URL] [--count-log PATH] [--max-requests N]
--kit: the kit mode, the trusted test scope of the kit gate
```

The 5 tools of `langc mcp` (`docs/MCP.md`) and `langc serve`
(`docs/SERVE.md`; over HTTP `check` and `fmt` accept `source` only):

| Tool | Arguments | CLI equivalent | HTTP route (`$0.01 USDC`) |
|---|---|---|---|
| `check` | `path` or `source` (XOR; `source` only over HTTP) | `langc check --json PATH` | `POST /v1/tools/check` |
| `fmt` | `path` or `source` (XOR; `source` only over HTTP) | `langc fmt PATH` | `POST /v1/tools/fmt` |
| `explain` | `code` | `langc explain CODE` | `POST /v1/tools/explain` |
| `list-base` | none | `langc list-base` | `POST /v1/tools/list-base` |
| `show-law` | optional `law` | `langc show-law [LAW]` | `POST /v1/tools/show-law` |

For compiled execution, `build/gaveld MODULE.wasm TRACE` replays
deterministic T1 Wasm traces (verified on `test/demo/D1.txt` to
`D8.txt`), and `build/gaveld member ...` runs the T4 WRK
authenticated-garbling member protocol (`docs/WRK-PROTOCOL.md`).

## Refusal quick reference

These 16 codes are the section-7 domain and target refusals of
`docs/PLAN.md` and `src/front/codes.c` (note `REFUSE_CELL` holds the
inline CM/CC check alongside `REFUSE_FORMER`). Run
`build/langc explain CODE` for the fix text of all 71 diagnostic codes.

| Code | Cause | Repair |
|---|---|---|
| `REFUSE_PARTIAL` | Partial kit word. | Use a total word instead of a partial name. |
| `REFUSE_BOUND` | Closed `Bids`, `Members`, `SealedBids`, `Handles`, `Ballots`, or `Certificate` exceeds 1024 entries. | Decrease the closed value to 1024 entries or fewer. |
| `REFUSE_AMOUNT` | Non-literal `Amount` operation outside compare, select, max, and second max. | Restrict `Amount` ops to compare, select, max, and second max. |
| `REFUSE_FORMER` | Type constructor outside CM or CC (`REFUSE_CELL` checks inline cons-list names). | Use `FreeMon` and the admitted CM/CC constructors of `domain/domain.lang`. |
| `REFUSE_FIXPOINT` | General recursion (rule R3) or `enAmend` whose `eaOk` field does not check. | Use only earlier defs, and provide a valid `eaOk` proof. |
| `REFUSE_CLOCK` | Wall-clock or host-tick name (`now`, `block`, `timestamp`, `time`, `clock`, `epoch`, `deadline`, `timeout`, `expires`). | Measure time by log `Height` and rename the item. |
| `REFUSE_PEEK` | Guest def reads a `Sealed` value, or `opOk` does not check. | Do not inspect `Sealed` in guest defs; satisfy `opOk` with a valid `Opening`. |
| `REFUSE_SAFETY` | Committee G1 field fails (`t <= f` or duplicate party). | Keep members distinct and set `f < t`. |
| `REFUSE_CENSOR` | Committee G2 field fails (`n - f < t`). | Set `t + f <= n`. |
| `REFUSE_FORK` | Params G3 field fails (`2*ta - n <= f`). | Set `n + f < 2*ta`. |
| `REFUSE_DEADLINE` | Params `prOrder` field fails (`prStampEnd` not before `prRelease`). | Order deadlines so `prStampEnd < prRelease`. |
| `REFUSE_APPROX` | Approximate word (`ckks`, `approx`, `approximate`, `float`, `double`). | Rename the item and use exact `Amount` arithmetic. |
| `REFUSE_WORD` | Guest program uses `Word` type, op, or literal. | Remove `Word` from guest code (only `domain/domain.lang` and `--kit` may use it). |
| `REFUSE_NOIR` | Duplicate Noir `Params` name or `n`/`t` outside `u32`. | Use unique Noir names and `u32`-range `n`, `t`. |
| `REFUSE_DEPTH` | TFHE reserve outside `--bits W` or circuit exceeds `65536` gates. | Keep reserve inside `[0, 2^W)` and circuit within `65536` gates. |
| `REFUSE_BRISTOL` | Zero/ambiguous `Params`, unknown `--params`, out-of-range reserve/`n`/`ta`, or > `65536` gates. | Select one in-range `Params` and keep circuit within `65536` gates. |

## Examples

All 5 graded examples run in pure guest mode (no `--kit`). Run every
command from the repository root. Each `text` block holds the exact
combined stdout and stderr of the command (an empty `text` block for
`fmt --check` 0-byte output), verified by `build/skilltool`
(`test/skilltool.c`).

### G1

Second-price auction in guest mode. Bids are 3, 5, and 2 with reserve 0.
The top bid 5 at index 1 wins; first price is 5 and second price is 3
(laws A1 and A2), witnessed by `refl`.

File: examples/skill/g1-second-price.lang

```lang
-- G1: a second-price auction in guest mode. The bids are 3, 5 and 2 with
-- the reserve 0. The top bid 5 at index 1 wins. The first price is 5 and
-- the second price is the next bid 3 (laws A1 and A2).
def two : Amount := amSucc (amSucc amZero)

def three : Amount := amSucc (amSucc (amSucc amZero))

def five : Amount := amSucc (amSucc (amSucc (amSucc (amSucc amZero))))

def bids : Bids := bdCons three (bdCons five (bdCons two bdNil))

def firstOf : Outcome := outcome firstPrice amZero bids

def secondOf : Outcome := outcome secondPrice amZero bids

def firstIsTop : Path Outcome firstOf (sale (szS sz0) five) := refl

def secondIsNext : Path Outcome secondOf (sale (szS sz0) three) := refl
```

`build/langc check examples/skill/g1-second-price.lang` gives:

```text
ok
```

The exit code is 0.

`build/langc fmt --check examples/skill/g1-second-price.lang` gives:

```text
```

The exit code is 0.

`build/langc eval examples/skill/g1-second-price.lang secondOf` gives:

```text
sale (szS sz0) (amSucc (amSucc (amSucc amZero)))
```

The exit code is 0.

`build/langc report examples/skill/g1-second-price.lang` gives:

```text
{"gavel":1,"kind":"program","laws_assumed":13,"laws_at_target":2,"laws_discharged":10,"laws_external":6,"laws_total":31,"leaks":["OI-10","OI-14"],"logs":0,"outcomes":2,"params":0}
{"gavel":1,"kind":"outcome","name":"firstOf","price":5,"result":"sale","winner":1}
{"gavel":1,"kind":"outcome","name":"secondOf","price":3,"result":"sale","winner":1}
```

The exit code is 0.

### G2

Reserve and tie-break in guest mode. A tie goes to the lowest index
(law A4), bids below the reserve are ineligible (`noSale`), and the
second-price floor never drops below the reserve (law A2).

File: examples/skill/g2-reserve-tie.lang

```lang
-- G2: a reserve and a tie in guest mode. A tie goes to the lowest index
-- (law A4). A bid below the reserve is not eligible. Under the second price
-- the price is never below the reserve (law A2).
def two : Amount := amSucc (amSucc amZero)

def three : Amount := amSucc (amSucc (amSucc amZero))

def four : Amount := amSucc (amSucc (amSucc (amSucc amZero)))

def five : Amount := amSucc (amSucc (amSucc (amSucc (amSucc amZero))))

def bids : Bids := bdCons three (bdCons five (bdCons two bdNil))

def tied : Bids := bdCons five (bdCons five (bdCons two bdNil))

def low : Bids := bdCons three (bdCons two bdNil)

def tieOf : Outcome := outcome secondPrice amZero tied

def noneOf : Outcome := outcome firstPrice five low

def floorOf : Outcome := outcome secondPrice five bids

def oneEligOf : Outcome := outcome secondPrice four bids

def tieSecond : Path Outcome tieOf (sale sz0 five) := refl

def belowReserve : Path Outcome noneOf noSale := refl

def reserveFloor : Path Outcome floorOf (sale (szS sz0) five) := refl

def oneEligible : Path Outcome oneEligOf (sale (szS sz0) four) := refl
```

`build/langc check examples/skill/g2-reserve-tie.lang` gives:

```text
ok
```

The exit code is 0.

`build/langc fmt --check examples/skill/g2-reserve-tie.lang` gives:

```text
```

The exit code is 0.

`build/langc eval examples/skill/g2-reserve-tie.lang tieOf` gives:

```text
sale sz0 (amSucc (amSucc (amSucc (amSucc (amSucc amZero)))))
```

The exit code is 0.

`build/langc eval examples/skill/g2-reserve-tie.lang noneOf` gives:

```text
noSale
```

The exit code is 0.

`build/langc report examples/skill/g2-reserve-tie.lang` gives:

```text
{"gavel":1,"kind":"program","laws_assumed":13,"laws_at_target":2,"laws_discharged":10,"laws_external":6,"laws_total":31,"leaks":["OI-10","OI-14"],"logs":0,"outcomes":4,"params":0}
{"gavel":1,"kind":"outcome","name":"tieOf","price":5,"result":"sale","winner":0}
{"gavel":1,"kind":"outcome","name":"noneOf","result":"noSale"}
{"gavel":1,"kind":"outcome","name":"floorOf","price":5,"result":"sale","winner":1}
{"gavel":1,"kind":"outcome","name":"oneEligOf","price":4,"result":"sale","winner":1}
```

The exit code is 0.

### G3

Double-bid slashing by evidence in guest mode. `proofA` and `proofB` are
the golden Noir eligibility proofs for two bids sharing deposit handle
`hA` with distinct commitments `cmA` and `cmB`. Equal commitments are
rejected by law P3 (`p3Slash`), and a mismatched proof gives
`invalid badProof` as a total `Verdict` without any runtime error.

File: examples/skill/g3-slash.lang

```lang
-- G3: a slash by evidence in guest mode. proofA and proofB are the golden
-- Noir eligibility proofs of two bids with the same deposit and handle hA
-- and different commitments. Every bad case gives a Verdict, never a
-- runtime error. Equal commitments are not evidence (law P3).
def rootA : Root := root (hash eligPub0)

def hA : Handle := handle (hash eligPub1)

def cmA : Commitment := commitment (hash eligPub2)

def cmB : Commitment := commitment (hash elig2Pub2)

def proofA : EligibilityProof := elgProof eligPrfA eligPrfB eligPrfC

def proofB : EligibilityProof := elgProof elig2PrfA elig2PrfB elig2PrfC

def slashValid : Verdict := slash rootA hA cmA proofA cmB proofB

def slashSame : Verdict := slash rootA hA cmA proofA cmA proofA

def slashBadProof : Verdict := slash rootA hA cmA proofA cmB proofA

def p3Same : Path Verdict slashSame (invalid notAccepted) := p3Slash rootA hA cmA proofA proofA
```

`build/langc check examples/skill/g3-slash.lang` gives:

```text
ok
```

The exit code is 0.

`build/langc fmt --check examples/skill/g3-slash.lang` gives:

```text
```

The exit code is 0.

`build/langc eval examples/skill/g3-slash.lang slashValid` gives:

```text
valid
```

The exit code is 0.

`build/langc eval examples/skill/g3-slash.lang slashSame` gives:

```text
invalid notAccepted
```

The exit code is 0.

`build/langc eval examples/skill/g3-slash.lang slashBadProof` gives:

```text
invalid badProof
```

The exit code is 0.

### G4

Amendment of the auction rule in guest mode. A 4-member committee
(`n = 4`, `t = 3`, `f = 1`, `ta = 3`) satisfies G1, G2, G3, and the
deadline order (`prOrder`) by `refl`. Four yes ballots and four signers
amend `prRule` from `secondPrice` to `firstPrice` (matching demo `D7`
and `OI-46`); missing ballots are rejected with `invalid notAccepted`.
`logRule` and `paramsAt` witness G5 causality at height 0 vs height 1.

File: examples/skill/g4-amend.lang

```lang
-- G4: an amendment of the auction rule in guest mode. The committee has
-- n = 4, t = 3, f = 1 and the amend threshold ta = 3. The refl fields of
-- committee and params check G1, G2, G3 and the deadline order. Four yes
-- ballots and four signers change the rule from secondPrice to firstPrice.
-- The log row is valid only with its refl proof, and paramsAt gives the
-- rule at each height (G5).
def s1 : Size := szS sz0

def s2 : Size := szS (szS sz0)

def s3 : Size := szS (szS (szS sz0))

def p0 : Party := party fxKey1

def p1 : Party := party fxKey2

def p2 : Party := party fxKey3

def p3 : Party := party fxKey4

def members : Members := mbCons p0 (mbCons p1 (mbCons p2 (mbCons p3 mbNil)))

def board : Committee := committee members s3 s1 refl refl

def setup : Params :=
  params secondPrice (amSucc amZero) board s3 (slot sz0) (height s1) (height s2) refl refl

def setupFirst : Params :=
  params firstPrice (amSucc amZero) board s3 (slot sz0) (height s1) (height s2) refl refl

def topicA : Hash := amendMsg (amendment sz0 setupFirst blNil)

def yesA : Party -> Ballot := fun (p : Party) => ballot p topicA (inr unit)

def ballotsA : Ballots :=
  blCons (yesA p0) (blCons (yesA p1) (blCons (yesA p2) (blCons (yesA p3) blNil)))

def certAm : Certificate :=
  ctCons p0 fxAmAK1R fxAmAK1S (ctCons p1 fxAmAK2R fxAmAK2S (ctCons p2 fxAmAK3R fxAmAK3S (ctCons p3 fxAmAK4R fxAmAK4S ctNil)))

def amRule : Amendment := amendment sz0 setupFirst ballotsA

def amendValid : Verdict := amendCheck setup amRule certAm

def amendNoBallots : Verdict := amendCheck setup (amendment sz0 setupFirst blNil) certAm

def entryRule : Entry setup setupFirst := enAmend setup setupFirst sz0 ballotsA certAm refl

def logRule : Log setup setupFirst :=
  lgCons setup setupFirst setupFirst entryRule (lgNil setupFirst)

def ruleAt0 : Path Rule (prRule (paramsAt setup setupFirst logRule (height sz0))) secondPrice :=
  refl

def ruleAt1 : Path Rule (prRule (paramsAt setup setupFirst logRule (height s1))) firstPrice := refl
```

`build/langc check examples/skill/g4-amend.lang` gives:

```text
ok
```

The exit code is 0.

`build/langc fmt --check examples/skill/g4-amend.lang` gives:

```text
```

The exit code is 0.

`build/langc eval examples/skill/g4-amend.lang amendValid` gives:

```text
valid
```

The exit code is 0.

`build/langc eval examples/skill/g4-amend.lang amendNoBallots` gives:

```text
invalid notAccepted
```

The exit code is 0.

`build/langc report examples/skill/g4-amend.lang` gives:

```text
{"gavel":1,"kind":"program","laws_assumed":13,"laws_at_target":2,"laws_discharged":10,"laws_external":6,"laws_total":31,"leaks":["OI-10","OI-14"],"logs":1,"outcomes":0,"params":2}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"kind":"params","n":4,"name":"setup","release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"kind":"params","n":4,"name":"setupFirst","release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"gavel":1,"kind":"log","length":1,"name":"logRule"}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":0,"kind":"height","log":"logRule","n":4,"release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"entry":"amend","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":1,"kind":"height","log":"logRule","n":4,"release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3,"verdict":"valid"}
```

The exit code is 0.

### G5

Full end-to-end demo scenario (`docs/PLAN.md` section 8.5) in guest mode
on the 4-member committee (`n = 4`, `t = 3`, `f = 1`, `ta = 3`,
`secondPrice`, reserve 1, bids 2 and 3): admitted bid (`D1`), late bid
(`D2`), bad proof (`D3`), double-bid slash (`D4`), authorized release
and outcome (`D6`, law P2), amendment to `firstPrice` (`D7`), indexed
log replay (`replayDemo`), and `p3Demo` via `p3Replay`.

File: examples/skill/g5-demo.lang

```lang
-- G5: the demo in guest mode (docs/PLAN.md section 8.5). The committee has
-- n = 4, t = 3, f = 1 and ta = 3, the rule is secondPrice with the reserve
-- 1, and the bids are 2 (hA) and 3 (hB). The rows: an admitted bid, a late
-- bid, a bad proof, a double-bid slash, an authorized release with its
-- outcome, an amendment to firstPrice, and a log replay.
def s1 : Size := szS sz0

def s2 : Size := szS (szS sz0)

def s3 : Size := szS (szS (szS sz0))

def p0 : Party := party fxKey1

def p1 : Party := party fxKey2

def p2 : Party := party fxKey3

def p3 : Party := party fxKey4

def members : Members := mbCons p0 (mbCons p1 (mbCons p2 (mbCons p3 mbNil)))

def board : Committee := committee members s3 s1 refl refl

def setup : Params :=
  params secondPrice (amSucc amZero) board s3 (slot sz0) (height s1) (height s2) refl refl

def auc : AucID := aucId s1

def rootA : Root := root (hash eligPub0)

def rootB : Root := root (hsOf s2)

def hA : Handle := handle (hash eligPub1)

def hB : Handle := handle (hsOf s2)

def cmA : Commitment := commitment (hash eligPub2)

def cmB : Commitment := commitment (hash elig2Pub2)

def proofA : EligibilityProof := elgProof eligPrfA eligPrfB eligPrfC

def proofB : EligibilityProof := elgProof elig2PrfA elig2PrfB elig2PrfC

def bidA : SealedBid := sealedBid hA cmA proofA (seal Amount (amSucc (amSucc amZero)))

def bidB : SealedBid := sealedBid hB cmB proofB (seal Amount (amSucc (amSucc (amSucc amZero))))

-- D1 to D3: three members certify the stamp of cmA at height 1.
def certA : Certificate :=
  ctCons p0 fxStAK1R fxStAK1S (ctCons p1 fxStAK2R fxStAK2S (ctCons p2 fxStAK3R fxStAK3S ctNil))

def admitValid : Verdict := admit setup hlNil rootA bidA (height s1) certA

def admitLate : Verdict :=
  admit setup hlNil rootA bidA (height s2) (ctCons p0 fxStLK1R fxStLK1S (ctCons p1 fxStLK2R fxStLK2S (ctCons p2 fxStLK3R fxStLK3S ctNil)))

def admitBadProof : Verdict := admit setup hlNil rootB bidA (height s1) certA

-- D4: two bids of the handle hA with different commitments.
def slashValid : Verdict := slash rootA hA cmA proofA cmB proofB

-- D6: three members certify the release at height 2 (P2, the refl field).
def openA : Opening :=
  opening auc setup (ctCons p1 fxOpAK2R fxOpAK2S (ctCons p2 fxOpAK3R fxOpAK3S (ctCons p3 fxOpAK4R fxOpAK4S ctNil))) refl

def openedOf : Outcome := outcomeOf setup (release openA (sbCons bidA (sbCons bidB sbNil)))

-- D7: four yes ballots and four signers change the rule to firstPrice.
def setupFirst : Params :=
  params firstPrice (amSucc amZero) board s3 (slot sz0) (height s1) (height s2) refl refl

def topicA : Hash := amendMsg (amendment sz0 setupFirst blNil)

def yesA : Party -> Ballot := fun (p : Party) => ballot p topicA (inr unit)

def ballotsA : Ballots :=
  blCons (yesA p0) (blCons (yesA p1) (blCons (yesA p2) (blCons (yesA p3) blNil)))

def certAm : Certificate :=
  ctCons p0 fxAmAK1R fxAmAK1S (ctCons p1 fxAmAK2R fxAmAK2S (ctCons p2 fxAmAK3R fxAmAK3S (ctCons p3 fxAmAK4R fxAmAK4S ctNil)))

def amRule : Amendment := amendment sz0 setupFirst ballotsA

def amendValid : Verdict := amendCheck setup amRule certAm

-- The log: the amendment, a slash of hA, then a claim of the slashed hA.
def entryRule : Entry setup setupFirst := enAmend setup setupFirst sz0 ballotsA certAm refl

def logDemo : Log setup setupFirst :=
  lgCons setup setupFirst setupFirst entryRule (lgCons setupFirst setupFirst setupFirst (enSlash setupFirst rootA hA cmA proofA cmB proofB) (lgCons setupFirst setupFirst setupFirst (enAdmit setupFirst rootA bidA (height s1) certA) (lgNil setupFirst)))

def replayDemo : Verdicts := replay setup setupFirst logDemo

def p3Demo : Path Verdicts (replay setupFirst setupFirst (lgCons setupFirst setupFirst setupFirst (enSlash setupFirst rootA hA cmA proofA cmA proofA) (lgNil setupFirst))) (vdCons (invalid notAccepted) vdNil) :=
  p3Replay setupFirst rootA hA cmA proofA proofA
```

`build/langc check examples/skill/g5-demo.lang` gives:

```text
ok
```

The exit code is 0.

`build/langc fmt --check examples/skill/g5-demo.lang` gives:

```text
```

The exit code is 0.

`build/langc eval examples/skill/g5-demo.lang openedOf` gives:

```text
sale (szS sz0) (amSucc (amSucc amZero))
```

The exit code is 0.

`build/langc eval examples/skill/g5-demo.lang replayDemo` gives:

```text
vdCons valid (vdCons valid (vdCons (invalid slashed) vdNil))
```

The exit code is 0.

`build/langc report examples/skill/g5-demo.lang` gives:

```text
{"gavel":1,"kind":"program","laws_assumed":13,"laws_at_target":2,"laws_discharged":10,"laws_external":6,"laws_total":31,"leaks":["OI-10","OI-14"],"logs":1,"outcomes":1,"params":2}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"kind":"params","n":4,"name":"setup","release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"kind":"params","n":4,"name":"setupFirst","release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"gavel":1,"kind":"outcome","name":"openedOf","price":2,"result":"sale","winner":1}
{"gavel":1,"kind":"log","length":3,"name":"logDemo"}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":0,"kind":"height","log":"logDemo","n":4,"release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
{"entry":"amend","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":1,"kind":"height","log":"logDemo","n":4,"release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3,"verdict":"valid"}
{"entry":"slash","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":2,"kind":"height","log":"logDemo","n":4,"release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3,"verdict":"valid"}
{"entry":"admit","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"height":3,"kind":"height","log":"logDemo","n":4,"reason":"slashed","release":2,"reserve":1,"rule":"firstPrice","slot":0,"stamp_end":1,"t":3,"ta":3,"verdict":"invalid"}
```

The exit code is 0.

To run the same demo compiled to zero-import T1 Wasm via `build/gaveld`
on the 8 offline trace fixtures `test/demo/D1.txt` to `D8.txt` (verified
by `make check` as `demo rows: 8 checked, 0 mismatches`):

```sh
build/langc --kit build domain/t1.lang -o /tmp/t1r.wasm
for row in test/demo/D1.txt test/demo/D2.txt test/demo/D3.txt test/demo/D4.txt test/demo/D5.txt test/demo/D6.txt test/demo/D7.txt test/demo/D8.txt; do
  build/gaveld /tmp/t1r.wasm "$row"
done
```
