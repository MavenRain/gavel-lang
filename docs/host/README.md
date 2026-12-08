# TinyCC Wasm host kit

This kit compiles a small typed language to a WebAssembly MVP module.
One C99 program, `build/langc`, holds the parser, the checker, the
evaluator, the lowering to a first-order IR and the Wasm writer.
TinyCC builds it.

## Files

These files make the language and its Wasm target:

- the front end: `src/front/` (including `codes.c`, `codes.h`, `checkjson.c`,
  `checkjson.h`, `plantab.c`, `plantab.h`, `fmt.c`, `fmt.h`, `report.c`,
  `report.h`, `noir.c`, `noir.h`, `tfhe.c`, `tfhe.h`, `bristol.c`,
  `bristol.h`), `src/ir.h`, `src/target.h`, `src/jsonout.c`, `src/jsonout.h`,
  `src/mcp.c`, `src/mcp.h` and `src/main.c`
- the target files: `src/wasm.c` and its opcode list `src/wasmop.h`
- the domain and its embed tool: `domain/` (`domain/domain.lang`,
  `domain/t1.lang`, `domain/wrk.lang`) and `gen/`
- the examples: `examples/`
- the host engine, `gaveld` (S10, S13 `share`) and JCS/JSON layer (S11):
  `host/engine.c`, `host/engine.h`, `host/wasmread.c`, `host/wasmread.h`,
  `host/gaveld.c`, `host/jsonin.c`, `host/jsonin.h`, `host/jcs.c` and
  `host/jcs.h`
- the tests: `test/parse/`, `test/check/`, `test/eval/`, `test/ir/`,
  `test/notrap/`, `test/engine/`, `test/gaveld/`, `test/demo/`,
  `test/report/`, `test/noir/`, `test/tfhe/`, `test/bristol/`,
  `test/fmt/`, `test/json/`, `test/mcp/`, `test/review.sh`,
  `test/fronttool.c`, `test/pathtool.c`, `test/notraptool.c`,
  `test/enginetool.c`, `test/reporttool.c`, `test/jsontool.c`,
  `test/tfhetool.c`, `test/bristoltool.c`, `test/wrktool.c`,
  `test/membertool.c`, `test/mcptool.c` and `test/cryptotool.c`
- the T2 Noir packages (S12, S13 `TFHE_LWE_*`): `noir/gavel/` (the
  `langc noir` text of `test/noir/auction.lang`), `noir/elig/`,
  `noir/outcome/` and `noir/share/` (`nargo` tests and KAT files)
- the differential files: `test/grid.awk` and `test/run-wasm.mjs`. They
  run in the S3 gate (see "Gate").
- the build and gate files: `Makefile`, `test/gate.sh` and `PIN`
- the host, report, Noir, TFHE, Bristol, WRK, check-JSON and MCP docs:
  `docs/host/README.md`, `docs/host/CAPABILITY.md`, `docs/REPORT-JSON.md`,
  `docs/NOIR-RELATIONS.md`, `docs/TFHE-CIRCUIT.md`,
  `docs/BRISTOL-CIRCUIT.md`, `docs/WRK-PROTOCOL.md`, `docs/CHECK-JSON.md`,
  `docs/MCP.md` and `formers/tcc-wasm.md`

## Build

From the root of this repository:

```sh
make build
make check
make check-clang
make check-member-full
```

`build` runs `tcc -run gen/embed.c` to copy `domain/domain.lang` into
`build/domain.c`. Then it builds `build/langc` (with `-Ihost` for the
JCS/JSON layer), `build/reporttool`, `build/jsontool`, `build/tfhetool`,
`build/bristoltool`, `build/mcptool` and the front, path, notrap and crypto
tools with `tcc -std=c99 -Wall -Werror`, and builds `build/enginetool`,
`build/gaveld`, `build/wrktool` and `build/membertool` with
`cc -std=c99 -O2 -Wall -Werror -Isrc -Ihost`
(Q-S10-9 (a), Q-S14b-6 (a), Q-S14c-8 (a)). The domain is part of `build/langc`.
`check-clang` checks all C sources (with `-Ihost` for `langc`, `jsontool`,
`tfhetool`, the engine, `gaveld`, `wrktool` and `membertool`)
with `cc -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only`.
`check` does both steps, then runs `test/gate.sh`.
`check-member-full` compiles `domain/wrk.lang` and runs `build/membertool --full`
for 4 full 128-bit Chou-Orlandi Base OT TCP loopback runs (`n = 2, 3`, live
`getentropy(32)`, Q-S14c-5 (a)).
The gate needs `node`, `wasm-validate`, `wasm-objdump` and `wat2wasm` on
the `PATH`.
`PIN` records the tool versions of the last GREEN gate.
The build and the gate need no external network access (the S14c member block
binds ephemeral TCP loopback sockets on `127.0.0.1:0`).

## Source language

A program is a sequence of `def NAME : TYPE := TERM`. A line comment
starts with `--`. Lambdas are `fun (x : A) => t`. There is no text type.

In kit mode, names include types `Nat Flag Prod Sum Option List Path PathP I`, values
`flagYes flagNo pair first second inl inr either none some option nil cons
pure map bind fold unfold filter pack witness payload refl sym trans
transport cong`, Nat operations `natAdd natSub natDiv natMod natEq natLe`,
the divisor type `NonZero Nat` with `nonZero` and `nonZeroValue`, and the
Flag eliminator `flagIf b yes no`. `Type 0 : Type 1` is the universe
chain. `Sigma (x : A) B` and `(x : A) * B` are dependent pairs.
`FORMERS.md` gives the status of each former.

The compiler enforces these rules:

| Rule | Code | The compiler refuses |
|---|---|---|
| R1 | `REFUSE_DATA` | a `family` declaration in a program |
| R2 | `REFUSE_AXIOM` | an `axiom` declaration |
| R3 | `REFUSE_FIXPOINT` | `def rec`, or a definition that refers to itself or to a later definition |
| R4 | `REFUSE_NAME` | a core name, a domain name, a reserved name or a repeated name as a new definition |

## CLI

```sh
build/langc check [--json] PROG
build/langc eval PROG NAME [ARGS...]
build/langc ir PROG
build/langc abi PROG [--text]
build/langc build PROG -o OUT [--runtime]
build/langc report PROG
build/langc noir PROG
build/langc tfhe PROG [--bids M] [--bits W]
build/langc bristol PROG [--kind auction|tally] [--params NAME] [--bids M] [--bits W]
build/langc fmt [--check] PROG
build/langc explain CODE
build/langc list-base
build/langc show-law [LAW]
build/langc mcp
```

- `check` prints `ok`, or refuses the program. With `--json` (either
  `check --json PROG` or `check PROG --json`), it writes one RFC 8785 (JCS)
  JSON line with diagnostics, fix hints and progress counts
  (`docs/CHECK-JSON.md`, see "JSON check output").
- `eval` prints the normal form of `NAME`. Each argument is a decimal
  number. An entry has no trap (see "No traps").
- `ir` prints the first-order IR. It has one `func` for each entry.
- `abi` prints the ABI (JSON by default, or one entry per line with
  `--text`).
- `build` writes the Wasm module to `OUT`. On this target, `--runtime`
  gives the same bytes.
- `report` checks `PROG` and writes the T5 JSON Lines report in RFC 8785
  (JCS) form (`docs/REPORT-JSON.md`).
- `noir` checks `PROG` and writes the T2 Noir library text: the `Params`
  globals and the relations `r_elig`, `r_outcome` and `r_share`
  (`docs/NOIR-RELATIONS.md`). A program that the export cannot name or
  fit is refused with `REFUSE_NOIR`.
- `tfhe` checks `PROG` and writes T3 TFHE Boolean compare circuits with
  static F1 depth bounds and pinned CGGI parameters in RFC 8785 (JCS)
  JSON Lines (`docs/TFHE-CIRCUIT.md`), refusing out-of-range reserves or
  oversized circuits with `REFUSE_DEPTH`.
- `bristol` checks `PROG`, selects one closed `Params` definition (via
  `--params NAME` or the unique closed `Params`), and writes one T4 KU
  Leuven Bristol Fashion `{AND, XOR, INV}` circuit to stdout for auction
  winner-and-price or amendment tally (`docs/BRISTOL-CIRCUIT.md`),
  refusing invalid `Params`, reserves, committee bounds, or oversized
  circuits with `REFUSE_BRISTOL`.
- `fmt` prints the canonical text of `PROG` on stdout (see "Canonical
  text"). It does not modify `PROG`.
- `explain CODE` prints `CODE: FIX` from the 71-row table in
  `src/front/codes.c` (exact case-sensitive lookup; unknown `CODE` exits 2
  with `USAGE`, `docs/MCP.md`).
- `list-base` prints the 31 base type and operation names from `docs/PLAN.md`
  section 4 (`NAME SORT KIND domain/domain.lang:LINE`) by parsing the embedded
  domain (`src/front/plantab.c`, `docs/MCP.md`).
- `show-law [LAW]` prints all 31 verbatim law rows from `docs/PLAN.md`
  section 6, or one row followed (for the 10 `DISCHARGED` rows) by its proof
  declarations extracted from the embedded domain (unknown `LAW` exits 2 with
  `USAGE`, `docs/MCP.md`).
- `mcp` runs the stdio JSON-RPC 2.0 NDJSON MCP server (`docs/MCP.md`, protocol
  pin `2025-11-25`, 5 tools `check`, `fmt`, `explain`, `list-base`,
  `show-law`, RFC 8785 JCS lines, `SIGPIPE` ignored).
- `serve` runs the paid HTTP/1.1 authoring server (`docs/SERVE.md`, S18,
  `GET /health`, stateless `POST /mcp` pinned to `2025-11-25` with `Origin`
  and `MCP-Protocol-Version` checks, `POST /v1/tools/{check,fmt,explain,list-base,show-law}`,
  x402 v2 `exact` at `$0.01` = `10000` atomic USDC, loopback `http://`
  facilitator client with zero external dependencies, `allow_path = 0`,
  optional 7-column 6-state `--count-log` TSV; `--kit serve` is refused with
  `USAGE` exit 2).

The exit status is 0 for success (including `mcp` stdin EOF, and `serve` on
`SIGTERM`, `SIGINT`, or `--max-requests`), 1 for a refused
program, a non-canonical `fmt --check` input, or a failed write on `report`,
`noir`, `tfhe` or `bristol`, and 2 for a usage error (including unknown
`explain` code, unknown `show-law` id, `--kit serve`, or missing/invalid
`serve` flags), input IO, OOM, `SIGPIPE`/write/read error on
`mcp`, `serve` listen/poll/count-log `IO` error, `fmt` write error,
`check --json` write error, or write error on
`explain`, `list-base` or `show-law`. A diagnostic on stderr has the form
`langc: CODE: DEF: message` (except `fmt --check`, which prints
`PROG:LINE: not canonical`, `check --json` exit 1, which writes the
diagnostic only in the JSON line on stdout with empty stderr, and `mcp` tool
errors, which return `isError: true` with an optional second text item in the
JSON-RPC reply).

### JSON check output

`langc [--kit] check --json PROG` (also `check PROG --json`, S16, A2,
Q-S16-1..4 (a)) checks `PROG` and writes one RFC 8785 (JCS) JSON line to
stdout (`docs/CHECK-JSON.md`):

- Top-level keys in JCS order: `diagnostics` (empty array on accept, or one
  diagnostic object with the 7 fixed keys `code`, `def`, `expected`, `fix`,
  `found`, `message`, `span` and `null` for absent fields) and `progress`
  (7 integer counts: `laws_assumed`, `laws_at_target`, `laws_discharged`,
  `laws_external`, `laws_total`, `parsed`, `typed`).
- Fix hints come from the 71-row table in `src/front/codes.c` (all 70 codes
  emitted in `src/` plus `REFUSE_FORMER`). `expected` and `found` are set on
  `PARSE_EXPECT`, `TYPE_MISMATCH` (`expect` and binder check) and
  `PATH_END`/`PATH_UIP`, and cleared when `law_field` rewrites a proof-field
  error.
- Exit 0 on accept (1 JCS line stdout, empty stderr), exit 1 on lex, parse or
  check refusal (1 JCS line stdout, empty stderr), and exit 2 on `USAGE`,
  `IO`, `IO_SIZE`, `OOM` or write/flush error (`SIGPIPE` is ignored before
  `out_line` + `fflush`; text diagnostic on stderr). A `PROG` starting with
  `-` is refused with `USAGE`.

### Canonical text

`langc [--kit] fmt [--check] PROG` (also `fmt PROG --check`, S15,
Q-S15-1..2 (a)) lexes and parses `PROG`, then prints its canonical text on
stdout. It does not load `domain/domain.lang` and does not type-check the
program (`--kit` is accepted with no effect). There is no `-`, `-w` or `-o`
flag.

- Canonical spelling: minimal parentheses by precedence; one name per binder
  group; adjacent lambdas merged into one `fun`; `Sigma (x : A) B`; decimal
  `Nat` with no leading zero; `Word` as `0x` + 8 lowercase hex digits + `w`
  (e.g. `31w` becomes `0x0000001fw`); flat declarations up to 100 bytes,
  else broken after `:=` with 2-space indent (`def`) or `  | ` constructor
  lines (`family`/`cofamily`); one blank line between declaration blocks and
  none before `and`; all `--` comments preserved (comments at or before a
  declaration's end line print above it; trailing comments follow after a
  blank line).
- `langc fmt --check PROG` prints nothing on stdout or stderr and exits 0
  when `PROG` is canonical; otherwise it prints `PROG:LINE: not canonical`
  on stderr at the first differing line and exits 1.
- A program that does not lex or parse exits 1 with its diagnostic and empty
  stdout. `fmt_validate` checks `SOURCE_MAX_BYTES` (`FMT_SIZE`, exit 1) and
  reparses the output before printing (e.g. `PARSE_DEPTH`, exit 1).
- The parser keeps all existing spellings and no repo `.lang` file is
  rewritten (`Q-S15-1 (a)`).

## Entries

An entry is a top-level program definition of one of two forms. The old
form: the declared type is `Nat`, `Flag` or `Word`, or a first-order
function from `Nat`, `Flag`, `Word` and `Amount` arguments to a `Nat`,
`Flag` or `Word` result. Each parameter and the result is an `i64`. The
host form (S9a): a first-order function with a bounded list parameter or
a family result, for example `outcomeT1 : Flag -> Amount -> Bids ->
Outcome` (`domain/t1.lang`). It returns the status 0 (ok) or 1 (a list
above its bound), and it gives its lists and its result through the
memory (see "Wasm layout"). `build` exports each entry by its name. Other
definitions are not exported. `docs/host/CAPABILITY.md` gives the limits
of the host form.

The slot form (S9b): the T1 entries `admitT1`, `slashT1`, `releaseT1`,
`authorizeT1` and `amendCheckT1` take no scalar parameters. Each
parameter has a fixed slot in the host region (`docs/PLAN.md`
Q-S9b-2 (a)). The slots start at byte 64, after the 8 out words: slot
word S is at byte 64 + 8 * S. A slot entry with a law has the result
`Sum Unit R`. The result `inl unit` gives the status 2 and no out word.
The result `inr r` gives the status 0 and the out form of `r`
(Q-S9b-u4-1). The status 1 is a list above its bound (1024) or a slot
word out of range (see `docs/STATUS.md`).

The image form (S9c): a slot entry has an image result when its result
is `T` or `Sum Unit T`, and `T` is a non-word family with a slot form
and no out form. The entry writes no out word. At the status 0 it writes the W
slot words of the result (the image) at byte 64 + 8 * S, after the S
slot words of its parameters. The image has the layout of a slot
parameter of the family `T`, thus the host can give an image back as a
parameter. The IR head is `out 0, image W` (`paramsAtT1`: W = 16393 for
a `Params`; `replayT1`: W = 8195 for a `Replayed`). The status 1 is a
list of the result above 1024 elements. The status 2 is `inl unit`. At
the status 1 or 2 the host must not read the image. `langc --kit eval`
prints the status, the out words and, at the status 0, the image words.

The step protocol (S9c): the host reads the log one entry at a time
(Q-S9c-1 (a)). Its state is the current `Params` p and the slashed
`Handles` (empty at the start). Each entry kind has one step:

- An amend entry (an `Amendment` a and a `Certificate` c): `paramsAtT1`
  with the flag 1, p, a and c. At the status 0 the image is the new
  Params `amTo a`, and the host sets p to it. The status 2 tells that the
  law of p, the law of `amTo a` or `amendCheck p a c` failed. Then the
  host stops at this entry (Q-S9c-2 (a)).
- A slash entry: `replayT1` with the Handles and the fields of the
  entry. The image is a `Replayed`: `rpValid` (`inr unit` is valid),
  `rpWhy` (the Reason of an invalid verdict) and `rpNext`. The host sets
  its Handles to `rpNext`. A valid verdict puts the handle of the entry
  first. p does not change.
- An admit entry: `admitT1` with p, the Handles and the fields of the
  entry. The state does not change.

With flag 0, `paramsAtT1` checks the law of p and returns p. The entry
still validates the slot encoding of a and c, so these slots must be
well formed. The host can fill both slots with zeroes for this call.
The model of this loop is `replayHost` and `paramsAtHost` in
`domain/domain.lang`. `examples/log.lang` proves that on a closed log
the model gives the verdicts of `replay` and the Params of `paramsAt`.

`Nat` is an unsigned 64-bit integer. `natAdd` gives an `Option Nat`:
`none` on an overflow past 2^64 - 1. `natSub` stops at 0. The divisor of
`natDiv` and `natMod` is a `NonZero Nat`. `Flag` is 0 or 1.

## Compilation

Compilation is partial evaluation. The compiler normalizes the body of
each entry with the parameters as free variables. Types and universes erase.
Proof contents erase. A lambda stays only as the direct function argument of
`fold`, `unfold`, `map`, `bind`, `filter`, `either` or `option`. The
lowering puts its body into a loop or a branch. The lowering refuses two
programs with a HOST-LIMIT code (see `docs/host/CAPABILITY.md`):

- `REFUSE_RUNTIME_CLOSURE`: a function value must exist at run time.
- `REFUSE_RUNTIME_TREE`: a fold walks a tree that exists only at run time.

## No traps

No entry can trap (R0, `docs/PLAN.md` section 2). Each op of the IR is
total, and a value is one word with no trap flag. `natAdd` gives
`none` on an overflow. The divisor of `natDiv` and `natMod` is a
`NonZero Nat`, so the checker refuses a literal 0 with `REFUSE_PARTIAL`.
`langc eval` and the Wasm module give the same value for each entry.

The Wasm writer emits no trap form:

- No `unreachable`. A `SWITCH` on a constructor tag uses its last arm as
  the `br_table` default.
- No `memory.grow`. The memory minimum is equal to the maximum: the
  pages of the largest static heap bound of an entry.
- Each `div_u` and `rem_u` has a guard on its divisor.

`test/notraptool.c` reads each built module and refuses each of these
forms. The differential row runs each case on the module and compares
the result with the `langc eval` result. It runs node in the S3 gate.
A `trap` result on either side fails the gate.

The lowering lowers a value one time in a block. The blocks in that
block use the same result, but the two arms of a branch do not share
results.

The evaluation fuel (`EVAL_FUEL`) is a host limit, not a trap.

Decision record: `docs/PLAN.md` sections 1 and 2.

## Wasm layout

- The module has one memory of a fixed size and one mutable `i64` global,
  the heap pointer. The size is the pages of the largest heap end of an
  entry: its heap base + its heap bound (at least 1 page). `langc` adds
  the words of each heap block on the longest path of an entry. When an
  entry makes heap blocks in a loop with a run-time count, its heap use
  has no static bound: `langc ir` and `langc build` refuse it with
  `REFUSE_LOWER` (`heap use has no static bound`). A bound larger than
  1 GiB gets the same refusal.
- Function 0 is the internal allocator `alloc (bytes : i32) -> i64`. It
  increases the heap pointer. It does not check the size, because the
  memory holds the heap bound of each entry.
- Function 1 + K is entry K. Each entry first sets the heap pointer to its
  heap base (0 for an old-form entry), so each call starts with an empty
  heap.
- In a module with a kernel (S9b), the kernel functions come after the
  entries: kernel function K is function 1 + the entry count + K, where
  K is the `KFN` id of `src/wasm.c`. A kernel function takes `i64`
  parameters only (the argument words, then the out address) and has no
  result. The ids 0 to 3 are the IR kernels 0 to 3 (`feMulC`,
  `keccakFC`, `poseidonPermC`, `ptMulC`). The ids 4 to 8 are the
  internal helpers `fe_mul`, `fe_add`, `fe_sub`, `g1_dbl` and `g1_madd`.
  Each module with a kernel has these 9 functions. A module with the
  pairing kernel (IR kernel 4) adds `pairCheckC` (id 9), the tower
  helpers (10 to 21), the Miller and curve helpers (22 to 28) and
  `final_exp` (29).
- A module with a kernel has a scratch area at `scratch_base`: the
  largest heap end of an entry, rounded up to 8. The scratch is 4096
  bytes (`KERNEL_SCRATCH_BYTES`), or 65536 bytes in a module with the
  pairing kernel (Q-S9b-u3b-1). The memory size includes the scratch. A
  module with no kernel has no scratch.
- A `Flag` argument is true when it is not 0. The entry sets it to 1.
- A word is 8 bytes. A heap block holds the tag in word 0 and the word of
  field K in word 1 + K. Each op is total; a value is one word.
- A tag switch is nested blocks and `br_table`. The last arm is the
  default, so a tag out of range runs the last arm.
- A module with a host-form entry exports its memory as `memory` (export
  kind 2, index 0). Another module has no memory export and keeps its old
  bytes.
- The host region of a host-form entry starts at byte 0. Bytes 0 to 63
  are 8 out words. From byte 64 come the list parameters in their order:
  for each list, one count word and then 1024 element words (`Bids` =
  8200 bytes). The heap base of the entry is the end of its last list
  (8264 for `outcomeT1`).
- The caller writes each list into the host region before the call. The
  entry reads each list one time: a count above 1024 returns the status 1
  and writes no out word. Else the entry copies the list into heap cells.
- At the status 0 the entry stores the result: out word 0 = the
  constructor tag, out word 1 + K = field K, and 0 in each word that the
  constructor does not use.

## Domain slot

`domain/domain.lang` holds the families and the operations of the domain.
Only this file can declare a `family` (rule R1). `domain/README.md` tells
how to replace the sample domain.

## gaveld

`build/gaveld` (`host/gaveld.c`, `host/wrk_common.c`, `host/wrk_net.c`) is
the host binary with two modes: T1 replay mode (S10, Q-S10-3 (a), Q-S10-8 (a),
Q-S10-13 (a), Q-S10-18 (a), when `argv[1] != "member"`) and WRK member mode
(S14c, Q-S14c-1 to Q-S14c-10, when `argv[1] == "member"`). Both modes hold
zero crypto code in C and pass a `NULL` host import binding to the own C99
Wasm engine (`host/engine.c`). Replay mode holds no secret.

Replay usage:

```sh
build/gaveld MODULE CASE
```

`MODULE` is the T1 Wasm module (`langc --kit build domain/t1.lang`, built
as `t1r.wasm` in `test/gate.sh`). `CASE` is a text file with one record
per line and no blank lines (at most `ENTRY_MAX = 4096` records,
`GROUP_MAX = 65536` groups, `POOL_MAX = 1048576` words, `LINE_CAP = 2 MiB`
or 2097152 bytes per line).

Each record has the form `KIND G G ...` (space-separated), where each
group `G` is `B:H,H,...`: `B` is a decimal byte offset (a multiple of 8)
inside the field span of `KIND`, and each `H` is one `u64` word in 1 to 16
hex digits. The 7 kinds are:

- `params`: must be record 1 (and only record 1); `B` is relative to the
  16393-word `Params` image (`[0, 131144)`). It sets the start `p_img`,
  prints no line and runs no `paramsAtT1` flag-0 check (Q-S10-16 (a)).
- `amend`: calls `paramsAtT1` with flag 1 at byte 64, `p_img` at byte 72
  and groups in `[131216, 794864)`. At status 0, copies the 16393-word
  image from byte 794864 into `p_img` and prints `N amend valid`. At
  status 2, prints `N amend stop` and stops the fold.
- `slash`: calls `replayT1` with `hs_img` at byte 64 and groups in
  `[65608, 66888)`. At status 0, reads `rpValid` at byte 66888 (1 =
  `valid`, 0 = `invalid REASON`), `rpWhy` at byte 66896 and `rpNext`
  (8193 words at byte 66904), updates `hs_img` to `rpNext`, and prints
  `N slash valid` or `N slash invalid REASON`.
- `admit`: calls `admitT1` with `p_img` at byte 64, `hs_img` at byte
  131208 and groups in `[196752, 525160)`. At status 0, reads the out
  words at bytes 0 and 8 (`0` = `valid`, `1` = `invalid REASON`). At
  status 2, prints `N admit refused` and goes on (Q-S10-15 (a)). State
  does not change.
- `release`: standalone (no state written or changed); calls `releaseT1`
  with groups in `[64, 1130664)`. Status 0 prints `N release valid`;
  status 2 prints `N release refused`.
- `outcome`: standalone (no state written or changed); line syntax
  `outcome FLAG RESERVE G ...` with 2 decimal call args (1 to 19 digits
  each) before groups in `[64, 8264)`. Calls `outcomeT1` with
  `(FLAG, RESERVE)`, reads out words `W0`, `W1`, `W2` at bytes 0, 8 and
  16, and prints `N outcome W0 W1 W2` in decimal.
- `share`: standalone (no state written or changed, S13 Q-S13-4 (a)); calls
  `shareVrfT1` with groups in `[64, 656)`. At status 0, reads out words at
  bytes 0 and 8 (`0` = `valid`, `1` = `invalid REASON`) and prints
  `N share valid` or `N share invalid REASON`.

The 8 `REASON` names are `badCert`, `badProof`, `late`, `early`,
`slashed`, `notAccepted`, `wrongHeight` and `malformed`. Status 1 on any
entry prints `N KIND refused` and the fold goes on without changing state.

`gaveld` parses the full `CASE` file before loading `MODULE`. A parse
failure (including a line over `LINE_CAP`) prints `- invalid malformed`
and exits 0 with no module call. Before each call, `gaveld` zeroes the
full Wasm linear memory (`memset`), the same clear that `test/enginetool.c`
uses before a slot call, then writes the state images and the record
groups. Exit codes: `0` when the fold ends (all records or `stop`) or on
`- invalid malformed`; `1` on a load or engine error (`gaveld: load: MSG`
or `gaveld: N KIND: MSG` on stderr); `2` on usage error.

A `release` record at the full 141325-word span with long hex words would
exceed `LINE_CAP` (2 MiB) and parse as malformed; D5 uses 57355 words and
fits.

### Member mode (S14c)

Member usage (Q-S14c-1 (a), Q-S14c-2 (a), Q-S14c-3 (a), Q-S14c-5 (a)):

```sh
build/gaveld member WRK_WASM CIRCUIT --me ID --n N --sid HEX --peers LIST \
  --in BITS [--listen HOST:PORT] [--bucket B] [--timeout MS] [--ready-file PATH] \
  [--seed HEX] [--baseot-fixture FILE]
```

- `WRK_WASM` is `domain/wrk.lang` compiled with `langc --kit build`. `CIRCUIT`
  is an S14 Bristol Fashion circuit (`nout == 1`).
- `--me ID` (`0 <= ID < N`, `2 <= N <= 8`), `--sid HEX` (32 hex chars, 16 B),
  `--peers LIST` (`N` comma-separated `host:port` endpoints; TLS is supplied by
  an external proxy per M2 / Q-S1-9 (b)), and `--in BITS` (exact bitstring of
  this member's owned inputs).
- For each pair `i < j`, party `i` accepts and party `j` dials. Members with
  `ID < N - 1` must set `--listen HOST:PORT`. Binding port `0` (such as
  `127.0.0.1:0`) with `--ready-file PATH` writes the actual bound `host:port`
  once listening.
- Entropy (`OI-41`, `M3`): by default each run reads 32 bytes from OS
  `getentropy(32)` and fails closed (stderr + exit `1`, no fallback) on error.
  `--seed HEX` (64 hex chars) and `--baseot-fixture FILE` (checked-in real Base
  OT fixture verified on `(me, n, sid, delta)`) are test-only overrides;
  production runs execute full real 128-bit Chou-Orlandi Base OT over TCP.
- Framing (`GVWK` v1): 40-byte LE header (`magic = "GVWK"`, `version = 1`,
  `msg_type` in `HELLO` + 19 WRK message types, `16 B` `sid`, `phase`,
  `sender`, `receiver`, `flags = 0`, `seq`, `word_count <= 131072`) followed by
  `word_count` flat LE `u64` slot words (upper 32 bits zero). Exchanges run via
  non-blocking `poll()` with strict `KOS_U -> KOS_CHI_SEED` and LA/Coin
  commit-before-open barriers; a `poll()` timeout calls `wrk.wasm` with
  `late = 1`. All secret buffers are cleared via volatile `wrk_zero` on every
  exit path.
- Output and exit codes (`OI-18`): party `0` prints `ok <BITS>` and party
  `> 0` prints `ok` on success (exit `0`); protocol/network faults print
  `invalid malformed lost_link`, `invalid late timeout`, or
  `invalid malformed <detail>` (`bad_frame`, `bad_hello`, `bad_params`,
  `bad_round`, `bad_message`, `bad_mac`, `bad_commit`) on stdout and exit `0`
  (matching replay R0). Local load, fixture, engine, or `getentropy(32)` errors
  write stderr and exit `1`; CLI usage errors write stderr and exit `2`.

## wrktool

`build/wrktool` (`test/wrktool.c`, linking `host/wrk_common.c`, `host/engine.c`
and `host/wasmread.c`, compiled with `cc -std=c99 -O2 -Wall -Werror -Isrc -Ihost`,
S14b `Q-S14b-6 (a)`, S14c `Q-S14c-4 (a)`) is the in-memory multi-party verifier
for the dedicated WRK module `domain/wrk.lang` (`docs/WRK-PROTOCOL.md`). It
holds zero crypto code in C (except an isolated test-only `gf128_mul_ref`
reference oracle used only in `kat` mode) and drives `n` isolated `Engine`
instances (`2 <= n <= 8`) over fixed-size slot-word message buffers matching
the wire layout of S14c `gaveld` member mode.

Subcommands (exit `0` on pass, `1` on usage, malformed input, mismatch, or
engine error):

- `build/wrktool kat WRK_WASM`: checks `wrkGf128Mul`, `wrkTranspose32`, and 8
  real Chou-Orlandi Base OTs at 8 slot indices (with slot 0 keys pinned as a
  regression golden) plus 3 bad-point `wrkBadMessage` refusals. It also checks
  the 128 OT padding coefficients and allocation-size validation (`wrk kat: 31
  checked, 0 mismatches`).
- `build/wrktool run WRK_WASM CIRCUIT --n N [--bucket B] [--baseot full|sample] [--seed HEX] [--timing] --in BITSTR`:
  strictly parses the S14 Bristol Fashion circuit (`nout == 1`, topological
  DAG, no trailing tokens) and `--in` bitstring before loading `WRK_WASM`,
  runs all 5 WRK stages across `N` parties (`--bucket` default `3`, `--baseot`
  default `sample`, deterministic test seeds or 64-hex-char `--seed HEX`),
  prints the decoded output bits, and checks them against clear circuit
  evaluation.
- `build/wrktool suite WRK_WASM [--full-baseot] [--dir DIR]`: runs 9 honest
  multi-party cases (`tally4`, `tally-frozen`, `single-fp`, `small2-fp`,
  `small2-sp`, `n = 2, 3, 4`, `B = 3`) against clear auction/tally semantics
  and 22 malicious tamper/error cases across all 5 WRK stages (`wrk suite: 9
  honest, 22 tamper, 0 mismatches`).
- `build/wrktool baseot-fixture WRK_WASM --n N --sid HEX --seeds S0,S1,... --out-prefix PREFIX`:
  generates real 128-bit Chou-Orlandi Base OT fixture files (`BOTF` v1) bound
  to `(me, n, sid, delta)` for fast S14c loopback gate runs (Q-S14c-5 (a)).

## membertool

`build/membertool` (`test/membertool.c`, linking `host/wrk_common.c`,
`host/engine.c` and `host/wasmread.c`, compiled with
`cc -std=c99 -O2 -Wall -Werror -Isrc -Ihost`, S14c `Q-S14c-8 (a)`) is the C99
TCP loopback harness for `build/gaveld member`:

- `build/membertool WRK_WASM [--dir DIR]`: runs 6 honest multi-party TCP
  loopback cases (`n = 2, 3, 4` using checked-in fixtures in
  `test/gaveld-member/`), 14 live-relay OI-18 fault cases (5 live
  `getentropy(32)` Base OT slot-0 faults plus 9 frame/barrier/MAC/commit
  faults), and 3 CLI/fixture refusal cases (`gaveld member: 6 honest, 17 fault,
  0 mismatches`).
- `build/membertool WRK_WASM --full [--dir DIR]` (run by `make check-member-full`):
  runs 4 honest full 128-bit Chou-Orlandi Base OT TCP loopback cases (`n = 2`
  `small2-fp`, `auction-fp`; `n = 3` `small2-fp`, `tally-frozen`) with live OS
  `getentropy(32)` and no fixtures (`gaveld member full: 4 honest, 0 mismatches`).

## Gate

`make check` prints these lines when it is GREEN (`test/gate.sh`, then
`test/review.sh`, `build/fronttool` and `build/pathtool`). The table
shows the S3 lines and counts plus the S10 engine, `gaveld` and demo
lines, the S11 report lines, the S12 Noir lines, the S13 TFHE/share
lines, the S14 Bristol lines, the S14b WRK lines, the S14c `gaveld` member
line, the S15 `fmt` lines, the S16 `check --json` lines and the S17 `mcp` /
authoring CLI lines. `docs/STATUS.md`
(Implemented) gives all counts of today:

| Line | What the gate does |
|---|---|
| `examples: 30 checked, 0 failed` | `langc check` accepts each `examples/*.lang` file |
| `parse refusals: 17 checked` | each `test/parse` file fails with the code in `test/parse/expect.txt`; one file has 1100 nested parentheses |
| `check refusals: 158 checked` | each `test/check` file fails with the code in `test/check/expect.txt`; the `PATH_END` message shows both normal forms |
| `kit-only refusals: 10 checked` | each `REFUSE_KIT` row refuses a kit item in guest mode only: `langc --kit check` accepts the file |
| `time hint: 1 checked` | a `REFUSE_CLOCK` refusal names the log height form (a `Height`, a position in the log) |
| `evals: 79 checked` | `langc eval` gives each result in `test/eval/expect.txt` |
| `builds: 1 checked` | `langc --kit build examples/functions.lang -o OUT` writes a module that `wasm-validate` accepts |
| `ir: 1 lowered` | `langc --kit ir examples/functions.lang` gives one `func` line for each `abi` line |
| `ir refusals: 5 checked` | `langc --kit ir` refuses `test/ir/closure.lang`, `kmap.lang`, `tree.lang`, `spine.lang` and `hop.lang`, each with its code |
| `ir lowerings: 2 lowered` | the `langc --kit ir` text of `test/ir/natops.lang` and `test/ir/block.lang` is `test/ir/natops.ir` and `test/ir/block.ir` |
| `notrap modules: 4 checked` | `langc build` writes the modules of `test/ir/natops.lang`, `test/ir/block.lang` and `examples/state-no-history.lang`, and `wasm-validate` accepts each one. `build/notraptool` (`test/notraptool.c`) accepts these three modules and the module of `examples/functions.lang`: no `unreachable`, no `memory.grow`, only the opcodes of `src/wasmop.h`, a divisor guard before each `i64.div_u` and `i64.rem_u`, and memory 0 with maximum = minimum. `build` lowers the `state` family of `examples/state-no-history.lang` as a plain family |
| `notrap bad rows: 7 checked` | `build/notraptool` refuses each module of `test/notrap/bad/` (`wat2wasm` makes it from its `.wat` file): exit 1 and the message of its line in `test/notrap/bad/expect.txt`. The 7 modules have `unreachable`, `memory.grow`, an `i64.div_u` and an `i64.rem_u` with no guard, a memory maximum above the minimum, a memory with no maximum, and `i32.add` (an opcode that is not in `src/wasmop.h`) |
| `spine evals: 10 checked` | `langc --kit eval` gives each eval of `test/ir/spine.lang` at 4 |
| `wasm: 33 modules valid` | all examples, `test/ir/natops.lang`, `test/ir/block.lang` and `test/ir/proof-trap.lang` pass validation and `build/notraptool` |
| `differential: 998 cases, 0 mismatches` | node and `langc eval` agree on every grid case; a `trap` fails |
| `engine refusals: 4 checked` | `build/enginetool` refuses `big` (8 MiB + 1 zero bytes), `badid` (section id 14), `test/engine/pages.wat` and `test/engine/unbound.wat`, each with exit 1 |
| `engine rows: 9 checked, 0 mismatches` | `build/enginetool` matches node on 9 T1 rows (one per T1 entry: 8 D rows including `shareVrfT1` plus the `slashT1` G row) |
| `gaveld rows: 16 checked, 0 mismatches` | `build/gaveld` on `t1r.wasm` matches `test/gaveld/*.want` (4 closed-log cases, 11 malformed cases and `share`) |
| `demo rows: 8 checked, 0 mismatches` | `build/gaveld` on `t1r.wasm` matches `test/demo/D1.want` to `D8.want` |
| `report rows: 5 checked` | `build/langc report` matches `test/report/*.json` on 4 golden rows and refuses `test/report/refused.lang` with `REFUSE_CENSOR` and 0 stdout bytes |
| `report write errors: 3 checked` | `build/reporttool` checks `langc report` on `test/report/params.lang` with writable stdout (exit 0), read-only stdout (exit 1), and a closed pipe (exit 1) |
| `json escapes: 5 checked` | `build/jsontool` checks 5 string escape rows through `out_bytes` and `out_line` against RFC 8785 (JCS) |
| `noir rows: 2 checked` | the `langc noir` text of `test/noir/auction.lang` and `test/noir/none.lang` is `test/noir/auction.nr` and `test/noir/none.nr` |
| `noir refusals: 1 checked` | `langc noir` refuses `test/noir/refuse/clash.lang` with `REFUSE_NOIR`, exit 1 and 0 stdout bytes |
| `noir package: 1 checked` | `noir/gavel/src/lib.nr` is the `langc noir` text of `test/noir/auction.lang` |
| `noir io: 1 checked` | `langc noir` with a closed stdout exits 1 with an `IO` diagnostic |
| `noir kat: 6 checked` | `build/cryptotool noirkat DIR` writes the 6 KAT files of `noir/elig/`, `noir/outcome/` and `noir/share/` byte for byte |
| `tfhe rows: 5 checked` | `langc tfhe` matches `test/tfhe/{auction,zero,none,small2,small3}.jsonl` byte for byte |
| `tfhe refusals: 2 checked` | `langc tfhe` refuses `resbig` (`reserve >= 2^W`) and `gatecap` (`gate_count > 65536`) with `REFUSE_DEPTH`, exit 1 and 0 stdout bytes |
| `tfhe io: 1 checked` | `langc tfhe` with a closed stdout exits 1 with an `IO` diagnostic |
| `tfhe sim: 8 circuits, 12564 vectors, 0 mismatches` | `build/tfhetool` checks JCS, schema, F1 depth bound and clear Boolean simulation on all 5 `test/tfhe/*.jsonl` goldens |
| `share checks: 5 checked, 0 mismatches` | `langc --kit eval` checks the 5 `checkShares` rows in `test/crypto/share-check.lang` |
| `bristol rows: 16 checked` | `langc bristol` matches all 16 `test/bristol/*.txt` goldens byte for byte |
| `bristol refusals: 5 checked` | `langc bristol` refuses `none`, `ambig`, `missing`, `resbig` and `gatecap` with `REFUSE_BRISTOL`, exit 1 and 0 stdout bytes |
| `bristol io: 1 checked` | `langc bristol` with a closed stdout exits 1 with an `IO` diagnostic |
| `bristol sim: 16 circuits, 11042 vectors, 0 mismatches` | `build/bristoltool` runs strict format/DAG checks on all 16 `test/bristol/*.txt` goldens plus exhaustive simulation on the 12 circuits with `inputs <= 12` |
| `wrk build: 1 module, 0 traps` | `langc --kit build domain/wrk.lang` emits `wrk.wasm` (`0` imports) and `build/notraptool` verifies `0` traps |
| `wrk kat: 36 checked, 0 mismatches` | 31 checks from `build/wrktool kat` plus 5 differential `langc --kit eval` vs `build/enginetool` rows (including pinned `wrkOpenVerify` ok and bad-MAC rows) |
| `wrk suite: 9 honest, 22 tamper, 0 mismatches` | `build/wrktool suite` runs 9 honest multi-party auction/tally cases and 22 tamper/error checks across all 5 WRK stages, plus 2 malformed Bristol circuit refusals (header and 2-output gate row) |
| `gaveld member: 6 honest, 17 fault, 0 mismatches` | `build/membertool` runs 6 honest TCP loopback cases (`n = 2, 3, 4`), 14 live-relay OI-18 fault cases (5 live `getentropy(32)` Base OT slot-0 + 9 frame/barrier/MAC/commit), and 3 CLI/fixture refusals against `build/gaveld member` |
| `fmt idempotent: 48 checked` | for each of the 48 files in `domain/*.lang`, `examples/*.lang`, `examples/seed/*.lang` and `test/crypto/*.lang`, `langc fmt` is idempotent and `langc fmt A --check` exits 0 with empty stdout and stderr |
| `fmt texts: 5 checked` | for each `test/fmt/{and,comment,forms,width,word}.canon`, `langc fmt X.lang` equals `X.canon` byte for byte and `langc fmt --check X.canon` exits 0 |
| `fmt not canonical: 1 checked` | `langc fmt --check test/fmt/check.lang` exits 1 with empty stdout and `test/fmt/check.lang:3: not canonical` on stderr |
| `fmt usage: 1 checked` | bad `fmt` CLI arguments (`fmt check.lang --bad` and `fmt --check`) exit 2 with `USAGE`; a generated 1001-binder grouped Pi whose canonical split exceeds parser depth exits 1 with `PARSE_DEPTH` and empty stdout (`Q-S15-6 (a1)`) |
| `fmt same ir: 10 checked` | for the fixed 10-file non-empty IR list (`Q-S15-5 (a)`), `langc [kit] ir` of `F` and of `fmt(F)` are byte-equal |
| `json rows: 18 checked` | `langc [--kit] check --json` matches all 18 `test/json/*.json` goldens (ok, lex, parse, `TYPE_MISMATCH`, `PATH_END`, 13 refusal codes) with empty stderr and flag-order parity (`check PROG --json` equals `check --json PROG` on ok and `REFUSE_SAFETY`) |
| `json codes: 13 of 13` | all 12 section 7 check refusal codes plus `REFUSE_CELL` appear in `test/json/expect.txt` with non-null `"fix"` strings in their golden `.json` files |
| `json usage: 5 checked` | 4 bad `check --json` CLI invocations (`USAGE`) and 1 missing file (`IO`) exit 2 with empty stdout and matching stderr prefix |
| `check json write errors: 3 checked` | `build/reporttool --check-json` checks `langc check --json` on `test/report/params.lang` with writable stdout (exit 0), read-only stdout (exit 2) and a closed pipe (exit 2) |
| `mcp rows: 9 checked` | `build/mcptool test/mcp/*.in` matches all 9 golden MCP exchanges (`check`, `crlf`, `errors`, `explain`, `fmt`, `kit-check`, `lifecycle`, `list-base`, `show-law`) with exit 0 and empty stderr |
| `mcp negatives: 4 checked` | `build/mcptool` refuses a modified `.out`, a missing `.out`, an empty row list (exit 2), and non-empty stderr from `langc` |
| `mcp tools: 5 checked` | `tools/list` returns the exact 5 tools in fixed order (`check`, `fmt`, `explain`, `list-base`, `show-law`) on one JCS line with empty stderr |
| `mcp long line: 2 checked` | `langc mcp` serves a `1048576`-byte line (`1 MiB`) and refuses a `1048577`-byte line with `-32700` (`id: null`) then serves a subsequent `ping` |
| `mcp arena line: 1 checked` | a `900001`-byte nested array line overflowing the `16 MiB` request arena returns `-32603` (`id: null`) and `langc mcp` serves a subsequent `ping` |
| `mcp write errors: 3 checked` | `build/mcptool --write-errors build/langc` checks `langc mcp` with writable stdout (exit 0), read-only stdout (exit 2) and a closed pipe with `SIGPIPE=SIG_DFL` (exit 2) |
| `explain codes: 71 checked` | `langc explain CODE` returns `CODE: ...` for all 71 codes in `src/front/codes.c` and exits 2 (`USAGE`) on `NO_SUCH_CODE` |
| `law rows: 31 checked` | all 31 `langc show-law` rows match unique rows of `docs/PLAN.md` section 6, all 10 `DISCHARGED` proof declarations exist at their reported `domain/domain.lang` lines, and `ZZ` exits 2 (`USAGE`) |
| `base names: 31 checked` | all 31 `langc list-base` rows match `docs/PLAN.md` sections 4.1 (21 types) and 4.2 (10 ops) and exist at their reported `domain/domain.lang` lines |
| `serve unit: 7 passed` | `build/servetool --unit` checks Base64, JSON normalizer, HTTP parser, config checks, count log, x402 wire and `allow_path` 0 |
| `serve startup: 7 of 7` | `build/servetool --startup` checks missing pay-to/facilitator/network, invalid flags and `--kit serve`, env fallback and `--max-requests`, CAIP-2 and `SIGTERM`, and count-log open fail |
| `serve routes: 11 of 11` | `build/servetool --routes` checks `/health`, unpaid 402s, bad args and `path` 400, paid 5 tool routes, exit-1 settled, exit-2 not settled, and `/mcp` `tools/call` (`path` `-32602`, 402, 200, exit-1, exit-2) |
| `serve http: 6 passed` | `build/servetool --http` checks `/health` and `/mcp` discovery, 202 notifications, `MCP-Protocol-Version` 400, `Origin` 403, 405 + `Allow`, and pretty JSON and exact body max bounds |
| `serve x402: 7 passed` | `build/servetool --x402` checks `D-S18-5` pre-checks with 0 stub calls, `/verify` refusals, `/settle` refusal, replay refusal, 60 KB settle header and sanitized `<= 63` byte reasons |
| `serve count log: 1 of 1` | `build/servetool --count-log` checks all 6 states, 7-column TSV, monotonic `seq` and no PII |
| `serve negatives: 8 of 8` | `build/servetool --negatives` checks unreachable facilitator, HTTP 500, chunked `Transfer-Encoding`, bad JSON, contract error, empty EOF, settle 500/missing `transaction`, and in-process exit 2 not settled |
| `gate: 0 failures` | the sum of all failures of `test/gate.sh` |
| `review regressions: passed` | `test/review.sh` passes |
| `domain regressions: passed` | `build/fronttool` (the domain declaration rows) passes |
| `path regressions: passed` | `build/pathtool` (the path rows) passes |

The gate also checks the usage and IO exit codes, five `eval` refusals and
the absence of em-dashes and en-dashes outside `design/DESIGN.md`. It
checks memory 0 of the modules of `test/ir/natops.lang` and
`examples/functions.lang` (0 heap words): 1 page, minimum = maximum.
`langc eval` refuses a Flag of 2 with `EVAL_ARGS` (`pick 2 4 9`). The doc
check of lang-template (`perl bin/doc-check.pl` with this repository as
the root) must report 0 problems.

The differential grid runs at S3. `test/grid.awk` makes cases from each
module's IR; node and `langc eval` must agree on every result.

## Known limits

- A `fold` over a bare `nil` cannot infer its type (`TYPE_INFER`). Use a
  definition with a declared `List` type.
- With no expected type, `either`, `map` and `cong` take the result type
  of the function at a fresh variable. A dependent result needs a
  declared type.
- A definition with a `List`, `Prod` or other non-scalar result is not an
  entry, except a host-form entry with a family result (see "Entries").
  `ir` and `abi` skip it.
- In an S9b slot entry, `szAdd` lowers to one `i64` add. The add wraps
  for a host `Size` word at or above 2^63. The host must keep each `Size`
  word below 2^63 (`src/front/lower.c:1452`, Q-S9b-u7-6 (a)).
- `langc eval` stops after 40000000 steps (`EVAL_FUEL`). The Wasm module
  has no step limit, so a large loop count can run on Wasm and stop in
  `eval`. The grid of `test/grid.awk` uses large values only for
  entries with no loop.
- The arena of `langc` stops at 1 GiB. The Wasm memory has a fixed size:
  minimum = maximum = the pages of the largest heap end of an entry (heap
  base + heap bound), at least 1 page. An entry with no static heap bound
  refuses (`REFUSE_LOWER`, `test/ir/spine.lang`).
- Source files are at most 1 MiB. `Nat` literals are at most
  18446744073709551615.
