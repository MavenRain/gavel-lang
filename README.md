# gavel-lang

gavel-lang is a domain-specific language for off-chain sealed-bid auctions
under an off-chain threshold authority that amends itself. It comes from
lang-template with the tcc-wasm host. The reference is arXiv:2606.14939
(see `design/DIGEST-2606.14939.md`). No program can have a runtime error.

Status: S9b DONE (commit pending), S9c NEXT. S9b adds the T1 entries
`admitT1`, `slashT1`, `releaseT1`, `authorizeT1` and `amendCheckT1`, with
the crypto prelude as emitted Wasm kernels. S9a: the kernel lowering to
Wasm with `outcomeT1` as the first T1 entry. S8c: ChaCha20, the seed input
and the MPC output check. S8b: the BN254 pairing,
the Groth16 verifier and the golden Noir proofs (`elgVrf`, `outcomeVrf`,
`shareVrf`). S8a: keccak-256,
Poseidon, the BN254 G1 curve, the Schnorr check, signed certificates and
Poseidon messages. S8: the machine `Word`,
the field `Fr` and `Fp`, the C oracle and `REFUSE_APPROX`. S7 (the log):
the Cubical TT kernel of ratify-lang
a46d5df, R0 from ratify-lang 71f2c22 (total Nat operations,
`REFUSE_PARTIAL`, and a Wasm writer that emits no trap form), and the
gavel-lang words in `domain/domain.lang`: `Amount`, `Bids`, `Rule`,
`Outcome`, `outcome`, the laws A1, A2 and A4, `REFUSE_AMOUNT` (S4), and
`Hash`, `Party`, `Members`, `Committee`, `Certificate`, `Params`,
`checkCert`, `outcomeOf`, the laws G1 to G3, `REFUSE_SAFETY`,
`REFUSE_CENSOR`, `REFUSE_FORK` and `REFUSE_BOUND` (S5), and `Slot`,
`Height`, the deadline fields of `Params`, `Sealed`, `SealedBid`, `Verdict`,
`elgVrf`, `admit`, `slash`, `Opening`, `release`, the laws P2 and P3,
`REFUSE_PEEK` and `REFUSE_DEADLINE` (S6), and `Ballot`, `Amendment`,
`authorize`, `amendCheck`, `Entry`, `Log`, `append`, `paramsAt`, `Machine`,
`replay`, the laws G4 and G5, `REFUSE_FIXPOINT` and `REFUSE_CLOCK` (S7).
The rest of the crypto layers and the targets do not exist yet.
`docs/PLAN.md` gives the readings, the route and the slices.

## When to reach for gavel-lang (DRAFT)

| Use gavel-lang when | Use something else when |
|---|---|
| You run a sealed-bid auction off chain, with a t-of-n committee that certifies deposits, timestamps bids and releases them together. | The auction runs on chain (EVM): use sealed-lang. |
| You need first price or second price, a reserve and a fixed tie-break, with no runtime error. | You need only a self-amending threshold authority, with no auction: use ratify-lang. |
| The winner and the price come from FHE (TFHE) or MPC (Bristol Fashion circuits), with a ZK eligibility proof for each bid. | You need approximate arithmetic (CKKS): gavel-lang refuses it. |
| The auction rules change only by a t-of-n authorized amendment, and you want the checker to prove the rule facts first. | You need a wall clock: gavel-lang has log heights only. |

## Files

- `docs/PLAN.md`: the plan, the rulings and the questions for the USER.
- `design/DESIGN.md`: the domain design. It is the only source of the core
  types and the core operations.
- `design/DIGEST-2606.14939.md`: the paper digest, verbatim.
- `AGENTS.md`: notes for coding agents (DRAFT).
- `SPEC.md`: the specification. Fill each section.
- `formers/FORMERS.md`: the type formers. `formers/tcc-wasm.md` gives their
  status on the tcc-wasm host.
- `probe/CAPABILITY.md`: the host probe.
- `docs/STATUS.md` and `docs/VALIDATION.md`: the status and the gate results.
- `docs/CHECK-JSON.md`: the JSON output schema, fix hints and progress counts
  for `langc check --json` (A2, S16).
- `docs/MCP.md`: the stdio JSON-RPC 2.0 MCP server (`langc mcp`) and authoring
  CLI verbs `explain`, `list-base` and `show-law` (A4, S17).
- `docs/SERVE.md`: the HTTP/1.1 authoring server (`langc serve`), routes,
  x402 v2 payment flow, loopback facilitator client and count log (S18),
  and the Base Sepolia test-network row `make check-testnet`, which is
  built and tested offline (S18b; the project does no live run of it).
- `test/crypto/crypto.lang` and `build/cryptotool`: the C oracle for the Word
  and field ops (`src/crypto` is from quorum-lang 8d1a113). `test/gate.sh`
  evaluates its 581 rows. `test/crypto/chacha.lang` has the ChaCha20 rows and
  `test/crypto/att.lang` has the outcome attestation rows.
- `docs/host/README.md`: how to build and test the host kit, and how to
  replace the sample domain in `domain/`.
