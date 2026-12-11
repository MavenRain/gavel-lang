# Host capability probe: tcc-wasm

Date: 2026-12-10 (M0 close, S22). Host tree:
`/Users/oobi/Documents/gavel-lang` at `b253e4c`, read only. Driver:
`build/langc` (built by `make build`; the build date is not recorded). Other
work loaded the machine during the S21 gate runs (load about 16 to 20), so
each wall time below is an upper bound.

To run the probe again: `make -B check` runs all steps; single steps run by
hand with the commands of section 1. `probe/guard.py` stops a command above
its resident memory limit (default 4096 MB) or its time limit (default
120 s), but neither `Makefile` nor `test/gate.sh` calls it; the S21 gate
runs used an outside 4 GiB RSS guard. The largest process tree in the S21
gate used 1223728 KiB (quiet host) and 1511808 KiB (load about 20).

## Questions

Each host must answer these questions. Each answer is one numbered section
below. An answer sets the status of a former in `formers/tcc-wasm.md`.

| Question | Section | Formers |
|---|---|---|
| Which commands check a file, print a normal form, build and run? | 1 | all |
| Does the host take several files, or must the driver join them? | 2 | all |
| Which recursion does the host accept, and how does it refuse the rest? | 3 | F6, F7 |
| Which `Nat` primitives exist? Does `Nat` have an eliminator? | 4 | F6, F7 |
| How does a result leave the host? | 5 | target |
| What do check and build cost (time and resident memory) at N = 100 and N = 1000? | 6 | all |
| Can a family take a parameter? Can a constructor of such a family appear in a term? | 7 | F4, F12, F15 |
| Can a program project a Sigma? Does the kernel accept Sigma eta? | 8 | F11 |
| How does a program use equality: transport, cong, an index type? | 9 | F12, F13 |
| How does the host report an axiom? | 10 | R2 |

## 1. Commands

Exit codes (`src/main.c`): 0 ok, 1 refused, 2 usage or I/O error.

| Job | Command | Result |
|---|---|---|
| Check | `build/langc check PROG` (or `check --json PROG`) | `ok` or a refusal code; exit 0, 1 or 2 |
| Print normal form | `build/langc eval PROG NAME [ARGS...]` | the normal form as text; decimal arguments |
| Build | `build/langc build PROG -o OUT` | a Wasm MVP module with one export for each entry |
| Run | `node test/run-wasm.mjs MODULE.wasm -` or `build/gaveld MODULE TRACE` | `langc` has no run verb; `eval`, node and `gaveld` agree on the gate grid |

Limits: one PROG of at most 1 MiB for each command. Not probed: the live
network rows of `make check-testnet` and the API route of `make tokens`.

## 2. Several files

Each command takes one PROG; the host has no import form. The domain file
`domain/domain.lang` is embedded in `build/langc` at build time
(`gen/embed.c`). A program cannot declare a family (rule R1).

## 3. Recursion and totality

The host refuses `def rec` (`REFUSE_FIXPOINT`, rule R3) and a reference to
the same or a later definition (`test/check/rec.lang`, `self.lang`,
`later.lang`). It accepts `fold` over `Nat`, `List` and the domain
families, `unfold` into `List` with a `Nat` step limit, and dependent
`elim` on domain families. HOST-LIMIT refusals: a run-time tree fold
(`REFUSE_RUNTIME_TREE`) and a run-time closure (`REFUSE_RUNTIME_CLOSURE`).
Bounds: check and eval depth 2000, parser nesting 1000, eval fuel
40000000 steps, arena 1 GiB.

## 4. Nat

`Nat` is u64. The lexer refuses a literal above 18446744073709551615.
`natAdd` gives `Option Nat` (none on overflow), `natSub` stops at 0,
`natDiv` and `natMod` take `NonZero Nat`, and `natEq` and `natLe` compare;
there is no `natMul`. `Nat` has no named eliminator: `fold` over `Nat` is
its recursion. On Wasm a `Nat` is one i64 word.

## 5. How a result leaves the host

`langc build PROG -o OUT` writes a module export for each entry (the
writer emits sections directly, with no library); a module with a
host-form entry also exports `memory`. Memory is fixed (min equals max)
and no path traps; the gate checks modules with `build/notraptool`,
`wasm-validate` and `wasm-objdump -x`. `langc eval` prints text, and the
kit verbs `report`, `noir`, `tfhe` and `bristol` print text or JSON.

## 6. Cost

| Step | N = 100 | N = 1000 |
|---|---|---|
| Check | Not probed | Not probed |
| Build | Not probed | Not probed |
| Run | Not probed | Not probed |

Not probed: no slice timed a synthetic N sweep, and `probe/` has no
runner. The measured costs are whole-gate numbers. S21 `make -B check`:
1253.1 s children CPU (budget 1380 s), 1558.1 s wall, peak RSS
1223728 KiB on a quiet host; 1453.5 s CPU, 1660.2 s wall, 1511808 KiB at
load about 20. `docs/host/CAPABILITY.md` keeps the S9b to S10 block
timings; `eval` of 64 bids runs out of the 1 GiB arena (about 48 bids
fit).

## 7. Parametric families

A domain family can take indices (`family Pos : Size -> Type 0`), and a
constructor takes its size first (`posFirst sz0 : Pos (szS sz0)`). The
`posNext` constructor has a field `nextPos : Pos nextSize` whose type
refers to its size argument. Indices erase on Wasm. A program cannot
declare a family (`REFUSE_DATA`, `test/check/data.lang`).
Probe files: `examples/bagorbit.lang`, `test/check/elim-motive-index.lang`.
F15 stays PARTIAL: indexed family declarations are domain-only.

## 8. Sigma projection and eta

`examples/sigma.lang` builds `Sigma (n : Nat) (Path Nat n price)` with
`pack`, projects it with `witness` and `payload`, and checks the star form
`(n : Nat) * Path Nat n price`. Not probed: no test names Sigma eta
(`pack (witness s) (payload s)` equal to `s`).

## 9. Equality

`Path A a b` is the equality type, with builtins `refl`, `sym` and `cong`;
`trans` is a guest definition by `hcomp` and `transport` by `transp`
(`domain/domain.lang`). Endpoints use `p @ i0`, and function extensionality
is in `examples/paths.lang`. Paths erase on Wasm. Probe file:
`examples/equality.lang`; `test/check/bad-refl.lang` refuses a bad `refl`.

## 10. Axiom detection

The host has no command that lists axioms, because it refuses each
`axiom` declaration (`REFUSE_AXIOM`, rule R2). Probe file:
`test/check/axiom.lang`; `build/langc check test/check/axiom.lang` exits 1
with `REFUSE_AXIOM`. The axiom set of each accepted program is empty.

## Consequences for M0

1. The driver gives one file to each command; there is no import (section 2).
2. Recursion is only `fold`, `unfold` and `elim`, inside fuel 40000000 and
   depth 2000 (section 3).
3. `Nat` arithmetic does not wrap or trap: `natAdd` gives `Option Nat`
   and `natSub` stops at 0 (section 4).
4. A program declares no family and no axiom; data lives only in
   `domain/domain.lang` (sections 7 and 10).
5. The gate costs 1253.1 s CPU against a 1380 s budget on a quiet host
   (section 6).
