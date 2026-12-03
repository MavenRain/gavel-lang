# JSON report (T5)

This file gives the schema of the T5 target (`docs/PLAN.md` section 8.2,
S11, Q-S11-1 to Q-S11-8 (a)). `langc [--kit] report PROG` checks `PROG`,
collects its closed facts and writes JSON Lines to stdout. It does not
lower `PROG`, and `gaveld` does not change (Q-S11-1 (a)).

## Rules for each line

- A line is one JSON object in its RFC 8785 (JCS) form, then `\n`
  (Q-S11-2 (a)). The writer (`src/front/report.c` and `src/jsonout.c`)
  formats the JSON text, then `json_parse` (`host/jsonin.c`) and
  `jcs_write` (`host/jcs.c`) produce the canonical bytes: keys in JCS
  order and no whitespace. `src/jsonout.c`, `host/jsonin.c` and
  `host/jcs.c` are ported from ratify-lang `08cfe5d` (originally
  permit-lang).
- Each line has `"gavel":1` (the schema version) and `"kind"`:
  `"program"`, `"params"`, `"outcome"`, `"log"` or `"height"`
  (Q-S11-2 (a), Q-S11-3 (a)).
- Each number is a JSON integer: a `Size` or `Amount` unary chain (below
  2^53, `JCS_MAX_INT = 9007199254740991`) or a signed `int64` margin.
- A report string cannot contain `"`, `\`, a control byte or a bad UTF-8
  byte: a definition name matches `[A-Za-z_][A-Za-z0-9_']*`, and all
  other strings are fixed constants. `build/jsontool` checks those writer
  escapes directly.
- A line has no time field (`docs/PLAN.md` section 5).
- A program definition gets a line only when its evaluated value decodes
  fully as closed constructors. A definition that does not decode emits
  no line and is not counted.
- Collect before write: all records (including `replay` evaluation on
  each closed `Log`) are collected before the first byte is written. A
  refused program writes 0 bytes to stdout.

## Line order

1. One `program` line.
2. One `params` line for each top-level program definition
   (`ORIGIN_PROGRAM`) of type `Params`, in definition order.
3. One `outcome` line for each top-level program definition of type
   `Outcome`, in definition order.
4. For each top-level program definition of type `Log P Q`, in definition
   order: one `log` line, then its `height` lines for `h = 0` to
   `length`.

## The program line

Keys in JCS order (Q-S11-3 (a), Q-S11-8 (a)):

| Key | Value |
|---|---|
| `gavel` | `1` |
| `kind` | `"program"` |
| `laws_assumed` | `13` (constant table, `docs/PLAN.md` section 6 "Count at S8b") |
| `laws_at_target` | `2` |
| `laws_discharged` | `10` |
| `laws_external` | `6` |
| `laws_total` | `31` |
| `leaks` | `["OI-10","OI-14"]` (see Leakage) |
| `logs` | count of `log` lines |
| `outcomes` | count of `outcome` lines |
| `params` | count of `params` lines |

Example (`test/report/empty.json`):

```json
{"gavel":1,"kind":"program","laws_assumed":13,"laws_at_target":2,"laws_discharged":10,"laws_external":6,"laws_total":31,"leaks":["OI-10","OI-14"],"logs":0,"outcomes":0,"params":0}
```

## The params line

One line for each closed `Params` definition (`domain/domain.lang:1597`).
Keys in JCS order (Q-S11-3 (a)):

| Key | Value |
|---|---|
| `f` | fault bound `cmF` of `prCommittee` |
| `g1_margin` | `t - f` (G1 safety margin; checked values have `g1_margin >= 1`) |
| `g2_margin` | `n - f - t` (G2 censorship margin; checked values have `g2_margin >= 0`) |
| `g3_margin` | `2 * ta - n - f` (G3 fork margin; checked values have `g3_margin >= 1`) |
| `gavel` | `1` |
| `kind` | `"params"` |
| `n` | member count `mbLen cmMembers` |
| `name` | definition name |
| `release` | release height `htOf prRelease` |
| `reserve` | reserve price `prReserve` |
| `rule` | `"firstPrice"` or `"secondPrice"` (`prRule`) |
| `slot` | slot tag `soTag prSlot` |
| `stamp_end` | stamp-end height `htOf prStampEnd` |
| `t` | threshold `cmT` of `prCommittee` |
| `ta` | amend threshold `prAmendT` |

The three margins are signed `int64` values in C; the checker enforces
G1, G2 and G3 on every accepted `Params` value.

Example (`test/report/params.json`, line 2):

```json
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":1,"gavel":1,"kind":"params","n":4,"name":"pA","release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":3}
```

## The outcome line

One line for each closed `Outcome` definition (`domain/domain.lang:418`).
Keys in JCS order (Q-S11-5 (a)):

| Key | Value |
|---|---|
| `gavel` | `1` |
| `kind` | `"outcome"` |
| `name` | definition name |
| `price` | clearing price `slPrice` (`"sale"` only) |
| `result` | `"sale"` or `"noSale"` |
| `winner` | winning bid index `slWinner` (`"sale"` only) |

Examples (`test/report/outcome.json`, lines 2 and 4):

```json
{"gavel":1,"kind":"outcome","name":"outFirst","price":5,"result":"sale","winner":1}
{"gavel":1,"kind":"outcome","name":"outNoSale","result":"noSale"}
```

## The log line and the height lines

For each closed `Log P Q` definition (`domain/domain.lang:1768`), the
writer emits one `log` line and then `length + 1` `height` lines for
`h = 0` to `length`.

The `log` line keys in JCS order:

| Key | Value |
|---|---|
| `gavel` | `1` |
| `kind` | `"log"` |
| `length` | count of `lgCons` steps |
| `name` | definition name |

Each `height` line carries `gavel`, `height` (`h`), `kind` (`"height"`),
`log` (the log definition name) and all 14 `params` fields of
`paramsAt h` without `name` (Q-S11-7 (a)). Height `0` takes `lgFrom` of
cons 1 (or `lgNilOf` of an empty log); height `h >= 1` takes `lgMid` of
cons `h`, which is `paramsAt h` by definition
(`domain/domain.lang:497-500, 1789-1819`).

For `h >= 1`, the writer evaluates `replay P Q l` once and attaches the
entry kind and verdict of step `h` (Q-S11-1 (a), Q-S11-6 (a)):

| Key | Value |
|---|---|
| `entry` | `"amend"`, `"slash"` or `"admit"` (`enAmend`, `enSlash`, `enAdmit`; `h >= 1` only) |
| `reason` | the `Reason` constructor name (`h >= 1` and `verdict` `"invalid"` only) |
| `verdict` | `"valid"` or `"invalid"` (`h >= 1` only) |

The full JCS key order of a `height` line is: `entry`, `f`, `g1_margin`,
`g2_margin`, `g3_margin`, `gavel`, `height`, `kind`, `log`, `n`,
`reason`, `release`, `reserve`, `rule`, `slot`, `stamp_end`, `t`, `ta`,
`verdict` (omitting `entry`, `verdict` and `reason` at `h = 0`, and
omitting `reason` when `verdict` is `"valid"`). If `replay P Q l` does
not decode to a `Verdicts` spine of length `length`, the log does not
decode and emits no lines.

Example (`test/report/log.json`, lines 7 to 10, `logSA`):

```json
{"gavel":1,"kind":"log","length":2,"name":"logSA"}
{"f":1,"g1_margin":2,"g2_margin":0,"g3_margin":3,"gavel":1,"height":0,"kind":"height","log":"logSA","n":4,"release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":4}
{"entry":"slash","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":3,"gavel":1,"height":1,"kind":"height","log":"logSA","n":4,"release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":4,"verdict":"valid"}
{"entry":"admit","f":1,"g1_margin":2,"g2_margin":0,"g3_margin":3,"gavel":1,"height":2,"kind":"height","log":"logSA","n":4,"reason":"slashed","release":2,"reserve":1,"rule":"secondPrice","slot":0,"stamp_end":1,"t":3,"ta":4,"verdict":"invalid"}
```

## Leakage (OI-10 and OI-14)

The `program` line carries `"leaks":["OI-10","OI-14"]` (Q-S11-8 (a)):

- `OI-10`: the auction outcome leaks the winner and the price
  (`docs/PLAN.md` section 13).
- `OI-14`: WRK authenticated garbling (T4, Q-S1-1 (b)) has no guaranteed
  output: one corrupt member can abort the T4 run. An aborted auction is
  a loss of liveness, not of safety (`docs/PLAN.md` section 13).

## Exit status

- `0`: all lines written and flushed to stdout.
- `1`: refused program or check/eval error (diagnostics on stderr, 0
  bytes on stdout) or a failed write (`fwrite`, `fputc` or `fflush`;
  output can be partial).
- `2`: usage error or unreadable input file.

## Rows

- `test/report/*.lang` and `test/report/*.json` (guest mode, no `--kit`):
  `test/gate.sh` runs `build/langc report` on each golden `.lang` file,
  requires exit 0 with empty stderr, and compares stdout byte for byte
  with `.json`. The 5 rows are `empty` (program line only, counts 0/0/0),
  `params` (3 `Params` definitions with distinct rules and margins),
  `outcome` (4 `Outcome` definitions: first-price sale, second-price
  sale, `noSale` and tie-break A4), `log` (2 `Params` definitions and 5
  logs covering `amend`, `slash`, `admit`, `valid`, `invalid slashed` and
  `invalid notAccepted`), and `refused.lang` (`REFUSE_CENSOR`, exit 1, 0
  stdout bytes). Gate line: `report rows: 5 checked`.
- `build/reporttool` (`test/reporttool.c`, ported from ratify-lang
  `08cfe5d`): runs `build/langc report test/report/params.lang` with
  writable stdout (want exit 0), read-only stdout (want exit 1) and
  stdout piped to a closed reader (want exit 1). Gate line:
  `report write errors: 3 checked`.
- `build/jsontool` (`test/jsontool.c`, ported from ratify-lang `08cfe5d`):
  writes 5 strings (`"`, `\`, `\n`, U+0001 and byte `0xff`) through
  `out_bytes` and `out_line` and compares each line with its RFC 8785 JCS
  form. Gate line: `json escapes: 5 checked`.

## Mutants (S11)

Ten mutants were run on a copy-tree against `test/gate.sh` lines 641 to
681 (u5, 10/10 KILLED, 0 SURVIVED, 0 INVALID):

| Mutant | Change | Result |
|---|---|---|
| M1 | `g1_margin` + 1 (`src/front/report.c:342`) | KILLED (`log`, `params`) |
| M2 | `g2_margin` = `n - t` without `f` (`src/front/report.c:343`) | KILLED (`log`, `params`) |
| M3 | `g3_margin` = `2 * ta - n` without `f` (`src/front/report.c:344`) | KILLED (`log`, `params`) |
| M4 | `LAWS_ASSUMED` 12 (`src/front/report.c:13`) | KILLED (`empty`, `log`, `outcome`, `params`) |
| M5 | height walk starts at 1 (`src/front/report.c:414`) | KILLED (`log`) |
| M6 | height h params from `lgFrom` of cons h (`src/front/report.c:295`) | KILLED (`log`) |
| M7 | outcome `price` + 1 (`src/front/report.c:389`) | KILLED (`outcome`) |
| M8 | `out_bytes` does not escape `"` (`src/jsonout.c:71`) | KILLED (`build/jsontool`) |
| M9 | `out_line` skips the JCS round trip (`src/jsonout.c:122`) | KILLED (`empty`, `log`, `outcome`, `params`, `build/jsontool`) |
| M10 | height h takes verdict h + 1 (`src/front/report.c:266`) | KILLED (`log`) |
