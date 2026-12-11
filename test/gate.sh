#!/bin/sh
# The kit gate. `make check` runs it from the kit directory after the build.
set -eu
fail=0
count=0
# kit LIST FILE prints --kit when FILE is a line of LIST. A row whose text uses a
# kit name or a Nat or word literal is a kit row (orbit-lang S3); the others run
# in guest mode.
kit() {
  if [ -f "$1" ] && rg -q -x -F "$2" "$1"; then echo --kit; fi
}
for prog in examples/*.lang; do
  out=$(build/langc $(kit examples/kit.txt "${prog#examples/}") check "$prog" 2>&1) || true
  count=$((count + 1))
  if [ "$out" != "ok" ]; then
    echo "FAIL $prog: $out"
    fail=$((fail + 1))
  fi
done
echo "examples: $count checked, $fail failed"

tmp=${TMPDIR:-/tmp}/langc-gate.$$
mkdir -p "$tmp"
awk 'BEGIN { printf "def deep : Nat := " } { } END {
  for (i = 0; i < 1100; i++) printf "("; printf "1"; for (i = 0; i < 1100; i++) printf ")"; print "" }' </dev/null >"$tmp/deep.lang"

# refusals DIR LABEL: each line of DIR/expect.txt is `FILE CODE`. `langc check`
# must exit 1 and print `langc: CODE: ...` on stderr.
refusals() {
  checked=0
  while read -r file code; do
    path="$1/$file"
    [ "$file" = "deep.lang" ] && path="$tmp/deep.lang"
    status=0
    build/langc $(kit "$1/kit.txt" "$file") check "$path" 2>"$tmp/err" >/dev/null || status=$?
    first=$(head -n 1 "$tmp/err")
    checked=$((checked + 1))
    case "$status:$first" in
      "1:langc: $code: "*) ;;
      *) echo "FAIL $file: want exit 1 and $code, got exit $status: $first"; fail=$((fail + 1)) ;;
    esac
  done <"$1/expect.txt"
  echo "$2 refusals: $checked checked"
}
refusals test/parse parse
refusals test/check check

# A REFUSE_KIT row refuses a kit item in guest mode only: `langc --kit check`
# must print ok.
kit_only=0
while read -r file code; do
  [ "$code" = "REFUSE_KIT" ] || continue
  status=0
  out=$(build/langc --kit check "test/check/$file" 2>&1) || status=$?
  kit_only=$((kit_only + 1))
  if [ "$status:$out" != "0:ok" ]; then
    echo "FAIL $file: want ok under --kit, got exit $status: $out"
    fail=$((fail + 1))
  fi
done <test/check/expect.txt
echo "kit-only refusals: $kit_only checked"

# A refl refusal shows both normal forms.
build/langc $(kit test/check/kit.txt bad-refl.lang) check test/check/bad-refl.lang 2>"$tmp/err" >/dev/null || true
if ! rg -q -F 'the path at i1 is some 1201, but the type needs some 1200' "$tmp/err"; then
  echo "FAIL bad-refl.lang: the message does not show both normal forms"
  fail=$((fail + 1))
fi

# A REFUSE_CLOCK refusal names the log height form (S3, O3; S7).
time_hint=0
build/langc $(kit test/check/kit.txt time-block.lang) check test/check/time-block.lang 2>"$tmp/err" >/dev/null || true
time_hint=$((time_hint + 1))
if ! rg -q -F 'time is the log height: use a `Height` (a position in the log)' "$tmp/err"; then
  echo "FAIL time-block.lang: the message does not name the log height form"
  fail=$((fail + 1))
fi
echo "time hint: $time_hint checked"

# Each line of test/eval/expect.txt is `FILE NAME [ARGS] => OUTPUT`. `langc eval`
# must exit 0 and print OUTPUT.
evals=0
while IFS= read -r line; do
  want=${line#* => }
  set -- ${line%% => *}
  file=$1
  name=$2
  shift 2
  status=0
  got=$(build/langc $(kit examples/kit.txt "$file.lang") eval "examples/$file.lang" "$name" "$@" 2>"$tmp/err") || status=$?
  first=$(head -n 1 "$tmp/err")
  evals=$((evals + 1))
  case "$status|$got|$first" in
    "0|$want|"*) ;;
    *) echo "FAIL eval $file $name: want $want, got exit $status: $got $first"; fail=$((fail + 1)) ;;
  esac
done <test/eval/expect.txt
echo "evals: $evals checked"

# Each line of `build/cryptotool` is `FILE NAME ARGS => RESULT` (S8, Q-S8-7 (a),
# Q-S8-9 (a)): FILE is the path of a kit file without `.lang`. `langc --kit
# eval` must exit 0 and print RESULT.
crypto=0
cryptobad=0
status=0
build/cryptotool >"$tmp/crypto.txt" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ]; then
  echo "FAIL cryptotool: exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
while IFS= read -r line; do
  want=${line#* => }
  set -- ${line%% => *}
  file=$1
  name=$2
  shift 2
  status=0
  got=$(build/langc --kit eval "$file.lang" "$name" "$@" 2>"$tmp/err") || status=$?
  first=$(head -n 1 "$tmp/err")
  crypto=$((crypto + 1))
  case "$status|$got|$first" in
    "0|$want|"*) ;;
    *) echo "FAIL crypto $file $name $*: want $want, got exit $status: $got $first"; cryptobad=$((cryptobad + 1)); fail=$((fail + 1)) ;;
  esac
done <"$tmp/crypto.txt"
echo "crypto oracle: $crypto rows, $cryptobad mismatches"

# `build/cryptotool noir NAME DIR` does the Groth16 check of the golden proof
# in DIR in C and prints the 14 `def` lines of its domain data (S8b, Q-S8b-20
# (a)). Each golden dir of test/noir must give exit 0 and 14 `def` lines.
noir=0
for name in elig elig2 outcome share; do
  status=0
  build/cryptotool noir "$name" "test/noir/$name" >"$tmp/noir.txt" 2>"$tmp/err" || status=$?
  defs=$(rg -c '^def ' "$tmp/noir.txt" || true)
  if [ "$status" -eq 0 ] && [ "$defs" = "14" ]; then
    noir=$((noir + 1))
  else
    echo "FAIL noir $name: want exit 0 and 14 def lines, got exit $status and ${defs:-0}: $(head -n 1 "$tmp/err")"
    fail=$((fail + 1))
  fi
done
echo "noir: $noir golden proofs passed"

# eval_refused STATUS CODE NAME [ARGS]: `langc --kit eval examples/entries.lang
# NAME ARGS` must exit STATUS and print `langc: CODE: NAME: ...` on stderr.
eval_refused() {
  want_status=$1
  code=$2
  shift 2
  status=0
  build/langc --kit eval examples/entries.lang "$@" 2>"$tmp/err" >/dev/null || status=$?
  case "$status:$(head -n 1 "$tmp/err")" in
    "$want_status:langc: $code: $1: "*) ;;
    *) echo "FAIL eval $*: want exit $want_status and $code, got exit $status"; fail=$((fail + 1)) ;;
  esac
}
eval_refused 2 EVAL_ARGS addPrice 1
eval_refused 2 EVAL_ARGS addPrice x 1
eval_refused 2 EVAL_ARGS addPrice 18446744073709551616 1
eval_refused 2 EVAL_ARGS pick 2 4 9
eval_refused 1 EVAL_ENTRY nope

# eval_amount STATUS WANT NAME [ARGS]: `langc --kit eval test/ir/amount.lang
# NAME ARGS` must exit STATUS. STATUS 0 wants stdout WANT and no stderr;
# STATUS 2 wants the first stderr line `langc: WANT: NAME: ...`. S9b: the
# evaluator does not compute an unused ih, thus an Amount near
# EVAL_AMOUNT_MAX evaluates (without the skip: OOM, the arena limit).
amount=0
eval_amount() {
  want_status=$1
  want=$2
  shift 2
  status=0
  build/langc --kit eval test/ir/amount.lang "$@" 2>"$tmp/err" >"$tmp/out" || status=$?
  case "$want_status:$status:$(cat "$tmp/out"):$(head -n 1 "$tmp/err")" in
    "0:0:$want:") amount=$((amount + 1)) ;;
    "2:2::langc: $want: $1: "*) amount=$((amount + 1)) ;;
    *) echo "FAIL amount eval $*: want exit $want_status and $want, got exit $status: $(head -n 1 "$tmp/err")"; fail=$((fail + 1)) ;;
  esac
}
eval_amount 0 1 leOf 256 256
eval_amount 0 11 selOf 256 256
eval_amount 2 EVAL_ARGS leOf 257 0
echo "amount eval: $amount rows passed"
# S9b u6 (Q-S9b-u6-2 (a)): the g16E known answer. The differential rows take
# the eval value as the want, thus a domain.lang mutant (MG1) moves the want
# and the Wasm value together. This row has a fixed want: eval g16E 0w = 1.
[ "$(build/langc --kit eval test/ir/pairing.lang g16E 0w 2>/dev/null)" = 1 ] || { echo "FAIL g16E known answer: eval g16E 0w is not 1"; fail=$((fail + 1)); }

# The target (S3). The Wasm writer is in the build: `langc build
# examples/functions.lang` must exit 0 and write a module that wasm-validate
# accepts.
builds=0
status=0
build/langc $(kit examples/kit.txt functions.lang) build examples/functions.lang -o "$tmp/functions.wasm" 2>"$tmp/err" || status=$?
builds=$((builds + 1))
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/functions.wasm" 2>>"$tmp/err"; then
  echo "FAIL build functions: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
echo "builds: $builds checked"

# The IR (S3): `langc ir examples/functions.lang` must exit 0 and give one
# func line for each line of `langc abi`.
irs=0
status=0
build/langc $(kit examples/kit.txt functions.lang) ir examples/functions.lang >"$tmp/ir.txt" 2>"$tmp/ir.err" || status=$?
irs=$((irs + 1))
funcs=$(rg -c '^func ' "$tmp/ir.txt" || echo 0)
entries=$(build/langc $(kit examples/kit.txt functions.lang) abi examples/functions.lang | rg -c '.' || echo 0)
[ "$status" -eq 0 ] && [ "$funcs" -gt 0 ] && [ "$funcs" -eq "$entries" ] || { echo "FAIL ir functions: exit $status, $funcs funcs for $entries entries: $(head -n 1 "$tmp/ir.err")"; fail=$((fail + 1)); }
echo "ir: $irs lowered"

# The IR refusals (S3): `langc --kit check` must accept each file, and
# `langc --kit ir` must exit 1 and print `langc: ` and the given text first.
# closure.lang gives a function value at run time (REFUSE_RUNTIME_CLOSURE).
# kmap.lang uses a KMap operation at run time (a refuse() arm of lower.c).
# tree.lang folds a tree that exists only at run time (REFUSE_RUNTIME_TREE).
# spine.lang walks lists that exist only at run time, so its heap use has no
# static bound (S3).
# amsucc.lang adds 1 to a run-time Amount (an i64 word wraps at 2^64).
# amelim.lang does an elim over a run-time Amount (one i64 word).
# memclash.lang has a def named memory next to a host-form entry: the host
# form exports the Wasm memory under the same name (Q-S9-39).
irrefusals=0
ir_refused() {
  status=0
  build/langc --kit check "test/ir/$1" > /dev/null 2>&1 || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: check exit $status"; fail=$((fail + 1)); }
  status=0
  first=$(build/langc --kit ir "test/ir/$1" 2>&1 > /dev/null) || status=$?
  case "$status:$first" in
    "1:langc: $2"*) ;;
    *) echo "FAIL $1: want exit 1 and $2, got exit $status: $first"; fail=$((fail + 1)) ;;
  esac
  irrefusals=$((irrefusals + 1))
}
ir_refused closure.lang "REFUSE_RUNTIME_CLOSURE: bad: "
ir_refused kmap.lang "REFUSE_LOWER: got: the Wasm host does not lower an elim, KMap"
ir_refused tree.lang "REFUSE_RUNTIME_TREE: tips: "
ir_refused spine.lang "REFUSE_LOWER: trapHead: heap use has no static bound"
ir_refused hop.lang "REFUSE_LOWER: hopDepth: a recursive fold over a block of families"
ir_refused amsucc.lang "REFUSE_LOWER: succLe: the Wasm host does not lower amSucc on a run-time Amount"
ir_refused amelim.lang "REFUSE_LOWER: amIsZero: the Wasm host does not lower an elim over a run-time Amount or Size"
ir_refused memclash.lang "REFUSE_LOWER: memory: the name memory clashes with the memory export of the host form"
# S9c u1b (O-s1-1 (a)): refverd.lang and refsum.lang each have a slot
# definition with a result that has no out form and no image form.
ir_refused refverd.lang "REFUSE_ENTRY_RESULT: refVerdicts: the result type has no out form"
ir_refused refsum.lang "REFUSE_ENTRY_RESULT: refSum: the result type has no out form"
echo "ir refusals: $irrefusals checked"
# Q-S9-39: memnohost.lang has a def named memory but no host-form entry, so
# the module has no memory export (Q-S9-1) and the lowering accepts it.
status=0
build/langc --kit ir test/ir/memnohost.lang > /dev/null 2>&1 || status=$?
[ "$status" -eq 0 ] || { echo "FAIL memnohost.lang: want ir exit 0, got exit $status (Q-S9-39)"; fail=$((fail + 1)); }

# The IR lowerings (S3): `langc
# --kit check` must accept each file and `langc --kit ir` must exit 0. The
# IR text of natops.lang and of block.lang (S3) must be
# test/ir/natops.ir and test/ir/block.ir (golden files: a change of the
# lowering changes the text).
irlowered=0
ir_lowered() {
  status=0
  build/langc --kit check "test/ir/$1" > /dev/null 2>&1 || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: check exit $status"; fail=$((fail + 1)); }
  status=0
  build/langc --kit ir "test/ir/$1" >"$tmp/$1.ir" 2>"$tmp/ir.err" || status=$?
  [ "$status" -eq 0 ] || { echo "FAIL $1: want ir exit 0, got exit $status: $(head -n 1 "$tmp/ir.err")"; fail=$((fail + 1)); }
  irlowered=$((irlowered + 1))
}
ir_lowered natops.lang
cmp -s "$tmp/natops.lang.ir" test/ir/natops.ir || { echo "FAIL natops.lang: the IR text is not test/ir/natops.ir"; fail=$((fail + 1)); }
ir_lowered block.lang
cmp -s "$tmp/block.lang.ir" test/ir/block.ir || { echo "FAIL block.lang: the IR text is not test/ir/block.ir"; fail=$((fail + 1)); }
ir_lowered femul.lang
echo "ir lowerings: $irlowered lowered"

# The writer (S3): `langc --kit build
# test/ir/natops.lang` must exit 0 and write a module that wasm-validate
# accepts. In `wasm-objdump -x`, memory 0 must have 1 page (minimum =
# maximum = the pages of the largest heap bound, at least 1). The module of
# examples/functions.lang (the builds rows) has 0 heap words: its memory 0
# must also have 1 page. The Wasm runs and the differential lines run node:
# they come back at S8 (Q-S3-2 (b)).

status=0
build/langc --kit build test/ir/natops.lang -o "$tmp/natops.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/natops.wasm" 2>>"$tmp/err"; then
  echo "FAIL build natops: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
# Q-S9-1: no entry of natops.lang has the host form, so no memory export.
if wasm-objdump -x -j Export "$tmp/natops.wasm" | rg -q -F -- '-> "memory"'; then
  echo "FAIL natops: a memory export, but no entry has the host form (Q-S9-1)"; fail=$((fail + 1))
fi
# The module of test/ir/block.lang (S3): the same build
# check. The notrap row below uses it.
status=0
build/langc --kit build test/ir/block.lang -o "$tmp/block.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/block.wasm" 2>>"$tmp/err"; then
  echo "FAIL build block: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
# The module of examples/state-no-history.lang (Q-S3-3 (b)): build lowers a
# state family as a plain family. The same build check; the notrap row
# below uses it. Its differential row comes at S8 (Q-S3-2 (b)).
status=0
build/langc $(kit examples/kit.txt state-no-history.lang) build examples/state-no-history.lang -o "$tmp/state-no-history.wasm" 2>"$tmp/err" || status=$?
if [ "$status" -ne 0 ] || ! wasm-validate "$tmp/state-no-history.wasm" 2>>"$tmp/err"; then
  echo "FAIL build state-no-history: want exit 0 and a valid module, got exit $status: $(head -n 1 "$tmp/err")"
  fail=$((fail + 1))
fi
for mod in natops functions; do
  wasm-objdump -x "$tmp/$mod.wasm" 2>/dev/null | rg -q -x -F ' - memory[0] pages: initial=1 max=1' ||
    { echo "FAIL $mod.wasm: memory 0 is not initial=1 max=1"; fail=$((fail + 1)); }
done
# build/notraptool (test/notraptool.c, S3) must accept the
# modules of natops.lang, block.lang, functions.lang and
# state-no-history.lang: exit 0 and no output. It fails a module with unreachable, memory.grow, an opcode that
# is not in src/wasmop.h, an i64.div_u or i64.rem_u with no divisor guard,
# or a memory with no maximum or a maximum that is not the minimum.
notrapmods=0
for mod in natops block functions state-no-history; do
  notrapmods=$((notrapmods + 1))
  status=0
  got=$(build/notraptool "$tmp/$mod.wasm" 2>&1) || status=$?
  [ "$status" -eq 0 ] && [ -z "$got" ] ||
    { echo "FAIL notrap $mod.wasm: want exit 0 and no output, got exit $status: $got"; fail=$((fail + 1)); }
done
echo "notrap modules: $notrapmods checked"
# The bad rows (S3): each line of test/notrap/bad/expect.txt is
# `NAME MESSAGE`. wat2wasm makes $tmp/NAME.wasm from test/notrap/bad/NAME.wat.
# build/notraptool must exit 1 and print the one line
# `notraptool: $tmp/NAME.wasm: MESSAGE`.
notrapbad=0
while read -r name msg; do
  notrapbad=$((notrapbad + 1))
  status=0
  got=$(wat2wasm "test/notrap/bad/$name.wat" -o "$tmp/$name.wasm" 2>&1 && build/notraptool "$tmp/$name.wasm" 2>&1) || status=$?
  [ "$status" -eq 1 ] && [ "$got" = "notraptool: $tmp/$name.wasm: $msg" ] ||
    { echo "FAIL notrap bad $name: want exit 1 and $msg, got exit $status: $got"; fail=$((fail + 1)); }
done <test/notrap/bad/expect.txt
echo "notrap bad rows: $notrapbad checked"
# The engine load refusals (S10 U1, the form of the ratify-lang S10 U1
# rows): each line below is `NAME MESSAGE`. wat2wasm makes
# $tmp/engine-NAME.wasm from test/engine/NAME.wat; the gate makes the big
# row (8 MiB + 1 zero bytes) and the badid row (section id 14, size 0).
# build/enginetool must exit 1 and print the one line
# `enginetool: load: MESSAGE`.
head -c 8388609 /dev/zero >"$tmp/engine-big.wasm"
printf '\000asm\001\000\000\000\016\000' >"$tmp/engine-badid.wasm"
enginerefusals=0
while read -r name msg; do
  enginerefusals=$((enginerefusals + 1))
  status=0
  case "$name" in
    big|badid) got=$(build/enginetool "$tmp/engine-$name.wasm" - </dev/null 2>&1) || status=$? ;;
    *) got=$(wat2wasm "test/engine/$name.wat" -o "$tmp/engine-$name.wasm" 2>&1 && build/enginetool "$tmp/engine-$name.wasm" - </dev/null 2>&1) || status=$? ;;
  esac
  [ "$status" -eq 1 ] && [ "$got" = "enginetool: load: $msg" ] ||
    { echo "FAIL engine refusal $name: want exit 1 and $msg, got exit $status: $got"; fail=$((fail + 1)); }
done <<'EOF'
big module too large
badid section id
pages memory too large
unbound unbound import
EOF
echo "engine refusals: $enginerefusals checked"
# The kit evals of test/ir/spine.lang at 4. Each line is `NAME VALUE`.
spineevals=0
while read -r name want; do
  got=$(build/langc --kit eval test/ir/spine.lang "$name" 4 2>&1) || got="exit $?: $got"
  spineevals=$((spineevals + 1))
  [ "$got" = "$want" ] || { echo "FAIL spine $name 4: want $want, got $got"; fail=$((fail + 1)); }
done <<'EOF'
foldOnes 8
mapUp 20
bindUp 50
filterUp 3
trapHead 1
trapSum 3
filterTrap 7
bindTrap 1
sizeSum 20
sizeTrap 4
EOF
echo "spine evals: $spineevals checked"

# The Wasm target (S3, OI-20): each module builds and is valid. Then the differential: on
# the grid of test/grid.awk, node and `langc eval` give the same result for
# each entry. R0 (docs/PLAN.md section 2, OI-4): no target traps, so a
# `trap` line on either side is a FAIL. The stderr of eval is not merged
# into stdout. A file in test/ir/ takes --kit.
wasms=0
cases=0
mismatches=0
: >"$tmp/kcases.txt"
: >"$tmp/kwant.txt"
difkit() {
  case "$1" in
    test/ir/* | domain/t1.lang) echo --kit ;;
    *) kit examples/kit.txt "$(basename "$1")" ;;
  esac
}
for f in examples/*.lang test/ir/natops.lang test/ir/block.lang test/ir/proof-trap.lang test/ir/femul.lang test/ir/amount.lang test/ir/outcome.lang test/ir/elim.lang test/ir/walk.lang test/ir/hostlist.lang test/ir/kernel.lang test/ir/pairing.lang test/ir/slot.lang domain/t1.lang; do
  w="$tmp/$(basename "$f" .lang).wasm"
  wasms=$((wasms + 1))
  if ! build/langc $(difkit "$f") build "$f" -o "$w" 2>"$tmp/w.err" || ! wasm-validate "$w" 2>>"$tmp/w.err" ||
    ! build/notraptool "$w" 2>>"$tmp/w.err" ||
    ! wasm-objdump -x "$w" >/dev/null 2>>"$tmp/w.err"; then
    echo "FAIL wasm $f: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
    continue
  fi
  # S9b u4a: test/ir/slot.lang has no differential cases, because the grid
  # does not fill its slot lists. The slot rows below test its entries (S9b
  # u4b: a slot D row gives `langc eval` the dense slot words).
  case "$f" in test/ir/slot.lang) continue ;; esac
  # S9b u5b (Q-S9b-u5b-4 (a)): the same holds for a slot entry in another
  # file (domain/t1.lang: admitT1, releaseT1, authorizeT1, amendCheckT1 and
  # slashT1). The grid gives it a bare `NAME out:N` case with no slot words,
  # so the loop drops the cases of each entry whose ir head has `slot
  # bytes`. The t1 rows below test those entries.
  build/langc $(difkit "$f") ir "$f" >"$tmp/dif.ir"
  awk '$1 == "func" && / slot bytes,/ { print $2 }' "$tmp/dif.ir" >"$tmp/slotnames.txt"
  awk -f test/grid.awk <"$tmp/dif.ir" |
    awk -v names="$(tr '\n' ' ' <"$tmp/slotnames.txt")" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) s[a[i]] = 1 } !($1 in s)' >"$tmp/cases.txt"
  : >"$tmp/want.txt"
  while read -r call; do
    status=0
    # A host-form case (S9a) has the last word out:N for node only.
    # A host list (S9a, D41) is the word at:B:W,W,... for node only. Eval
    # takes the count, then the elements.
    case "$call" in
      *" at:"*) args=$(echo "${call% out:*}" | awk '{ gsub(/at:[0-9]+:/, ""); gsub(/,/, " "); print }') ;;
      *) args=${call% out:*} ;;
    esac
    want=$(build/langc $(difkit "$f") eval "$f" $args 2>/dev/null) || status=$?
    [ "$status" -eq 0 ] || want="eval-exit-$status"
    # A Word result (S8) prints as 0x0000000fw in eval; node prints 15.
    case "$want" in 0x*w) want=$((${want%w})) ;; esac
    echo "$want" >>"$tmp/want.txt"
  done <"$tmp/cases.txt"
  if ! node test/run-wasm.mjs "$w" - <"$tmp/cases.txt" >"$tmp/got.txt" 2>"$tmp/w.err"; then
    echo "FAIL node $f: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
    continue
  fi
  cases=$((cases + $(rg -c '.' "$tmp/cases.txt" || echo 0)))
  paste -d '|' "$tmp/cases.txt" "$tmp/want.txt" "$tmp/got.txt" | awk -F '|' '$2 != $3' >"$tmp/bad.txt"
  bad=$(rg -c '.' "$tmp/bad.txt" || echo 0)
  mismatches=$((mismatches + bad))
  [ "$bad" -eq 0 ] || { echo "FAIL differential $f: $bad mismatches, first $(head -n 1 "$tmp/bad.txt")"; fail=$((fail + 1)); }
  traps=$(cat "$tmp/want.txt" "$tmp/got.txt" | rg -c -x -F trap || echo 0)
  [ "$traps" -eq 0 ] || { echo "FAIL trap $f: $traps trap lines (R0)"; fail=$((fail + 1)); }
  # S9b u3a1: keep the cases and the eval results of kernel.lang for the
  # kernel wasmtime rows below. S9b u3b: also those of pairing.lang.
  case "$f" in
    test/ir/kernel.lang | test/ir/pairing.lang)
      cp "$tmp/cases.txt" "$tmp/$(basename "$f" .lang)-kcases.txt"
      cat "$tmp/cases.txt" >>"$tmp/kcases.txt"
      cat "$tmp/want.txt" >>"$tmp/kwant.txt"
      ;;
  esac
done
echo "wasm: $wasms modules valid"
echo "differential: $cases cases, $mismatches mismatches"
# The kernel wasmtime rows (S9b u3a1): the cases of test/ir/kernel.lang
# and of test/ir/pairing.lang (S9b u3b) again, each on the module of its
# file, through `wasmtime run --invoke ENTRY MODULE ARGS`, against the
# langc eval results of the loop above. The pairCheckC rows are in their
# own file, because wasmtime compiles the module for each case and the
# pairing kernel makes the module larger. wasmtime takes each argument as a
# decimal i64 (wtword: the word 0x...w or Nw gives its value) and prints
# the i64 result in decimal on stdout. Its stderr is not compared (it
# warns that --invoke is experimental). Its stdin is /dev/null, thus the
# read loop keeps the cases.
wtword() {
  for x in "$@"; do
    case "$x" in
      0x*w) x=$((${x%w})) ;;
      *w) x=${x%w} ;;
    esac
    printf ' %s' "$x"
  done
}
: >"$tmp/kgot.txt"
for k in kernel pairing; do
  [ -s "$tmp/$k-kcases.txt" ] || { echo "FAIL kernel wasmtime: no cases (test/ir/$k.lang)"; fail=$((fail + 1)); continue; }
  while read -r entry rest; do
    status=0
    got=$(wasmtime run --invoke "$entry" "$tmp/$k.wasm" $(wtword $rest) </dev/null 2>/dev/null) || status=$?
    [ "$status" -eq 0 ] || got="wasmtime-exit-$status"
    echo "$got" >>"$tmp/kgot.txt"
  done <"$tmp/$k-kcases.txt"
done
kcases=$(rg -c '.' "$tmp/kcases.txt" || echo 0)
paste -d '|' "$tmp/kcases.txt" "$tmp/kwant.txt" "$tmp/kgot.txt" | awk -F '|' '$2 != $3' >"$tmp/kbad.txt"
kbad=$(rg -c '.' "$tmp/kbad.txt" || echo 0)
[ "$kbad" -eq 0 ] || { echo "FAIL kernel wasmtime: $kbad mismatches, first $(head -n 1 "$tmp/kbad.txt")"; fail=$((fail + 1)); }
echo "kernel wasmtime: $kcases cases, $kbad mismatches"
# The t1 rows (S9a u5): test/ir/t1-rows.txt has lines KIND|CALL|WANT for
# the entries of domain/t1.lang (built with --kit). A D row compares
# node with `langc eval`, as the loop above does. A G row compares node with
# WANT and has no eval run (the n 1024 list and the n 1025 count word). An E
# row and an I row (S9b u5a) are as in the slot rows below: an E row counts
# a line of `langc --kit abi --text`, and an I row matches a line of the IR
# text of an entry. A build fail, a node fail, a mismatch or a trap line is
# a FAIL. S13 u4c (superseding S9b u5b D-u5-3): node runs with --no-liftoff
# (TurboFan only), because Node v23 Liftoff allocates 8.71 GiB compiling
# admitT1 and crosses the 4 GiB tree RSS cap. The admitT1 D rows run as a
# second node batch on a module that has only the admitT1 line of
# domain/t1.lang (D-u5-4).
t1d=0
t1g=0
t1e=0
t1i=0
t1bad=0
t1eng=0
t1engbad=0
t1seen=" "
if ! build/langc --kit build domain/t1.lang -o "$tmp/t1r.wasm" 2>"$tmp/w.err"; then
  echo "FAIL t1 build: $(head -n 1 "$tmp/w.err")"
  fail=$((fail + 1))
else
  build/langc --kit ir domain/t1.lang >"$tmp/t1.ir" 2>/dev/null || echo "ir-fail" >"$tmp/t1.ir"
  build/langc --kit abi domain/t1.lang --text >"$tmp/t1.abi" 2>/dev/null || echo "abi-fail" >"$tmp/t1.abi"
  : >"$tmp/t1calls.txt"
  : >"$tmp/t1want.txt"
  : >"$tmp/t1bad.txt"
  : >"$tmp/t1acalls.txt"
  : >"$tmp/t1awant.txt"
  : >"$tmp/t1eng.txt"
  : >"$tmp/t1aeng.txt"
  while IFS='|' read -r kind call want; do
    case "$kind" in
      D)
        t1d=$((t1d + 1))
        status=0
        args=$(echo "${call% out:*}" | awk '{ gsub(/at:[0-9]+:/, ""); gsub(/,/, " "); print }')
        want=$(build/langc --kit eval domain/t1.lang $args 2>/dev/null </dev/null) || status=$?
        [ "$status" -eq 0 ] || want="eval-exit-$status"
        t1en=${call%% *}
        t1ef=t1eng
        [ "$t1en" = admitT1 ] && t1ef=t1aeng
        case "$t1seen" in *" $t1en "*) ;; *) t1seen="$t1seen$t1en "; echo "$call|$want" >>"$tmp/$t1ef.txt" ;; esac
        case "$call" in
          "admitT1 "*) echo "$call" >>"$tmp/t1acalls.txt"; echo "$want" >>"$tmp/t1awant.txt" ;;
          *) echo "$call" >>"$tmp/t1calls.txt"; echo "$want" >>"$tmp/t1want.txt" ;;
        esac
        ;;
      G)
        t1g=$((t1g + 1))
        echo "$call" >>"$tmp/t1calls.txt"
        echo "$want" >>"$tmp/t1want.txt"
        case "$call" in "slashT1 "*) echo "$call|$want" >>"$tmp/t1eng.txt" ;; esac
        ;;
      E)
        t1e=$((t1e + 1))
        got=$(rg -c -x -F -- "$call" "$tmp/t1.abi" || echo 0)
        [ "$got" = "$want" ] || echo "E|$call|want $want got $got" >>"$tmp/t1bad.txt"
        ;;
      I)
        t1i=$((t1i + 1))
        awk -v e="$call" '$1 == "func" { on = ($2 == e) } on' "$tmp/t1.ir" | rg -q -- "$want" || echo "I|$call|no line matches $want" >>"$tmp/t1bad.txt"
        ;;
      *) echo "bad kind $kind" >>"$tmp/t1bad.txt" ;;
    esac
  done <test/ir/t1-rows.txt
  if ! node --no-liftoff test/run-wasm.mjs "$tmp/t1r.wasm" - <"$tmp/t1calls.txt" >"$tmp/t1got.txt" 2>"$tmp/w.err"; then
    echo "FAIL t1 node: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
  else
    paste -d '|' "$tmp/t1calls.txt" "$tmp/t1want.txt" "$tmp/t1got.txt" | awk -F '|' '$2 != $3' >>"$tmp/t1bad.txt"
    traps=$(cat "$tmp/t1want.txt" "$tmp/t1got.txt" | rg -c -x -F trap || echo 0)
    [ "$traps" -eq 0 ] || { echo "FAIL t1 trap: $traps trap lines (R0)"; fail=$((fail + 1)); }
  fi
  if [ -s "$tmp/t1acalls.txt" ]; then
    : >"$tmp/w.err"
    rg '^def admitT1 ' domain/t1.lang >"$tmp/t1a.lang" 2>"$tmp/w.err" || echo "no admitT1 def in domain/t1.lang" >"$tmp/w.err"
    if [ -s "$tmp/w.err" ] || ! build/langc --kit build "$tmp/t1a.lang" -o "$tmp/t1a.wasm" 2>"$tmp/w.err"; then
      echo "FAIL t1 admitT1 build: $(head -n 1 "$tmp/w.err")"
      fail=$((fail + 1))
    elif ! node --no-liftoff test/run-wasm.mjs "$tmp/t1a.wasm" - <"$tmp/t1acalls.txt" >"$tmp/t1agot.txt" 2>"$tmp/w.err"; then
      echo "FAIL t1 admitT1 node: $(head -n 1 "$tmp/w.err")"
      fail=$((fail + 1))
    else
      paste -d '|' "$tmp/t1acalls.txt" "$tmp/t1awant.txt" "$tmp/t1agot.txt" | awk -F '|' '$2 != $3' >>"$tmp/t1bad.txt"
      traps=$(cat "$tmp/t1awant.txt" "$tmp/t1agot.txt" | rg -c -x -F trap || echo 0)
      [ "$traps" -eq 0 ] || { echo "FAIL t1 admitT1 trap: $traps trap lines (R0)"; fail=$((fail + 1)); }
    fi
  fi
  # The engine rows (S10 U1, Q-S10-5 (a)): build/enginetool runs the first
  # D row of each entry and the slashT1 G row on the module of node, and
  # must print the row want.
  cut -d '|' -f 1 "$tmp/t1eng.txt" | build/enginetool "$tmp/t1r.wasm" - >"$tmp/t1enggot.txt" 2>"$tmp/w.err" || echo "engine-exit" >>"$tmp/t1enggot.txt"
  cut -d '|' -f 1 "$tmp/t1aeng.txt" | build/enginetool "$tmp/t1a.wasm" - >>"$tmp/t1enggot.txt" 2>>"$tmp/w.err" || echo "engine-exit" >>"$tmp/t1enggot.txt"
  cat "$tmp/t1eng.txt" "$tmp/t1aeng.txt" | cut -d '|' -f 2 >"$tmp/t1engwant.txt"
  t1eng=$(rg -c '.' "$tmp/t1engwant.txt" || echo 0)
  t1engbad=$(paste -d '|' "$tmp/t1engwant.txt" "$tmp/t1enggot.txt" | awk -F '|' '$1 != $2' | rg -c '.' || echo 0)
  [ "$t1engbad" -eq 0 ] || { echo "FAIL engine rows: $t1engbad mismatches, first $(paste -d '|' "$tmp/t1engwant.txt" "$tmp/t1enggot.txt" | awk -F '|' '$1 != $2' | head -n 1 | cut -c 1-160)"; fail=$((fail + 1)); }
  [ "$t1eng" -eq 9 ] || { echo "FAIL engine rows: $t1eng rows, want 9"; fail=$((fail + 1)); }
  t1bad=$(rg -c '.' "$tmp/t1bad.txt" || echo 0)
  [ "$t1bad" -eq 0 ] || { echo "FAIL t1 rows: $t1bad mismatches, first $(head -n 1 "$tmp/t1bad.txt" | cut -c 1-160)"; fail=$((fail + 1)); }
fi
echo "t1 rows: $t1d diff, $t1g golden, $t1e abi, $t1i ir, $t1bad mismatches"
echo "engine rows: $t1eng checked, $t1engbad mismatches"
# The gaveld rows (S10 U2, Q-S10-8 (a)): each test/gaveld/NAME.txt is one
# case file; build/gaveld on the t1r module must exit 0 and print exactly
# test/gaveld/NAME.want.
gaveldrows=0
gaveldbad=0
for c in test/gaveld/*.txt; do
  name=${c##*/}
  name=${name%.txt}
  gaveldrows=$((gaveldrows + 1))
  status=0
  build/gaveld "$tmp/t1r.wasm" "$c" >"$tmp/gaveld.out" 2>"$tmp/gaveld.err" || status=$?
  [ "$status" -eq 0 ] && cmp -s "$tmp/gaveld.out" "test/gaveld/$name.want" ||
    { echo "FAIL gaveld $name: exit $status: $(cat "$tmp/gaveld.out" "$tmp/gaveld.err" | head -n 1 | cut -c 1-160)"; gaveldbad=$((gaveldbad + 1)); fail=$((fail + 1)); }
done
[ "$gaveldrows" -eq 16 ] || { echo "FAIL gaveld rows: $gaveldrows rows, want 16"; fail=$((fail + 1)); }
echo "gaveld rows: $gaveldrows checked, $gaveldbad mismatches"
# The demo rows (S10 U3, PLAN 8.5): each test/demo/DN.txt is one case
# file; build/gaveld on the t1r module must exit 0 and print exactly
# test/demo/DN.want.
demorows=0
demobad=0
for c in test/demo/D*.txt; do
  name=${c##*/}
  name=${name%.txt}
  demorows=$((demorows + 1))
  status=0
  build/gaveld "$tmp/t1r.wasm" "$c" >"$tmp/demo.out" 2>"$tmp/demo.err" || status=$?
  [ "$status" -eq 0 ] && cmp -s "$tmp/demo.out" "test/demo/$name.want" ||
    { echo "FAIL demo $name: exit $status: $(cat "$tmp/demo.out" "$tmp/demo.err" | head -n 1 | cut -c 1-160)"; demobad=$((demobad + 1)); fail=$((fail + 1)); }
done
[ "$demorows" -eq 8 ] || { echo "FAIL demo rows: $demorows rows, want 8"; fail=$((fail + 1)); }
echo "demo rows: $demorows checked, $demobad mismatches"
# The JSON report (S11 u3, Q-S11-2 (a)): test/report/NAME.json is the
# `langc report` text of test/report/NAME.lang (guest mode, no --kit). Each
# golden run exits 0 with no stderr, and the text equals NAME.json byte for
# byte. test/report/refused.lang exits 1 with 0 stdout bytes and
# REFUSE_CENSOR on stderr.
reports=0
for want in $(printf '%s\n' test/report/*.json | LC_ALL=C sort); do
  reports=$((reports + 1))
  name=$(basename "$want" .json)
  status=0
  build/langc report "test/report/$name.lang" >"$tmp/r.out" 2>"$tmp/r.err" || status=$?
  if [ "$status" -ne 0 ] || [ -s "$tmp/r.err" ]; then
    echo "FAIL report $name: exit $status $(head -n 1 "$tmp/r.err" | cut -c1-120)"
    fail=$((fail + 1))
  elif ! cmp -s "$want" "$tmp/r.out"; then
    echo "FAIL report $name: the text is not $want: $(cmp "$want" "$tmp/r.out" 2>&1 | cut -c1-120)"
    fail=$((fail + 1))
  fi
done
reports=$((reports + 1))
status=0
build/langc report test/report/refused.lang >"$tmp/r.out" 2>"$tmp/r.err" || status=$?
first=$(head -n 1 "$tmp/r.err")
case "$status:$(test -s "$tmp/r.out" && echo nonempty || echo empty):$first" in
  '1:empty:langc: REFUSE_CENSOR: '*) ;;
  *) echo "FAIL report refused: exit $status $(wc -c <"$tmp/r.out") bytes: $first"; fail=$((fail + 1)) ;;
esac
[ "$reports" -eq 5 ] || { echo "FAIL report rows: $reports rows, want 5"; fail=$((fail + 1)); }
echo "report rows: $reports checked"
# The write errors of langc report (S11 u3, a port of ratify-lang
# test/reporttool.c): build/reporttool runs report on test/report/params.lang
# with writable stdout, read-only stdout and a closed pipe, then writes its count line.
if ! build/reporttool build/langc test/report/params.lang; then
  fail=$((fail + 1))
fi
# The string escapes of src/jsonout.c (S11 u1, Q-S11-2 (a)): build/jsontool
# writes 5 strings through out_bytes and out_line, and compares each line
# with its RFC 8785 form. It writes the count line.
if ! build/jsontool; then
  fail=$((fail + 1))
fi
# The T2 Noir export (S12 u2, Q-S12-1..8 (a)): test/noir/NAME.nr is the
# `langc noir` text of test/noir/NAME.lang (guest mode), test/noir/refuse/*.lang
# exits 1 with 0 stdout bytes and REFUSE_NOIR, noir/gavel/src/lib.nr matches
# test/noir/auction.lang, closed stdout exits 1 with IO, and `cryptotool
# noirkat` reproduces the 6 KAT files under noir/{elig,outcome,share}.
nrows=0
for want in $(printf '%s\n' test/noir/*.nr | LC_ALL=C sort); do
  nrows=$((nrows + 1))
  name=$(basename "$want" .nr)
  status=0
  build/langc noir "test/noir/$name.lang" >"$tmp/nr.out" 2>"$tmp/nr.err" || status=$?
  if [ "$status" -ne 0 ] || [ -s "$tmp/nr.err" ]; then
    echo "FAIL noir row $name: exit $status $(head -n 1 "$tmp/nr.err" | cut -c1-120)"
    fail=$((fail + 1))
  elif ! cmp -s "$want" "$tmp/nr.out"; then
    echo "FAIL noir row $name: the text is not $want: $(cmp "$want" "$tmp/nr.out" 2>&1 | cut -c1-120)"
    fail=$((fail + 1))
  fi
done
[ "$nrows" -eq 2 ] || { echo "FAIL noir rows: $nrows rows, want 2"; fail=$((fail + 1)); }
echo "noir rows: $nrows checked"
nrefs=0
for src in $(printf '%s\n' test/noir/refuse/*.lang | LC_ALL=C sort); do
  nrefs=$((nrefs + 1))
  name=$(basename "$src" .lang)
  status=0
  build/langc noir "$src" >"$tmp/nrf.out" 2>"$tmp/nrf.err" || status=$?
  first=$(head -n 1 "$tmp/nrf.err")
  case "$status:$(test -s "$tmp/nrf.out" && echo nonempty || echo empty):$first" in
    '1:empty:langc: REFUSE_NOIR: '*) ;;
    *) echo "FAIL noir refusal $name: exit $status $(wc -c <"$tmp/nrf.out") bytes: $first"; fail=$((fail + 1)) ;;
  esac
done
[ "$nrefs" -eq 1 ] || { echo "FAIL noir refusals: $nrefs rows, want 1"; fail=$((fail + 1)); }
echo "noir refusals: $nrefs checked"
status=0
build/langc noir test/noir/auction.lang >"$tmp/np.out" 2>"$tmp/np.err" || status=$?
if [ "$status" -ne 0 ] || [ -s "$tmp/np.err" ]; then
  echo "FAIL noir package: exit $status $(head -n 1 "$tmp/np.err" | cut -c1-120)"
  fail=$((fail + 1))
elif ! cmp -s noir/gavel/src/lib.nr "$tmp/np.out"; then
  echo "FAIL noir package: noir/gavel/src/lib.nr differs: $(cmp noir/gavel/src/lib.nr "$tmp/np.out" 2>&1 | cut -c1-120)"
  fail=$((fail + 1))
fi
echo "noir package: 1 checked"
status=0
build/langc noir test/noir/auction.lang >&- 2>"$tmp/nio.err" || status=$?
first=$(head -n 1 "$tmp/nio.err")
case "$status:$first" in
  '1:langc: IO: '*) ;;
  *) echo "FAIL noir io: exit $status: $first"; fail=$((fail + 1)) ;;
esac
echo "noir io: 1 checked"
mkdir -p "$tmp/nk/elig/src" "$tmp/nk/outcome/src" "$tmp/nk/share/src"
status=0
build/cryptotool noirkat "$tmp/nk" >"$tmp/nk.out" 2>"$tmp/nk.err" || status=$?
if [ "$status" -ne 0 ] || [ -s "$tmp/nk.out" ] || [ -s "$tmp/nk.err" ]; then
  echo "FAIL noir kat: cryptotool exit $status $(head -n 1 "$tmp/nk.err" | cut -c1-120)"
  fail=$((fail + 1))
fi
nkats=0
for rel in elig/Prover.toml elig/src/kat.nr outcome/Prover.toml outcome/src/kat.nr share/Prover.toml share/src/kat.nr; do
  nkats=$((nkats + 1))
  if ! cmp -s "noir/$rel" "$tmp/nk/$rel"; then
    echo "FAIL noir kat $rel: $(cmp "noir/$rel" "$tmp/nk/$rel" 2>&1 | cut -c1-120)"
    fail=$((fail + 1))
  fi
done
[ "$nkats" -eq 6 ] || { echo "FAIL noir kat: $nkats files, want 6"; fail=$((fail + 1)); }
echo "noir kat: $nkats checked"
# The T3 TFHE compare circuit export, simulator and share checks (S13 u2,
# Q-S13-1..6 (a)): 5 JCS JSONL goldens, 2 REFUSE_DEPTH refusals, closed stdout
# IO, build/tfhetool clear Boolean simulator (exhaustive on small2/small3, edge
# + 512 random on auction/zero), and 5 checkShares guest evals.
trows=0
for spec in \
  "auction|test/tfhe/auction.lang|" \
  "zero|test/tfhe/zero.lang|" \
  "none|test/tfhe/none.lang|" \
  "small2|test/tfhe/small.lang|--bids 2 --bits 4" \
  "small3|test/tfhe/small.lang|--bids 3 --bits 3"; do
  trows=$((trows + 1))
  tname=${spec%%|*}
  trest=${spec#*|}
  tsrc=${trest%%|*}
  tflags=${trest#*|}
  status=0
  build/langc tfhe "$tsrc" $tflags >"$tmp/tfhe.out" 2>"$tmp/tfhe.err" || status=$?
  if [ "$status" -ne 0 ] || [ -s "$tmp/tfhe.err" ]; then
    echo "FAIL tfhe row $tname: exit $status $(head -n 1 "$tmp/tfhe.err" | cut -c1-120)"
    fail=$((fail + 1))
  elif ! cmp -s "test/tfhe/$tname.jsonl" "$tmp/tfhe.out"; then
    echo "FAIL tfhe row $tname: differs from test/tfhe/$tname.jsonl: $(cmp "test/tfhe/$tname.jsonl" "$tmp/tfhe.out" 2>&1 | cut -c1-120)"
    fail=$((fail + 1))
  fi
done
[ "$trows" -eq 5 ] || { echo "FAIL tfhe rows: $trows rows, want 5"; fail=$((fail + 1)); }
echo "tfhe rows: $trows checked"
trefs=0
for spec in \
  "resbig|test/tfhe/refuse/resbig.lang|--bits 2" \
  "gatecap|test/tfhe/auction.lang|--bids 1024 --bits 64"; do
  trefs=$((trefs + 1))
  tname=${spec%%|*}
  trest=${spec#*|}
  tsrc=${trest%%|*}
  tflags=${trest#*|}
  status=0
  build/langc tfhe "$tsrc" $tflags >"$tmp/tfref.out" 2>"$tmp/tfref.err" || status=$?
  first=$(head -n 1 "$tmp/tfref.err")
  case "$status:$(test -s "$tmp/tfref.out" && echo nonempty || echo empty):$first" in
    '1:empty:langc: REFUSE_DEPTH: '*) ;;
    *) echo "FAIL tfhe refusal $tname: exit $status $(wc -c <"$tmp/tfref.out") bytes: $first"; fail=$((fail + 1)) ;;
  esac
done
[ "$trefs" -eq 2 ] || { echo "FAIL tfhe refusals: $trefs rows, want 2"; fail=$((fail + 1)); }
echo "tfhe refusals: $trefs checked"
status=0
build/langc tfhe test/tfhe/auction.lang >&- 2>"$tmp/tfio.err" || status=$?
first=$(head -n 1 "$tmp/tfio.err")
case "$status:$first" in
  '1:langc: IO: '*) ;;
  *) echo "FAIL tfhe io: exit $status: $first"; fail=$((fail + 1)) ;;
esac
echo "tfhe io: 1 checked"
status=0
tsim=$(build/tfhetool test/tfhe/auction.jsonl test/tfhe/zero.jsonl test/tfhe/none.jsonl test/tfhe/small2.jsonl test/tfhe/small3.jsonl 2>"$tmp/tsim.err") || status=$?
case "$status:$(test -s "$tmp/tsim.err" && echo nonempty || echo empty):$tsim" in
  '0:empty:tfhe sim: '*,*' 0 mismatches') echo "$tsim" ;;
  *) echo "FAIL tfhe sim: exit $status: $tsim $(head -n 1 "$tmp/tsim.err" | cut -c1-120)"; fail=$((fail + 1)) ;;
esac
shrows=0
shbad=0
for spec in \
  "shOk|valid" \
  "shBadIdx|invalid badProof" \
  "shOutRange|invalid badProof" \
  "shEmpty|invalid badProof" \
  "shDup|invalid badProof"; do
  shrows=$((shrows + 1))
  shname=${spec%%|*}
  shwant=${spec#*|}
  status=0
  shgot=$(build/langc --kit eval test/crypto/share-check.lang "$shname" 2>"$tmp/sh.err") || status=$?
  first=$(head -n 1 "$tmp/sh.err")
  case "$status|$shgot|$first" in
    "0|$shwant|"*) ;;
    *) echo "FAIL share check $shname: want $shwant, got exit $status: $shgot $first"; shbad=$((shbad + 1)); fail=$((fail + 1)) ;;
  esac
done
[ "$shrows" -eq 5 ] || { echo "FAIL share checks: $shrows rows, want 5"; fail=$((fail + 1)); }
echo "share checks: $shrows checked, $shbad mismatches"
# The T4 Bristol Fashion export and clear Boolean simulator (S14 u2,
# Q-S14-1..4): 16 text goldens, 5 REFUSE_BRISTOL refusals, closed stdout IO,
# and build/bristoltool strict parse + exhaustive simulation (inputs <= 12).
brows=0
for spec in \
  "auction-fp|test/bristol/auction.lang|--params fp" \
  "auction-sp|test/bristol/auction.lang|--params sp" \
  "zero-fp|test/bristol/zero.lang|--params fp" \
  "zero-sp|test/bristol/zero.lang|--params sp" \
  "small2-fp|test/bristol/small.lang|--params fp --bids 2 --bits 4" \
  "small2-sp|test/bristol/small.lang|--params sp --bids 2 --bits 4" \
  "small3-fp|test/bristol/small.lang|--params fp --bids 3 --bits 3" \
  "small3-sp|test/bristol/small.lang|--params sp --bids 3 --bits 3" \
  "small2z-fp|test/bristol/zero.lang|--params fp --bids 2 --bits 3" \
  "small2z-sp|test/bristol/zero.lang|--params sp --bids 2 --bits 3" \
  "resmax-sp|test/bristol/small.lang|--params sp --bids 2 --bits 2" \
  "single-fp|test/bristol/single.lang|--bids 2 --bits 2" \
  "tally4|test/bristol/auction.lang|--kind tally --params fp" \
  "tally7|test/bristol/small.lang|--kind tally --params fp" \
  "tally1|test/bristol/single.lang|--kind tally" \
  "tally-frozen|test/bristol/frozen.lang|--kind tally"; do
  brows=$((brows + 1))
  bname=${spec%%|*}
  brest=${spec#*|}
  bsrc=${brest%%|*}
  bflags=${brest#*|}
  status=0
  build/langc bristol "$bsrc" $bflags >"$tmp/bristol.out" 2>"$tmp/bristol.err" || status=$?
  if [ "$status" -ne 0 ] || [ -s "$tmp/bristol.err" ]; then
    echo "FAIL bristol row $bname: exit $status $(head -n 1 "$tmp/bristol.err" | cut -c1-120)"
    fail=$((fail + 1))
  elif ! cmp -s "test/bristol/$bname.txt" "$tmp/bristol.out"; then
    echo "FAIL bristol row $bname: differs from test/bristol/$bname.txt: $(cmp "test/bristol/$bname.txt" "$tmp/bristol.out" 2>&1 | cut -c1-120)"
    fail=$((fail + 1))
  fi
done
[ "$brows" -eq 16 ] || { echo "FAIL bristol rows: $brows rows, want 16"; fail=$((fail + 1)); }
echo "bristol rows: $brows checked"
brefs=0
for spec in \
  "none|test/bristol/none.lang|" \
  "ambig|test/bristol/auction.lang|" \
  "missing|test/bristol/auction.lang|--params nope" \
  "resbig|test/bristol/refuse/resbig.lang|--bits 2" \
  "gatecap|test/bristol/auction.lang|--params fp --bids 1024 --bits 64"; do
  brefs=$((brefs + 1))
  bname=${spec%%|*}
  brest=${spec#*|}
  bsrc=${brest%%|*}
  bflags=${brest#*|}
  status=0
  build/langc bristol "$bsrc" $bflags >"$tmp/bfref.out" 2>"$tmp/bfref.err" || status=$?
  first=$(head -n 1 "$tmp/bfref.err")
  case "$status:$(test -s "$tmp/bfref.out" && echo nonempty || echo empty):$first" in
    '1:empty:langc: REFUSE_BRISTOL: '*) ;;
    *) echo "FAIL bristol refusal $bname: exit $status $(wc -c <"$tmp/bfref.out") bytes: $first"; fail=$((fail + 1)) ;;
  esac
done
[ "$brefs" -eq 5 ] || { echo "FAIL bristol refusals: $brefs rows, want 5"; fail=$((fail + 1)); }
echo "bristol refusals: $brefs checked"
status=0
build/langc bristol test/bristol/single.lang >&- 2>"$tmp/bfio.err" || status=$?
first=$(head -n 1 "$tmp/bfio.err")
case "$status:$first" in
  '1:langc: IO: '*) ;;
  *) echo "FAIL bristol io: exit $status: $first"; fail=$((fail + 1)) ;;
esac
echo "bristol io: 1 checked"
bsims=0
bvecs=0
bbad=0
for spec in \
  "auction-fp|auction firstPrice 3 8 16" \
  "auction-sp|auction secondPrice 3 8 16" \
  "zero-fp|auction firstPrice 0 8 16" \
  "zero-sp|auction secondPrice 0 8 16" \
  "small2-fp|auction firstPrice 3 2 4" \
  "small2-sp|auction secondPrice 3 2 4" \
  "small3-fp|auction firstPrice 3 3 3" \
  "small3-sp|auction secondPrice 3 3 3" \
  "small2z-fp|auction firstPrice 0 2 3" \
  "small2z-sp|auction secondPrice 0 2 3" \
  "resmax-sp|auction secondPrice 3 2 2" \
  "single-fp|auction firstPrice 1 2 2" \
  "tally4|tally 4 3" \
  "tally7|tally 7 5" \
  "tally1|tally 1 1" \
  "tally-frozen|tally 4 5"; do
  bsims=$((bsims + 1))
  bname=${spec%%|*}
  bargs=${spec#*|}
  status=0
  bsim=$(build/bristoltool $bargs "test/bristol/$bname.txt" 2>"$tmp/bsim.err") || status=$?
  case "$status:$(test -s "$tmp/bsim.err" && echo nonempty || echo empty):$bsim" in
    '0:empty:bristol ok: '*' vectors='*' mismatches=0')
      bv=${bsim#* vectors=}
      bv=${bv%% *}
      bvecs=$((bvecs + bv))
      ;;
    *)
      echo "FAIL bristol sim $bname: exit $status: $bsim $(head -n 1 "$tmp/bsim.err" | cut -c1-120)"
      bbad=$((bbad + 1))
      fail=$((fail + 1))
      ;;
  esac
done
[ "$bsims" -eq 16 ] || { echo "FAIL bristol sim count: $bsims, want 16"; fail=$((fail + 1)); }
[ "$bvecs" -eq 11042 ] || { echo "FAIL bristol sim vectors: $bvecs, want 11042"; fail=$((fail + 1)); }
echo "bristol sim: $bsims circuits, $bvecs vectors, $bbad mismatches"
# S14b (Q-S14b-1..Q-S14b-8): WRK authenticated garbling party module.
# Builds domain/wrk.lang into a dedicated Wasm module (zero crypto imports),
# checks R0 no-trap via notraptool, verifies eval vs enginetool differential
# rows + KATs (gf128Mul, wrkTranspose32, sampled Chou-Orlandi Base OT + bad
# point refusals), and runs the honest + tamper multi-party WRK suite.
wtraps=0
wkat=0
wkat_mis=0
wsuite_line="wrk suite: 0 honest, 0 tamper, 1 mismatches"
if ! build/langc --kit build domain/wrk.lang -o "$tmp/wrk.wasm" 2>"$tmp/wrk.err"; then
  echo "FAIL wrk build: $(head -n 1 "$tmp/wrk.err")"
  fail=$((fail + 1))
else
  if ! build/notraptool "$tmp/wrk.wasm" 2>"$tmp/wrk-nt.err"; then
    echo "FAIL wrk notrap: $(head -n 1 "$tmp/wrk-nt.err")"
    wtraps=1
    fail=$((fail + 1))
  fi
  echo "wrk build: 1 module, $wtraps traps"
  status=0
  wkat_out=$(build/wrktool kat "$tmp/wrk.wasm" 2>"$tmp/wkat.err") || status=$?
  case "$status:$(test -s "$tmp/wkat.err" && echo nonempty || echo empty):$wkat_out" in
    '0:empty:wrk kat: 31 checked, 0 mismatches')
      wk=${wkat_out#wrk kat: }
      wkat=${wk%% *}
      ;;
    *)
      echo "FAIL wrk kat: exit $status: $wkat_out $(head -n 1 "$tmp/wkat.err" | cut -c1-120)"
      wkat_mis=$((wkat_mis + 1))
      fail=$((fail + 1))
      ;;
  esac
  for wrow in \
    "wrkGf128Mul 2 0 0 0 0 0 0 2147483648|wrkGf128Mul at:64:2,0,0,0,0,0,0,2147483648 out:5" \
    "wrkOpenVerify 3 0 1 2 3 4 10 20 30 40 1 11 22 29 44|wrkOpenVerify at:64:3,0,1,2,3,4,10,20,30,40,1,11,22,29,44 out:1" \
    "wrkOpenVerify 3 0 1 2 3 4 10 20 30 40 1 12 22 29 44|wrkOpenVerify at:64:3,0,1,2,3,4,10,20,30,40,1,12,22,29,44 out:1" \
    "wrkCommit 1 2 3 4 0 7 2 10 20 30 40|wrkCommit at:64:1,2,3,4,0,7,2,10,20,30,40 mem:152:9" \
    "wrkTranspose32 2 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0|wrkTranspose32 at:64:2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 mem:320:32"; do
    weval=${wrow%%|*}
    weng=${wrow#*|}
    wkat=$((wkat + 1))
    estatus=0
    ewant=$(build/langc --kit eval domain/wrk.lang $weval 2>/dev/null) || estatus=$?
    gstatus=0
    egot=$(printf '%s\n' "$weng" | build/enginetool "$tmp/wrk.wasm" - 2>/dev/null) || gstatus=$?
    # Pinned wrkOpenVerify results: MAC = K xor b*Delta verifies (0 0 = WRK_OK)
    # and a changed MAC word is refused (0 4 = WRK_BAD_MAC). Equality of the 2
    # engines alone cannot see a MAC check that both engines skip.
    wpin=$ewant
    case "$weval" in
      'wrkOpenVerify '*' 11 22 29 44') wpin='0 0' ;;
      'wrkOpenVerify '*' 12 22 29 44') wpin='0 4' ;;
    esac
    if [ "$estatus" -ne 0 ] || [ "$gstatus" -ne 0 ] || [ "$ewant" != "$egot" ] || [ "$ewant" != "$wpin" ]; then
      echo "FAIL wrk diff $weval: eval($estatus)=$ewant eng($gstatus)=$egot pin=$wpin"
      wkat_mis=$((wkat_mis + 1))
      fail=$((fail + 1))
    fi
  done
  echo "wrk kat: $wkat checked, $wkat_mis mismatches"
  status=0
  wsuite_out=$(build/wrktool suite "$tmp/wrk.wasm" 2>"$tmp/wsuite.err") || status=$?
  case "$status:$(test -s "$tmp/wsuite.err" && echo nonempty || echo empty):$wsuite_out" in
    '0:empty:wrk suite: '*' honest, '*' tamper, 0 mismatches')
      wsuite_line="$wsuite_out"
      ;;
    *)
      echo "FAIL wrk suite: exit $status: $wsuite_out $(head -n 1 "$tmp/wsuite.err" | cut -c1-120)"
      fail=$((fail + 1))
      ;;
  esac
  status=0
  build/wrktool run "$tmp/missing.wasm" test/bristol/single.lang --n 2 --in 00 >/dev/null 2>"$tmp/wbad.err" || status=$?
  if [ "$status" -ne 1 ] || ! rg -q 'malformed circuit' "$tmp/wbad.err"; then
    echo "FAIL wrk bad circuit: exit $status $(head -n 1 "$tmp/wbad.err")"
    fail=$((fail + 1))
  fi
  # A Bristol gate row that declares 2 outputs must be refused: the first gate
  # row of single-fp.txt with field 2 rewritten from 1 to 2, on a valid module.
  awk 'hit == 0 && NF >= 5 && ($NF == "AND" || $NF == "XOR" || $NF == "INV") { $2 = 2; hit = 1 } { print }' \
    test/bristol/single-fp.txt >"$tmp/wrk-nout2.txt"
  status=0
  build/wrktool run "$tmp/wrk.wasm" "$tmp/wrk-nout2.txt" --n 2 --in 00 >/dev/null 2>"$tmp/wbad2.err" || status=$?
  if [ "$status" -ne 1 ] || ! rg -q 'malformed circuit' "$tmp/wbad2.err"; then
    echo "FAIL wrk bad gate row: exit $status $(head -n 1 "$tmp/wbad2.err")"
    fail=$((fail + 1))
  fi
  echo "$wsuite_line"
fi
# S14c (Q-S14c-8): gaveld member mode on TCP loopback. build/membertool starts
# build/gaveld member processes on 127.0.0.1:0 with the Base OT fixtures of
# test/gaveld-member/ and the wrk.wasm of the S14b block. The counts are
# pinned (6 honest rows, 14 OI-18 relay fault rows, 3 CLI and fixture refusal
# rows): a removed row, a stderr line or a nonzero exit is a FAIL.
member_line="gaveld member: 0 honest, 0 fault, 1 mismatches"
status=0
build/membertool "$tmp/wrk.wasm" >"$tmp/member.out" 2>"$tmp/member.err" || status=$?
case "$status:$(test -s "$tmp/member.err" && echo nonempty || echo empty):$(cat "$tmp/member.out")" in
  '0:empty:gaveld member: 6 honest, 17 fault, 0 mismatches')
    member_line="gaveld member: 6 honest, 17 fault, 0 mismatches"
    ;;
  *)
    echo "FAIL gaveld member: exit $status: $(head -n 1 "$tmp/member.out" | cut -c1-120) $(head -n 1 "$tmp/member.err" | cut -c1-120)"
    fail=$((fail + 1))
    ;;
esac
echo "$member_line"
# S15 (A1, Q-S15-1..5 (a)): canonical forms and `langc fmt`. For each file F
# in domain, examples, examples/seed and test/crypto, fmt(F) is canonical:
# fmt(fmt(F)) equals fmt(F) and `fmt A --check` exits 0 with no output.
# S15 does not rewrite F. For each test/fmt/X.canon, fmt(X.lang) equals
# X.canon and `fmt --check X.canon` exits 0. `fmt --check test/fmt/check.lang`
# refuses line 3; bad usage exits 2 with USAGE; a deep grouped Pi whose
# canonical text exceeds PARSE_DEPTH exits 1 with empty stdout (Q-S15-6 (a1)).
# For the fixed 10-file non-empty IR set (Q-S15-5 (a)), `langc [kit] ir` of
# F and of fmt(F) are byte-equal.
fmt_rows=0
for f in domain/*.lang examples/*.lang examples/seed/*.lang test/crypto/*.lang; do
  status=0
  build/langc fmt "$f" >"$tmp/fmt-a.lang" 2>"$tmp/fmt.err" || status=$?
  build/langc fmt "$tmp/fmt-a.lang" >"$tmp/fmt-b.lang" 2>>"$tmp/fmt.err" || status=$((status + 10))
  build/langc fmt "$tmp/fmt-a.lang" --check >"$tmp/fmt.out" 2>>"$tmp/fmt.err" || status=$((status + 100))
  if [ "$status" -eq 0 ] && cmp -s "$tmp/fmt-a.lang" "$tmp/fmt-b.lang" && [ ! -s "$tmp/fmt.out" ] && [ ! -s "$tmp/fmt.err" ]; then
    fmt_rows=$((fmt_rows + 1))
  else
    echo "FAIL fmt $f: exit $status: $(head -n 1 "$tmp/fmt.err")"
    fail=$((fail + 1))
  fi
done
echo "fmt idempotent: $fmt_rows checked"
fmt_texts=0
for c in test/fmt/*.canon; do
  f=${c%.canon}.lang
  status=0
  build/langc fmt "$f" >"$tmp/fmt-a.lang" 2>"$tmp/fmt.err" || status=$?
  build/langc fmt --check "$c" >"$tmp/fmt.out" 2>>"$tmp/fmt.err" || status=$((status + 10))
  if [ "$status" -eq 0 ] && cmp -s "$tmp/fmt-a.lang" "$c" && [ ! -s "$tmp/fmt.out" ] && [ ! -s "$tmp/fmt.err" ]; then
    fmt_texts=$((fmt_texts + 1))
  else
    echo "FAIL fmt $f: exit $status, want the text of $c: $(head -n 1 "$tmp/fmt.err")"
    fail=$((fail + 1))
  fi
done
echo "fmt texts: $fmt_texts checked"
status=0
build/langc fmt --check test/fmt/check.lang >"$tmp/fmt.out" 2>"$tmp/fmt.err" || status=$?
if [ "$status" -eq 1 ] && [ ! -s "$tmp/fmt.out" ] && [ "$(cat "$tmp/fmt.err")" = "test/fmt/check.lang:3: not canonical" ]; then
  echo "fmt not canonical: 1 checked"
else
  echo "FAIL fmt --check test/fmt/check.lang: exit $status: $(head -n 1 "$tmp/fmt.err")"
  fail=$((fail + 1))
fi
status=0
build/langc fmt test/fmt/check.lang --bad >"$tmp/fmt.out" 2>"$tmp/fmt.err" || status=$?
status2=0
build/langc fmt --check >"$tmp/fmt2.out" 2>"$tmp/fmt2.err" || status2=$?
if [ "$status" -eq 2 ] && [ ! -s "$tmp/fmt.out" ] && rg -q '^langc: USAGE:' "$tmp/fmt.err" \
  && [ "$status2" -eq 2 ] && [ ! -s "$tmp/fmt2.out" ] && rg -q '^langc: USAGE:' "$tmp/fmt2.err"; then
  echo "fmt usage: 1 checked"
else
  echo "FAIL fmt usage: exit $status/$status2: $(head -n 1 "$tmp/fmt.err") $(head -n 1 "$tmp/fmt2.err")"
  fail=$((fail + 1))
fi
awk 'BEGIN { printf "def deep : Type 0 := ("; for (i = 0; i < 1001; i++) printf "x%d ", i; printf ": Nat) -> Nat\n" }' >"$tmp/fmt-deep.lang"
status=0
build/langc fmt "$tmp/fmt-deep.lang" >"$tmp/fmt.out" 2>"$tmp/fmt.err" || status=$?
if [ "$status" -ne 1 ] || [ -s "$tmp/fmt.out" ] || ! rg -q '^langc: PARSE_DEPTH:' "$tmp/fmt.err"; then
  echo "FAIL fmt validate refuse: exit $status: $(head -n 1 "$tmp/fmt.err")"
  fail=$((fail + 1))
fi
fmt_ir=0
for f in \
  domain/wrk.lang \
  examples/committee-bound-edge.lang \
  examples/crypto.lang \
  examples/entries.lang \
  examples/functions.lang \
  examples/oppos.lang \
  examples/sealed-bound-edge.lang \
  examples/sigma.lang \
  examples/state-no-history.lang \
  test/crypto/chacha.lang; do
  case "$f" in
    domain/* | test/crypto/*) fkit="--kit" ;;
    examples/*) fkit=$(kit examples/kit.txt "${f#examples/}") ;;
    *) fkit="" ;;
  esac
  status=0
  build/langc fmt "$f" >"$tmp/fmt-a.lang" 2>"$tmp/fmt.err" || status=$?
  build/langc $fkit ir "$f" >"$tmp/fmt-ir1.txt" 2>>"$tmp/fmt.err" || status=$((status + 10))
  build/langc $fkit ir "$tmp/fmt-a.lang" >"$tmp/fmt-ir2.txt" 2>>"$tmp/fmt.err" || status=$((status + 100))
  if [ "$status" -eq 0 ] && [ -s "$tmp/fmt-ir1.txt" ] && cmp -s "$tmp/fmt-ir1.txt" "$tmp/fmt-ir2.txt" && [ ! -s "$tmp/fmt.err" ]; then
    fmt_ir=$((fmt_ir + 1))
  else
    echo "FAIL fmt same ir $f: exit $status: $(head -n 1 "$tmp/fmt.err")"
    fail=$((fail + 1))
  fi
done
if [ "$fmt_ir" -eq 0 ]; then
  echo "FAIL fmt same ir: 0 checked"
  fail=$((fail + 1))
fi
echo "fmt same ir: $fmt_ir checked"
# S16 A2: `langc [--kit] check --json PROG` (Q-S16-1..5 (a)).
json_rows=0
while read -r jmode jpath jwant jgolden jcode; do
  jkit=""
  [ "$jmode" = "kit" ] && jkit="--kit"
  status=0
  build/langc $jkit check --json "$jpath" >"$tmp/json.out" 2>"$tmp/json.err" || status=$?
  if [ "$status" -eq "$jwant" ] && [ ! -s "$tmp/json.err" ] && cmp -s "$tmp/json.out" "test/json/$jgolden"; then
    json_rows=$((json_rows + 1))
  else
    echo "FAIL json row $jgolden: exit $status (want $jwant): $(head -n 1 "$tmp/json.err")"
    fail=$((fail + 1))
  fi
done <test/json/expect.txt
for jpair in "guest:test/report/params.lang:0:ok.json" "guest:test/check/safety-tf.lang:1:refuse-safety.json"; do
  jmode=${jpair%%:*}
  jrest=${jpair#*:}
  jpath=${jrest%%:*}
  jrest=${jrest#*:}
  jwant=${jrest%%:*}
  jgolden=${jrest#*:}
  jkit=""
  [ "$jmode" = "kit" ] && jkit="--kit"
  status=0
  build/langc $jkit check "$jpath" --json >"$tmp/json.out" 2>"$tmp/json.err" || status=$?
  if [ "$status" -ne "$jwant" ] || [ -s "$tmp/json.err" ] || ! cmp -s "$tmp/json.out" "test/json/$jgolden"; then
    echo "FAIL json flag parity $jpath: exit $status (want $jwant)"
    fail=$((fail + 1))
  fi
done
[ "$json_rows" -eq 18 ] || fail=$((fail + 1))
echo "json rows: $json_rows checked"
json_codes=0
for jcode in \
  REFUSE_PARTIAL REFUSE_BOUND REFUSE_AMOUNT REFUSE_CELL REFUSE_FIXPOINT \
  REFUSE_CLOCK REFUSE_PEEK REFUSE_SAFETY REFUSE_CENSOR REFUSE_FORK \
  REFUSE_DEADLINE REFUSE_APPROX REFUSE_WORD; do
  jgolden=$(awk -v c="$jcode" '$5 == c { print $4; exit }' test/json/expect.txt)
  if [ -n "$jgolden" ] && [ -f "test/json/$jgolden" ] && rg -q -F "\"code\":\"$jcode\"" "test/json/$jgolden" && rg -q '"fix":"[^"]+"' "test/json/$jgolden"; then
    json_codes=$((json_codes + 1))
  else
    echo "FAIL json code coverage: $jcode"
    fail=$((fail + 1))
  fi
done
echo "json codes: $json_codes of 13"
json_usage=0
for jcase in \
  "USAGE:check --json" \
  "USAGE:check --json --bad" \
  "USAGE:check --bad --json" \
  "USAGE:check --json test/report/params.lang extra" \
  "IO:check --json $tmp/missing.lang"; do
  jcode=${jcase%%:*}
  jargs=${jcase#*:}
  status=0
  build/langc $jargs >"$tmp/json.out" 2>"$tmp/json.err" || status=$?
  if [ "$status" -eq 2 ] && [ ! -s "$tmp/json.out" ] && rg -q "^langc: $jcode: " "$tmp/json.err"; then
    json_usage=$((json_usage + 1))
  else
    echo "FAIL json usage ($jargs): exit $status: $(head -n 1 "$tmp/json.err")"
    fail=$((fail + 1))
  fi
done
echo "json usage: $json_usage checked"
if ! build/reporttool --check-json build/langc test/report/params.lang; then
  fail=$((fail + 1))
fi
# S17 A4: `langc [--kit] mcp`, `explain`, `list-base`, `show-law` (Q-S17-1..4 (a)).
if ! build/mcptool test/mcp/*.in; then
  fail=$((fail + 1))
fi

mcp_root=$(pwd)
mkdir -p "$tmp/mcp-neg/build"
cp test/mcp/explain.in "$tmp/mcp-neg/bad.in"
printf 'wrong\n' >"$tmp/mcp-neg/bad.out"
cp test/mcp/explain.in "$tmp/mcp-neg/miss.in"
rm -f "$tmp/mcp-neg/miss.out"
cp test/mcp/explain.in "$tmp/mcp-neg/err.in"
cp test/mcp/explain.out "$tmp/mcp-neg/err.out"
printf '#!/bin/sh\necho "noise" >&2\nexec "%s/build/langc" "$@"\n' "$mcp_root" >"$tmp/mcp-neg/build/langc"
chmod +x "$tmp/mcp-neg/build/langc"
mcp_neg=0
status=0
build/mcptool "$tmp/mcp-neg/bad.in" >"$tmp/mcp-neg.out" 2>"$tmp/mcp-neg.err" || status=$?
if [ "$status" -eq 1 ] && [ ! -s "$tmp/mcp-neg.out" ] && rg -q -F "stdout is not equal to the .out file" "$tmp/mcp-neg.err"; then
  mcp_neg=$((mcp_neg + 1))
else
  echo "FAIL mcp negative bad-out: exit $status: $(head -n 1 "$tmp/mcp-neg.err")"
  fail=$((fail + 1))
fi
status=0
build/mcptool "$tmp/mcp-neg/miss.in" >"$tmp/mcp-neg.out" 2>"$tmp/mcp-neg.err" || status=$?
if [ "$status" -eq 1 ] && [ ! -s "$tmp/mcp-neg.out" ] && rg -q -F "no .out file" "$tmp/mcp-neg.err"; then
  mcp_neg=$((mcp_neg + 1))
else
  echo "FAIL mcp negative missing-out: exit $status: $(head -n 1 "$tmp/mcp-neg.err")"
  fail=$((fail + 1))
fi
status=0
build/mcptool >"$tmp/mcp-neg.out" 2>"$tmp/mcp-neg.err" || status=$?
if [ "$status" -eq 2 ] && [ ! -s "$tmp/mcp-neg.out" ] && rg -q -F "FAIL mcp rows: no rows" "$tmp/mcp-neg.err"; then
  mcp_neg=$((mcp_neg + 1))
else
  echo "FAIL mcp negative no-rows: exit $status: $(head -n 1 "$tmp/mcp-neg.err")"
  fail=$((fail + 1))
fi
status=0
(
  cd "$tmp/mcp-neg"
  "$mcp_root/build/mcptool" err.in
) >"$tmp/mcp-neg.out" 2>"$tmp/mcp-neg.err" || status=$?
if [ "$status" -eq 1 ] && [ ! -s "$tmp/mcp-neg.out" ] && rg -q -F "stderr is not empty" "$tmp/mcp-neg.err"; then
  mcp_neg=$((mcp_neg + 1))
else
  echo "FAIL mcp negative stderr: exit $status: $(head -n 1 "$tmp/mcp-neg.err")"
  fail=$((fail + 1))
fi
echo "mcp negatives: $mcp_neg checked"

status=0
printf '{"jsonrpc":"2.0","id":1,"method":"tools/list"}\n' | build/langc mcp >"$tmp/mcp-tools.out" 2>"$tmp/mcp-tools.err" || status=$?
rg -o '"name":[^,}]+' "$tmp/mcp-tools.out" >"$tmp/mcp-tools.names" || true
mcp_tools_got=$(tr '\n' ' ' <"$tmp/mcp-tools.names")
mcp_tools_want='"name":"check" "name":"fmt" "name":"explain" "name":"list-base" "name":"show-law" '
mcp_tools_lines=$(wc -l <"$tmp/mcp-tools.out")
if [ "$status" -eq 0 ] && [ ! -s "$tmp/mcp-tools.err" ] && [ "$mcp_tools_lines" -eq 1 ] && rg -q -F '"tools":[' "$tmp/mcp-tools.out" && [ "$mcp_tools_got" = "$mcp_tools_want" ]; then
  mcp_tools=5
else
  mcp_tools=0
  echo "FAIL mcp tools: exit $status got [$mcp_tools_got]"
  fail=$((fail + 1))
fi
echo "mcp tools: $mcp_tools checked"

mcp_long=0
awk 'BEGIN {
  p = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}"
  pad = 1048576 - length(p)
  s = ""
  for (i = 0; i < 1024; i++) s = s " "
  printf "%s", p
  while (pad >= 1024) { printf "%s", s; pad -= 1024 }
  while (pad > 0) { printf " "; pad-- }
  printf "\n"
}' </dev/null >"$tmp/mcp-long-ok.in"
printf '{"id":1,"jsonrpc":"2.0","result":{}}\n' >"$tmp/mcp-long-ok.want"
status=0
build/langc mcp <"$tmp/mcp-long-ok.in" >"$tmp/mcp-long.out" 2>"$tmp/mcp-long.err" || status=$?
if [ "$status" -eq 0 ] && [ ! -s "$tmp/mcp-long.err" ] && cmp -s "$tmp/mcp-long.out" "$tmp/mcp-long-ok.want"; then
  mcp_long=$((mcp_long + 1))
else
  echo "FAIL mcp long line 1048576: exit $status"
  fail=$((fail + 1))
fi
awk 'BEGIN {
  p = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}"
  pad = 1048577 - length(p)
  s = ""
  for (i = 0; i < 1024; i++) s = s " "
  printf "%s", p
  while (pad >= 1024) { printf "%s", s; pad -= 1024 }
  while (pad > 0) { printf " "; pad-- }
  printf "\n{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n"
}' </dev/null >"$tmp/mcp-long-over.in"
printf '{"error":{"code":-32700,"message":"Parse error"},"id":null,"jsonrpc":"2.0"}\n{"id":2,"jsonrpc":"2.0","result":{}}\n' >"$tmp/mcp-long-over.want"
status=0
build/langc mcp <"$tmp/mcp-long-over.in" >"$tmp/mcp-long.out" 2>"$tmp/mcp-long.err" || status=$?
if [ "$status" -eq 0 ] && [ ! -s "$tmp/mcp-long.err" ] && cmp -s "$tmp/mcp-long.out" "$tmp/mcp-long-over.want"; then
  mcp_long=$((mcp_long + 1))
else
  echo "FAIL mcp long line 1048577: exit $status"
  fail=$((fail + 1))
fi
echo "mcp long line: $mcp_long checked"

mcp_arena=0
awk 'BEGIN {
  c = ""
  for (i = 0; i < 100; i++) c = c ",[]"
  printf "[[]"
  for (i = 0; i < 2999; i++) printf "%s", c
  for (i = 0; i < 99; i++) printf ",[]"
  printf "]\n{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n"
}' </dev/null >"$tmp/mcp-arena.in"
printf '{"error":{"code":-32603,"message":"Internal error"},"id":null,"jsonrpc":"2.0"}\n{"id":2,"jsonrpc":"2.0","result":{}}\n' >"$tmp/mcp-arena.want"
status=0
build/langc mcp <"$tmp/mcp-arena.in" >"$tmp/mcp-arena.out" 2>"$tmp/mcp-arena.err" || status=$?
if [ "$status" -eq 0 ] && [ ! -s "$tmp/mcp-arena.err" ] && cmp -s "$tmp/mcp-arena.out" "$tmp/mcp-arena.want"; then
  mcp_arena=1
else
  echo "FAIL mcp arena line: exit $status"
  fail=$((fail + 1))
fi
echo "mcp arena line: $mcp_arena checked"

if ! build/mcptool --write-errors build/langc; then
  fail=$((fail + 1))
fi

awk -F'"' '/^  \{"[A-Z0-9_]+",/ { print $2 }' src/front/codes.c >"$tmp/mcp-codes.txt"
mcp_exp=0
while IFS= read -r ecode; do
  status=0
  build/langc explain "$ecode" >"$tmp/mcp-exp.out" 2>"$tmp/mcp-exp.err" || status=$?
  mcp_exp_lines=$(wc -l <"$tmp/mcp-exp.out")
  if [ "$status" -eq 0 ] && [ ! -s "$tmp/mcp-exp.err" ] && [ "$mcp_exp_lines" -eq 1 ] && rg -q "^${ecode}: .+" "$tmp/mcp-exp.out"; then
    mcp_exp=$((mcp_exp + 1))
  else
    echo "FAIL explain code $ecode: exit $status"
    fail=$((fail + 1))
  fi
done <"$tmp/mcp-codes.txt"
status=0
build/langc explain NO_SUCH_CODE >"$tmp/mcp-exp.out" 2>"$tmp/mcp-exp.err" || status=$?
if [ "$status" -ne 2 ] || [ -s "$tmp/mcp-exp.out" ] || ! rg -q "^langc: USAGE: " "$tmp/mcp-exp.err"; then
  echo "FAIL explain unknown: exit $status"
  fail=$((fail + 1))
fi
if [ "$mcp_exp" -ne 71 ]; then
  echo "FAIL explain codes count: $mcp_exp (want 71)"
  fail=$((fail + 1))
fi
echo "explain codes: $mcp_exp checked"

awk '/^## 6\./ { in6 = 1; next } /^## / && in6 { in6 = 0 } in6 && /^\| [A-Z][0-9]+ \| / { print }' docs/PLAN.md >"$tmp/mcp-plan-laws.txt"
status=0
build/langc show-law >"$tmp/mcp-laws.out" 2>"$tmp/mcp-laws.err" || status=$?
mcp_laws=0
if [ "$status" -ne 0 ] || [ -s "$tmp/mcp-laws.err" ]; then
  echo "FAIL show-law: exit $status"
  fail=$((fail + 1))
else
  mcp_laws=$(awk '
    FNR == NR { plan[$0] = 1; nplan++; next }
    {
      wrapped = "| " $0 " |"
      if (!(wrapped in plan) || (wrapped in seen)) { bad++; next }
      seen[wrapped] = 1
      ok++
    }
    END {
      if (nplan != 31 || bad > 0 || ok != 31) print -1
      else print ok
    }
  ' "$tmp/mcp-plan-laws.txt" "$tmp/mcp-laws.out")
  if [ "$mcp_laws" -ne 31 ]; then
    echo "FAIL law rows: PLAN match failed ($mcp_laws)"
    fail=$((fail + 1))
    mcp_laws=0
  fi
fi
status=0
build/langc show-law ZZ >"$tmp/mcp-law1.out" 2>"$tmp/mcp-law1.err" || status=$?
if [ "$status" -ne 2 ] || [ -s "$tmp/mcp-law1.out" ] || ! rg -q "^langc: USAGE: " "$tmp/mcp-law1.err"; then
  echo "FAIL show-law unknown: exit $status"
  fail=$((fail + 1))
fi
mcp_dis=0
: >"$tmp/mcp-proofs.txt"
awk -F' \\| ' '$3 == "DISCHARGED" { print $1 }' "$tmp/mcp-laws.out" >"$tmp/mcp-dis.txt"
while IFS= read -r lid; do
  mcp_dis=$((mcp_dis + 1))
  status=0
  build/langc show-law "$lid" >"$tmp/mcp-law1.out" 2>"$tmp/mcp-law1.err" || status=$?
  if [ "$status" -ne 0 ] || [ -s "$tmp/mcp-law1.err" ]; then
    echo "FAIL show-law $lid: exit $status"
    fail=$((fail + 1))
    continue
  fi
  if ! rg -q -x -F "$(head -n 1 "$tmp/mcp-law1.out")" "$tmp/mcp-laws.out"; then
    echo "FAIL show-law $lid header mismatch"
    fail=$((fail + 1))
  fi
  mcp_pcount=$(awk -v lid="$lid" '
    /^-- / {
      if ($0 !~ /^-- [A-Za-z0-9_]+ \(domain\/domain\.lang:[0-9]+\)$/) { bad++; next }
      name = $2
      loc = $3
      sub(/^\(domain\/domain\.lang:/, "", loc)
      sub(/\)$/, "", loc)
      print lid " " name " " loc >> out
      n++
    }
    END { if (bad > 0 || n == 0) print -1; else print n }
  ' out="$tmp/mcp-proofs.txt" "$tmp/mcp-law1.out")
  if [ "$mcp_pcount" -lt 1 ]; then
    echo "FAIL show-law $lid proofs: bad or empty proof headers"
    fail=$((fail + 1))
  fi
done <"$tmp/mcp-dis.txt"
if [ "$mcp_dis" -ne 10 ]; then
  echo "FAIL show-law discharged count: $mcp_dis (want 10)"
  fail=$((fail + 1))
fi
if ! awk '
  FNR == NR { dline[FNR] = $0; next }
  {
    n++
    lid = $1; name = $2; ln = $3 + 0
    if (!(ln in dline) || (dline[ln] !~ "^(family|def) " name "([ :]|$)")) {
      print "FAIL show-law proof " lid " " name " line " ln
      bad++
    }
  }
  END { exit (bad > 0 || n == 0 ? 1 : 0) }
' domain/domain.lang "$tmp/mcp-proofs.txt"; then
  fail=$((fail + 1))
fi
echo "law rows: $mcp_laws checked"

awk '
  /^### 4\.1 Types/ { sec = 1; buf = ""; next }
  /^### 4\.2 Operations/ { sec = 2; buf = ""; next }
  /^### / || /^## / { sec = 0 }
  sec == 1 || sec == 2 {
    if ($0 == "" && buf != "") {
      p = index(buf, ". ")
      if (p > 0) buf = substr(buf, 1, p)
      while (match(buf, /`[A-Za-z0-9_]+`/)) {
        nm = substr(buf, RSTART + 1, RLENGTH - 2)
        if (sec == 2 && nm == "amend") nm = "amendCheck"
        print (sec == 1 ? "type" : "op") " " nm
        buf = substr(buf, RSTART + RLENGTH)
      }
      sec = 0
      next
    }
    buf = (buf == "" ? $0 : buf " " $0)
  }
' docs/PLAN.md >"$tmp/mcp-plan-base.txt"
status=0
build/langc list-base >"$tmp/mcp-base.out" 2>"$tmp/mcp-base.err" || status=$?
mcp_base=0
if [ "$status" -ne 0 ] || [ -s "$tmp/mcp-base.err" ]; then
  echo "FAIL list-base: exit $status"
  fail=$((fail + 1))
else
  mcp_base=$(awk '
    ARGIND_STAGE == 1 { dline[FNR] = $0; next }
    ARGIND_STAGE == 2 {
      plan[$1 " " $2] = 1
      if ($1 == "type") pt++
      if ($1 == "op") po++
      next
    }
    {
      if (NF != 4) { bad++; next }
      name = $1; role = $2; kind = $3; loc = $4
      if ((role == "type" && kind != "family") || (role == "op" && kind != "def") || (role != "type" && role != "op")) { bad++; next }
      if (!((role " " name) in plan) || (name in seen)) { bad++; next }
      if (loc !~ /^domain\/domain\.lang:[0-9]+$/) { bad++; next }
      ln = loc
      sub(/^domain\/domain\.lang:/, "", ln)
      ln = ln + 0
      if (!(ln in dline) || (dline[ln] !~ "^" kind " " name "([ :]|$)")) { bad++; next }
      seen[name] = 1
      if (role == "type") gt++
      if (role == "op") go++
      ok++
    }
    END {
      if (pt != 21 || po != 10 || gt != 21 || go != 10 || bad > 0 || ok != 31) print -1
      else print ok
    }
  ' ARGIND_STAGE=1 domain/domain.lang ARGIND_STAGE=2 "$tmp/mcp-plan-base.txt" ARGIND_STAGE=3 "$tmp/mcp-base.out")
  if [ "$mcp_base" -ne 31 ]; then
    echo "FAIL base names: PLAN or domain match failed ($mcp_base)"
    fail=$((fail + 1))
    mcp_base=0
  fi
fi
echo "base names: $mcp_base checked"

for margs in \
  "mcp extra" \
  "explain" \
  "explain A B" \
  "list-base X" \
  "show-law A B"; do
  status=0
  build/langc $margs >"$tmp/mcp-use.out" 2>"$tmp/mcp-use.err" || status=$?
  if [ "$status" -ne 2 ] || [ -s "$tmp/mcp-use.out" ] || ! rg -q "^langc: USAGE: " "$tmp/mcp-use.err"; then
    echo "FAIL mcp usage ($margs): exit $status: $(head -n 1 "$tmp/mcp-use.err")"
    fail=$((fail + 1))
  fi
done

# S18 u4: `langc serve` HTTP server, /mcp, x402 v2 and count log (Q-S18-1..8 (a)).
# build/servetool runs in-process unit checks, then live checks against
# build/langc serve and loopback build/x402stub on port 0 (K = 7 kept lines).
serve_run() {
  smode="$1"
  swant="$2"
  stag="$3"
  status=0
  build/servetool "$smode" >"$tmp/serve-$stag.out" 2>&1 || status=$?
  cat "$tmp/serve-$stag.out"
  if [ "$status" -ne 0 ] || ! rg -q -x -F -- "$swant" "$tmp/serve-$stag.out"; then
    echo "FAIL serve $stag: exit $status (want '$swant')"
    fail=$((fail + 1))
  fi
}
serve_run --unit "serve unit: 7 passed" unit
serve_run --startup "serve startup: 7 of 7" startup
serve_run --routes "serve routes: 11 of 11" routes
serve_run --http "serve http: 6 passed" http
serve_run --x402 "serve x402: 7 passed" x402
serve_run --count-log "serve count log: 1 of 1" count-log
serve_run --negatives "serve negatives: 8 of 8" negatives

# S18b u4: the public test-network row, offline only (Q-S18b-1..8 (a)).
# build/servetool --testnet-selftest runs the testnet checks with the loopback
# facilitator build/x402stub (6 kept lines). No output of this block may
# contain a raw 0x value. The project does no live run: with no input the
# live mode must give exit 1 and write no count log. Each of the 4 negative
# kinds must give exit 1 (K = 8 kept lines).
status=0
build/servetool --testnet-selftest --count-log "$tmp/testnet-count.tsv" >"$tmp/testnet-self.out" 2>&1 || status=$?
cat "$tmp/testnet-self.out"
[ "$status" -eq 0 ] || { echo "FAIL serve testnet selftest: exit $status"; fail=$((fail + 1)); }
for row in "serve testnet selftest: 4 of 4" "serve testnet stub stats: 1 of 1" "serve testnet count log: 1 of 1" \
  "serve testnet stop rule: 1 of 1" "serve testnet guards: 35 of 35" "serve testnet redaction: 1 of 1"; do
  rg -q -x -F -- "$row" "$tmp/testnet-self.out" || { echo "FAIL serve testnet row: no line '$row'"; fail=$((fail + 1)); }
done
if rg -q -F -- "0x" "$tmp/testnet-self.out"; then
  echo "FAIL serve testnet redaction: 0x in the output"
  fail=$((fail + 1))
fi
status=0
(unset GAVEL_PAY_TO GAVEL_FACILITATOR_URL GAVEL_X402_PAYMENT
  build/servetool --testnet --count-log "$tmp/testnet-live.tsv") >"$tmp/testnet-absent.out" 2>&1 || status=$?
if [ "$status" -eq 1 ] && rg -q -x -F -- "FAIL: serve testnet: GAVEL_PAY_TO is necessary" "$tmp/testnet-absent.out" \
  && rg -q -x -F -- "serve testnet: 0 of 4" "$tmp/testnet-absent.out" && [ ! -e "$tmp/testnet-live.tsv" ] \
  && ! rg -q -F -- "0x" "$tmp/testnet-absent.out"; then
  echo "serve testnet absent input: 1 of 1"
else
  echo "FAIL serve testnet absent input: exit $status"
  fail=$((fail + 1))
fi
testnet_neg=0
for kind in testnet-mainnet testnet-overcap testnet-replay testnet-leak; do
  status=0
  build/servetool --testnet-negative "$kind" >"$tmp/testnet-neg.out" 2>&1 || status=$?
  if [ "$status" -eq 1 ] && rg -q -F -- "FAIL: serve negative $kind: " "$tmp/testnet-neg.out" \
    && ! rg -q -F -- "0x" "$tmp/testnet-neg.out"; then
    testnet_neg=$((testnet_neg + 1))
  else
    echo "FAIL serve negative $kind: exit $status"
    fail=$((fail + 1))
  fi
done
echo "serve testnet negatives: $testnet_neg of 4"

# The metadata rows (S19 u4, Q-S19-1 to Q-S19-4 (a)): server.json,
# openapi.yaml, llms.txt, funding.json and .github/FUNDING.yml.
# build/metatool --unit runs its 6 unit checks. build/metatool --check
# verifies the 5 files and prints 4 result rows. Each of the 5 negative
# kinds must give exit 1, empty stdout and its FAIL line on stderr (K = 6
# kept lines).
status=0
build/metatool --unit >"$tmp/meta-unit.out" 2>"$tmp/meta-unit.err" || status=$?
cat "$tmp/meta-unit.out" "$tmp/meta-unit.err"
printf '%s\n' "meta unit: 6 passed" >"$tmp/meta-unit.want"
if [ "$status" -ne 0 ] || [ -s "$tmp/meta-unit.err" ] || ! cmp -s "$tmp/meta-unit.out" "$tmp/meta-unit.want"; then
  echo "FAIL meta unit: exit $status"
  fail=$((fail + 1))
fi
status=0
build/metatool --check >"$tmp/meta-check.out" 2>"$tmp/meta-check.err" || status=$?
cat "$tmp/meta-check.out" "$tmp/meta-check.err"
printf '%s\n' "meta server: 1 of 1" "meta openapi: 7 of 7" "meta llms: 1 of 1" \
  "meta funding: 1 of 1" >"$tmp/meta-check.want"
if [ "$status" -ne 0 ] || [ -s "$tmp/meta-check.err" ] || ! cmp -s "$tmp/meta-check.out" "$tmp/meta-check.want"; then
  echo "FAIL meta check: exit $status"
  fail=$((fail + 1))
fi
meta_neg=0
for kind in bad-server bad-openapi-price bad-llms-link bad-funding-channel bad-oi5-address; do
  status=0
  build/metatool --negative "$kind" >"$tmp/meta-neg.out" 2>"$tmp/meta-neg.err" || status=$?
  if [ "$status" -eq 1 ] && [ ! -s "$tmp/meta-neg.out" ] && rg -q -F -- "FAIL: meta negative $kind: " "$tmp/meta-neg.err"; then
    meta_neg=$((meta_neg + 1))
  else
    echo "FAIL meta negative $kind: exit $status"
    fail=$((fail + 1))
  fi
done
echo "meta negatives: $meta_neg of 5"

# The skill rows (S20 u4, Q-S20-1 (a)): skills/gavel-lang/SKILL.md quotes
# the 5 guest examples in examples/skill/. Each example must give `ok` under
# build/langc check and exit 0 with empty output under build/langc fmt
# --check. build/skilltool verifies the 5 quotes and the 24 output rows
# (R = 24, D-S20-s4-1). Each of the 3 negative fixtures in test/skill/
# (N = 1) must give exit 1, empty stderr and its one exact FAIL line (K = 4
# kept lines).
skill_ok=0
printf '%s\n' "ok" >"$tmp/skill-check.want"
for f in examples/skill/g1-second-price.lang examples/skill/g2-reserve-tie.lang \
  examples/skill/g3-slash.lang examples/skill/g4-amend.lang examples/skill/g5-demo.lang; do
  status=0
  build/langc check "$f" >"$tmp/skill-check.out" 2>"$tmp/skill-check.err" || status=$?
  build/langc fmt --check "$f" >"$tmp/skill-fmt.out" 2>&1 || status=$((status + 10))
  if [ "$status" -eq 0 ] && [ ! -s "$tmp/skill-check.err" ] && [ ! -s "$tmp/skill-fmt.out" ] && cmp -s "$tmp/skill-check.out" "$tmp/skill-check.want"; then
    skill_ok=$((skill_ok + 1))
  else
    echo "FAIL skill check $f: exit $status"
    fail=$((fail + 1))
  fi
done
echo "skill checks: $skill_ok of 5"
status=0
build/skilltool >"$tmp/skill.out" 2>"$tmp/skill.err" || status=$?
cat "$tmp/skill.out" "$tmp/skill.err"
printf '%s\n' "skill quotes: 5 of 5" "skill outputs: 24 of 24" >"$tmp/skill.want"
if [ "$status" -ne 0 ] || [ -s "$tmp/skill.err" ] || ! cmp -s "$tmp/skill.out" "$tmp/skill.want"; then
  echo "FAIL skill tool: exit $status"
  fail=$((fail + 1))
fi
skill_neg=0
for kind in changed-quote no-text bad-exit; do
  case "$kind" in
    changed-quote) want='FAIL: skill: G1: the program block is not examples/skill/g1-second-price.lang' ;;
    no-text) want='FAIL: skill: G1: the row at line 30 has no command, text block or exit sentence' ;;
    bad-exit) want="FAIL: skill: G1: \`build/langc check examples/skill/g1-second-price.lang\` exits 0, the sentence gives '1.'" ;;
  esac
  printf '%s\n' "$want" >"$tmp/skill-neg.want"
  status=0
  build/skilltool "test/skill/$kind.md" 1 >"$tmp/skill-neg.out" 2>"$tmp/skill-neg.err" || status=$?
  rg -N -e '^FAIL' -- "$tmp/skill-neg.out" >"$tmp/skill-neg.fail" || true
  if [ "$status" -eq 1 ] && [ ! -s "$tmp/skill-neg.err" ] && cmp -s "$tmp/skill-neg.fail" "$tmp/skill-neg.want"; then
    skill_neg=$((skill_neg + 1))
  else
    echo "FAIL skill negative $kind: exit $status"
    fail=$((fail + 1))
  fi
done
echo "skill negatives: $skill_neg of 3"

# The token rows (S21 u4, Q-S21-3 (a)): docs/TOKEN-BASELINE.md gives the
# SHA-256 of the 15 counted files and holds the estimate block between the
# tokcount begin and end markers. build/tokcount --check must match the 15
# hashes, and build/tokcount --estimate must give the estimate block byte for
# byte (K = 2 kept lines). The negative fixture test/token/bad-hash.md (N = 1)
# has 1 wrong hash: it must give exit 1, empty stderr, its one exact FAIL line
# and the tail line with 14 of 15 (no kept line).
status=0
build/tokcount --check docs/TOKEN-BASELINE.md >"$tmp/tokens-check.out" 2>"$tmp/tokens-check.err" || status=$?
cat "$tmp/tokens-check.out" "$tmp/tokens-check.err"
printf '%s\n' "token report hashes: 15 of 15" >"$tmp/tokens-check.want"
if [ "$status" -ne 0 ] || [ -s "$tmp/tokens-check.err" ] || ! cmp -s "$tmp/tokens-check.out" "$tmp/tokens-check.want"; then
  echo "FAIL token check: exit $status"
  fail=$((fail + 1))
fi
status=0
build/tokcount --estimate >"$tmp/tokens-estimate.md" 2>"$tmp/tokens-estimate.err" || status=$?
awk '/^<!-- tokcount end -->$/ { keep = 0 } keep { print } /^<!-- tokcount begin -->$/ { keep = 1 }' docs/TOKEN-BASELINE.md >"$tmp/tokens-estimate.want"
if [ "$status" -eq 0 ] && [ ! -s "$tmp/tokens-estimate.err" ] && cmp -s "$tmp/tokens-estimate.md" "$tmp/tokens-estimate.want"; then
  echo "token estimate: passed"
else
  echo "FAIL token estimate: exit $status"
  fail=$((fail + 1))
fi
status=0
build/tokcount --check test/token/bad-hash.md >"$tmp/tokens-neg.out" 2>"$tmp/tokens-neg.err" || status=$?
printf '%s\n' "FAIL: tokens: examples/skill/g1-second-price.lang: the hash in the report is not the SHA-256 of the file now" \
  "token report hashes: 14 of 15" >"$tmp/tokens-neg.want"
if [ "$status" -ne 1 ] || [ -s "$tmp/tokens-neg.err" ] || ! cmp -s "$tmp/tokens-neg.out" "$tmp/tokens-neg.want"; then
  echo "FAIL token negative bad-hash: exit $status"
  fail=$((fail + 1))
fi

# The slot rows (S9b u4a): test/ir/slot-rows.txt has lines KIND|CALL|WANT
# for the entries of test/ir/slot.lang (built with --kit). A D row (S9b
# u4b) compares node with `langc --kit eval`, as a t1 D row does: eval
# takes the dense slot words (CALL with each at:B: removed, the commas
# changed to spaces and out:N dropped), WANT is not used, and an eval fail
# gives eval-exit-N. A G row compares node with WANT, as a t1 G row does
# (the rows with a list of 1024 cells stay G rows). An E row: CALL
# is a line of `langc --kit abi --text`, WANT is the count of that line (1
# or 0). An I row: CALL is an entry, WANT is a regex that a line of the IR
# text of that entry (`langc --kit ir`) must match. An L row: CALL is an
# entry, WANT is the count of its declared Wasm locals (wasm-objdump -d). A
# build fail, a node fail, a mismatch or a trap line is a FAIL.
sdf=0
sg=0
se=0
si=0
sl=0
sbad=0
if ! build/langc --kit build test/ir/slot.lang -o "$tmp/slotr.wasm" 2>"$tmp/w.err"; then
  echo "FAIL slot build: $(head -n 1 "$tmp/w.err")"
  fail=$((fail + 1))
else
  build/langc --kit ir test/ir/slot.lang >"$tmp/slot.ir" 2>/dev/null || echo "ir-fail" >"$tmp/slot.ir"
  build/langc --kit abi test/ir/slot.lang --text >"$tmp/slot.abi" 2>/dev/null || echo "abi-fail" >"$tmp/slot.abi"
  wasm-objdump -d "$tmp/slotr.wasm" >"$tmp/slot.dis" 2>/dev/null || echo "objdump-fail" >"$tmp/slot.dis"
  : >"$tmp/slotcalls.txt"
  : >"$tmp/slotwant.txt"
  : >"$tmp/slotbad.txt"
  while IFS='|' read -r kind call want; do
    case "$kind" in
      D)
        sdf=$((sdf + 1))
        status=0
        args=$(echo "${call% out:*}" | awk '{ gsub(/at:[0-9]+:/, ""); gsub(/,/, " "); print }')
        want=$(build/langc --kit eval test/ir/slot.lang $args 2>/dev/null </dev/null) || status=$?
        [ "$status" -eq 0 ] || want="eval-exit-$status"
        echo "$call" >>"$tmp/slotcalls.txt"
        echo "$want" >>"$tmp/slotwant.txt"
        ;;
      G)
        sg=$((sg + 1))
        echo "$call" >>"$tmp/slotcalls.txt"
        echo "$want" >>"$tmp/slotwant.txt"
        ;;
      E)
        se=$((se + 1))
        got=$(rg -c -x -F -- "$call" "$tmp/slot.abi" || echo 0)
        [ "$got" = "$want" ] || echo "E|$call|want $want got $got" >>"$tmp/slotbad.txt"
        ;;
      I)
        si=$((si + 1))
        awk -v e="$call" '$1 == "func" { on = ($2 == e) } on' "$tmp/slot.ir" | rg -q -- "$want" || echo "I|$call|no line matches $want" >>"$tmp/slotbad.txt"
        ;;
      L)
        sl=$((sl + 1))
        got=$(awk -v e="$call" '$2 ~ /^func\[/ { on = ($3 == "<" e ">:") } on && match($0, /local\[[0-9]+(\.\.[0-9]+)?\]/) { s = substr($0, RSTART + 6, RLENGTH - 7); n = split(s, p, /\.\./); t += (n == 2 ? p[2] - p[1] + 1 : 1) } END { print t + 0 }' "$tmp/slot.dis")
        [ "$got" = "$want" ] || echo "L|$call|want $want got $got" >>"$tmp/slotbad.txt"
        ;;
      *) echo "bad kind $kind" >>"$tmp/slotbad.txt" ;;
    esac
  done <test/ir/slot-rows.txt
  if ! node test/run-wasm.mjs "$tmp/slotr.wasm" - <"$tmp/slotcalls.txt" >"$tmp/slotgot.txt" 2>"$tmp/w.err"; then
    echo "FAIL slot node: $(head -n 1 "$tmp/w.err")"
    fail=$((fail + 1))
  else
    paste -d '|' "$tmp/slotcalls.txt" "$tmp/slotwant.txt" "$tmp/slotgot.txt" | awk -F '|' '$2 != $3 { print "row|" substr($1, 1, 60) "|want " $2 " got " $3 }' >>"$tmp/slotbad.txt"
    traps=$(rg -c -x -F trap "$tmp/slotgot.txt" || echo 0)
    [ "$traps" -eq 0 ] || { echo "FAIL slot trap: $traps trap lines (R0)"; fail=$((fail + 1)); }
  fi
  sbad=$(rg -c '.' "$tmp/slotbad.txt" || echo 0)
  [ "$sbad" -eq 0 ] || { echo "FAIL slot rows: $sbad mismatches, first $(head -n 1 "$tmp/slotbad.txt" | cut -c 1-160)"; fail=$((fail + 1)); }
fi
echo "slot rows: $sdf diff, $sg golden, $se abi, $si ir, $sl locals, $sbad mismatches"
# A Flag argument larger than 1 (langc eval refuses it with EVAL_ARGS). R0
# (docs/PLAN.md section 2, OI-4): the entry sets a Flag argument of 2 or
# more to 1 (flag_norm in src/wasm.c), so the module gives 4 and does not
# trap.
got=$(node test/run-wasm.mjs "$tmp/entries.wasm" pick 2 4 9 2>&1) || true
[ "$got" = "4" ] || { echo "FAIL wasm pick 2 4 9: want 4, got $got"; fail=$((fail + 1)); }
# A Word argument of 2^32 or more (S8). The entry keeps the low 32 bits of a
# Word argument (flag_norm in src/wasm.c), so weq 4294967297 1 gives 1.
# Without the mask, the module compares 2^32 + 1 with 1 and gives 0.
build/langc $(kit examples/kit.txt crypto.lang) build examples/crypto.lang -o "$tmp/crypto.wasm" 2>/dev/null || true
got=$(node test/run-wasm.mjs "$tmp/crypto.wasm" weq 4294967297 1 2>&1) || true
[ "$got" = "1" ] || { echo "FAIL wasm weq 4294967297 1: want 1, got $got"; fail=$((fail + 1)); }

status=0
build/langc 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL usage: want exit 2, got $status"; fail=$((fail + 1)); }
status=0
build/langc --kit 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL usage --kit: want exit 2, got $status"; fail=$((fail + 1)); }
status=0
build/langc noir 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL usage noir: want exit 2, got $status"; fail=$((fail + 1)); }
for uargs in \
  "tfhe" \
  "tfhe test/tfhe/auction.lang --bids 1" \
  "tfhe test/tfhe/auction.lang --bids 1025" \
  "tfhe test/tfhe/auction.lang --bits 0" \
  "tfhe test/tfhe/auction.lang --bits 65" \
  "tfhe test/tfhe/auction.lang --unknown" \
  "bristol" \
  "bristol test/bristol/single.lang --kind bogus" \
  "bristol test/bristol/single.lang --kind tally --bids 4" \
  "bristol test/bristol/single.lang --kind tally --bits 8" \
  "bristol test/bristol/single.lang --bids 1" \
  "bristol test/bristol/single.lang --bids 1025" \
  "bristol test/bristol/single.lang --bits 0" \
  "bristol test/bristol/single.lang --bits 65" \
  "bristol test/bristol/single.lang --params" \
  "bristol test/bristol/single.lang --params --unknown" \
  "bristol test/bristol/single.lang --unknown"; do
  status=0
  build/langc $uargs 2>/dev/null || status=$?
  [ "$status" -eq 2 ] || { echo "FAIL usage $uargs: want exit 2, got $status"; fail=$((fail + 1)); }
done
status=0
build/langc check "$tmp/missing.lang" 2>/dev/null || status=$?
[ "$status" -eq 2 ] || { echo "FAIL missing file: want exit 2, got $status"; fail=$((fail + 1)); }
rm -rf "$tmp"

if rg -n '\x{2013}|\x{2014}' . >/dev/null; then
  echo "FAIL: an em-dash or en-dash is in the kit"
  fail=$((fail + 1))
fi
echo "gate: $fail failures"
[ "$fail" -eq 0 ]
