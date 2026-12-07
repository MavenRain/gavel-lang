# JSON check output (A2)

This file gives the CLI, schema, fix hints and progress counts of
`langc check --json` (`docs/PLAN.md` section 9 item A2, section 12 row S16,
Q-S16-1 to Q-S16-6 (a)). `langc [--kit] check --json PROG` runs the front
end on `PROG` and writes one RFC 8785 (JCS) JSON line to stdout. Text mode
`langc [--kit] check PROG` does not change.

## CLI

Accepted forms (Q-S16-3 (a)):

```
build/langc [--kit] check --json PROG
build/langc [--kit] check PROG --json
```

Both flag positions produce byte-equal output. In JSON mode, a `PROG`
argument that starts with `-` is refused with `USAGE` (exit 2). Extra
arguments, unknown flags or a missing `PROG` also exit 2 with `USAGE`.

## Exit status and streams

| Exit | stdout | stderr | When |
|---|---|---|---|
| `0` | 1 JCS line (`"diagnostics":[]`) | empty | program accepted |
| `1` | 1 JCS line (1 diagnostic object) | empty | lex, parse or check refusal |
| `2` | empty (or partial on mid-write error) | `langc: CODE: ...` | `USAGE`, `IO`, `IO_SIZE`, `OOM`, or `SIGPIPE`/write/flush error |

Before writing the JSON line, `langc` ignores `SIGPIPE` so that a closed
stdout pipe gives a clean write or `fflush` failure (exit 2) instead of
terminating the process by signal.

## Schema

Output is one JSON object in RFC 8785 (JCS) form followed by `\n`.
`src/front/checkjson.c` formats the object through `src/jsonout.c`
(`out_line` runs `json_parse` in `host/jsonin.c`, `jcs_write` in
`host/jcs.c` and `fflush`): keys are in JCS order and there is no extra
whitespace.

Top-level keys in JCS order (Q-S16-1 (a)):

| Key | Value |
|---|---|
| `diagnostics` | JSON array: empty (`[]`) on accept, or one diagnostic object on lex, parse or check refusal |
| `progress` | JSON object with seven integer counts (`CheckProgress`) |

### Diagnostic object

Every diagnostic object has the same seven keys in JCS order. Absent optional
fields are `null` and are never omitted:

| Key | Type | Meaning |
|---|---|---|
| `code` | string | diagnostic code (`diag->code`) |
| `def` | string or `null` | failing definition name (`null` when empty or `"-"`) |
| `expected` | string or `null` | expected token, type or path end when available |
| `fix` | string or `null` | fix hint from `code_fix(code)` in `src/front/codes.c` (`null` only if the code is absent from the table) |
| `found` | string or `null` | found token, type or path end when available |
| `message` | string | clean diagnostic text (`diag->msg`, the same text that follows `CODE: DEF: ` in text mode) |
| `span` | object or `null` | source span when `span.line > 0`, else `null` |

When `span` is not `null`, its five keys in JCS order are:

| Key | Type | Meaning |
|---|---|---|
| `col` | integer | 1-based start byte column |
| `end_col` | integer | 1-based exclusive end byte column |
| `end_line` | integer | 1-based end line |
| `file` | string | the CLI `PROG` path argument |
| `line` | integer | 1-based start line |

### Progress object

The seven `progress` keys in JCS order (`docs/PLAN.md` section 6, Q-S0-27,
Q-S16-4 (a)):

| Key | Accepted or program check refusal | Lex or parse refusal |
|---|---|---|
| `laws_assumed` | `13` | `0` |
| `laws_at_target` | `2` | `0` |
| `laws_discharged` | `10` | `0` |
| `laws_external` | `6` | `0` |
| `laws_total` | `31` | `0` |
| `parsed` | count of `ORIGIN_PROGRAM` declarations | `0` |
| `typed` | count of `ORIGIN_PROGRAM` declarations checked before the first failure | `0` |

Rules for `progress`:

- The law counts share the single constant table `GAVEL_LAWS_*` in
  `src/front/check.h` with `langc report` (`src/front/report.c`). An
  `ASSUMED` row is never counted as discharged (`10 + 13 + 2 + 6 = 31`).
- In `parsed` and `typed`, each sort in a mutual `and` block counts as one
  `ORIGIN_PROGRAM` declaration. Domain declarations are never counted in
  `parsed` or `typed`.
- On accept, `typed` equals `parsed`. On a program check refusal at
  declaration index `stop`, `typed` counts only `ORIGIN_PROGRAM` declarations
  strictly before `stop`.
- If a domain declaration itself fails (synthetic `build/fronttool` domain
  tests), all `laws_*` counts stay `0`.

## Span rules

- Lexer (`LEX_CHAR`, `LEX_NAT_RANGE`, `LEX_WORD_RANGE` in
  `src/front/lexer.c`): offending byte or literal token span (`end_col ==
  col + 1` for a single bad byte).
- Parser (`PARSE_EXPECT`, `PARSE_DEPTH` in `src/front/parser.c`): offending
  token span (`end_col == col` at end of input).
- Checker and check-time evaluator (`src/front/check.c`, `src/front/eval.c`):
  span of the failing `ORIGIN_PROGRAM` declaration (`line`, `col`,
  `end_line`, `end_col`). Domain or kernel-spliced declarations carry
  `line == 0`, which writes `"span":null`.

## Expected and found

`expected` and `found` are populated at four failure sites (Q-S16-2 (a)):

1. `PARSE_EXPECT` (`src/front/parser.c:fail_at`): expected token label and
   found token kind name.
2. `TYPE_MISMATCH` (`src/front/check.c:expect`): printed expected type and
   printed found type.
3. `TYPE_MISMATCH` (`src/front/check.c:checked_annotation`): printed binder
   domain type and printed annotation type.
4. `PATH_END` and `PATH_UIP` (`src/front/check.c:end_fail`): printed expected
   path end and printed found path end.

All other sites emit `null` for both fields. When `law_field` rewrites a
proof-field failure into a domain law refusal (`REFUSE_SAFETY`,
`REFUSE_CENSOR`, `REFUSE_FORK`, `REFUSE_DEADLINE`, `REFUSE_PEEK`,
`REFUSE_FIXPOINT`), it calls `diag_clear_expect` so stale `expected` and
`found` strings are cleared to `null`.

## Fix-hint table

`src/front/codes.c` holds 71 rows sorted in byte order by code name
(`code_fix` uses binary search): all 70 diagnostic codes emitted in `src/`
plus `REFUSE_FORMER` (Q-S16-2 (a)). `REFUSE_CELL` stays emitted in S16, and
both `REFUSE_CELL` and `REFUSE_FORMER` have hints.

| Code | Fix hint |
|---|---|
| `BLOCK_ORDER` | In a header, name only the earlier sorts of the block, or move the sort up in the block. |
| `CHECK_DEPTH` | Divide the term into smaller definitions to decrease its nesting depth. |
| `DOMAIN_FAMILY` | Give the recursive field the family type at the parameters of its own family. |
| `EVAL_ARGS` | Give the operation an argument of the kind that the message names. |
| `EVAL_DEPTH` | Decrease the nesting of the computation, or divide it into smaller definitions. |
| `EVAL_ENTRY` | Make sure that the entry is a closed term that computes a number. |
| `EVAL_FUEL` | Decrease the size of the computation. The evaluator has a fixed step limit. |
| `EVAL_PRINT` | Use a term whose normal form has source syntax. |
| `FIN_CASE` | Correct the case that the message names so that it checks for that value of Fin. |
| `FIN_RANGE` | Use a literal that is less than the bound of the Fin type. |
| `FMT_SIZE` | Decrease the size of the program text. |
| `GLUE_BINDER` | Write _ for the tube binder of the branch. |
| `GLUE_BOUNDARY` | Make unglue of the branch equal to the base of glue where the key of the branch holds. |
| `GLUE_EQUIV` | Make each branch a pack T e with T : Type 0 and e : Equiv T of the base type. |
| `HCOMP_CAP` | Make the base of hcomp equal to each branch at i0. |
| `HCOMP_UNIVERSE` | Move the composition to Type 0. A composition in a higher universe is not available. |
| `HIT_BOUNDARY` | Correct the boundary terms or the fold cases of the path constructor that the message names. |
| `HIT_INDEX` | Give each boundary term of the path constructor the family type at the index of the constructor. |
| `INTERNAL` | Report this failure. It is a defect in langc, not in the program. |
| `INTERVAL_TYPE` | Bind an interval variable only with a path abstraction or a PathP line. |
| `IO` | Make sure that the input file exists and can be read, and that the output can be written. |
| `IO_SIZE` | Decrease the size of the input file. |
| `LEX_CHAR` | Remove or replace the character that the span marks. |
| `LEX_NAT_RANGE` | Use a Nat literal that is not larger than 2^64 - 1. |
| `LEX_WORD_RANGE` | Use a Word literal that is not larger than 0xffffffff. |
| `NAME_UNKNOWN` | Declare the name before its use, or correct its spelling. |
| `OOM` | Decrease the size of the program, or make more memory available. |
| `PARSE_DEPTH` | Decrease the nesting of the term, or divide it into smaller definitions. |
| `PARSE_EXPECT` | Write the expected token at the position that the span marks. |
| `PATH_END` | Change the path so that its end is the term that the type needs. |
| `PATH_UIP` | Give an explicit proof that the two ends are equal. No rule of unique identity proofs applies. |
| `REFUSE_AMOUNT` | On an Amount that is not a literal, use only compare, select, max and second max. |
| `REFUSE_APPROX` | Rename the item. The words ckks, approx, approximate, float and double are not permitted. |
| `REFUSE_AXIOM` | Give the definition a proof term. A program cannot declare an axiom. |
| `REFUSE_BOUND` | Decrease the closed value to 1024 entries or less. |
| `REFUSE_BRISTOL` | Give one closed Params (or --params NAME) whose values are in the range of the circuit. |
| `REFUSE_CELL` | Use FreeMon of domain/domain.lang as the cell monad, not a cons-list name. |
| `REFUSE_CENSOR` | Change the Params so that the G2 field checks: t + f <= n. |
| `REFUSE_CLOCK` | Use a Height (the log height) for time, and rename the item. |
| `REFUSE_DATA` | Remove the family declaration. Only domain/domain.lang can declare a family. |
| `REFUSE_DEADLINE` | Change the Params so that the prOrder field checks: prStampEnd < prRelease. |
| `REFUSE_DEPTH` | Use a reserve that fits in the --bits width, and keep the circuit at 65536 gates or less. |
| `REFUSE_ENTRY_RESULT` | Give the entry a result type that has an out form. |
| `REFUSE_FIXPOINT` | Remove the recursion (a def can use earlier defs only), or make the eaOk field of the amendment check. |
| `REFUSE_FORK` | Change the Params so that the G3 field checks: n + f < ta + ta. |
| `REFUSE_FORMER` | Use only the CM and CC type constructors of domain/domain.lang. |
| `REFUSE_HISTORY_WRITE` | In a definition with State in its type, refer only to names that the history rule checks. |
| `REFUSE_KIT` | Remove the kit item, or use the kit mode langc --kit. |
| `REFUSE_LAW` | Give the definition a law type, or remove the law-only name. |
| `REFUSE_LOWER` | Remove from the entry the item that the Wasm host does not lower. |
| `REFUSE_MAP` | Use Nat as the key type of the Map. |
| `REFUSE_NAME` | Use a different name for the item (rule R4). |
| `REFUSE_NOIR` | Give each closed Params definition a different Noir name, and keep n and t in the u32 range. |
| `REFUSE_PARTIAL` | Use a total kit word, not the partial name. |
| `REFUSE_PEEK` | Do not read a Sealed value in a guest def, and make the opOk field check. |
| `REFUSE_RUNTIME_CLOSURE` | Apply the function fully, so that no function value stays at run time. |
| `REFUSE_RUNTIME_TREE` | Change the entry so that the fold over the tree computes before run time. |
| `REFUSE_SAFETY` | Change the Params so that the G1 field checks: the members are distinct and f < t. |
| `REFUSE_SIG` | Give the slot the type that the message names. |
| `REFUSE_STATE` | Correct the state declaration as the message tells you. A program has one state. |
| `REFUSE_WORD` | Remove the Word type, the Word op or the Word literal. Only domain/domain.lang and langc --kit can use them. |
| `SYSTEM_COVER` | Add branches so that the join of the keys covers the face that the message names. |
| `SYSTEM_OVERLAP` | Make the two branches equal where both keys hold. |
| `TRANSP_LINE` | Make the line of transp constant where the face holds. |
| `TYPE_ARITY` | Give the number of arguments that the message names. |
| `TYPE_INFER` | Add a declared type at the position that the message names. |
| `TYPE_MISMATCH` | Change the term so that it has the expected type, or change the declared type. |
| `TYPE_NOT_FUNCTION` | Apply only a term that has a function type. |
| `TYPE_UNIVERSE` | Use a universe level that is not above the largest universe. |
| `UNGLUE_TYPE` | Apply unglue only to a term of a type Glue A phi sys. |
| `USAGE` | Correct the command line. The usage line shows the permitted forms. |

## Examples

The examples below are indented for reading. `langc check --json` writes each
result on one single RFC 8785 (JCS) line with no whitespace; the exact bytes
are pinned in `test/json/*.json`.

Accepted program (`langc check --json test/report/params.lang`, exit 0,
`test/json/ok.json`):

```json
{
  "diagnostics": [],
  "progress": {
    "laws_assumed": 13,
    "laws_at_target": 2,
    "laws_discharged": 10,
    "laws_external": 6,
    "laws_total": 31,
    "parsed": 18,
    "typed": 18
  }
}
```

Parse failure (`langc check --json test/parse/unclosed.lang`, exit 1,
`test/json/parse.json`):

```json
{
  "diagnostics": [
    {
      "code": "PARSE_EXPECT",
      "def": "x",
      "expected": "')'",
      "fix": "Write the expected token at the position that the span marks.",
      "found": "end of input",
      "message": "test/parse/unclosed.lang:2:1: expected ')', found end of input",
      "span": {
        "col": 1,
        "end_col": 1,
        "end_line": 2,
        "file": "test/parse/unclosed.lang",
        "line": 2
      }
    }
  ],
  "progress": {
    "laws_assumed": 0,
    "laws_at_target": 0,
    "laws_discharged": 0,
    "laws_external": 0,
    "laws_total": 0,
    "parsed": 0,
    "typed": 0
  }
}
```

Type mismatch (`langc --kit check --json test/check/mismatch.lang`, exit 1,
`test/json/type-mismatch.json`):

```json
{
  "diagnostics": [
    {
      "code": "TYPE_MISMATCH",
      "def": "wrong",
      "expected": "Flag",
      "fix": "Change the term so that it has the expected type, or change the declared type.",
      "found": "Nat",
      "message": "expected a term of type Flag, found a term of type Nat",
      "span": {
        "col": 1,
        "end_col": 22,
        "end_line": 1,
        "file": "test/check/mismatch.lang",
        "line": 1
      }
    }
  ],
  "progress": {
    "laws_assumed": 13,
    "laws_at_target": 2,
    "laws_discharged": 10,
    "laws_external": 6,
    "laws_total": 31,
    "parsed": 1,
    "typed": 0
  }
}
```

Domain law refusal (`langc check --json test/check/safety-tf.lang`, exit 1,
`test/json/refuse-safety.json`, `expected` and `found` cleared by
`law_field`):

```json
{
  "diagnostics": [
    {
      "code": "REFUSE_SAFETY",
      "def": "board",
      "expected": null,
      "fix": "Change the Params so that the G1 field checks: the members are distinct and f < t.",
      "found": null,
      "message": "board: the proof field cmSafe of committee does not check, so the law G1 (the members are distinct and f < t) does not hold; Q-S5-9 (a)",
      "span": {
        "col": 1,
        "end_col": 59,
        "end_line": 6,
        "file": "test/check/safety-tf.lang",
        "line": 6
      }
    }
  ],
  "progress": {
    "laws_assumed": 13,
    "laws_at_target": 2,
    "laws_discharged": 10,
    "laws_external": 6,
    "laws_total": 31,
    "parsed": 5,
    "typed": 4
  }
}
```

## Rows and tests

- `test/json/expect.txt` and 18 golden `test/json/*.json` files (Q-S16-5 (a)):
  1 accepted program (`ok.json`), 1 lex error (`lex.json`), 1 parse error
  (`parse.json`), 1 type mismatch (`type-mismatch.json`), 1 path mismatch
  (`path-end.json`), and 13 refusal rows covering all 12 section 7 check
  codes plus `REFUSE_CELL`. `test/gate.sh` checks exit status, empty stderr,
  byte-equal stdout and flag-order parity (`check PROG --json` equals
  `check --json PROG` on `ok.json` and `refuse-safety.json`). Gate line:
  `json rows: 18 checked`.
- Code coverage check: `test/gate.sh` verifies that all 13 refusal codes
  appear in `test/json/expect.txt` with a non-null `"fix"` string in their
  golden `.json` file. Gate line: `json codes: 13 of 13`.
- Exit-2 usage and missing-file rows: `check --json`, `check --json --bad`,
  `check --bad --json`, `check --json test/report/params.lang extra`
  (`USAGE`) and `check --json $tmp/missing.lang` (`IO`), each requiring exit
  2, empty stdout and the matching stderr prefix. Gate line:
  `json usage: 5 checked`.
- `build/reporttool --check-json build/langc test/report/params.lang`
  (`test/reporttool.c`): runs `langc check --json` with writable stdout
  (exit 0), read-only stdout (exit 2) and a closed stdout pipe (exit 2).
  Gate line: `check json write errors: 3 checked`.
- `build/fronttool` (`test/fronttool.c`, `check_s16_front`): checks all 71
  rows of `codes.c` (count, byte sort order, uniqueness, ASCII hints,
  unknown code returns `NULL`), lex spans, parse `expected`/`found`,
  `check_program_progress`, binder `TYPE_MISMATCH`, `PATH_END`, `law_field`
  clearing and zero law counts on a failing domain declaration.

## Mutants (S16)

Fourteen single-site mutants (`M01` to `M14`) plus controls (`m00` PASS,
`m99` KILLED) ran in a copy tree against `build/fronttool`,
`build/reporttool --check-json` and the solo S16 gate block (u5,
`14/14` KILLED, `0` LIVE, `78.0 s` children CPU, 352 ps samples, 0 guard
events):

| Mutant | Change | Result |
|---|---|---|
| M01 | `base.c` `diag_vfail` drops `span` (`0,0,0,0`) | KILLED |
| M02 | `base.c` `diag_fail_expect` drops `expected` | KILLED |
| M03 | `base.c` `diag_fail_expect` drops `found` | KILLED |
| M04 | `base.c` `diag_clear_expect` becomes a no-op | KILLED |
| M05 | `codes.c` returns `NULL` for `REFUSE_SAFETY` | KILLED |
| M06 | `codes.c` drops `REFUSE_FORMER` | KILLED (`fronttool` only) |
| M07 | `lexer.c` drops `end_col` (`col + 1` to `col`) on `LEX_CHAR` | KILLED |
| M08 | `parser.c` `fail_at` swaps `expected` and `found` | KILLED |
| M09 | `check.c` `check_program_progress` counts domain decls in `parsed` | KILLED |
| M10 | `check.c` `check_program_progress` counts failing decl in `typed` | KILLED |
| M11 | `check.c` `check_program_progress` adds `ASSUMED` into `laws_discharged` | KILLED |
| M12 | `checkjson.c` emits `"-"` instead of `null` for absent `def` | KILLED (solo S16 block only) |
| M13 | `main.c` exits `1` instead of `2` on `check --json` write error | KILLED (`reporttool` and solo block) |
| M14 | `main.c` prints stderr diag on `check --json` exit `1` | KILLED (solo S16 block only) |
