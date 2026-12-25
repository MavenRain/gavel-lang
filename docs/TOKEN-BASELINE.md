# Token baseline (S21)

This file compares the tokens of the worked examples G1 to G5 in
gavel-lang, Python, and Rust (`Q-S0-26 (a)`, `Q-S21-1` to `Q-S21-5 (a)`).
The numbers in this file are an offline estimate: `ceil(bytes / 4)` of each
file, labeled "estimate". An estimate is a byte ratio, not a tokenizer
count. The API route (`make tokens`: `POST /v1/messages/count_tokens` with
the newest Claude model) is in `Makefile` and is not run in S21, because no
API Console key is available (`OI-50`). `make check` (via `test/gate.sh`)
verifies the 15 file hashes and the estimate block in this file offline,
with no key and no network.

Status: 2026-12-10; offline estimate from `build/tokcount --estimate`;
equal Python outputs verified by `make check-baseline` (`token outputs: 5
of 5`); Rust outputs last compared on 2026-12-11; API route not run
(`OI-50`).

## The task

Each G is one worked example of `skills/gavel-lang/SKILL.md`. All 5 run in
guest mode (no `--kit`). G5 is the `docs/PLAN.md` section 8.5 demo in guest
mode. The 3 programs of a G do the same task and print the same lines:

| G | task | eval rows |
| :--- | :--- | :--- |
| G1 | second-price auction over three bids with reserve 2 (guest mode) | `secondOf` |
| G2 | reserve rejection and lowest-index tie-breaking (guest mode) | `tieOf`, `noneOf` |
| G3 | double-open slashing by evidence: valid, same opening, bad proof (guest mode) | `slashValid`, `slashSame`, `slashBadProof` |
| G4 | t-of-n governance amendment of auction rule and G5 height causality (guest mode) | `amendValid`, `amendNoBallots` |
| G5 | end-to-end sealed-bid auction demo and replay (`docs/PLAN.md` section 8.5, guest mode) | `openedOf`, `replayDemo` |

## The files

- `examples/skill/g1-second-price.lang` to `g5-demo.lang`: the gavel-lang
  programs. All 5 run in guest mode against the embedded
  `domain/domain.lang`. The count is of the `.lang` file only:
  `domain/domain.lang` is the pinned standard library of the language,
  parallel to the Python and Rust standard libraries (`Q-S21-1 (a)`).
- `test/baseline/g1-second-price.py` to `g5-demo.py`: the same tasks in
  Python, with the standard library only, run as `python3 -I` (`Q-S21-1
  (a)`).
- `test/baseline/rust/src/bin/g1.rs` to `g5.rs`: the same tasks in Rust,
  1 crate with 5 bins, `std` only, and 0 external dependencies (`Q-S21-1
  (a)`). `Cargo.lock` pins the crate.

Each Python and each Rust program checks the laws of its G at concrete
values and then prints the eval lines of its G in the `SKILL.md` order. The
lines must be equal, byte for byte, to the output of `build/langc eval`
(guest mode). `make check-baseline` checks this offline for the 5 Python
programs and prints `token outputs: 5 of 5`. `make tokens` runs
`check-baseline` before it sends any request (`Q-S21-2 (a)`).

The 5 Rust files are fixed text: they are counted, but no target compiles
or runs them. Their outputs were last compared with `build/langc eval` on
2026-12-11, and all 5 were equal. `make check` refuses a changed `.rs` file,
because its SHA-256 is then not the hash in the table below.

## The method

- Estimate: `build/tokcount --estimate` reads the full text of each file,
  comments included. The estimate of a file is `ceil(bytes / 4)`, that is
  `(bytes + 3) / 4` in integers (`Q-S21-2 (a)`). It needs no key and no
  network. An estimate is not a tokenizer count: it has no model and no
  message frame.
- Request (the API route): `POST /v1/messages/count_tokens` with 1 user
  message. The message is the full text of 1 file, comments included. The
  reply is `{"input_tokens": N}`.
- Model (the API route): the model with the newest `created_at` in the
  reply of `GET /v1/models?limit=1000` on the run date.
- Frame (the API route): N includes the tokens of the message frame. Thus
  `make tokens` also counts a fixed 1-byte message, `x`. The net count of a
  file is N minus the count of that message.
- Ratios: each ratio divides 2 estimates now (2 net counts on the API
  route), half up, with 2 decimals. One line gives each Python file and
  each Rust file over the gavel-lang file of the same G. The last 2 lines
  give the sum of each language over the sum of the 5 gavel-lang files.
  Each file is a full alternative, thus the table has no total row.
- Hashes: the SHA-256 of each counted file. `test/gate.sh` (during
  `make check`) runs `build/tokcount --check docs/TOKEN-BASELINE.md`. Each
  hash in the table must be the hash of the file now. `test/gate.sh` also
  compares the lines between the markers with the output of
  `build/tokcount --estimate`. Thus a changed program fails the gate until
  a new estimate block replaces the old one.

## The run

The offline estimate: from the repo root, with no key and no network:

```
build/tokcount --estimate
```

The output is the block between the markers below, byte for byte.

The offline equal-output check of the Python programs (requires `python3`,
no key and no network):

```
make check-baseline
```

The API route (not run; it needs an API Console key): from the repo root,
outside the sandbox, with `ANTHROPIC_API_KEY` set:

```
make tokens
```

The rule does these 6 steps:

1. It checks that `ANTHROPIC_API_KEY` is set and that `curl` is present.
2. It runs `make check-baseline` (checks that the outputs of the 5 Python
   programs match `langc eval`; it does not compile or run the Rust files).
3. It gets the model list (`GET /v1/models?limit=1000`) and selects the
   model (`build/tokcount --model`).
4. It builds 16 request bodies with `build/tokcount --request` (1 for the
   frame message `x` and 1 for each of the 15 counted files).
5. It sends 16 `POST /v1/messages/count_tokens` requests and keeps each
   reply in `build/tokens/`.
6. It writes the table with `build/tokcount --table build/tokens`.

Now the lines between the markers below come from `build/tokcount
--estimate`. On the API route, step 6 replaces them.

## The table

Model: none (an offline estimate). Date: 2026-12-10.

<!-- tokcount begin -->
| file | bytes | estimate | sha256 |
| :--- | ---: | ---: | :--- |
| examples/skill/g1-second-price.lang | 698 | 175 | ced0eb340e83a3d0e406d0d3228cd69cfcce80ac9bbe6d04587cce5c6cb1a11a |
| test/baseline/g1-second-price.py | 1637 | 410 | 46889bb22c4cb7387f801a531fd734cea9a9058577e4a92968324e8586842612 |
| test/baseline/rust/src/bin/g1.rs | 2668 | 667 | 341292ebc6c2e3eb66401caab52e73633b0427b075a06bae0eae7b7ef1b7cd31 |
| examples/skill/g2-reserve-tie.lang | 1096 | 274 | f5fcaf0f76995c4c447ff21ac94864f04acc91067c6c4f5ee50abe8b22164750 |
| test/baseline/g2-reserve-tie.py | 1887 | 472 | 4d76b609d2419ba10fffe86b9c892b0c7919aeafc9ce87c52ec78b2ec3ed01d6 |
| test/baseline/rust/src/bin/g2.rs | 3052 | 763 | dda65d8577f2098571cbbb639669ca74f631455cc9d04eb2d71e4f5c59dda067 |
| examples/skill/g3-slash.lang | 912 | 228 | 416dab0a10320637d3904546fd30f7080509209703764acd5707fe92fc57d8fd |
| test/baseline/g3-slash.py | 2155 | 539 | 1c5aaa6c9857d9b62acd5b003a2e70828dd510a9ee7b4ce89371b42952616a78 |
| test/baseline/rust/src/bin/g3.rs | 3028 | 757 | c848239a51e0f0059df40844e515f7103e43ba212abab3049134ad68d8c2bacb |
| examples/skill/g4-amend.lang | 2012 | 503 | a2b92a7e0ee547f81d4f90411a188b31fdd61ca7652f9bb9afa6be7743ecea10 |
| test/baseline/g4-amend.py | 4889 | 1223 | 915d76d0c8f23631e43a6b9a79dc71fcdc9e741180a6079f81b2ada2cf4a1726 |
| test/baseline/rust/src/bin/g4.rs | 7220 | 1805 | c918b24509c0538e125a69a3ca0964b016d3a699720c7cac67e749651e4c5999 |
| examples/skill/g5-demo.lang | 3901 | 976 | 17a240e142a1174542acbb83a8d0e574efd5bc0bc0a40518cad86cb13ad12c30 |
| test/baseline/g5-demo.py | 10111 | 2528 | 949286503767e8be8d2880abc62d4aa5cb3160514319e7b9bf05df5083aa416e |
| test/baseline/rust/src/bin/g5.rs | 14790 | 3698 | 017a69f96820e80f5b95d759d23ad240606a605c6d8efabad6d7abc61bcfe49c |

estimate: ceil(bytes / 4) of each file; this is not a tokenizer count.

ratio of the estimates (test/baseline/g1-second-price.py over examples/skill/g1-second-price.lang): 2.34
ratio of the estimates (test/baseline/rust/src/bin/g1.rs over examples/skill/g1-second-price.lang): 3.81
ratio of the estimates (test/baseline/g2-reserve-tie.py over examples/skill/g2-reserve-tie.lang): 1.72
ratio of the estimates (test/baseline/rust/src/bin/g2.rs over examples/skill/g2-reserve-tie.lang): 2.78
ratio of the estimates (test/baseline/g3-slash.py over examples/skill/g3-slash.lang): 2.36
ratio of the estimates (test/baseline/rust/src/bin/g3.rs over examples/skill/g3-slash.lang): 3.32
ratio of the estimates (test/baseline/g4-amend.py over examples/skill/g4-amend.lang): 2.43
ratio of the estimates (test/baseline/rust/src/bin/g4.rs over examples/skill/g4-amend.lang): 3.59
ratio of the estimates (test/baseline/g5-demo.py over examples/skill/g5-demo.lang): 2.59
ratio of the estimates (test/baseline/rust/src/bin/g5.rs over examples/skill/g5-demo.lang): 3.79
ratio of the estimates (the 5 Python files over the 5 gavel-lang files): 2.40
ratio of the estimates (the 5 Rust files over the 5 gavel-lang files): 3.57
<!-- tokcount end -->

Result: for the 5 G together, the estimate of the Python files is 2.40
times the estimate of the gavel-lang files, and the estimate of the Rust
files is 3.57 times the estimate of the gavel-lang files.

## Notes

- Versions: `make check-baseline` records the Python version in
  `build/tokens/versions.txt` (on 2026-12-10: `Python 3.15.2`). On that
  date it also recorded the Rust tools, which it no longer uses:
  `rustc 1.96.0-nightly (cf7da0b72 2026-03-30)` and
  `cargo 1.96.0-nightly (e84cb639e 2026-03-21)`. The estimate itself uses
  no tool version; it reads only the bytes of the files.
- A `make tokens` run that replaces the estimate block must also update
  the estimate compare in `test/gate.sh`.
- `Q-S21-5 (a)`: the crypto is modeled. Proofs are
  `Proof(root, handle, commitment)` and signatures are
  `Sig(signer, message)`, named values that carry what they attest; a
  verifier compares fields. The Groth16, Schnorr, Poseidon and keccak256
  code of `domain.lang` is not ported. The domain logic (`ctCount`,
  `checkCert`, `authorize`, `amendCheck`, `admit`, `slash`, `release`,
  `outcomeOf`, `replay`) is ported in the same check order.
- `admit`'s canonical-commitment check is true for named tags.
- `D-S21-s4-1`: every `Path` def and `refl` field of a G becomes a law
  check at the concrete G values. Laws that hold for all inputs in the
  guest file (A2, A4, P3, G1..G5) are checked only at those values.
- `#![allow(dead_code)]`: Rust bins `g1`, `g2`, `g4`, and `g5` use
  `#![allow(dead_code)]` for domain-parity fields and variants that the
  example does not read, so the crate had 0 warnings when it was last
  compiled. The Python programs keep the same fields and variants.
