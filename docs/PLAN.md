# gavel-lang plan

gavel-lang is a Cubical TT language for one job: off-chain sealed-bid
auctions under an off-chain threshold authority that amends itself. A
bidder commits to a bid under a one-time handle. A committee of n members
certifies the deposit root, timestamps each commitment and releases the
bids together after a certified deadline. FHE or MPC computes the winner
and the price. A t-of-n authorized amendment changes the auction rules,
and the old amend rule judges the new rules. The checker proves the rule
facts before any bid. A host replays the log and checks the certificates.
No program can have a runtime error.

The design is `design/DESIGN.md`: the role map, the base types, the
operations, the laws and the four C programs, and the request, verbatim.
The paper digest is `design/DIGEST-2606.14939.md`, verbatim. This file
gives the readings of the request, the route, the slices and the open
questions. "design sec N" is section N of `design/DESIGN.md`. Section 14
lists the questions for the USER. A reading that is not ruled stays a
recommendation.

Status: S22 DONE (M0 closed). All slices S0 to S22 are DONE; see section 12
for S13 to S22 and `docs/STATUS.md` for the current state.
S12 DONE: S12 builds T2, the Noir
relation export (`docs/NOIR-RELATIONS.md`): `langc [--kit] noir PROG`
(`src/front/noir.c`, `src/front/noir.h`, sharing `report_params` in
`src/front/report.c`) writes one Noir library module (`lib.nr`,
ratify-lang `08cfe5d` S13 form) with `RULE_`/`RESERVE_`/`N_`/`T_`
globals per closed `Params` definition and the three relations `r_elig`,
`r_outcome` (`bids_cm` 4th public OI-47, `noSale = (0, 0)` OI-44) and
`r_share` (LWE test defaults OI-16), imported by
`noir/{elig,outcome,share}` with 6 KAT files from
`build/cryptotool noirkat DIR`, 5 bytes-only gate rows (u4 full gate
853.2 s children CPU within the 1080 s budget, S12 block alone 1.29 s
CPU), 37/37 offline `nargo 1.0.0` tests (outside gate), and u5 mutants
(C/KAT 10/10 testable KILLED + 2 NOT TESTABLE; Noir 26/27 KILLED, `D10`
SURVIVED; Q-S12-1 to Q-S12-9 (a)).
S11 DONE: S11 builds T5, the JSON
report (`docs/REPORT-JSON.md`): `langc [--kit] report PROG`
(`src/front/report.c`, `src/front/report.h`) over the RFC 8785 (JCS)
JSON layer (`src/jsonout.c`, `host/jsonin.c`, `host/jcs.c`, ported from
ratify-lang 08cfe5d), with 5 golden/refusal report rows in `test/report/`,
3 write-error rows (`build/reporttool`), 5 escape rows (`build/jsontool`),
a 1080 s gate children-CPU budget (u4 full gate 816.7 s) and 10/10
killed mutants (Q-S11-1 to Q-S11-8 (a)).
S10 DONE: S10 builds the own C99 Wasm
engine (`host/engine.c`, `host/wasmread.c`, ported from ratify-lang
08cfe5d with the 4 i64 ops and 8 MiB / 16384-page bounds), the driver
`build/enginetool`, and `build/gaveld` in replay mode (`host/gaveld.c`,
hex text records of sparse `B:H,...` groups across 6 kinds). It adds the
demo D1 to D8 in `test/demo/` (2 bidders using the 2 golden Noir proofs,
no C generator) and 4 engine refusal, 8 engine, 15 `gaveld` and 8 demo
rows in `test/gate.sh` (Q-S10-1 to Q-S10-23).
S9c DONE: S9c makes `paramsAt` and
`replay` (the Log) T1 entries in the step entry form: one T1 call for
each log entry, and the host keeps the state between calls. The
wrappers in `domain/t1.lang` are `paramsAtT1` (the Params step) and
`replayT1` (the slash step: the verdict and the next Handles). Each
writes its result as an image in the layout of its slot parameter
(Q-S9c-1 to Q-S9c-14).
S9b DONE: S9b makes `admit`, `slash`,
`release`, `authorize` and `amendCheck` T1 entries, with the crypto
prelude as emitted Wasm kernels: the kernels `feMulC`, `keccakFC`,
`poseidonPermC`, `ptMulC` and `pairCheckC`, the fixed-slot entry form
with the status 1 and the status 2, and the wrappers `admitT1`,
`slashT1`, `releaseT1`, `authorizeT1` and `amendCheckT1` in
`domain/t1.lang` (Q-S9-4 (a), Q-S9-9 (b), Q-S9-10 (a), Q-S9-11 (b),
Q-S9b-u2-1 to Q-S9b-u6-5).
S9a DONE: the kernel lowering to
Wasm with `outcome` as the first T1 entry and no crypto: the run-time
`elim`, the bounded walk, the input ABI (the exported memory and a host
region with a count word and the elements for each list), `Amount` and
`Size` as one `i64` word, the status and the out words, the kit wrapper
`outcomeT1` in `domain/t1.lang` and the refusal of an entry named
`memory` (Q-S9-1 (a) to Q-S9-3 (a), Q-S9-5 (a) to Q-S9-8 (a), Q-S9-39
(a)).
S8c DONE: ChaCha20 of RFC 8439 as guest defs, the family `Seed` and
`sdExpand`, and `outcomeAtt`, the n-of-n attestation check of the MPC
output (Q-S8c-2 to Q-S8c-5).
S8b DONE: the BN254 pairing
(the C builtin `pairCheckC` and the guest spec), the Groth16 verifier
`g16Verify`, `elgVrf` on Groth16, `outcomeVrf`, `shareVrf` and the golden
Noir proofs in `test/noir/` (Q-S8b-1 (a) to Q-S8b-20 (a)).
S8a DONE: keccak-256,
Poseidon, the BN254 G1 curve, the Schnorr check, the builtins `feMulC` and
`ptMulC`, the signed certificate and the Poseidon messages, and the
kernel parts for them: the open `wEq` rule, the sealed defs and the memo
(Q-S8a-1 (a) to Q-S8a-10 (a)). S8 DONE: the machine `Word`
and its ops, the `SwapWord` rename, the BN254 field `Fr` and `Fp`, the C
oracle, `REFUSE_WORD` and `REFUSE_APPROX` (Q-S8-1 (a) to Q-S8-9 (a)).
S7 DONE (the log): the Cubical TT kernel of ratify-lang
a46d5df (a port of permit-lang 3d47120), R0 from ratify-lang 71f2c22 and
the domain words are in: `Amount`, `Bids`, `Rule`, `Outcome`, `outcome`,
the laws A1, A2 and A4 (S4), `Hash`, `Party`, `Members`, `Committee`,
`Certificate`, `Params`, `checkCert`, `outcomeOf`, the laws G1 to G3 as
proof fields, `REFUSE_SAFETY`, `REFUSE_CENSOR`, `REFUSE_FORK` and the
committee half of `REFUSE_BOUND` (S5), and from S6 `Slot`, `Height`, the
deadline fields of `Params`, `AucID`, `Root`, `Handle`, `Commitment`,
`Deposit`, `EligibilityProof`, `Sealed`, `SealedBid`, `Reason`, `Verdict`,
`elgVrf`, `admit`, `slash`, `Opening`, `release`, the laws P2 and P3,
`REFUSE_PEEK`, `REFUSE_DEADLINE` and the sealed and handle half of
`REFUSE_BOUND` (Q-S6-1 (b) to Q-S6-9 (a)), and from S7 `Ballot`,
`Ballots`, `Amendment`, `authorize`, `amendCheck`, `Entry`, `Log`,
`append`, `paramsAt`, `Machine`, `Verdicts`, `replay`, `slashedOf`, the
laws G4 and G5, `REFUSE_FIXPOINT`, `REFUSE_CLOCK` and the ballot half of
`REFUSE_BOUND` (Q-S7-1 (a) to Q-S7-10 (a)). Section 1 has the rulings.
Next: S9b (admit, slash, release, authorize and amendCheck as T1 entries:
the crypto prelude in Wasm).

## 1. Rulings

| Date | Ruling | Source |
|---|---|---|
| 2026-11-05 | Name: gavel-lang. Repo MavenRain/gavel-lang, private at creation. The USER makes it public. | USER, S0 |
| 2026-11-05 | T1 (primary): a Wasm module and a TinyCC C host `gaveld`, from the lang-template `hosts/tcc-wasm` kit. The auction rule, the amend rule and the log replay compile to one Wasm module. The ZK, FHE and MPC crypto is behind a fixed import ABI. Differential tests under node and wasmtime. | USER, S0 |
| 2026-11-05 | Extra targets (later slices): T2 ZK relation export (the eligibility relation of Alg 2, statement (root_s, hu, cm), and the auction-outcome proof); T3 FHE compare circuit (winner and price over encrypted bids, TFHE, a static depth bound, CKKS refused); T4 MPC circuit (Bristol Fashion Boolean circuits for winner and price and for the amendment tally); T5 JSON report. | USER, S0 |
| 2026-11-05 | Not chosen: native C through TinyCC (a new host kit), a JS module (tcc-js) as the primary target. | USER, S0 |
| 2026-11-05 | x402 route: `langc serve`, an HTTP server in C that tcc builds. It links libcurl for the facilitator verify and settle calls and runs behind a TLS proxy. The repo ships `server.json`, `openapi.yaml`, `llms.txt` and `funding.json`. Not chosen: a Cloudflare Worker, files only. (2026-12-07: superseded on libcurl by `Q-S18-1 (a)`; zero external dependencies, C99 + POSIX TCP `http://` facilitator client behind a local TLS proxy.) | USER, S0 |
| 2026-11-05 | Host: TinyCC. `langc`, `langc mcp`, `langc serve` and `gaveld` are C99 that TinyCC builds. | USER, S0 |
| 2026-11-05 | Each deploy, each registry submission, each AgentFund campaign and the payTo wallet are USER steps. The repo holds no wallet address that Claude made up. | USER, S0 |
| 2026-11-05 | Q-S0-1 "(a) Compare only (Recommended)": `Amount` admits compare, select, max and second max only. | USER, S1 |
| 2026-11-05 | Q-S0-2 "(a) Verdict value (Recommended)": `Verdict = valid \| invalid Reason` with the eight reasons of section 2. | USER, S1 |
| 2026-11-05 | Q-S0-3 "(a) Section 3 table (Recommended)": the R1 classes of section 3. | USER, S1 |
| 2026-11-05 | Q-S0-4 "(a) Design sec 2 (Recommended)": the role map of design sec 2. | USER, S1 |
| 2026-11-05 | Q-S0-5 "(a) Section 4.1 list (Recommended)": the base types of section 4.1, with `Slot`. Q-S1-7 adds `Word` for the prelude only. | USER, S1 |
| 2026-11-05 | Q-S0-6 "(a) Params + t-of-n (Recommended)": one `Params` record, t-of-n amendments, the amend rule can amend itself, order by log height. | USER, S1 |
| 2026-11-05 | Q-S0-7 "(a) Deploy setting (Recommended)": the price list is a deploy setting, not in `Params`. | USER, S1 |
| 2026-11-05 | Q-S0-8 "(a) Abstract Hash (Recommended)": an abstract `Hash`. Poseidon at T2 and, by Q-S0-13 (b), in the crypto prelude, not in `gaveld`. | USER, S1 |
| 2026-11-05 | Q-S0-9 "(a) T2 outcome proof (Recommended)": a T2 proof of the auction outcome. | USER, S1 |
| 2026-11-05 | Q-S0-10 "(a) Noir (Recommended)": T2 exports Noir. | USER, S1 |
| 2026-11-05 | Q-S0-11 "(a) TFHE (Recommended)": T3 uses TFHE. | USER, S1 |
| 2026-11-05 | Q-S0-12 "(b) Pin one protocol": this plan pins one MPC protocol. Not the recommendation. Edits: section 6 (M1), 8.2 (T4), 11, 12, 13. Q-S1-1 and Q-S1-2 come from this ruling. | USER, S1 |
| 2026-11-05 | Q-S0-13 "(b) In the module": the ZK, FHE and MPC crypto is in the Wasm module, not in `gaveld`. Not the recommendation. It replaces the clause "The ZK, FHE and MPC crypto is behind a fixed import ABI" of the S0 T1 row. Edits: section 2, 4.1, 4.2, 6, 7, 8.2, 8.3, 10, 11, 12, 13; design sec 3, 4 and 7. Q-S1-3, Q-S1-4, Q-S1-7, Q-S1-8 and Q-S1-10 come from this ruling. | USER, S1 |
| 2026-11-05 | Q-S0-14 "(a) ratify-lang kernel (Recommended)": S2 ports the ratify-lang kernel (the permit-lang kernel without the affine layer). | USER, S1 |
| 2026-11-05 | Q-S0-15 "(a) Own C99 interpreter (Recommended)": `gaveld` runs the module on its own C99 Wasm interpreter; node and wasmtime are oracles in the gate. | USER, S1 |
| 2026-11-05 | Q-S0-16 "(a) POST routes + /mcp (Recommended)": JSON POST routes for the five tools and MCP streamable HTTP at `/mcp`, each behind x402. | USER, S1 |
| 2026-11-05 | Q-S0-17 "(a) Tiered 0.01/0.05/0.20 (Recommended)": $0.01 for check, fmt, explain, list-base and show-law; $0.05 for build (T1 module); $0.20 for the T2 to T4 exports. | USER, S1 |
| 2026-11-05 | Q-S0-18 "(a) USDC on Base (Recommended)": USDC on Base mainnet; base-sepolia in tests. | USER, S1 |
| 2026-11-05 | Q-S0-19 "(a) packages + remotes (Recommended)": `server.json` has a `packages` entry (the stdio `langc mcp` bundle) and a `remotes` entry (the `langc serve` `/mcp` URL, after the USER deploys it). | USER, S1 |
| 2026-11-05 | Q-S0-20 "(a) 3.1 with 402s (Recommended)": `openapi.yaml` 3.1; each route lists its 402 response with the x402 body schema and the price. | USER, S1 |
| 2026-11-05 | Q-S0-21 "(a) No ai-donate.json (Recommended)": `.github/FUNDING.yml`, `funding.json`, `llms.txt`; no `.well-known/ai-donate.json`. | USER, S1 |
| 2026-11-05 | Q-S0-22 "(a) Local count log (Recommended)": `langc serve` writes a local count log; nothing leaves the host. | USER, S1 |
| 2026-11-05 | Q-S0-23 "(a) Candidate milestones (Recommended)": this plan lists candidate milestones only; the USER runs any campaign. | USER, S1 |
| 2026-11-05 | Q-S0-24 '(a) "What an agent gets" (Recommended)': the README gets the section "What an agent gets" in ROI terms. | USER, S1 |
| 2026-11-05 | Q-S0-25 "(b) Also public testnet": also a test against a public test-network facilitator; the network is in the gate. Not the recommendation. Edits: section 9 (USER steps), 10, 12 (S18), 13 (OI-19). Q-S1-5 and Q-S1-6 come from this ruling. | USER, S1 |
| 2026-11-05 | Q-S0-26 "(a) permit-lang ruling (Recommended)": count_tokens, equal outputs. | USER, S1 |
| 2026-11-05 | Q-S0-27 "(a) Four buckets (Recommended)": the four buckets of section 6; `laws_discharged` counts DISCHARGED rows only. | USER, S1 |
| 2026-11-05 | Q-S0-28 "(a) Eleven codes (Recommended)": the codes of section 7. Q-S1-7 (a) adds `REFUSE_WORD`, thus twelve codes. | USER, S1 |
| 2026-11-05 | Q-S1-1 "(b) WRK authenticated garbling": T4 targets the protocol of Wang, Ranellucci and Katz (CCS 2017): dishonest majority, malicious, up to n - 1 corrupt members. Not the recommendation. M1 becomes ASSUMED. Edits: section 6 (M1), 8.2 (T4), 11, 13 (OI-14, OI-15). | USER, S1 |
| 2026-11-05 | Q-S1-2 "(b) Party program too": the module also runs the WRK rounds of one member, and `gaveld` carries the messages. Not the recommendation. Edits: section 8.2 (T1, T4), 8.3 (`gaveld` member mode), 10, 12 (S14b, S14c); design sec 7. | USER, S1 |
| 2026-11-05 | Q-S1-3 "(b) Guest-language prelude": the crypto is gavel-lang terms over a new total `Word` type, checked by the kernel and lowered by langc. quorum-lang `src/crypto` is the reference and a C oracle in the gate. Not the recommendation. Edits: section 2, 4.2, 8.2, 10, 11, 12 (S8, S8b, S8c). | USER, S1 |
| 2026-11-05 | Q-S1-4 "(b) Also TFHE share checks": the module checks Poseidon, the Schnorr certificates on BN254 G1 (keccak-256 challenge, the ratify-lang Q-S1-3 (a) scheme), the Noir proofs with the BN254 pairing, the MPC outputs and each TFHE decryption share. `gaveld` has no crypto code. Not the recommendation. Edits: section 4.2, 6 (Z5), 8.2 (T1, T3), 12 (S8b, S13), 13 (OI-16, OI-17). | USER, S1 |
| 2026-11-05 | Q-S1-5 "(a) Strict: gate fails (Recommended)": from S18, `make check` runs the test-network row and fails when the network or a test input is absent. The USER gives the inputs in environment variables; the repo holds none of them. (2026-12-07: superseded by `Q-S18-10 (a)`; `make check` stays offline and adds 1 `absent input` row in S18b, while the live Base Sepolia row runs in fail-closed `make check-testnet`.) | USER, S1 |
| 2026-11-05 | Q-S1-6 "(a) Verify and settle (Recommended)": each run pays $0.01 test USDC on base-sepolia; the log keeps the settle transaction hash. The C test client signs the EIP-3009 authorization (keccak-256 and secp256k1 in C99 under `test/`). (2026-12-07: superseded by `Q-S18-11 (a)`; the USER gives a pre-signed `PAYMENT-SIGNATURE` in an env var, with no private key in a session and no new curve code.) | USER, S1 |
| 2026-11-05 | Q-S1-7 "(a) Prelude only (Recommended)": only the crypto prelude names `Word` (wrapping 32-bit: add, sub, mul, mulhi, and, or, xor, not, shifts, rotates, compare; no division). A user program that names it gets `REFUSE_WORD`. Edits: section 4.1, 7, 12 (S8). | USER, S1 |
| 2026-11-05 | Q-S1-8 "(a) Noir proof per share (Recommended)": each member gives a Noir proof that its TFHE share is the partial decryption under its committed key share with bounded noise. T2 exports the relation; the in-module Noir verifier checks it. Edits: section 6 (Z5), 8.2 (T2, T3), 12 (S12). | USER, S1 |
| 2026-11-05 | Q-S1-9 "(b) TCP links": in member mode `gaveld` opens TCP links to the other members, with TLS by a proxy. Not the recommendation. Edits: section 2, 6 (M2), 8.3, 9 (USER steps), 12 (S14c), 13 (OI-18). | USER, S1 |
| 2026-11-05 | Q-S1-10 "(a) OS seed per run (Recommended)": in member mode `gaveld` reads 32 bytes from the OS (getentropy) for each run and gives them to the module as an input; the prelude expands them with ChaCha20 on `Word`. Edits: section 2, 6 (M3), 8.3, 12 (S8c). | USER, S1 |
| 2026-11-06 | Q-S2-1 "(a) ratify a46d5df (Recommended)": the port base is ratify-lang a46d5df (its S2 kernel commit), with name edits only. S3 takes the 71f2c22 R0 delta. The ratify-lang S4 to S7 domain parts are not ported. Edits: sections 11, 12. | USER, S2 |
| 2026-11-06 | Q-S2-2 "(a) Accept until S3 (Recommended)": `src/front/lower.c`, `src/wasm.c` and `src/ir.h` stay at the kit text and out of the build. `langc build` gives `REFUSE_LOWER` "target pending S3". The IR rows, the Wasm modules and the differential cases come back at S3. Edits: sections 12, 13 (OI-20). | USER, S2 |
| 2026-11-06 | Q-S2-3 "(a) Keep as refusals (Recommended)": the four affine rows stay as parse or check refusals: affine-arrow.lang (`LEX_CHAR`), affine-budget.lang and affine-unpack.lang (`NAME_UNKNOWN`), affine-mult.lang (`TYPE_MISMATCH`). No affine code. Edits: section 12 (S2). | USER, S2 |
| 2026-11-06 | Q-S2-4 "(a) Keep in S2 (Recommended)": the state and history part of the kernel (`state`, `REFUSE_STATE`, `REFUSE_HISTORY_WRITE`) stays byte equal to a46d5df. A later slice can cut it. Edits: section 12 (S2). | USER, S2 |
| 2026-11-06 | Q-S3-1 "(a) Take 71f2c22 files (Recommended)": `docs/host/CAPABILITY.md` and `docs/host/README.md` come from ratify-lang 71f2c22 with one name edit (CAPABILITY.md line 6, "gavel-lang S3"). Edits: section 12 (S3). | USER, S3 |
| 2026-11-06 | Q-S3-2 "(a) Gavel S3 status (Recommended)": the README.md status line and the AGENTS.md section "State at S3" give the S3 state in gavel-lang words, on the model of ratify-lang 71f2c22 README.md lines 13 to 18 and AGENTS.md lines 6 to 14. Edits: README.md, AGENTS.md. | USER, S3 |
| 2026-11-06 | Q-S4-1 "(a) Inductive (Recommended)": `family Amount := amZero | amSucc (amPred : Amount)` in `domain/domain.lang`, so A1, A2 and A4 are proofs by elim and stay DISCHARGED. In a program, an elim, a fold or a projection of `Amount`, or `amSucc` on a term that is not a literal, gives `REFUSE_AMOUNT`: a program uses only `amLe`, `amSelect`, `amMax` and `amMin`. Edits: sections 12 (S4), 13 (OI-21). | USER, S4 |
| 2026-11-06 | Q-S4-2 "(a) Bids family (Recommended)": `family Bids := bdNil | bdCons (bdHead : Amount) (bdTail : Bids)`, the free monoid at `Amount`. The section 3 `List` row reads as `Bids`; the core `List` is kit only. Edits: sections 3, 12 (S4). | USER, S4 |
| 2026-11-06 | Q-S4-3 "(a) Domain keeps it (Recommended)": the domain owns `Outcome` and `outcome`. The kernel signature slot `Outcome` becomes `DaoOutcome` in `src/front/check.c`, in the DAO prelude of `src/front/front.c` and in 23 `.lang` files; the code of each row stays the same. The guest `outcome` rename was not necessary. Edits: sections 12 (S4), 13 (OI-23). | USER, S4 |
| 2026-11-06 | Q-S4-4 "(a) Rule + reserve (Recommended)": `family Rule := firstPrice | secondPrice` and `outcome : Rule -> Amount -> Bids -> Outcome` (the rule, the reserve, the bids). At S5, `outcomeOf (p : Params)` gives the DESIGN.md form. Edits: section 12 (S4). | USER, S4 |
| 2026-11-06 | Q-S4-5 "(a) Reserve floor (Recommended)": `family Outcome := noSale | sale (slWinner : Size) (slPrice : Amount)`, with a 0-based winner index into `Bids`. A bid below the reserve is dropped. First price: the price is the winner bid. Second price: the price is the larger of the reserve and the second highest eligible bid. No eligible bid gives `noSale`. Edits: sections 6 (A2), 12 (S4). | USER, S4 |
| 2026-11-06 | Q-S4-6 "(a) 1024 bids (Recommended)": a closed `Bids` value with more than 1024 bids in a def type or a def body gives `REFUSE_BOUND` (`BID_LIST_BOUND` in `src/front/check.c`). An open input list passes at check time; the T1 entry bounds it at S9. Edits: sections 12 (S4), 13 (OI-22). | USER, S4 |
| 2026-11-06 | Q-S4-7 "(a) General in domain (Recommended)": the general A1, A2 and A4 terms (`Path` types, proofs by elim on `Bids` and `Amount`) are in `domain/domain.lang`. `examples/auction.lang` has the closed `refl` rows and the eval rows. Edits: section 12 (S4). | USER, S4 |
| 2026-11-06 | Q-S5-1 "(a) Member list (Recommended)": `family Party := party (ptKey : Size)` (abstract key; S8 makes it a BN254 G1 key); `family Members := mbNil | mbCons (mbHead : Party) (mbTail : Members)`; a `Committee` holds the members, t and f; n is the length of the members. A repeated party breaks G1 (`REFUSE_SAFETY`). Edits: sections 4.1, 12 (S5), 13 (OI-25). | USER, S5 |
| 2026-11-06 | Q-S5-2 "(a) Size + szLe, szEq (Recommended)": t, n, f and ta are `Size`. The words are `szLe`, `szLt`, `szEq`, `szAdd`, `sAnd`, `sOr`, `sNot`, `ptEq`, `hsEq`, `mbLen`, `mbHas` and `mbDistinct`. The result type is `Sum Unit Unit`, and `inr unit` means yes (the `amLe` convention). Edits: section 12 (S5). | USER, S5 |
| 2026-11-06 | Q-S5-3 "(a) Abstract Hash now (Recommended)": `family Hash := hash (hsTag : Size)`. The DESIGN `Message` argument reads as `Hash`. S6 keeps this `Hash`. Edits: sections 4.1, 12 (S5, S6). | USER, S5 |
| 2026-11-06 | Q-S5-4 "(a) Ideal signature list (Recommended)": `family Certificate := ctNil | ctCons (ctSigner : Party) (ctMsg : Hash) (ctRest : Certificate)`. `checkCert` counts each member one time when the certificate has an entry with that signer and that message, and accepts when the count is at least t. Equal entries count one time. At S8 the entry match becomes the Schnorr check. Edits: section 12 (S5), 13 (OI-25). | USER, S5 |
| 2026-11-06 | Q-S5-5 "(c) Proof fields": G1 to G3 are `Path` proof fields, and the kernel checks them as types. There is no C decision of G1 to G3 on closed values. Not the recommendation. Edits: the law fields `cmSafe`, `cmCensor` and `prFork`; sections 6, 12 (S5). | USER, S5 |
| 2026-11-06 | Q-S5-6 "(b) Separate amend t": `Params` has a separate amend threshold ta (`prAmendT : Size`). G3 holds on ta (2ta - n > f, in the field n + f < ta + ta). G1 and G2 hold on the certificate t. Not the recommendation. Edits: `prAmendT` and `prFork` in `Params`; sections 6, 12 (S5). | USER, S5 |
| 2026-11-06 | Q-S5-7 "(a) 1024 members (Recommended)": `#define COMMITTEE_BOUND 1024u`. A closed `Members` value with more than 1024 members in a program def type, body, nested value or consumed subterm gives `REFUSE_BOUND`. An open committee passes; the T1 entry bounds it later. Edits: sections 7, 12 (S5), 13 (OI-26). | USER, S5 |
| 2026-11-06 | Q-S5-8 "(a) At S6 (Recommended)": there are no deadlines at S5. S6 adds the deadline fields with `Slot` and `release` (P2). Edits: sections 12 (S6), 13 (OI-27). | USER, S5 |
| 2026-11-06 | Q-S5-9 "(a) Field failure = code (Recommended)": a law field that does not check gives the law code: the G1 field `REFUSE_SAFETY`, the G2 field `REFUSE_CENSOR`, the G3 field `REFUSE_FORK`. This holds for every term (`refl` on closed numbers that break the law, or no proof for open numbers). G1 to G3 hold for open inputs too: DISCHARGED by the type, as P2. Edits: sections 6, 7, 12 (S5). | USER, S5 |
| 2026-11-06 | Q-S5-10 "(a) G1, G2 in Committee (Recommended)": `Committee := committee (cmMembers) (cmT) (cmF) (cmSafe : G1 field) (cmCensor : G2 field)`. G1: no repeated party and f < t. G2: t + f <= n. `Params := params (prRule) (prReserve) (prCommittee) (prAmendT) (prFork : G3 field)`. G3: n + f < ta + ta. Edits: sections 6, 12 (S5). | USER, S5 |
| 2026-11-06 | Q-S5-11 "(a) G3 only (Recommended)": there is no upper law on ta. New open item: ta > n - f stops amendments by the honest members (a loss of liveness, not of safety). S7 states it. Edits: sections 12 (S5), 13 (OI-24). | USER, S5 |
| 2026-11-06 | Q-S6-1 "(b) (a) plus an order proof": new `family Height := height (htOf : Size)`. `Params` gets `prSlot : Slot`, `prStampEnd : Height` and `prRelease : Height` before `prFork`, and a proof field after `prFork`: `prOrder : Path (Sum Unit Unit) (htLt prStampEnd prRelease) (inr unit)`. Edits: sections 4.1, 12 (S6), 13 (OI-27). | USER, S6 |
| 2026-11-06 | Q-S6-2 "(a) Opening proof field": `family Opening := opening (opAuc : AucID) (opParams : Params) (opCert : Certificate) (opOk : Path (Sum Unit Unit) (checkCert (prCommittee opParams) (openMsg opAuc (prRelease opParams)) opCert) (inr unit))`. `release : Opening -> SealedBids -> Bids` opens the whole list in one call. A failed `opOk` gives `REFUSE_PEEK`. P2 is DISCHARGED by the type. Edits: sections 6, 7, 12 (S6). | USER, S6 |
| 2026-11-06 | Q-S6-3 "(a) Any guest read": `sealed family Sealed (A : Type 0) := seal (sealOf : A)`. A guest program def that elims, folds or projects a sealed family gives `REFUSE_PEEK`, law-typed defs included. `REFUSE_LAW` stays for the other law-only names (decrypt, observe). The domain, where `release` is, is exempt. A build with `seal` is allowed. Edits: sections 7, 12 (S6). | USER, S6 |
| 2026-11-06 | Q-S6-4 "(a) slash decision + law": `slash : Root -> Handle -> Commitment -> EligibilityProof -> Commitment -> EligibilityProof -> Verdict` gives `valid` when both `elgVrf` checks say yes and the two commitments differ. Else it gives `invalid badProof`, or `invalid notAccepted` for equal commitments. P3 at S6 is the path law `p3Slash` on `slash`. The log entry and `replay` are S7. The `Root` argument is new (OI-7). Edits: sections 6, 12 (S6), 13. | USER, S6 |
| 2026-11-06 | Q-S6-5 "(a) Ideal proof record": `EligibilityProof := elgProof (epRoot : Root) (epHandle : Handle) (epCommit : Commitment)`. `elgVrf : Root -> Handle -> Commitment -> EligibilityProof -> Sum Unit Unit` says yes when the three match. At S8b the match becomes the Noir verifier. New open item. Edits: sections 12 (S6), 13. | USER, S6 |
| 2026-11-06 | Q-S6-6 "(a) Size tags + Hash wraps": `aucId (auTag : Size)`, `slot (soTag : Size)`; `root (rtHash : Hash)`, `handle (hdHash : Hash)`, `commitment (coHash : Hash)`; `Deposit := deposit (dpOwner : Size) (dpSecret : Hash)`, with no amount. Edits: sections 4.1, 12 (S6). | USER, S6 |
| 2026-11-06 | Q-S6-7 "(a) Verdict + Handles now": `Reason` (badCert, badProof, late, early, slashed, notAccepted, wrongHeight, malformed) and `Verdict := valid | invalid (vdWhy : Reason)`. `admit : Params -> Handles -> Root -> SealedBid -> Height -> Certificate -> Verdict`. `Handles` is the slashed set; S7 takes it from the Log. A closed `SealedBids` or `Handles` list with more than 1024 entries gives `REFUSE_BOUND` (two new bounds). Edits: sections 7, 12 (S6), 13. | USER, S6 |
| 2026-11-06 | Q-S6-8 "(a) szPair + msg words": a total injective pairing `szPair : Size -> Size -> Size` (Cantor, by fold and `szAdd`), and a kind tag so the two messages differ: `stampMsg : Commitment -> Height -> Hash` and `openMsg : AucID -> Height -> Hash`. At S8 and T2 the message is Poseidon. Edits: sections 12 (S6), 13. | USER, S6 |
| 2026-11-06 | Q-S6-9 "(a) New REFUSE_DEADLINE": a follow-up to Q-S6-1 (b). A failed `prOrder` gives `REFUSE_DEADLINE` (the stamp end is before the release). Section 7 has one new row. `prOrder` is after `prFork`, so `fork.lang` still fails at `prFork` first. Edits: sections 7, 12 (S6). | USER, S6 |
| 2026-11-07 | Q-S7-1 "(a) Indexed Entry and Log": `family Entry : Params -> Params -> Type 0` with `enAmend` (a proof that the EARLIER Params accept the amendment; it moves the Params), `enSlash` (raw slash evidence; the Params stay) and `enAdmit` (a raw bid claim; the Params stay). `family Log : Params -> Params -> Type 0 := lgNil \| lgCons`, and `append`. The ballots are inside the amendment. Releases stay outside the Log (OI-35). | USER, S7 |
| 2026-11-07 | Q-S7-2 "(a) Ballot and authorize": `Ballot := ballot (blVoter) (blTopic) (blYes)`, `Ballots := blNil \| blCons`. `authorize` is yes: at least ta yes ballots on the topic from distinct committee members. `Amendment := amendment (amTag) (amTo) (amBallots)`. The amend check does `authorize` first (else `notAccepted`), then `checkCert` on `amendMsg` with the kind tag `szS (szS sz0)` (else `badCert`), else `valid`. The S7 word is `amendCheck`, not `amend` (the DAO prelude has the word `amend`). Edits: sections 4.2, 12 (S7). | USER, S7 |
| 2026-11-07 | Q-S7-3 "(a) Total paramsAt": `paramsAt : (p q : Params) -> Log p q -> Height -> Params`. Height 0 gives p, height h + 1 gives the tail at h, and a height past the end gives q (the clamp replaces the DESIGN `Fin` bound). `Machine := Stream Params`, `machineOf` by `sCorec`. | USER, S7 |
| 2026-11-07 | Q-S7-4 "(a) replay with Handles from the Log": `Verdicts := vdNil \| vdCons`. `replay` is one elim with the motive `Handles -> Verdicts`. A valid slash entry adds its handle. `admit` judges an admit entry with the handles so far. An amend entry gives `valid`. `slashedOf` gives the handles of a log. `admit` keeps its S6 signature. OI-29 is CLOSED. P3 on the log is the path law `p3Replay`. | USER, S7 |
| 2026-11-07 | Q-S7-5 "(a) G4 and G5": G4 is `appendNilL`, `appendNilR` and `appendAssoc` (paths by induction) with closed `refl` rows. G5 holds by the type (the `enAmend` proof field reads only the earlier Params), with `paramsAt` rows and the negative row `amend-self.lang`. | USER, S7 |
| 2026-11-07 | Q-S7-6 "(a) REFUSE_FIXPOINT": the kit code `REFUSE_REC` is renamed `REFUSE_FIXPOINT` at its 2 sites (rule R3). The `LAW_FIELDS` row `Entry`, `eaOk` gives `REFUSE_FIXPOINT`: an amendment that the earlier Params do not accept is Params that authorize themselves. New test `test/check/amend-self.lang`. | USER, S7 |
| 2026-11-07 | Q-S7-7 "(a) REFUSE_CLOCK": the kit code `REFUSE_TIME` is renamed `REFUSE_CLOCK` at its 4 sites. The time words get `deadline`, `timeout` and `expires` (9 words). The hint says that time is the log height and names `Height`. New tests `time-deadline`, `time-timeout`, `time-expires`. | USER, S7 |
| 2026-11-07 | Q-S7-8 "(a) State OI-24": OI-24 is stated, with no law and no refusal. One closed eval row: ta > n - f, and `authorize` on all n - f honest yes ballots gives `inl unit`. | USER, S7 |
| 2026-11-07 | Q-S7-9 "(a) Linear szLe": `szLe` uses the linear words `szIsZ` and `szDec`, and `szLt` is below `szDec`. The S5 and S6 rows stay green. OI-34 is CLOSED. | USER, S7 |
| 2026-11-07 | Q-S7-10 "(a) Ballot bound": `BALLOT_BOUND` is 1024u, with the `LIST_BOUNDS` row `Ballots`. A closed `Ballots` value with more than 1024 ballots gives `REFUSE_BOUND`. New test `test/check/bound-ballots.lang`. The indexed `Log` has no bound (OI-36), and `Verdicts` has no bound. | USER, S7 |
| 2026-11-07 | Q-S8-1 "(a) Two commits": S8 is `Word` and its native ops, `REFUSE_WORD`, the `SwapWord` rename, the Fr and Fp field, `REFUSE_APPROX`, the C oracle tool with the field rows and the ASSUMED rows. The new row S8a is Poseidon, keccak-256, the G1 curve, the Schnorr check, the Party key and the Poseidon message words (it closes OI-25 and OI-30). S8b and S8c do not change. Each part ends in a USER commit. `elgVrf` stays ideal until S8b (OI-28). | USER, S8 |
| 2026-11-07 | Q-S8-2 "(a) Rename bag to SwapWord": only the domain family `Word` (bag words of adjacent swaps) is now `SwapWord`. Its constructors and fields keep their names. The machine type is `Word` (Q-S1-7 (a)). | USER, S8 |
| 2026-11-07 | Q-S8-3 "(a) Native uint32 value": `CORE_WORD` and `VAL_WORD` (uint32, wrapping). O(1) ops `wAdd`, `wSub`, `wMul`, `wMulHi`, `wAnd`, `wOr`, `wXor`, `wNot`, `wShl`, `wShr`, `wRotl`, `wRotr`, `wLt`, `wEq` (a compare gives `Sum Unit Unit`). Literals `0x1fw` and `31w` (`LEX_WORD_RANGE` above 0xffffffff). A guest program that names them gets `REFUSE_WORD`; only the domain file and the kit mode may. `Word` lowers to Wasm i32 ops. | USER, S8 |
| 2026-11-07 | Q-S8-4 "(a) 8 limbs, Montgomery": `Fr` and `Fp` are 8 Words, least significant first. The form is Montgomery inside (CIOS multiply) and canonical (value below the modulus) at each boundary. The curve at S8a is BN254 G1 only, type `Pt1`, affine with (0, 0) as infinity at the boundary and Jacobian inside the scalar multiply. G2 waits for the pairing (S8b). | USER, S8 |
| 2026-11-07 | Q-S8-5 "(a) circomlib t=3" (built at S8a): Poseidon is circomlib width 3 (2 inputs) on Fr, alpha 5, R_F 8, R_P 57, with the quorum-lang constants. `Hash` carries an Fr. Each message is poseidon2(tag, poseidon2(x, y)) with the kind tags 0, 1, 2; `szPair` and `szTri` go. The Merkle leaf and node encoding stay open in OI-8 for T2. | USER, S8 |
| 2026-11-07 | Q-S8-6 "(a) ratify scheme, Pt1 key" (built at S8a): `party (ptKey : Pt1)`, and `ptEq` compares canonical points. A certificate entry gains (ctR : Pt1) and (ctS : Fr). `schnorrCheck` tests s*G == R + e*P with e = keccak256(R.x, R.y, P.x, P.y, m) mod r, where m is the 32-byte big-endian Hash value. `checkCert` counts the members whose entry passes. The nonce rule is signer side, not in the prelude. | USER, S8 |
| 2026-11-07 | Q-S8-7 "(a) cryptotool + kit example": `src/crypto` is a byte copy of quorum-lang 8d1a113 (u256, bn254, keccak, poseidon). `test/cryptotool.c` builds `build/cryptotool`, which prints `FILE NAME ARGS => RESULT` rows from a fixed seed and known answers. `test/gate.sh` evaluates each row with `langc --kit eval` and prints `crypto oracle: N rows, M mismatches`. Q-S8-9 (a) moved the field rows to `test/crypto/crypto.lang` (outside the Wasm set); the Word rows stay in `examples/crypto.lang`. | USER, S8 |
| 2026-11-07 | Q-S8-8 "(a) 3 rows + ratify list": section 6 gets three ASSUMED rows (K1 Poseidon collision resistance, K2 keccak-256 as a random oracle for the challenge, K3 Schnorr EUF-CMA under discrete log on BN254 G1) and one EXTERNAL row (E1, the Word and field ops equal the C oracle). `REFUSE_APPROX` has the list `ckks`, `approx`, `approximate`, `float`, `double` (from ratify-lang 2aaaac6), checked right after `time_word` at the four `REFUSE_CLOCK` sites. Tests `approx-ckks` and `approx-float`. | USER, S8 |
| 2026-11-08 | Q-S8-9 "(a) test/crypto/crypto.lang": the field oracle rows (add, sub, mul, inv on Fr and Fp) are in the new kit file `test/crypto/crypto.lang`, outside the Wasm set. The Word rows stay in `examples/crypto.lang`. Cause: the lowering refuses `frInv` with `EVAL_DEPTH` (more than 2000 levels). S8a rows use the same file. | USER, S8 |
| 2026-11-08 | Q-S8a-1 "(a) Measure first": build the guest `Pt1`, `ptDbl`, `ptMadd` and `ptMul` first, and measure a 16-bit and a 32-bit scalar multiply under the current limits before the route is asked (Q-S8a-4). No fuel or arena change. |
| 2026-11-08 | Q-S8a-2 "(a) Bake, Montgomery": `build/cryptotool poseidon` prints the 195 round constants and the 9 MDS values (quorum-lang 8d1a113, BN254 Fr) in Montgomery form, and `domain/domain.lang` holds them as data (`psRcsFr`, `psMdsFr`). One oracle row checks perm(0, 1, 2) against the quorum-lang known answer. |
| 2026-11-08 | Q-S8a-3 "(a) Domain fixtures": the domain file exports fixed test keys (`fxKey1` to `fxKey5`) and signed certificate entries by name, made by `build/cryptotool fixtures` from fixed secret keys. The examples and the `test/check` files use these names, because a guest program cannot name a Word literal. |
| 2026-11-08 | Q-S8a-4 "(a) Native field mul": a C builtin for the Fe CIOS multiply. The guest `feMul` stays the spec, and oracle rows compare the builtin with it. |
| 2026-11-08 | Q-S8a-5 "(a) Raise cap to 64": `ENTRY_PARAMS_MAX` is 64 (`src/front/check.h`), so the curve rows stay full-equality rows. No fuel or arena change. |
| 2026-11-08 | Q-S8a-6 "(a) Builtin feMulC, lower as guest feMul, fixed 64": `feMulC md a b` (`OP_FE_MUL`, `RULE_FE_MUL`, `VIS_WORD`: a guest program gets `REFUSE_WORD`). The C CIOS is in `src/front/eval.c`, and one call charges 64 eval steps. The lowering applies the domain def `feMul` to the arguments and lowers the result, so Wasm runs the spec (`test/ir/femul.lang` compares the two paths). |
| 2026-11-08 | Q-S8a-7 "(a) Native scalar mul": `ptMulC md k p` (`OP_PT_MUL`, `RULE_PT_MUL`, `VIS_WORD`) is a C builtin for `ptMul`. The guest `ptMul` stays the spec, and oracle rows compare the two. Q-S9-4 (a) changes the Wasm route: from S9b, Wasm runs an emitted kernel (`src/wasm.c`), not the spec. Asked with the s7 numbers: one `schnorrCheck` cost 6352241 steps and 519 MiB, so a `checkCert` of 2 or more members did not fit one eval. |
| 2026-11-08 | Q-S8a-8 "(a) Kernel wEq rule": `wEq x y` gives `inr unit` when x and y have the same form, also for open words (`word_same` in `src/front/eval.c`, a bounded structural test). `feEqRefl` proves `feEq a a` is `inr unit` for an open a, and `p3Slash` uses it, so P3 stays an open law on an Fe tag. The rule is in `src/front/eval.c`, not in `check.c`, because the check only builds the Core term. |
| 2026-11-08 | Q-S8a-9 "(a) Closed-only unfolding": the sealed defs `hsMsg` and `schnorrCheck` unfold only on closed arguments. On an open argument the application stays neutral (`OP_DEF_APP`), and conversion compares it by the def and the arguments. The eval rows do not change, and the proof field `eaOk` (Q-S7-4 (a)) stays. |
| 2026-11-09 | Q-S8a-10 "(a) Memo of closed sealed applications": the machine keeps a memo of each closed sealed application (the def and the arguments). Each distinct `hsMsg` or `schnorrCheck` value is computed one time in a langc run, and the list-bound walk and the eval rows use the memo. The memo-ok rule: a sealed def whose body reaches a `LIST_BOUNDS` family gets no memo, so a memo hit hides no list from the bound check. |
| 2026-11-09 | Q-S8b-1 "(a) C pairing builtin": the pairing check is the C builtin `pairCheckC` (`VIS_WORD`). The guest tower, the Miller loop and the final exponentiation are the spec. Q-S9-4 (a) changes the Wasm route: from S9b, Wasm runs an emitted kernel (`src/wasm.c`), not the spec (OI-17). |
| 2026-11-09 | Q-S8b-2 "(a) Groth16": the verifier is Groth16 on BN254: an MSM on G1 with `ptMulC`, then one check of 4 pairs. |
| 2026-11-09 | Q-S8b-3 "(b) Real Noir proofs now": the golden proofs are real proofs of Noir circuits. |
| 2026-11-09 | Q-S8b-4 "(b) All three now": `elgVrf`, `outcomeVrf` and `shareVrf` are all built at S8b. |
| 2026-11-09 | Q-S8b-5 "(a) noir-groth16 + snarkjs": the proofs come from Noir with a Groth16 back end, and snarkjs. These are generation tools only (circomlibjs 0.1.7 too). The gate does not use them. |
| 2026-11-09 | Q-S8b-6 "(a) Golden files, offline gate": the golden files are in `test/noir/`, and the gate is offline. |
| 2026-11-09 | Q-S8b-7 "(b) Real eligibility now": the eligibility circuit is the real Alg 2 relation. The outcome and share circuits are stubs. |
| 2026-11-09 | Q-S8b-8 "(a) On-curve + G2 subgroup": `pairCheckC` and the spec check that each point is on its curve and that each G2 point is in the subgroup. |
| 2026-11-09 | Q-S8b-9 "(a) USER runs script": the USER runs the generation script once, outside the gate. The script and its tools are not in the repo. |
| 2026-11-09 | Q-S8b-10 "(a) hez ptau 14 + fixed p2": the setup is the Hermez powers of tau file of power 14 and one phase-2 contribution with fixed entropy. The keys are for tests only (OI-39). |
| 2026-11-09 | Q-S8b-11 "(a) Tagged hsMsg, depth 8": the circuit hash is hsMsg(tag, x, y) = poseidon2(tag, poseidon2(x, y)), and the Merkle depth is 8. |
| 2026-11-09 | Q-S8b-12 "(a) Fixture constants": the verification keys are domain data defs (`build/cryptotool noir` converts `verification_key.json`). The stub publics are (auction, winner handle, price) for the outcome and (auction, share index, share commitment) for a share. |
| 2026-11-09 | Q-S8b-13 "(c) Private witness (paper)": AucID is a private witness of the eligibility circuit. The statement is (root, handle, commitment), and the `elgVrf` signature does not change. OI-37 records the result. |
| 2026-11-09 | Q-S8b-14 "(a) Fifth tag": the secret commitment is C_u = hsMsg(7, rho_u, 0). The tags are 3 leaf, 4 node, 5 handle, 6 commitment and 7 secret (0, 1 and 2 are the message tags). |
| 2026-11-10 | Q-S8b-15 (a): `check_program` gives each declaration a fresh fuel, and a law field keeps the kept failure codes: `EVAL_FUEL` does not become a law refusal. |
| 2026-11-10 | Q-S8b-16 (b): cut the check-time evaluation of the spec defs: each Fp2 word takes its modulus through `mdGate2`. |
| 2026-11-10 | Q-S8b-17 (a): a second golden eligibility proof (`test/noir/elig2`): the same deposit and handle, a second bid, so a second commitment. The examples use the golden statements, and the slash example still gives `slashed`. |
| 2026-11-10 | Q-S8b-18 (a): there is no `amToFe` word. `outcomeVrf` reads the price by an inline elim and is the fifth `Amount` reader. |
| 2026-11-10 | Q-S8b-19 (a): `EVAL_FUEL_STEPS` goes from 20000000 to 40000000: with the golden statements, `replayAll` in `examples/log.lang` replays an amend, a slash and an admit. |
| 2026-11-10 | Q-S8b-20 (a): `test/gate.sh` runs `build/cryptotool noir` on the 4 golden dirs and prints `noir: 4 golden proofs passed`. |
| 2026-11-10 | Q-S8c-2 "Words only (Recommended)": the ChaCha20 key is the seed as 8 Words, the nonce is (stream tag, 0, 0), the counter is the block index, and the output is the 16 Words of the block (`sdExpand`). There is no field sampler. |
| 2026-11-10 | Q-S8c-3 "Domain Seed, kit rows (Recommended)": `Seed` is a domain family and the ChaCha20 rows are kit rows (`test/crypto/chacha.lang`). The checker, the lowering and the Wasm entry do not change. |
| 2026-11-10 | Q-S8c-4 "n-of-n attestations (Recommended)": the MPC output check is `outcomeAtt`. Each member signs the hash of (tag, AucID, winner handle, price), and the check needs the signatures of all n members. design/DESIGN.md line 38 says "t attestations": for the MPC output this ruling makes it n (OI-42). |
| 2026-11-10 | Q-S8c-5 "One commit (Recommended)": S8c is one commit. Q-S8c-1 was not asked: ChaCha20 is a guest def, and there is no C builtin for it. |
| 2026-11-11 | Q-S9-5 "(a) Three slices (Recommended)": S9a = the kernel lowering (run-time elim, bounded walk, input ABI, Amount word) with `outcome` as the first entry, no crypto. S9b = admit, slash, release, authorize, amendCheck (the crypto prelude in Wasm). S9c = paramsAt and replay (the Log). One commit for each. Q-S9-4 (the pairing and the heavy prelude in Wasm) and the entry name (`amend` or `amendCheck`) were not asked; S9b asks them. |
| 2026-11-11 | Q-S9-1 "(a) Exported memory + host region (Recommended)": the module exports its memory; the host writes each list in a fixed layout (a count word, then the elements) in a region below the heap, and the entry takes scalars. |
| 2026-11-11 | Q-S9-2 "(a) One i64 word (Recommended)": `Amount` is one unsigned 64-bit word at run time, unsigned compares, each bit pattern is a valid Amount; the four ops become word ops in the lowering; the unary defs stay the spec for the laws. |
| 2026-11-11 | Q-S9-3 "(a) 1024 each, status value (Recommended)": each list input has the 1024 bound of the checker, the Log gets 1024 too; above a bound the entry returns a status value (tranche-lang Q-S3-22 (a)), no trap, no clamp. |
| 2026-11-11 | Q-S9-6 "(a) Status + out words (Recommended)": the entry returns only a status: 0 = ok, 1 = a list count above 1024. The result goes to fixed out words at the start of the host region: word 0 = the constructor tag (0 noSale, 1 sale), word 1 = the winner index, word 2 = the price. One rule for all later entries. One new IR store statement. The winner index `Size` is one word in the lowering (as permit-lang Q-S8-9 (a)). |
| 2026-11-11 | Q-S9-7 "(a) Kit wrapper file (Recommended)": a new kit file (`domain/t1.lang`) has one wrapper def for each T1 entry. S9a adds `outcomeT1 : Flag -> Amount -> Bids -> Outcome` (flag 0 = firstPrice, 1 = secondPrice). The kernel gets two new parameter kinds only: `Amount` = one i64, and a bounded list family = the host region. The Wasm export is the wrapper name. |
| 2026-11-11 | Q-S9-8 "(a) Edit old run-wasm.mjs (Recommended)": a memory-write and out-word read form in the old node runner, a list argument form in `langc eval`, and a new rows section in the old test/gate.sh. No new harness file. |
| 2026-11-11 | Q-S9-39 (a): the lowering refuses (`REFUSE_LOWER`, one diag) an entry named `memory` only when the module has a host-form entry. A module with no host-form entry keeps `def memory`. No old module changes bytes; the export name `memory` stays. |
| 2026-11-11 | Q-S9-4 "(a) Emitted kernels (Recommended)": each primitive (Poseidon, Keccak-256, G1 add and mul, the pairing check) is a C builtin in the evaluator and an internal Wasm function that `src/wasm.c` emits. The guest defs stay the spec; oracle rows tie the C to the spec. This changes Q-S8a-7 (a) and Q-S8b-1 (a). The kernels use a fixed scratch area with no static heap growth. (USER, S9b s1) |
| 2026-11-11 | Q-S9-9 "(b) All five in S9b": admit, slash, release, authorize and amendCheck in one S9b commit, as Q-S9-5 (a) says. Not the recommendation ("(a) Pairing in a later slice"). (USER, S9b s1) |
| 2026-11-11 | Q-S9-10 "(a) amendCheckT1 (Recommended)": the wrapper and the Wasm export are `amendCheckT1`. The T1 list of section 8.2 says `amendCheck`. (USER, S9b s1) |
| 2026-11-11 | Q-S9-11 "(b) Do it in S9b": `src/front/eval.c` skips an `ih` that the step does not use, and the eval Amount limit goes up from 16. Not the recommendation ("(a) Keep it open"). The S9b s7 measure gave a composed limit of 498 (`EVAL_DEPTH` at 499); the USER ruling (b) of s7 sets `EVAL_AMOUNT_MAX` to 256. (USER, S9b s1 and s7) |
| 2026-11-12 | Q-S9b-1 "(a) Wrapper re-checks (Recommended)": each T1 wrapper runs a guest decision of its laws on the run-time inputs: G1 (distinct members, f < t), G2 (t + f <= n), G3 (n + f < ta + ta) and the deadline order (`prStampEnd < prRelease`) on each Params or Committee. `releaseT1` also runs `checkCert` of `openMsg` at `prRelease` (P2). When a law fails, the entry gives the status 2 before the entry body runs. Not selected: "(b) Trusted host input", "(c) Re-check P2 only". (USER, S9b s2) |
| 2026-11-12 | Q-S9b-2 "(a) Fixed slots (Recommended)": the S9b entries take no scalar parameters. Each parameter, in binder order, has a fixed slot in the host region: a record = its leaf words; a list = a count word + 1024 elements of fixed word size, also inside a record. Results: `Verdict` = 2 out words (tag, reason), the authorize flag = 1 word, the release `Bids` = an out-list slot (count + 1024 words). The heap base moves past the slots. `outcomeT1` keeps the S9a form. This extends Q-S9-1 (a) and Q-S9-6 (a). Not selected: "(b) One serialized stream", "(c) Flatten + 1-word lists". (USER, S9b s2) |
| 2026-11-12 | Q-S9b-u2-1 "(a) C in eval.c, any consts (Recommended)": `src/front/eval.c` computes `keccakFC` and `poseidonPermC` in C for any constant list. `src/crypto` is not linked into `langc`; `build/cryptotool` stays the independent known-answer oracle. This replaces the S9b s2 link note. (USER, S9b s8) |
| 2026-11-12 | Q-S9b-u2-2 "Switch callers (Recommended)": `kcHash160` calls `keccakFC` and `poseidon2` calls `poseidonPermC`. `keccakF` and `poseidonPerm` stay the spec. (USER, S9b s8) |
| 2026-11-12 | Q-S9b-u3a-1 "Top of memory (Recommended)": the kernel scratch is a fixed area above the largest heap bound (4096 bytes). Only a module with a kernel gets these pages. The heap bases, the host ABI and the bytes of a module with no kernel do not change. (USER, S9b s15) |
| 2026-11-12 | Q-S9b-u3a-2 "Two units (Recommended)": u3a1 = the kernel route, Fe, `keccakFC` and `poseidonPermC`; u3a2 = G1 (`ptMulC`). (USER, S9b s15) |
| 2026-11-12 | Q-S9b-u3a-3 "node + wasmtime (Recommended)": the gate runs the kernel rows through node and wasmtime and compares both with `langc eval`. The old rows stay node only. (USER, S9b s15) |
| 2026-11-12 | Gate MK1 (USER ruling (2) of s22) "Add a feMulC row": the gate gets `feMulC` rows with inputs that make the Montgomery result >= m. Thus `fe_mul` kills the mutant MK1 directly. Then the MK1 mutation check and the gate run again with the new counts. (USER, S9b s22) |
| 2026-11-12 | Gate CPU (USER ruling of s26): the gate run of u3a1 is for correctness only. The gate rc and the cmp rc decide u3a1. The CPU of that run is a number from a loaded machine. The clean CPU re-measure (USER ruling (1) of s22) stays open for a quiet machine and does not block the next unit. The 2026-11-14 Gate CPU row closes it. (USER, S9b s26) |
| 2026-11-14 | Q-S9b-u3b-1 "64 KiB, pairing only (Recommended)": the scratch is 65536 bytes only in a module with the pairing kernel. Other modules keep 4096 bytes and their bytes. (USER, S9b s33) |
| 2026-11-14 | Q-S9b-u3b-2 "One unit, W1 in steps (Recommended)": one u3b unit: the tower, then the Miller loop and the G1 and G2 checks, then the final exponentiation and the `pairCheckC` arm. (USER, S9b s33) |
| 2026-11-14 | Q-S9b-u3b-3 "EIP-197 + g16, 1 case each (Recommended)": the 6 EIP-197 vectors, pcYes, pcNo and one g16 row, measured first. The measured gate add (130.7 s CPU) was above the 105 s limit, so Q-S9b-u3b-7 was asked. (USER, S9b s33) |
| 2026-11-14 | Q-S9b-u3b-4 "Guard, fail closed (Recommended)": the pairing kernel compares the md modulus limbs and n0 with BN_P and BN_N0; a mismatch returns `inl` (no). `langc eval` gives an internal error there, so no differential row has it. (USER, S9b s33) |
| 2026-11-14 | Q-S9b-u3b-5 (a) (default): `builtin_spec` and its comment are deleted from `src/front/lower.c`, because no caller remains. (default, S9b s38) |
| 2026-11-14 | Q-S9b-u3b-6 (a) (default): each pairing row has one Word parameter a (8 cases). Limb 0 of the first G1 x is `wAdd a L0`, and the case a = 0 is the vector. (default, S9b s39) |
| 2026-11-14 | Q-S9b-u3b-7 "(b)": the pairing rows are in their own file `test/ir/pairing.lang`; `test/ir/kernel.lang` keeps the other kernel rows. The gate add after the split is 24.52 s CPU. (USER, S9b s40) |
| 2026-11-14 | Gate CPU: the s41 run (941.6 s of children CPU at load 27 to 29, below the 1050 s budget) closes the clean re-measure of the s22 ruling. The number of record is 941.6 s. (USER, S9b s42) |
| 2026-11-15 | Q-S9b-u4-1 "Sum Unit R (Recommended)": a T1 wrapper with a law has the result `Sum Unit R`. `inl unit` (a law fails) gives the status 2 with no out word; `inr r` gives the status 0 with the out form of r. (USER, S9b s44) |
| 2026-11-15 | Q-S9b-u4-2 "No new kernel (Recommended)": the guest `g16Verify` lowers on the `ptMulC` and `pairCheckC` kernels. (USER, S9b s44) |
| 2026-11-15 | Q-S9b-u4-3 "1024, measure first (Recommended)" (OI-26): each list keeps the bound 1024 (Q-S9-3 (a)). The measure stopped: a `checkCert` of 1024 entries needs about 62 times `IR_HEAP_WORDS_MAX`, which gave DEC-11 and DEC-12. (USER, S9b s44) |
| 2026-11-15 | Q-S9b-u4-4 "Split, hand build (Recommended)": u4a = the fixed-slot entry form with the status 1 and 2; u4b = the `g16Verify` lowering and the eval argument text. (USER, S9b s44) |
| 2026-11-15 | Q-S9b-u4a-1 "Cell = all head fields (Recommended)": a list cell is the slots of each cons field before the tail, in order. A Certificate cell is 40 words. (USER, S9b s45) |
| 2026-11-15 | Q-S9b-u4a-2 "Sealed A = slots of A (Recommended)": `Sealed A` has the slots of A, for the Sealed family only. (USER, S9b s45) |
| 2026-11-15 | Q-S9b-u4a-3 "LIST_BOUNDS row (Recommended)": `Certificate` gets a `LIST_BOUNDS` row with the bound 1024. A closed Certificate with more than 1024 entries gives `REFUSE_BOUND` (`test/check/bound-cert.lang`). (USER, S9b s46) |
| 2026-11-25 | Q-S9b-u4b-1 "(b)": the emit in `src/wasm.c` reuses locals, so `slashT1` stays below `WASM_LOCALS_MAX` (50000). A larger limit alone fails: `wasm-validate` and the Wasm JS API refuse a function with more than 50000 declared locals (DEC-13). (USER, S9b s71) |
| 2026-11-26 | Q-S9b-u5-1 "szAdd word add (Recommended)": `szAdd` of two run-time Size words lowers to one `i64` add (`src/front/lower.c`). (USER, S9b s85) |
| 2026-11-26 | Q-S9b-u5-2 "Both p and amTo (Recommended)": `amendCheckT1` checks the laws of p and of `amTo a`. (USER, S9b s85) |
| 2026-11-26 | Q-S9b-u5-3 "Plain Verdict (Recommended)": `slashT1` returns a plain `Verdict`, with the status 0 only. (USER, S9b s85) |
| 2026-11-26 | Q-S9b-u5-4 "u5a + u5b (Recommended)": u5a = the `szAdd` lowering and the 5 wrappers in `domain/t1.lang`; u5b = the differential, status 2, no-trap and heap rows and the gate. (USER, S9b s85) |
| 2026-11-26 | Q-S9b-u5b-1 (a) (default): a slot entry has an eval leg and a node leg only, with no wasmtime leg. (default, S9b s92) |
| 2026-11-26 | Q-S9b-u5b-2 "(c) then (b)": the node leg of the T1 rows runs Liftoff only (`--liftoff --no-wasm-tier-up`) below the 4 GB limit. The `admitT1` node leg runs on its own module (the admitT1 entry only). (USER, S9b s91) |
| 2026-11-27 | Q-S9b-u5b-3 "(a)": `MODULE_MAX` in `test/notraptool.c` is 1 << 23 (8 MiB). The module of `domain/t1.lang` has 4090874 bytes. (USER, S9b s94) |
| 2026-11-29 | Q-S9b-u5b-4 "(a)": the gate drops the grid cases of each entry whose ir head has `slot bytes`. The T1 D rows test these entries. (USER, S9b s95) |
| 2026-11-29 | Q-S9b-u6-1 (a) (default): the S9b mutation check runs the 31 earlier mutants again on the final tree, plus the new u6 mutants. (default, S9b s96) |
| 2026-11-29 | Q-S9b-u6-2 (a) (default): the gate has the fixed-want row `eval pairing.lang g16E 0w = 1` (`test/gate.sh`), which kills the mutant MG1. (default, S9b s97) |
| 2026-11-29 | Q-S9b-u6-3 (a) (default): no guest fold has an unused `ih`, so the mutant AM2 is a recorded survivor. (default, S9b s96) |
| 2026-11-29 | Q-S9b-u6-4 (a) (default): `test/ir/slot.lang` has the probe entries pSb and pBl, each with a D row at the count 1025 (the status 1), for SealedBids and Ballots. (default, S9b s99) |
| 2026-11-29 | Q-S9b-u6-5 (a) (default): the 12 kernel mutants run a gate block with only `test/ir/kernel.lang` and `test/ir/pairing.lang` in the Wasm loop. (default, S9b s100) |
| 2026-11-29 | Q-S9c-1 "(a) Step entry (Recommended)": one T1 call for each log entry. The host keeps the state (the current Params, the slashed Handles) between calls. The fold is host code in `gaveld` (S10). The kernel does not bound the log. (USER, S9c s1) |
| 2026-11-29 | Q-S9c-2 "(a) Status 2 (Recommended)": an amend entry runs `amendCheck`. A result that is not `valid` is a failed law: `inl unit`, status 2, no out word. (USER, S9c s1) |
| 2026-11-29 | Q-S9c-3 "(a) Thread it (Recommended)": the host gives the first Params only. Each amend entry gives the next Params (`eaTo`). Slash and admit entries hold no Params. (USER, S9c s1) |
| 2026-11-29 | Q-S9c-4 "(b) Params word group": the `paramsAt` entry writes a Params into the out region. Q-S9c-9 (a) replaces the placement. (USER, S9c s1) |
| 2026-11-29 | Q-S9c-5 (a) (default): the step form has no log list, so the kernel has no log bound and no `Verdicts` list result. `Handles` and `Members` keep the bound 1024 (status 1 above it). OI-36 changes. (default, S9c s1) |
| 2026-11-29 | Q-S9c-6 (a) (default): the names `paramsAtT1` (the Params step) and `replayT1` (the verdict step). `admitT1` stays the admit step. (default, S9c s1) |
| 2026-11-29 | Q-S9c-7 "(a) Amend step out (Recommended)": `paramsAtT1` takes the Params at height h and the fields of entry h, and gives the Params at height h + 1. An amend entry runs `amendCheck` (status 2 on a failure) and gives `eaTo`. A slash or admit entry gives the current Params again. The host stores only what the kernel gave. (USER, S9c s1) |
| 2026-11-29 | Q-S9c-8 "(a) Kernel gives them (Recommended)": `replayT1` is the slash step. The kernel writes the verdict and the next Handles. (USER, S9c s2) |
| 2026-11-29 | O-s1-1 "(a) Refusal in u1 (Recommended)": a program def with a slot parameter and a result with no out form is a named refusal with rc not 0 in the kit modes abi, ir and build. Q-S9c-12 (a) narrows it. (USER, S9c s2) |
| 2026-11-29 | Q-S9c-9 "(a) Slot image (Recommended)": the kernel writes the result Params in the layout of a Params parameter (16393 words) at byte 64 + 8 * S. The host copies 131144 bytes into the Params slot of the next call. One writer serves each family with a slot form (the Handles too). The 8 out words are not used. (USER, S9c s2) |
| 2026-11-29 | Q-S9c-10 "(a) Edit the old reader (Recommended)": a call word `mem:B:N` in `test/run-wasm.mjs` prints N words from byte B after the out words. `langc --kit eval` prints the same words, so a D row compares the two writers. (USER, S9c s2) |
| 2026-11-30 | Q-S9c-12 "(a) Narrow rule (Recommended)": the refusal of O-s1-1 applies only when the result (after the `Sum Unit` peel) is a Sum or a family that is not a word family. A Path, Word, Nat, Flag, Unit or word family result stays a helper def with no message. This also rules Q-S9c-11 (a): `pCcount` stays no entry. (USER, S9c s5) |
| 2026-11-30 | Q-S9c-13 "(a)": one new slot row writes words that are not 0 into the unused image cells. (USER, S9c s8) |
| 2026-11-30 | Q-S9c-14: that row is a G row (node against a fixed WANT, no eval call, no harness change). (USER, S9c s8) |
| 2026-12-01 | Q-S9c-16 (a) (default, OPEN with the USER): no new rows for the 6 kit mutants (P3, P5, P6, P7, R3, R4) that die only by the IR head row. (default, S9c s17) |
| 2026-12-01 | Q-S10-1 "(a) Accept as base": S10 starts on 36b1bd6 (tree 4af3fed4). The flag-0 note is a `gaveld` rule: fill the `a` and `c` slots well formed. (USER, S10 s1) |
| 2026-12-01 | Q-S10-2 "(a) Copy ratify engine": `host/engine.c`, `host/engine.h`, `host/wasmread.c` and `host/wasmread.h` copy ratify-lang 08cfe5d `host/` (ratify Q-S10-3 (a)), plus the gavel delta: `I64_AND`, `I64_XOR`, `I64_SHL`, `I64_SHR_U`, the slot region, and the T1 module and memory bounds. (USER, S10 s1) |
| 2026-12-01 | Q-S10-3 "(a) Hex text records": one text file per case and one line per record (`KIND`, then hex fields). `gaveld` prints one verdict line per entry. A parse failure gives `- invalid malformed` before any module call. (USER, S10 s1) |
| 2026-12-01 | Q-S10-4 "(a) Three units, one commit": U1 the engine (`host/`, `test/enginetool.c`, load refusals, engine against node rows); U2 `gaveld` replay mode (fold, image copy, verdict lines); U3 the demo D1 to D8, the docs and the close. Each unit has its own serial gate; one USER commit at the close. (USER, S10 s1) |
| 2026-12-01 | Q-S10-5 "(a) 1 row per entry (Recommended)": the U1 engine rows are 8 rows, one for each of the 8 T1 entries. The rest of the gate CPU budget goes to the `gaveld` and demo rows. (USER, S10 s3) |
| 2026-12-01 | Q-S10-6 "(a) Compact slot words (Recommended)": one line per log entry with kinds `params` (first line: the start `p`), `amend`, `slash` and `admit`. Q-S10-13 (a) replaces dense padding with sparse `B:H,...` groups at absolute bases; Q-S10-18 (a) adds standalone `release` and `outcome`. (USER, S10 s3) |
| 2026-12-01 | Q-S10-7 "(a) cryptotool demo, 2 bidders (Recommended)": 2 bidders (A and B) using the 2 golden Noir proofs, with no new Noir run. Q-S10-19 (a) replaces the C `cryptotool demo DIR` generator with the probe plus `demo.py` method (and D7 needs no new certificate, OI-46). (USER, S10 s3) |
| 2026-12-01 | Q-S10-8 "(a) N KIND VERDICT (Recommended)": one line per entry: 1-based index, kind, then `valid`, `invalid REASON`, `stop` (amend status 2; `gaveld` stops after it) or `refused` (status 1, or status 2 on admit and release). A bad case file gives `- invalid malformed`, exit 0, with no module call. (USER, S10 s3) |
| 2026-12-01 | Q-S10-9 "(a) CC -O2": build `build/enginetool` and `build/gaveld` with `$(CC) -std=c99 -O2 -Wall -Werror` so the interpreter runs fit the gate CPU budget (`tcc` is too slow on `replayT1`). (USER, S10 s4) |
| 2026-12-01 | Q-S10-10 "(a) slashT1 G row": add the golden T1 row `G|slashT1 out:2|0 1 5` (zero slots) to `test/ir/t1-rows.txt` as the `slashT1` engine row. (USER, S10 s4) |
| 2026-12-01 | Q-S10-11 "(a) Keep import code": keep `load_imports` and `call_host` in `host/engine.c`, pass a `NULL` binding, and test `unbound import` in the engine refusal rows. (USER, S10 s4) |
| 2026-12-01 | Q-S10-12 "(a) replayT1 row 50": the `replayT1` engine row is row 50 of `test/ir/t1-rows.txt` (the first D row). (USER, S10 s4) |
| 2026-12-01 | Q-S10-13 "(a) Sparse groups": case lines carry sparse `B:H,...` groups at absolute byte bases inside the field span of the kind (and relative to the Params image for `params`), replacing the dense padding text of Q-S10-6 (a). (USER, S10 s6) |
| 2026-12-01 | Q-S10-14 "(a) Image probe": derive the `gaveld` closed-log case words from `examples/log.lang` by `langc --kit eval` of image entries, checked against a control row. (USER, S10 s6) |
| 2026-12-01 | Q-S10-15 "(a) Refused continues": status 1 on any step, and status 2 on `admit` (and `release`, Q-S10-18 (a)), prints `N KIND refused` and the fold goes on without changing state. (USER, S10 s6) |
| 2026-12-01 | Q-S10-16 "(a) No start check": `gaveld` does not run a `paramsAtT1` flag-0 check on the start `params` record before the fold. (USER, S10 s6) |
| 2026-12-01 | Q-S10-17 "(a) Trimmed probe file": remove the `Path` proof defs from the scratch probe copy of `examples/log.lang` so `langc --kit eval` of the image entries stays under `EVAL_FUEL`. (USER, S10 s7) |
| 2026-12-02 | Q-S10-18 "(a) Standalone release and outcome": add two standalone `gaveld` record kinds, `release` (`releaseT1`, status 0 `valid`, status 2 `refused`) and `outcome` (`outcomeT1`, 2 decimal call args `FLAG RESERVE`, prints `N outcome W0 W1 W2`), that change no state. (USER, S10 s11) |
| 2026-12-02 | Q-S10-19 "(a) No C generator": build `test/demo/D1.txt` to `D8.txt` and their `.want` files with the u4 probe method plus `demo.py`, with no C `cryptotool demo DIR` mode (superseding the generator part of Q-S10-7 (a)). (USER, S10 s11) |
| 2026-12-02 | Q-S10-20 "(a) D3 bidA with proofB": D3 (bad eligibility proof) uses `bidA` with `proofB`, giving `1 admit invalid badProof`. (USER, S10 s11) |
| 2026-12-02 | Q-S10-21 "(a) Main loop build": run the u5 demo build in the main loop by hand. (USER, S10 s11) |
| 2026-12-02 | Q-S10-22 "(a) D5 splice": D5 (early release) splices `imOpA` words 1 to 16394 (`auc` and `Params`) with the plain `certE` image (40961 words, keys 2 to 4 at height 1) because the guest type refuses an early `Opening`; the `gaveld` hand run sets the want (`1 release refused`). (USER, S10 s12) |
| 2026-12-02 | Q-S10-23 "(a) Document only (Recommended)": keep `E5`, `G3` and `G6` as documented u6 mutant survivors in the u7 docs, with no new test cases and no gate count change (same as Q-S9c-16 (a)). (USER, S10 s16) |
| 2026-12-02 | Q-S11-1 "(a) langc report": `langc [--kit] report PROG` (ratify-lang S11 form) writes the facts of the closed defs of PROG; the verdict at height h comes from evaluating `replay` on each closed Log. `gaveld` does not change (no `gaveld --json`). (USER, S11 s1) |
| 2026-12-02 | Q-S11-2 "(a) Port ratify JCS": copy ratify-lang 08cfe5d `src/jsonout.c`, `host/jsonin.c`, `host/jcs.c` (RFC 8785 round trip per line, JSON Lines, `"gavel":1` + `kind`), plus `test/jsontool.c` (5 escape rows) and `test/reporttool.c` (2 write-error rows). (USER, S11 s1) |
| 2026-12-02 | Q-S11-3 "(a) Full ratify-style set": `program` (line counts, section 6 law counts 10/13/2/6 of 31 from a constant table, leak notes OI-10 and OI-14), `params` for each closed `Params` (rule, reserve, n, t, f, ta, G1/G2/G3 margins, slot, stamp end, release), `outcome` for each closed `Outcome` (winner, price or noSale), `log` + `height` lines (`paramsAt h` margins + `replay` verdict at h); 5 rows in `test/report/`. (USER, S11 s1) |
| 2026-12-02 | Q-S11-4 "(a) 1080 s budget": raise the gate children-CPU budget from 1050 s to 1080 s (a 30 s S11 allowance). Measure the S11 block alone with `/usr/bin/time -l` (< 10 s; measured 1.05 s real, 0.98 s CPU, 201 MiB RSS in s4; full u4 gate measured 816.7 s CPU in s5). (USER, S11 s1) |
| 2026-12-02 | Q-S11-5 "(a) outcome result": `outcome` has `"result":"sale"` or `"noSale"`; `winner` and `price` appear only on a sale. (USER, S11 s3) |
| 2026-12-02 | Q-S11-6 "(a) height verdict": `height` h >= 1 has `entry` (`"amend"`, `"slash"` or `"admit"`), `verdict` (`"valid"` or `"invalid"`) and `reason` (the `Reason` ctor name) only when invalid. (USER, S11 s3) |
| 2026-12-02 | Q-S11-7 "(a) height params": `height` lines carry all `params` keys of `paramsAt h`, without `name` (ratify form). (USER, S11 s3) |
| 2026-12-02 | Q-S11-8 "(a) program leaks": `program` carries `"leaks":["OI-10","OI-14"]`; the text is in `docs/REPORT-JSON.md`. (USER, S11 s3) |
| 2026-12-02 | Q-S12-1 "(a) langc [--kit] noir PROG (ratify-lang S13 lib form)": emit one Noir library module (`lib.nr`) to stdout with globals from closed `Params` defs plus relation fns; `REFUSE_NOIR` on name clash or `u32` range overflow; `noir/` packages import it; S8b `test/noir/{elig,elig2,outcome,share}` untouched. (USER, S12 s1) |
| 2026-12-02 | Q-S12-2 "(a) All 3 relations in S12": `r_elig`, `r_outcome` and `r_share`; `r_share` parameterized over TFHE LWE `N`, `q`, `bnd` with test defaults until S13 fixes OI-16. (USER, S12 s1) |
| 2026-12-02 | Q-S12-3 "(a) Bytes-only offline gate": gate compares bytes only (goldens, refusal, `lib.nr` equality, IO failure, `cryptotool noirkat` KATs) next to S8b `noir: 4 golden proofs passed` (ratify-lang Q-S13-4 (a)); local `nargo 1.0.0` (check/test/execute/info) and emitter mutants run outside the gate. (USER, S12 s1) |
| 2026-12-02 | Q-S12-4 "(a) Keep 1080 s budget": keep the 1080 s full-gate children-CPU budget (S11 close 944.7 s); measure the S12 block alone under `/usr/bin/time -l` (< 10 s CPU; measured 1.29 s CPU in s3; full u4 gate 853.2 s CPU in s5; u7 close gate 1113.3 s CPU under two concurrent gates in s7, cause not measured, USER accepted). (USER, S12 s1) |
| 2026-12-02 | Q-S12-5 "(a) 4th public bids_cm": `r_outcome` binds bids via a hash chain of `(handle_i, amount_i)` seeded by `auc_id` under tag 8; `noir/outcome` exposes 4 publics (`auc_id`, `winner`, `price`, `bids_cm`) while guest `outcomeVrf` keeps 3 publics (recorded as OI-47 per Q-S12-9 (a)); Z4 note added; section 6 claim counts 10/13/2/6 unchanged. (USER, S12 s2) |
| 2026-12-02 | Q-S12-6 "(a) noSale = winner 0, price 0": `r_outcome` forces `winner = 0, price = 0` when `count = 0` or every bid is below `reserve` (OI-44 note). (USER, S12 s2) |
| 2026-12-02 | Q-S12-7 "(a) r_share folds all into share_cm": `d = <a, s> + e - k' q` with centered noise `|e| <= bnd` and `k = wrap + 1`; `(auc_id, idx, key_cm, ct_cm, d)` folded into `share_cm`; tags 10 (`share`), 11 (`key`), 12 (`ct`); defaults `LWE_N = 8`, `LWE_Q = 2^32`, `LWE_B = 2^10` (OI-16). (USER, S12 s2) |
| 2026-12-02 | Q-S12-8 "(a) RULE/RESERVE/N/T globals per Params def": emit `RULE_<P>: u8`, `RESERVE_<P>: u64`, `N_<P>: u32`, `T_<P>: u32` per closed `Params` definition. (USER, S12 s2) |
| 2026-12-03 | Q-S12-9 "(a) Renumber S12 bids_cm OI to OI-47 and patch comments": `docs/PLAN.md` already has `OI-45` (S8c) and `OI-46` (S10); number the `noir/outcome` 4-public gap `OI-47` in docs and update the comment `OI-45` to `OI-47` in `src/front/noir.c`, `noir/gavel/src/lib.nr`, `test/noir/auction.nr` and `test/noir/none.nr`. (USER, S12 s7) |
| 2026-12-04 | Q-S14-1 "(a) langc bristol CLI and REFUSE_BRISTOL": `langc [--kit] bristol PROG [--kind auction\|tally] [--params NAME] [--bids M] [--bits W]` writes one Bristol Fashion text circuit to stdout (`auction` default, `M` in `2..1024` default `8`, `W` in `1..64` default `16`; `--bids`/`--bits` exit `2` with `--kind tally`; omitting `--params` succeeds iff `PROG` defines 1 closed `Params`); `REFUSE_BRISTOL` (exit `1`, 0 stdout bytes) on missing/ambiguous `Params`, reserve overflow, invalid `n`/`ta`, or `gate_count > 65536`; section 7 updated with `REFUSE_DEPTH` and `REFUSE_BRISTOL` to 16 codes. (USER, S14 s1) |
| 2026-12-04 | Q-S14-2 "(a) Standard Bristol Fashion Free-XOR format": KU Leuven 4-line header (`num_gates num_wires`, input widths, output widths, blank line), `{AND, XOR, INV}` only, auction I/O matching T3 wire order (`M` x `W+1` in, `3 1 clog2(M) W` out), tally I/O (`n` x `1` in, `1 1` out for `sum >= ta` with zero count leakage), strict topological wire IDs `inputs + g` with outputs on the final tail wires via lazy `zero = XOR(0, 0)` and free `XOR`/`INV`. (USER, S14 s1) |
| 2026-12-04 | Q-S14-3 "(a) Dedicated Free-XOR builder in src/front/bristol.{h,c}": share `report_params` and T3 auction semantics (A4 lowest-index tie-break, `noSale = (0, 0, 0)`, `secondPrice = max(sec, reserve)`) without modifying `src/front/tfhe.c`; 1-AND-per-bit Kolesnikov-Schneider comparator, 1-AND-per-bit Free-XOR mux, and `(n - hw(n))`-AND column-compression popcount for tally. (USER, S14 s1) |
| 2026-12-04 | Q-S14-4 "(b) bristoltool structural + exhaustive (inputs <= 12) only": `build/bristoltool` (`test/bristoltool.c`, `tcc` + `check-clang`) runs strict format/DAG verification on all circuits and 64-way bit-parallel exhaustive simulation only when `inputs <= 12`, with no random/edge generator on large circuits and no negative parser-test rows in `test/gate.sh`. (USER, S14 s1) |
| 2026-12-04 | Q-S14-5 "(a) Keep OI-47 and OI-31 open in S14": `OI-47` stays open (T4 does not touch guest `outcomeVrf` or S8b test keys `OI-39`); `OI-31` stays open with wording updated from "until S14" to "until S14b" (S14 exports T4 circuits; S14b adds the WRK party program and share types). (USER, S14 s1) |
| 2026-12-04 | Q-S14-6 "(a) Keep 1080 s budget and 10/13/2/6 claim counts": keep the 1080 s full-gate CPU budget, target `< 10 s` CPU for the S14 solo block, keep section 6 counts at 10/13/2/6 (`M1` stays `ASSUMED`, `src/front/report.c` and `test/report/*.json` unchanged), and add `docs/BRISTOL-CIRCUIT.md`. (USER, S14 s1) |
| 2026-12-04 | Q-S14-7 "(a) Accept V4": the u5 survivor `V4` (the `out != want_out \|\| a >= out \|\| b >= out` check of `parse_gate_2in` in `test/bristoltool.c` disabled) is a documented consequence of Q-S14-4 (b): `test/gate.sh` has no negative parser rows. No src or test edit; u4 stays valid. (USER, S14 s7) |
| 2026-12-04 | Q-S14-8 "(a) Add OI-48": the committee arena limit (`n = 512` and `n = 1024` exit 1 with `langc: OOM: com: the arena limit is reached` under `langc --kit bristol`, while `n = 256` passes) becomes `OI-48` in section 13, with notes in `docs/BRISTOL-CIRCUIT.md` and `docs/STATUS.md`. (USER, S14 s7) |
| 2026-12-04 | Q-S14b-1 "(a) Dedicated domain/wrk.lang module": compile `domain/wrk.lang` separately (`t1r.wasm` untouched) with pure per-step functional entries for all 5 WRK stages and explicit `WrkCode` error values (never traps). (USER, S14b s1) |
| 2026-12-04 | Q-S14b-2 "(a) Reuse existing kernels (zero src/wasm.c changes)": Chou-Orlandi Base OT on BN254 G1 (`ptMulC`, precomputed `a^2*G`) + `keccakFC`, KOS15 COT (`sdExpand` ChaCha20 PRG + `32x32` tiled transpose + `GF(2^128)` check), domain-separated Keccak-256 (`keccakFC`) garbling/TCCR/commit, ChaCha20 (`sdExpand`) PRF/seed. Closes `OI-15`. (USER, S14b s1) |
| 2026-12-04 | Q-S14b-3 "(a) Dishonest majority n in 2..8, B = 3, zero host crypto": up to `n - 1` corrupt (`OI-14` abort), `2 <= n <= 8` with flat `PeerBlocks`, configurable bucket size `B` (default `3`), host-parsed S14 Bristol Fashion `{AND, XOR, INV}` circuits with zero crypto in host. (USER, S14b s1) |
| 2026-12-04 | Q-S14b-4 "(a) Explicit Seed slot input, zero Wasm imports": 8-`Word` (32 B) `Seed` expanded via domain-separated `sdExpand`; S14b `build/wrktool` uses deterministic test seeds by default (`--seed HEX` override), S14c `gaveld` passes `getentropy(32)` (`OI-41` updated). (USER, S14b s1) |
| 2026-12-04 | Q-S14b-5 "(a) Keep Sealed untouched for T1, add WRK share types": keep `Sealed` unchanged for T1 replay (`release`, `REFUSE_PEEK`, `test/gaveld/*`, `test/demo/*`); add concrete WRK share types (`Block128`, `PeerBlocks`, `ABit`, `ATriple`, `GarbledRow`, `GarbledGate`, `WrkWire`) in `domain/domain.lang`; close `OI-15` and `OI-31`; keep `OI-39`, `OI-47`, `OI-48` open; keep section 6 counts `10/13/2/6` unchanged. (USER, S14b s1) |
| 2026-12-04 | Q-S14b-6 "(a) C99 build/wrktool verifier and gate/u3 split": `test/wrktool.c` -> `build/wrktool` (`cc -O2`, `check-clang`, linking `host/engine.c` + `host/wasmread.c`, zero crypto in C except test-only `gf128_mul_ref` in `kat`) drives `n` isolated `Engine`s on in-memory links; gate runs `notraptool`, KATs + eval-vs-enginetool diff, sampled Base OT + full KOS15/LaAND/aAND/garble/eval + tamper suite; u3 runs full 128-bit Base OT (`n = 2, 3, 4`), `tally7`, `auction-fp`. (USER, S14b s1) |
| 2026-12-04 | Q-S14b-7 "(a) Docs, 1080 s gate budget, check-time loop gating": add `docs/WRK-PROTOCOL.md`, update `PLAN.md`, `STATUS.md`, `host/README.md`, `AGENTS.md`; keep `1080 s` full-gate CPU budget; check-time gate WRK prelude loops (`wrkGateBlk`/`wrkGateW32`, like `ccGate`). (USER, S14b s1) |
| 2026-12-04 | Q-S14b-8 "(a) Single slice u0..u7": execute S14b as one `u0..u7` slice. (USER, S14b s1) |
| 2026-12-04 | S14b s2b solo budget "(a) Keep full S14b gate suite": keep all 9 honest cases (`B = 3`, `n = 2, 3, 4`), the tamper checks, and the real Base OT checks in `test/gate.sh` (measured u2 solo `34.09 s` CPU) and record the measured solo/u4 budgets in u6 docs under the `1080 s` full-gate CPU budget. (USER, S14b s2b) |
| 2026-12-05 | S14b s8 u5 gaps "(b) Close all 5 real test gaps": patch `test/gate.sh` (`D7` pinned `wrkOpenVerify` rows, `H1` 2-output Bristol gate row refusal) and `test/wrktool.c` (`D3` slot-0 Base OT key regression golden in `kat_base_ot`, `H3` + `H4` `run_preproc_triples_ex` + 1 control + 3 `preproc bad slot` tamper cases -> `22 tamper`), verify `5/5` kills on rerun, and re-baseline the u7 want (`W/s14b/gate-s14b-s8-want.txt`). (USER, S14b s8) |
| 2026-12-06 | Q-S14c-1 "(a) gaveld member subcommand and TCP topology": `gaveld member WRK_WASM CIRCUIT --me ID --n N --sid HEX --peers LIST ...` (replay mode byte-identical when `argv[1] != "member"`); `i < j` accept/dial topology (`127.0.0.1:0` + `--ready-file`); stdout `ok <BITS>` / `ok` / `invalid <REASON> <DETAIL>`; exit `0` on `ok`/`invalid`, `1` on local/engine/entropy fault, `2` on CLI usage. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-2 "(a) 40-byte GVWK v1 wire framing and OI-18 map": 40-byte LE header (`GVWK` v1, `HELLO` + 19 WRK message types, `16 B` `sid`, `phase`, `sender`, `receiver`, `flags`, `seq`, `word_count <= 131072`) + flat LE `u64` slot words (zero crypto in C); strict `KOS_U -> KOS_CHI_SEED` and LA/Coin commit-before-open barriers; `poll()` timeout sets `late = 1`; OI-18 map (`lost_link -> invalid malformed lost_link`, timeout -> `invalid late timeout`, bad frame/hello/params/round/msg/mac/commit -> `invalid malformed <detail>`); volatile `wrk_zero` on all secrets on every exit path. Closes `OI-18`. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-3 "(a) OS getentropy(32) default and isolated POSIX macros": default 32-byte seed from `getentropy(32)` per run (fail closed exit `1`, no fallback; closes `OI-41`, `M3`), plus test-only `--seed HEX`; keep global `Makefile` `-std=c99 -Wall -Werror` and isolate `_DARWIN_C_SOURCE` / `_POSIX_C_SOURCE 200809L` solely inside `host/wrk_net.c`. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-4 "(a) Extract host/wrk_common.{h,c} and host/wrk_net.{h,c}": extract zero-crypto, macro-free shared code into `host/wrk_common.{h,c}` + new `host/wrk_net.{h,c}`; refactor `test/wrktool.c` to include `host/wrk_common.h` while keeping `gf128_mul_ref`, sample Base OT copy, host OT cross-check, `bad_slot`, and in-memory `ps[]` drivers strictly in `test/wrktool.c`. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-5 "(a) Production full Base OT, fixture gate rows, and 1320 s budget": keep production `gaveld member` default as full real Chou-Orlandi Base OT; add test-only `--baseot-fixture FILE` (checked-in real Base OT fixtures in `test/gaveld-member/` verified on `(me, n, sid, delta)`) plus live `getentropy(32)` Base-OT slot-0 fault rows for fast loopback gate rows; separate `make check-member-full` target for real full 128-bit Base OT TCP runs (`n = 2, 3`); raise full-gate CPU budget from `1080 s` to `1320 s`. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-6 "(a) One S14c loopback block in test/gate.sh": add one S14c block running `build/membertool` on `127.0.0.1:0` + `--ready-file` (outside sandbox like `nargo`), emitting `K = 1` kept line `gaveld member: 6 honest, 17 fault, 0 mismatches` (`50 + 1 = 51` kept lines total). (USER, S14c s2) |
| 2026-12-06 | Q-S14c-7 "(a) Close OI-18 and OI-41, keep 10/13/2/6 counts": close `OI-18` and `OI-41`; keep `OI-39`, `OI-47`, `OI-48` open; keep section 6 counts at `10/13/2/6 = 31` (add S14c note); fix `docs/host/README.md:382-383` ("8 sampled" -> "8 real Chou-Orlandi Base OTs at 8 slot indices"); execute S14c as one slice `u0..u7`. (USER, S14c s2) |
| 2026-12-06 | Q-S14c-8 "(a) C99 build/membertool harness": build `test/membertool.c` -> `build/membertool` (`cc -std=c99 -O2 -Wall -Werror`, `check-clang`, linking `host/wrk_common.c`, `host/engine.c`, `host/wasmread.c`) as the C loopback driver for both `test/gate.sh` and `make check-member-full` (per `AGENTS.md` C/gavel-lang test rule). (USER, S14c s4) |
| 2026-12-06 | Q-S14c-9 "(a) Run u5 by hand in s6": run the S14c u5 copy-tree mutant loop by hand in the main loop of s6 (R read-only, 16 to 20 single-site mutants across classes `(a)..(j)`). (USER, S14c s6) |
| 2026-12-06 | Q-S14c-10 "(a) Accept M04 as documented gap": accept the single `GAP` survivor `M04` (`host/wrk_net.c:852`, `check_hello_hdr` magic check; `M01` already kills the identical magic check in `validate_frame_hdr`), keep `test/membertool.c` at `6 honest, 17 fault`, and mark `[x] u5`. (USER, S14c s6) |
| 2026-12-06 | Q-S15-1 "(a) fmt normalizes, parser keeps spellings, comments kept": the parser keeps all existing spellings; `langc fmt` prints one canonical spelling, keeps all `--` comments, and `fmt --check` is the canonical test; no repo `.lang` file is rewritten. (USER, S15 s1) |
| 2026-12-06 | Q-S15-2 "(a) pontoon CLI contract": `langc [--kit] fmt [--check] PROG` (also `fmt PROG --check`), stdout only, exit 0 ok, 1 refused or not canonical, 2 usage/IO/OOM; `--kit` accepted with no effect; no `-`, no `-w`, no `-o`. (USER, S15 s1) |
| 2026-12-06 | Q-S15-3 "(a) Same core term = AST dump + ir cmp": port the pontoon-lang position-free AST dump rows in `test/fronttool.c` (`fmt_dump`, `dump_differs`, 5 `fmt_limit` rows, `fmt_dumps` over all 48 files) AND add `test/gate.sh` rows comparing `langc [kit] ir` of FILE and `fmt(FILE)`. (USER, S15 s1) |
| 2026-12-06 | Q-S15-4 "(a) Baseline full gate on 8f47bb4 before R edits": run one baseline `make -B check` on `8f47bb4` under the 4 GiB fail-closed RSS guard before applying any S15 edit to R. (USER, S15 s1) |
| 2026-12-07 | Q-S15-5 "(a) Fixed 10-file non-empty IR list for fmt same ir": `fmt same ir` in `test/gate.sh` checks a fixed 10-file non-empty IR list (`domain/wrk.lang`, `examples/{committee-bound-edge,crypto,entries,functions,oppos,sealed-bound-edge,sigma,state-no-history}.lang`, `test/crypto/chacha.lang`) to stay under the `< 5 s` S15 block CPU target (full 48-file scan measured `18.5-21.0 s` CPU; 17 non-empty IR files `~8.4 s` CPU; 10-file block `3.760 s` CPU on R). (USER, S15 s4) |
| 2026-12-07 | Q-S15-6 "(a1) Kill all 4 s5 LIVE mutants inside the 5 kept lines": add `test/fmt/and.{lang,canon}`, `test/fmt/width.{lang,canon}`, and a generated 1001-binder grouped Pi `PARSE_DEPTH` refusal check in `test/gate.sh` without adding a 6th kept line (56 kept lines total), bringing u5 copy-tree mutants to `17/17` KILLED, `0` LIVE. (USER, S15 s6) |
| 2026-12-07 | Q-S16-1 "(a) JCS single-line schema with 7 fixed diagnostic keys": `langc check --json` writes one RFC 8785 (JCS) line via `src/jsonout.c` + `host/jcs.c` with top-level keys `diagnostics` and `progress`; each diagnostic has 7 fixed keys (`code`, `def`, `expected`, `fix`, `found`, `message`, `span`) with `null` for absent optional fields; `span` has `col`, `end_col`, `end_line`, `file`, `line` or `null`; `message` is `diag->msg`. (USER, S16 s1) |
| 2026-12-07 | Q-S16-2 "(a) 71-row fix-hint table and 4 expected/found sites": add `src/front/codes.{h,c}` covering all 70 emitted codes in `src/` plus `REFUSE_FORMER` (71 rows; USER approved all 71 texts in S16 s5); populate `expected`/`found` on `TYPE_MISMATCH` (`expect` and binder check), `PATH_END`/`PATH_UIP` (`end_fail`), and `PARSE_EXPECT` (`fail_at`), `null` elsewhere and cleared when `law_field` rewrites a diag; keep `REFUSE_CELL` emitted in S16 with hints for both `REFUSE_CELL` and `REFUSE_FORMER`. (USER, S16 s1) |
| 2026-12-07 | Q-S16-3 "(a) Both --json positions, exit 0/1/2, SIGPIPE ignore": accept both `langc [--kit] check --json PROG` and `langc [--kit] check PROG --json`, rejecting a `PROG` starting with `-` as `USAGE`; exit 0 on accept (1 JCS line stdout, empty stderr), exit 1 on lex/parse/check refusal (1 JCS line stdout, 1 diag, empty stderr), exit 2 on `USAGE`/`IO`/`IO_SIZE`/`OOM`/write error (empty stdout on pre-write errors, text diag on stderr); ignore `SIGPIPE` before `out_line` + `fflush`. (USER, S16 s1) |
| 2026-12-07 | Q-S16-4 "(a) Shared section 6 progress counts": `progress` uses `GAVEL_LAWS_*` in `src/front/check.h` (shared with `src/front/report.c`: `10/13/2/6 = 31`, `ASSUMED` never counted as discharged) once `check_program` checks the domain, with `parsed`/`typed` counting `ORIGIN_PROGRAM` decls (`typed` stops before first failure); on lex/parse failure all 7 counts are `0`. (USER, S16 s1) |
| 2026-12-07 | Q-S16-5 "(a) S16 gate block (4 kept lines, < 5 s CPU)": add S16 block in `test/gate.sh` after `fmt` with 18 golden `test/json/*.json` rows (ok, lex, parse, `TYPE_MISMATCH`, `PATH_END`, 12 section 7 check codes + `REFUSE_CELL`), flag-order parity, 13-code fix coverage, 5 exit-2 usage/missing rows, `build/reporttool --check-json` (0/2/2 write errors), and `build/fronttool` unit tests; 60 kept lines total (`json rows`, `json codes`, `json usage`, `check json write errors`). (USER, S16 s1) |
| 2026-12-07 | Q-S16-6 "(a) Baseline full gate on 4bcf9a9 and single-slice u0..u7": run one baseline `make -B check` on `4bcf9a9` (`bec00bbd`) before any R edit; carry `OI-39`, `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged. (USER, S16 s1) |
| 2026-12-07 | Q-S17-1 "(a) Subcommand + SIGPIPE": `langc [--kit] mcp` in `src/main.c` plus new `src/mcp.{h,c}` linked into `build/langc`; NDJSON over stdio, protocol pin `2025-11-25`, 1 MiB line cap, batch arrays refused with `-32600`, no lifecycle state, `SIGPIPE` ignored at start so a closed stdout pipe exits 2 (tested in `test/mcptool.c`); section 8.3 wording updated at u6 (separate entry points, one binary for `langc` and `langc mcp`). (USER, S17 s1) |
| 2026-12-07 | Q-S17-2 "(a) path XOR source": `check` and `fmt` tools take exactly one of `path` (file read by the server, 1 MiB cap) or `source` (inline text, diagnostics report `<source>`); all 5 tool schemas set `additionalProperties: false` with strict key and type checking; kit mode is per process only (`langc --kit mcp`). (USER, S17 s1) |
| 2026-12-07 | Q-S17-3 "(a) Curated names + extraction": static table `src/front/plantab.{h,c}` holds the 31 section 6 law rows and the 31 section 4.1 + 4.2 base names; base kind/line and proof declaration text for the 10 DISCHARGED laws are extracted from the embedded domain at run time (`front_load_domain` + `fmt_decl`); new CLI verbs `langc [--kit] explain CODE`, `list-base`, and `show-law [LAW]` emit the same text; the gate cross-checks against PLAN sections 4 and 6 and `domain/domain.lang`. (USER, S17 s1) |
| 2026-12-07 | Q-S17-4 "(a) -32602 + JCS lines": a refused program, unknown code, unknown law, or unreadable file returns a tool result with `isError: true` (and optional stderr content item 2); unknown tool, unknown key, wrong type, NUL byte, or both/neither of `path`/`source` returns `-32602`; bad JSON `-32700`, bad request `-32600`, unknown method `-32601`, arena/memstream overflow `-32603`; every stdout line goes through `out_line` (RFC 8785 JCS), refusing non-string/non-safe-integer ids (`|id| > 2^53 - 1`, floats, `-0`, `null`) with `-32600`. (USER, S17 s1) |
| 2026-12-07 | D-S17-5..9 (confirmed as written): `D-S17-5` unknown `explain` code or `show-law` row uses diag `USAGE` and exit 2 (keeping `src/front/codes.c` at 71 rows); `D-S17-6` law rows emit all 4 verbatim PLAN section 6 columns (`id`, `statement`, `kind`, `how`); `D-S17-7` `serverInfo` is `{"name":"gavel-lang","version":"S17"}`; `D-S17-8` `fmt` tool has no `--check` argument; `D-S17-9` S17 gate block adds 9 kept lines with a baseline full gate on `5a840e3` before any R edit. (USER, S17 s2) |
| 2026-12-07 | S17 proof declaration list (`src/front/plantab.c` lines 6-15, "Approve as written"): approved the curated proof declarations for the 10 DISCHARGED laws (`P2`: `Opening`, `release`; `P3`: `p3Slash`, `p3Replay`; `G1`: `Committee`; `G2`: `Committee`; `G3`: `Params`; `G4`: `appendNilL`, `appendNilR`, `appendAssoc`; `G5`: `Entry`, `paramsAt`; `A1`: `a1Bid`, `a1Price`, `a1Sale`; `A2`: `a2Second`, `a2Floor`, `a2Top`; `A4`: `a4`, `outcome`). (USER, S17 s5) |
| 2026-12-07 | Q-S18-1 "(a) Subcommand, TinyCC only, zero external deps": `serve` is a subcommand of `build/langc`, TinyCC only, zero external dependencies, NO libcurl; the facilitator client is C99 + POSIX TCP `http://` only, with a local TLS proxy fronting an HTTPS facilitator; supersedes libcurl text in line 115 and sections 8.3/8.4. (USER, S18 s1) |
| 2026-12-07 | Q-S18-2 "(a) Tool routes, /mcp, free /health": `POST /v1/tools/{check,fmt,explain,list-base,show-law}` (body = `arguments` object, 200 body = `content` + `isError`), `POST /mcp`, and free `GET /health`. (USER, S18 s1) |
| 2026-12-07 | Q-S18-3 "(a) Stateless /mcp pinned to 2025-11-25": one JSON-RPC message per POST (200 `application/json`, 202 notification, GET 405, no SSE, no session id); `initialize`, `ping`, `tools/list` free; `tools/call` paid. (USER, S18 s1) |
| 2026-12-07 | Q-S18-4 "(a) allow_path + mcp_handle": `src/mcp.{h,c}` gain `McpConfig.allow_path` and exported `mcp_handle`; over HTTP `path` is refused (400 tool route, `-32602` `/mcp`) and omitted from `tools/list`; stdio output and the 69 kept lines stay byte-equal. (USER, S18 s1) |
| 2026-12-07 | Q-S18-5 "(a) x402 v2 exact at 10000 USDC": `x402Version` 2, scheme `exact`, headers `PAYMENT-REQUIRED` / `PAYMENT-SIGNATURE` / `PAYMENT-RESPONSE` (base64 JSON; 402 body matches header), CAIP-2 `eip155:8453` (Base) and `eip155:84532` (Base Sepolia), `amount` `"10000"` ($0.01 USDC, 6 decimals); closes `OI-1`. (USER, S18 s1) |
| 2026-12-07 | Q-S18-6 "(a) Pre-flight, verify, run, settle": bad arguments return 400 with no payment step; settle on exit 0 and exit 1 (`isError` true), no settle on exit 2 or internal error; facilitator refusal = 402; facilitator transport/contract failure = 502. (USER, S18 s1) |
| 2026-12-07 | Q-S18-7 "(a) Required config with no defaults": `--pay-to`/`GAVEL_PAY_TO`, `--facilitator`/`GAVEL_FACILITATOR_URL`, `--network`/`GAVEL_NETWORK` (`base`, `base-sepolia` or CAIP-2), flag wins over env, exit 2 when absent (`OI-12`); also `--bind` (`127.0.0.1`), `--port` (`8080`), `--public-url`, `--max-requests`; price fixed in source. (USER, S18 s1) |
| 2026-12-07 | Q-S18-8 "(a) Opt-in count log, 7 TSV fields, 6 states, no PII": off unless `--count-log PATH`; 1 flushed line per reply (`seq`, `method`, `route`, `tool`, `http_status`, `x402_state`, `amount`; states `free`, `challenge`, `verify_fail`, `settle_fail`, `settled`, `upstream_err`); no payer, address, hash, body or time. (USER, S18 s1) |
| 2026-12-07 | Q-S18-9 "(a) C loopback stub and servetool in gate": `build/x402stub` + `build/servetool` (C, TinyCC) on `127.0.0.1` port 0 with no shell; 7 new kept lines (`69 + 7 = 76`), `< 5 s` solo CPU target. (USER, S18 s1) |
| 2026-12-07 | Q-S18-10 "(a) Separate fail-closed make check-testnet": Base Sepolia live row runs in fail-closed `make check-testnet` (S18b); `make check` stays offline and keeps 1 `absent input` row; supersedes `Q-S1-5 (a)`. (USER, S18 s1) |
| 2026-12-07 | Q-S18-11 "(a) Pre-signed PAYMENT-SIGNATURE env var": USER supplies a pre-signed `PAYMENT-SIGNATURE` in an env var; no private key in a session, no new curve code; supersedes `Q-S1-6 (a)`. (USER, S18 s1) |
| 2026-12-07 | Q-S18-12 "(a) Split S18 offline and S18b live": S18 = offline serve (u2..u7, USER commit) with baseline full gate on `806ca5c` before the first R edit; S18b (after commit) = live testnet row. (USER, S18 s1) |
| 2026-12-08 | Q-S18-8 "(a) HTTP 402 on /mcp (no _meta transport)": on `/mcp` an unpaid `tools/call` returns HTTP 402 + `PAYMENT-REQUIRED` header and matching JSON body, and payment arrives in the `PAYMENT-SIGNATURE` HTTP header; the x402 MCP `_meta` transport is not served (documented in `docs/SERVE.md`). (USER, S18 s5) |
| 2026-12-07 | D-S18-1..10 (main-loop design decisions): `D-S18-1` port from `rampart-lang` `a14f8ef`; `D-S18-2` `--kit serve` exit 2 (`CHECK_GUEST`); `D-S18-3` facilitator URL loopback `127.0.0.1`/`localhost` `http://` only; `D-S18-4` HTTP/1.1 subset and limits; `D-S18-5` local payment pre-check before facilitator call; `D-S18-6` 30 s call deadline, 64 KiB reply cap, 63-byte sanitized refusal reason, no local nonce store; `D-S18-7` existing `USAGE`/`IO` diag codes only; `D-S18-8` `/health` version `"S18"` while `serverInfo.version` stays `"S17"` for stdio parity; `D-S18-9` `/mcp` `Origin` (403) and `MCP-Protocol-Version` (400) checks; `D-S18-10` `/mcp` HTTP 402 confirmed by USER `Q-S18-8 (a)` on 2026-12-08. (S18 s1..s5) |
| 2026-12-08 | Q-S18b-1 (a): port the test-network row from the `rampart-lang` S19 working tree (base `a14f8ef`), pin the sha1 of its files, and compare with `rampart-lang` again before the code step. (USER, S18b s1) |
| 2026-12-08 | Q-S18b-2 (a): the pre-signed `PAYMENT-SIGNATURE` value is in the env var `GAVEL_X402_PAYMENT`. (USER, S18b s1) |
| 2026-12-08 | Q-S18b-3 (a): the C client is a 9th mode `build/servetool --testnet` (no new binary); the `make check` `absent input` row has the 3 inputs not set and wants exit 1, `FAIL: serve testnet: GAVEL_PAY_TO is necessary`, 0 network calls and the kept line `serve testnet absent input: 1 of 1`; amended by `Q-S18b-6 (a)`. (USER, S18b s1) |
| 2026-12-08 | Q-S18b-4 (a): only the USER runs the live row, in the USER's own terminal; a session sends 0 requests to a facilitator and 0 public requests, and reads the log only. (USER, S18b s1) |
| 2026-12-08 | Q-S18b-5 (a): output with no hex prefix: the tool examines in memory that the settle transaction is 32 bytes of hex, prints only `tx_format=ok amount=10000`, and writes no hex-prefix value to the standard output, the standard error, the count log or the proxy log; supersedes the transaction hash logging of `Q-S1-6 (a)`. (USER, S18b s2) |
| 2026-12-08 | Q-S18b-6 (a): port the full offline S19 coverage of `rampart-lang` into `make check` (`--testnet-selftest`, the `absent input` row, 4 `--testnet-negative` kinds): 8 new kept lines, `76 + 8 = 84`; amends `Q-S18b-3 (a)`. (USER, S18b s2) |
| 2026-12-08 | Q-S18b-7 (a): the local TLS proxy stays outside the repository (the repository keeps zero external dependencies); the proxy starts only with an explicit choice of no authentication header or `GAVEL_PROXY_AUTH_HEADER`. (USER, S18b s2) |
| 2026-12-08 | Q-S18b-8 (a): withdraw the live run (as `rampart-lang` `417d39f`, `Q-S19b-1 (a)`). The project does no live run of the public test-network row and records none. The row stays built and tested offline. An operator can run `make check-testnet` with the operator's own inputs (`docs/SERVE.md`). (USER, S18b s6) |
| 2026-12-08 | D-S18b-1..6 (main-loop design decisions): `D-S18b-1` spend cap `10000` at 3 points, 20 input checks P1..P20 before the first request (P10 and P12 with the exact letter case) and 7 `FAIL: serve testnet:` diagnostics; `D-S18b-2` output redaction filter and in-memory check of the settle transaction; `D-S18b-3` the 4 checks on `POST /v1/tools/list-base`, the stop rule and the 8 offline kept lines; `D-S18b-4` rules of the local TLS proxy; `D-S18b-5` signing recipe and runbook of the operator (outside the repository); `D-S18b-6` `make check-testnet` target and count log `build/testnet-count.tsv`. (S18b s2) |
| 2026-12-08 | Q-S19-1 (a): `server.json` follows `rampart-lang` `Q-S18-1 (a)`: `$schema` `2025-12-11`, `name` `io.github.MavenRain/gavel-lang`, `title`, `description` (at most 100 characters), `version` `0.1.0`, `repository`, `websiteUrl`; no `packages` and no `remotes` at S19 (no release artifact and no hosted endpoint yet, `OI-49`). (USER, S19 s2) |
| 2026-12-08 | Q-S19-2 (a): `funding.json` follows `rampart-lang` `Q-S18-3 (a)`: `$schema` and `version` `v1.1.1`, entity `individual` `MavenRain` with an empty `email`, 1 project `gavel-lang`, ruled channel and plan values. (USER, S19 s2) |
| 2026-12-08 | Q-S19-3 (a): `openapi.yaml` follows `rampart-lang` `Q-S18-2 (a)`: OpenAPI `3.1.0` in JSON text (valid YAML 1.2, read by `host/jsonin.c`), no `x-*` key, 7 paths (`GET /health`, `POST /mcp`, 5 `POST /v1/tools/NAME`), 1 server `http://{bind}:{port}`. (USER, S19 s2) |
| 2026-12-08 | Q-S19-4 (a): port `test/metatool.c` by hand from `rampart-lang` `a14f8ef`: `--unit`, `--check` (server, openapi, llms, funding), 5 `--negative` kinds; `Makefile` 17th binary, `check-clang` line and `build/metatool --unit` in `check`; 6 `meta` rows in `test/gate.sh`. (USER, S19 s2) |
| 2026-12-09 | Q-S19-5a (a): the OI-5 diagnostic of `test/metatool.c` gives the digit count and the byte offset, not the address text. Q-S19-5b (a): `unit_fundyml` adds negative `check_fundyml` assertions (wrong handle, 2 keys). Q-S19-5c (a): mutant `M6c` (doubled curly braces in `funding.json`) is design-equivalent; `text_clean` stays unchanged. (USER, S19 s8) |
| 2026-12-09 | Q-S20-1 (a): 5 standalone canonical guest-mode files `examples/skill/g1-second-price.lang` to `g5-demo.lang`, quoted verbatim in `skills/gavel-lang/SKILL.md` and checked by the C99 port `build/skilltool` (`test/skilltool.c`, the 18th binary, a `check-clang` line) with 3 negative fixtures in `test/skill/` and 4 gate rows (`skill checks`, `skill quotes`, `skill outputs`, `skill negatives`); G5 models the full demo end to end in guest mode, and `SKILL.md` gives the T1 `gaveld` demo (`test/demo/D1..D8`) in prose. (USER, S20 s1) |
| 2026-12-09 | Q-S20-2 (a): `llms.txt` links `skills/gavel-lang/SKILL.md`, `README.md` and `AGENTS.md` (15 to 18 links); `test/metatool.c` removes `README.md` and `AGENTS.md` from `LLMS_DRAFTS` (`SPEC.md`, `docs/STATUS.md` and `docs/VALIDATION.md` stay there for S22), adds the 3 files to `LLMS_CORE` and adds their assertions to `unit_llms`. (USER, S20 s1) |
| 2026-12-09 | Q-S20-3 (a): the final `README.md` (the section "What an agent gets" from measured S1..S19 facts only, per Q-S0-24 (a); the final "When to reach for gavel-lang" table; Demo, Tools, Files, Build and test, Funding, License; no S21 token counts and no S22 milestones) and a concise `AGENTS.md` of about 90 lines after `rampart-lang` `eb0166e`. (USER, S20 s1) |
| 2026-12-09 | Q-S20-4 (a): the standard u2..u7 flow, with a baseline full gate on `1653aa4` before the first repository edit; `src/` stays byte-equal to `1653aa4`; the section 6 counts `10/13/2/6 = 31` and the open items do not change. (USER, S20 s1) |
| 2026-12-10 | D-S20-s4-1: `SKILL.md` has `R = 24` checked output rows across G1..G5. The 2 `check --json` rows are not checked rows: the single JCS line ends in two closing curly braces, which `doc-check.pl` rejects while `src/` is frozen. The section "The loop" of `SKILL.md` shows `check --json` pretty-printed, as `docs/MCP.md` does. (USER, S20 s4) |
| 2026-12-10 | D-S20-s5-1: the solo CPU of the S20 `skill` block of `test/gate.sh` is `6.25 s`, more than the `5 s` target. The measured value is accepted, the solo budget is `7.0 s`, all rows stay, and the work item `O-s3-1` is closed. (USER, S20 s5) |
| 2026-12-10 | Q-S21-1 (a): the A6 task set is the 10 `langc eval` rows of G1..G5 in `skills/gavel-lang/SKILL.md` (`examples/skill/g1-second-price.lang` to `g5-demo.lang`); G5 is the section 8.5 demo in guest mode. There are 15 counted files: the 5 `.lang` files, 5 Python files `test/baseline/g1-second-price.py` to `g5-demo.py` (stdlib only, `python3 -I`) and the Rust crate `test/baseline/rust/` (`Cargo.toml`, `Cargo.lock`, `src/bin/g1.rs` to `g5.rs`, std only, 0 dependencies). Each producer prints the eval rows of its G in `SKILL.md` order, byte-equal to `build/langc eval`. A separate fail-closed `make check-baseline` (needs `python3` and `cargo`, `cargo build --offline -j 2`, no key, no network) prints `token outputs: 10 of 10`; it is not part of `make check`. (USER, S21 s1) |
| 2026-12-10 | Q-S21-2 (a): `docs/TOKEN-BASELINE.md` gives the offline estimate `ceil(bytes / 4)`, labeled "estimate" (not a tokenizer count), and `make check` verifies it offline. `make tokens` (the Q-S0-26 (a) `count_tokens` route; fails closed without `ANTHROPIC_API_KEY` or `curl`; runs `check-baseline` first) is in the `Makefile` and is not run in S21 (`OI-50`). (USER, S21 s1) |
| 2026-12-10 | Q-S21-3 (a): port `src/sha256.c` and `src/sha256.h` of `rampart-lang` `4b6d8c3` as the test-only `test/sha256.c` and `test/sha256.h`, and its `test/tokcount.c` (`--estimate`, `--check DOC`, `--model FILE`, `--request MODEL [FILE]`, `--table DIR`; 15 files) as the 19th binary `build/tokcount` with a `check-clang` line; a `test/gate.sh` `tokens` block with 2 kept lines (`token report hashes: 15 of 15`, `token estimate: passed`; 95 to 97) and 1 negative fixture `test/token/bad-hash.md`. (USER, S21 s1) |
| 2026-12-10 | Q-S21-4 (a): `llms.txt` links `docs/TOKEN-BASELINE.md` (18 to 19 links); `test/metatool.c` adds it to `LLMS_CORE` (10 to 11) and to `unit_llms`. `src/`, `README.md`, `AGENTS.md`, `skills/gavel-lang/SKILL.md`, `examples/`, `test/skilltool.c`, `test/skill/`, `server.json`, `openapi.yaml`, `funding.json` and `.github/` stay byte-equal to `5b39af5`; the section 6 counts `10/13/2/6 = 31` do not change. (USER, S21 s1) |
| 2026-12-10 | Q-S21-5 (a): the Python and Rust baselines model the crypto symbolically. A proof or a signature is a named value that carries what it attests (`Proof(root, handle, commitment)`, `Sig(signer, message)`), a verifier compares fields, there are 0 hex constants, and the domain logic is ported exactly. The Notes of `docs/TOKEN-BASELINE.md` state that the crypto is modeled. (USER, S21 s3) |
| 2026-12-10 | D-S21-s4-1: as in G1 and G2, each `Path` definition and each `refl` field of a guest file becomes a concrete law check in the Python and Rust baselines before the rows print (G3 `p3Same`; G4 `cmSafe`, `cmCensor`, `prFork`, `prOrder`, `eaOk`, `ruleAt0`, `ruleAt1`; G5 the same guards with `opOk`, `eaOk`, `admitValid`, `admitLate`, `admitBadProof`, `slashValid`, `amendValid`, `p3Demo`). Each G declares only the `Reason` variants it uses. (S21 s4) |
| 2026-12-10 | Q-S22-1 (a): full M0 close per section 12 row S22 plus narrow M0-close status refresh in `README.md` and `AGENTS.md`: finalize `SPEC.md`, `probe/CAPABILITY.md` and `docs/VALIDATION.md`; update `docs/PLAN.md` and `docs/STATUS.md`; unfreeze `README.md` and `AGENTS.md` only to update stale S20 status (`S22 DONE (M0 closed)`, 19 binaries, S21 token baseline, S22 finalized docs and B3 pointer); unfreeze `llms.txt` and `test/metatool.c` per `Q-S22-4 (a)`. All other 638 of 647 tracked files stay byte-equal to `b253e4c` (including `src/`, `host/`, `domain/`, `examples/`, `noir/`, `skills/`, `test/skilltool.c`, `test/skill/`, `server.json`, `openapi.yaml`, `funding.json`, `.github/`, `design/`, `Makefile`, `test/gate.sh` and all S21 files), and `docs/PLAN.md` sections 4 and 6 (`10/13/2/6 = 31`) stay unchanged. (USER, S22 s1) |
| 2026-12-10 | Q-S22-2 (a): B3 candidate milestones stay PLAN-only per `Q-S0-23 (a)`: add a `### Candidate milestones (B3)` subsection in `docs/PLAN.md` section 9 with 5 concrete candidate milestones `M1..M5`, each with scope/OI, deliverable and acceptance command, explicitly noting candidates only (not funded or scheduled; not part of `make check`; any AgentFund campaign is USER-only). No new `docs/MILESTONES.md`. (USER, S22 s1) |
| 2026-12-10 | Q-S22-3 (a): `docs/VALIDATION.md` combines an M0 close summary (toolchains, 19 binaries, 97 kept lines, measured CPU/RSS, non-gate offline `make check-baseline` and `make check-member-full`, excluded network/USER-key `make check-testnet` and `make tokens`, S22 hand mutants and S22 close verification) with a compact S0 to S22 slice validation table (1 row per slice: commit, gate counts, mutant ratio, citing `docs/PLAN.md` section 12). (USER, S22 s1) |
| 2026-12-10 | Q-S22-4 (a): promote finalized close docs into `llms.txt` and `LLMS_CORE`: link `SPEC.md`, `probe/CAPABILITY.md`, `docs/STATUS.md` and `docs/VALIDATION.md` in `llms.txt` (19 to 23 links); in `test/metatool.c` add all 4 to `LLMS_CORE` (11 to 15), remove the now-empty `LLMS_DRAFTS` array and draft-reject check (C99 forbids empty arrays) and update `unit_llms`. Keep `test/gate.sh` untouched at 97 kept lines (0 new kept lines). (USER, S22 s1) |
| 2026-12-10 | Q-S22-5 (a): compact `u2..u6` schedule with 1 full `make -B check` final close gate (skipping a redundant baseline gate on `b253e4c`, since S21 u4/u7 and STEP 0 already pinned 97/97 kept lines and 19/19 binaries). (USER, S22 s1) |
| 2026-12-10 | Q-S22-6 (a): keep versions frozen (`server.json` and `openapi.yaml` `"0.1.0"`, `test/metatool.c` `META_VERSION "0.1.0"`, `src/mcp.c` `"S17"`, no `VERSION` file); keep all 34 unclosed section 13 open items as documented limits with a 50-OI close tally (`16 CLOSED`, `4` enforced/measured/scoped/stated, `30` open/standing) at the end of `docs/PLAN.md` section 13; put optional post-commit USER `v0.1.0` tag and push commands plus the outward USER checklist in `W/S22-HANDOFF.md`. Zero commits, tags, pushes or network actions by the agent. (USER, S22 s1) |

The seed is `bin/new-lang.sh gavel-lang tcc-wasm` from lang-template
5265a2a. The kit gives the parser, the checker, the evaluator, the lowering
and the Wasm writer. No kit emits a C host, a ZK relation, an FHE circuit,
a Bristol circuit, a JSON report, an MCP server or an HTTP server, so
these are new code.

Carried default, not ruled for gavel-lang: proofs are guest-language terms
only (quorum-lang ruling, 2026-10-25). Lean export is not a target.

## 2. The reading of R0: no runtime error

R0: no program can trap or surface an exception, on any target.

The reading is the ratify-lang reading (ratify-lang 55310c5 docs/PLAN.md
lines 43 to 91), which is the permit-lang reading (permit-lang f9d8a15
docs/PLAN.md lines 147 to 212). Each operation is total on its declared
type. Each run of each target gives a value of the result type. A
rejection is a value, never an error:

- `Verdict = valid | invalid Reason` (Q-S0-2). The reasons: `badCert`,
  `badProof`, `late`, `early`, `slashed`, `notAccepted`, `wrongHeight`,
  `malformed`.
- A late bid, a failed proof check and a bad decryption share are values
  (`invalid late`, `invalid badProof`, `invalid badCert`).
- A host failure (a socket error, a missing file, bytes that do not parse)
  never reaches the module. `gaveld` maps it to `invalid malformed` first
  (relay-lang rule N6). `langc serve` maps a failed facilitator call to a
  402 or a 502 response, never a crash.
- `outcome` on an empty bid list, or with no bid at the reserve, gives
  `noSale`.
- Equal top bids give the lowest index (A4), so `outcome` is a function.

Amount arithmetic (Q-S0-1). (a) `Amount` admits only compare, select, max
and second max. That is enough for first price, second price, the reserve
and the tie-break, and no operation can overflow. (b) Bounded add and sub
with a static bound obligation.

Other sources of a trap and their reading:

- `paramsAt` past the end of the log: the height is `Fin (length + 1)` of
  a given `Log` (ratify-lang Q-S0-3 (a)).
- A committee or a bid list larger than the target bound gives
  `REFUSE_BOUND`.
- A partial kit word (`head`, `tail`, `pred`, `div`, `rem`) gives
  `REFUSE_PARTIAL` (permit-lang f9d8a15 docs/PLAN.md line 182).
- The Wasm writer emits no `unreachable`, puts a guard before each `div_u`
  and `rem_u`, and gives each `br_table` a default that runs the last arm.
  The entry sets a Flag argument above 1 to 1 (`flag_norm` in
  `src/wasm.c`). A C tool `test/notraptool.c` checks each module (port
  from ratify-lang 71f2c22).
- The kit gate row "a trap is equal to a trap" changes: R0 makes a trap a
  failure on each target (permit-lang f9d8a15 docs/PLAN.md lines 188 to
  201). Closed at S3 (OI-4).

The crypto prelude (Q-S0-13 (b), Q-S1-3 (b)) is guest code, so R0 holds
for it. Each `Word` operation wraps and does not trap. There is no
division. Each loop is a fold on a static bound. In member mode
(Q-S1-2 (b)), a lost TCP link, a late message or a bad message is a
value, not a crash (Q-S1-9 (b), OI-18). The OS seed is an input of the
module, not an import (Q-S1-10 (a)).

## 3. The reading of R1

R1: the type constructors are the cell monads and their duals, as
represented computationally in Cubical TT.

gavel-lang takes the ratify-lang reading, verbatim where the words are the
same (ratify-lang 55310c5 docs/PLAN.md lines 93 to 128, from permit-lang
and accrue-lang). The ambient structure is not limited: Pi, Sigma, `Path`,
`PathP`, the interval `I`, `transp`, `hcomp`, the universe `U`, `Glue` and
`ua`. A declared type constructor must be one of two classes:

- CM, cell monad: the free algebra monad of a cell signature. The parameter
  occurs only in the generator `eta`. Unit is `eta`, bind is the recursor,
  and the laws are paths by induction.
- CC, cocell comonad: the cofree coalgebra comonad of a cocell signature.
  One observation `eps`, each other field `D -> D` or `D -> E -> D`. Counit
  is `eps`, extend is the corecursor.

The formers that the design needs (Q-S0-3):

| Former | Class | Reading | Design |
|---|---|---|---|
| `Log` | CM (indexed) | The free category on accepted entries (amendments, admitted bids, slash entries, releases). `nil` is the unit, `cons e log` adds one cell, `append` is the bind. G4 is a path by induction. | sec 4, sec 5 |
| `Machine` | CC (dual of `Log`) | The cofree comonad of `Entry -> _`: a Moore machine. `eps` is the `Params` at the current height; `step` moves one height. `paramsAt h` is `eps` after h steps. | sec 5 |
| `Bids` | CM | The free monoid at `Amount`, `family Bids`: the bid list of one auction. The core `List` is kit only (Q-S4-2 (a)). | sec 4 |
| `Sealed a`, `Share a` | CM, no cells | The identity monad at a base type: `seal` and `share` are the unit, and the denotation is the value. The parameter is a base type only (`Amount`, `Bool`). No projection to `a` exists outside `release` (P1). | sec 3, sec 4 |
| `Proof R x` | none (a base sort) | A proposition-indexed sort: the meaning is the claim that a witness exists. | sec 3 |
| `Protocol a b` | none (a base sort) | The meaning is the ideal functionality. Composition holds only up to indistinguishability, so it is ASSUMED (section 6). | sec 7 |

REFUSED formers: general recursion and fixpoints (`REFUSE_FIXPOINT`),
exceptions, effects, a clock (`REFUSE_CLOCK`). Section 7 lists the codes.

## 4. The minimal base signature (R2)

R2: admit only what off-chain ZK, FHE and MPC sealed-bid auctions and
their threshold governance need. Each name cites the design. Nothing
outside this list is core.

### 4.1 Types

The draft list is design sec 3 (Q-S0-5): `AucID`, `Slot`, `Height`,
`Hash`, `Root`, `Handle`, `Commitment`, `Deposit`, `EligibilityProof`,
`Amount`, `SealedBid`, `Party`, `Committee`, `Certificate`, `Verdict`,
`Reason`, `Outcome`, `Params`, `Amendment`, `Ballot`, `Log`. `Word`
(wrapping 32-bit) is a type of the crypto prelude only (Q-S1-7 (a)).

The role map of design sec 2 is the core reading (Q-S0-4): the deposit
root, the timestamp and the release each become a t-of-n certificate, and
slashing becomes a certified log entry.

Hash (Q-S0-8 (a)): an abstract `Hash` in the language (leaf-lang
precedent); Poseidon at T2 and in the crypto prelude (Q-S0-13 (b)). From
S5 (Q-S5-3 (a)): `family Hash := hash (hsTag : Size)` is the abstract
`Hash`, the DESIGN `Message` argument reads as `Hash`, and S6 keeps it.
`Party` is `party (ptKey : Pt1)`, a BN254 G1 key from S8a (Q-S5-1 (a), Q-S8-6 (a)).
`Members` is the committee list, and a `Committee` holds the members, t
and f.

### 4.2 Operations

The draft list is design sec 4: `checkCert`, `elgVrf`, `admit`, `slash`,
`release`, `outcome`, `authorize`, `amend`, `paramsAt`, `replay`. Each one
is total and gives a `Verdict`, a `Bool` or an `Outcome`. The S7 word for
`amend` is `amendCheck`: the DAO prelude (`src/front/front.c`) has a word
`amend`, and the domain name gave `REFUSE_NAME` (rule R4) in the regimes
and oneuse examples.

The crypto prelude (Q-S0-13 (b), Q-S1-3 (b), Q-S1-4 (b)) is gavel-lang
terms over `Word`: the BN254 field and curve, Poseidon, keccak-256, the
Schnorr certificate check, the BN254 pairing, the Noir verifier (for
`elgVrf`, the outcome proof and the TFHE share proof of Q-S1-8 (a)), the
MPC output check, the WRK rounds of one member (Q-S1-2 (b)) and ChaCha20
(Q-S1-10 (a)). `checkCert` and `elgVrf` call the prelude. There is no
crypto import.

At S8c the MPC output check is `outcomeAtt` (Q-S8c-4): the certificate
must have a signature of each of the n members on the outcome message of
the auction, the winner handle and the price. The seed input is the
family `Seed` (8 Words), and `sdExpand` gives one ChaCha20 block of 16
Words for a stream tag and a block index (Q-S8c-2).

Governance (Q-S0-6). (a) One `Params` record (the auction rule, the
reserve, the committee, t, n, f, the deadlines). Only a t-of-n authorized
`Amendment` changes it. The amend rule can amend itself. Amendments order
by log height (ratify-lang 55310c5 docs/PLAN.md sections 5 and 8). (b) The
auction rule is fixed for each `AucID`; amendments change only the
committee.

The price list of `langc serve` (Q-S0-7). (a) Not in `Params`: it is a
deploy setting of the USER. (b) In `Params`, so the governance layer sets
the prices.

## 5. Time

There is no clock. Time is the log height. A deadline is a height that a
t-of-n certificate fixes. A bid is late when its timestamp certificate
names a height after the deadline. `release` needs the deadline
certificate (P2). A wall clock or a host tick gives `REFUSE_CLOCK`.

## 6. Laws and obligations

Each law is a guest-language term with a `Path` type, or a decision of the
checker on finite data. `langc check --json` reports the counts in
`progress` (Q-S0-27): `laws_discharged` and `laws_total`, `laws_assumed`,
`laws_at_target` and `laws_external`. An ASSUMED row is never counted as
discharged.

| Row | Statement | Kind | How |
|---|---|---|---|
| P1 | Hiding: no party learns a bid before the release | ASSUMED | scheme security (FHE, MPC, commitment) |
| P2 | Simultaneous release: an `Opening` needs t certificates of `openMsg` at `prRelease` | DISCHARGED | the type of `release`: the proof field `opOk` of `Opening` (Q-S6-2 (a)) |
| P3 | No free bid withdrawal: a slash on two equal commitments is never valid | DISCHARGED | the path law `p3Slash` on `slash` (Q-S6-4 (a)); on the log, the path law `p3Replay` on `replay` (Q-S7-4 (a)) |
| P4 | Handle uniqueness for each deposit and auction | ASSUMED | collision resistance (paper Lemma 14) |
| P5 | Completeness: an honest eligible bid is admitted | ASSUMED | proof-system completeness (paper Lemma 12) |
| Z1 | Knowledge soundness of pi^m | ASSUMED | proof system; the paper states no such assumption |
| Z2 | Threshold decryption matches the ideal | ASSUMED | noise flooding proof |
| Z3 | dec(eval g cs) = g(dec cs) at T1 | ASSUMED | scheme correctness |
| G1 | Safety: t > f | DISCHARGED | the type of `Committee` (a proof field) |
| G2 | Censorship resistance: n - f >= t | DISCHARGED | the type of `Committee` (a proof field) |
| G3 | Fork freedom of the amend rule: 2ta - n > f | DISCHARGED | the type of `Params` (a proof field on ta) (ratify-lang O5) |
| G4 | `nil` is the unit, `append` is associative | DISCHARGED | the Log is a category: `lgNil` is a unit and `append` is associative, by the path defs `appendNilL`, `appendNilR` and `appendAssoc` (paths by induction, ratify-lang TCM-E; Q-S7-5 (a)) |
| G5 | Causality: an entry reads only earlier `Params` | DISCHARGED | by construction: the `enAmend` proof field reads only the earlier Params; `paramsAt` gives the Params at a height of the log (Q-S7-3 (a), Q-S7-5 (a), ratify-lang O10) |
| G6 | At most one entry for each height | EXTERNAL | G3 and honest single signing (ratify-lang O11) |
| A1 | First price: the winner bid is at least each bid; the price is the winner bid | DISCHARGED | path by induction on the list |
| A2 | Second price: the price is the larger of the reserve and the second highest eligible bid, at most the winner bid (Q-S4-5 (a)) | DISCHARGED | path by induction on the list |
| A3 | Under second price, a true bid is a dominant strategy | EXTERNAL | auction-lang theorem (name only) |
| A4 | Tie-break: equal top bids give the lowest index | DISCHARGED | definition of `outcome` |
| F1 | FHE exactness for `outcome` | AT TARGET (T3) | a static depth bound for each circuit |
| Z4 | The T2 relation is the guest relation | AT TARGET (T2) | golden files (`noir/gavel/src/lib.nr` and `test/noir/{auction,none}.nr` from `langc noir`, `noir/{elig,outcome,share}` KATs from `build/cryptotool noirkat DIR`, plus offline `nargo 1.0.0` 37/37 tests; `noir/outcome` has 4 publics vs guest `outcomeVrf` 3, OI-47; Q-S12-1 to Q-S12-9 (a)) |
| M1 | MPC security and the corruption model | ASSUMED | the WRK proof (Wang, Ranellucci, Katz, CCS 2017): malicious, up to n - 1 corrupt members, abort possible (Q-S1-1 (b)) |
| M2 | Private, authenticated channels between members | EXTERNAL | the TLS proxy of each member (Q-S1-9 (b)) |
| M3 | The OS seed is uniform and fresh for each run | ASSUMED | getentropy (Q-S1-10 (a)); the guest takes the seed as a `Seed` of 8 Words and expands it with `sdExpand` (Q-S8c-2); S14b `build/wrktool` supplies deterministic test seeds (`--seed HEX` override), and S14c `gaveld member` supplies `getentropy(32)` per run with fail-closed exit `1` on error (Q-S14c-3 (a), `OI-41` closed) |
| Z5 | Soundness of the TFHE share proof | ASSUMED | proof system (Q-S1-8 (a)) |
| K1 | Poseidon is collision resistant | ASSUMED | the S8a def of Poseidon (Q-S8-5 (a), Q-S8-8 (a)) |
| K2 | keccak-256 is a random oracle for the Schnorr challenge | ASSUMED | the S8a def of `schnorrCheck` (Q-S8-6 (a), Q-S8-8 (a)) |
| K3 | Schnorr is EUF-CMA under discrete log on BN254 G1 | ASSUMED | the S8a def of `schnorrCheck` (Q-S8-6 (a), Q-S8-8 (a)) |
| K4 | Groth16 on BN254 is knowledge sound | ASSUMED | the S8b def of `g16Verify` (Q-S8b-2 (a)) |
| K5 | The Groth16 setup of each circuit is honest | EXTERNAL | the setup of a deploy; the keys of `test/noir/` are for tests only (Q-S8b-10 (a), OI-39) |
| E1 | The Word and field ops equal the C oracle on the vectors | EXTERNAL | `crypto oracle: 581 rows, 0 mismatches` (`build/cryptotool`, `src/crypto` from quorum-lang 8d1a113; Q-S8-7 (a), Q-S8-9 (a)) |
| E2 | The guest pairing spec, the guest Groth16 verifier and the C check agree on the vectors and the golden proofs | EXTERNAL | the 16 rows of `test/crypto/pair-spec.lang`, the 18 rows of `test/crypto/g16.lang`, `noir: 4 golden proofs passed`, the EIP-197 known answers in the `build/cryptotool` self-check (Q-S8b-6 (a), Q-S8b-20 (a)) |

Count at S1: DISCHARGED 10 (P2, P3, G1, G2, G3, G4, G5, A1, A2, A4),
ASSUMED 9 (P1, P4, P5, Z1, Z2, Z3, Z5, M1, M3), AT TARGET 2 (F1, Z4),
EXTERNAL 3 (G6, A3, M2). Total 24.

Count at S8: DISCHARGED 10 (P2, P3, G1, G2, G3, G4, G5, A1, A2, A4),
ASSUMED 12 (P1, P4, P5, Z1, Z2, Z3, Z5, M1, M3, K1, K2, K3), AT TARGET 2
(F1, Z4), EXTERNAL 4 (G6, A3, M2, E1). Total 28.

Count at S8b: DISCHARGED 10 (no change), ASSUMED 13 (K4 is new), AT
TARGET 2 (F1, Z4), EXTERNAL 6 (K5 and E2 are new). Total 31.

Count at S14c: unchanged (DISCHARGED 10, ASSUMED 13, AT TARGET 2, EXTERNAL 6,
total 31; `M1` and `M3` remain `ASSUMED`, `M2` remains `EXTERNAL`, Q-S14c-7 (a)).

Count at S15: unchanged (DISCHARGED 10, ASSUMED 13, AT TARGET 2, EXTERNAL 6,
total 31; `OI-39`, `OI-47`, `OI-48` remain OPEN).

Count at S16: unchanged (DISCHARGED 10, ASSUMED 13, AT TARGET 2, EXTERNAL 6,
total 31; `src/front/check.h` `GAVEL_LAWS_*` is shared by `langc report` and
`langc check --json`; `OI-39`, `OI-47`, `OI-48` remain OPEN, Q-S16-4 (a),
Q-S16-6 (a)).

Count at S17: unchanged (DISCHARGED 10, ASSUMED 13, AT TARGET 2, EXTERNAL 6,
total 31; `src/front/plantab.c` mirrors all 31 verbatim rows and curated proof
declarations for the 10 DISCHARGED laws, cross-checked against this table by
`test/gate.sh`; `OI-39`, `OI-47`, `OI-48` remain OPEN, Q-S17-3 (a), D-S17-6).

## 7. Refusals

New check and export codes (Q-S0-28 (a), Q-S1-7 (a), Q-S6-9 (a), Q-S12-1 (a), Q-S13-1 (a), Q-S14-1 (a)): sixteen. Each one gets a `fix`
hint at A2.

| Code | When | Source |
|---|---|---|
| `REFUSE_PARTIAL` | A partial kit word. | R0 |
| `REFUSE_BOUND` | A committee or a bid list larger than the target bound: a closed `Bids` value with more than 1024 bids (Q-S4-6 (a)), a closed `Members` value with more than 1024 members (Q-S5-7 (a)), a closed `SealedBids` or `Handles` value with more than 1024 entries (Q-S6-7 (a)), a closed `Ballots` value with more than 1024 ballots (Q-S7-10 (a)), or a closed `Certificate` value with more than 1024 entries (Q-S9b-u4a-3). | R0 |
| `REFUSE_AMOUNT` | An `Amount` operation other than compare, select, max, second max. | R0, Q-S0-1 |
| `REFUSE_FORMER` | A type constructor that is not CM or CC. | R1 |
| `REFUSE_FIXPOINT` | General recursion (rule R3: a def uses itself or a later def), or `Params` that authorize themselves (an `eaOk` field of `enAmend` that does not check). The kit code `REFUSE_REC` is renamed. | R1, G5, Q-S7-6 (a) |
| `REFUSE_CLOCK` | A wall clock or a host tick: a name from `now`, `block`, `timestamp`, `time`, `clock`, `epoch`, `deadline`, `timeout` and `expires`. Time is the log height: use a `Height`. The kit code `REFUSE_TIME` is renamed. | section 5, Q-S7-7 (a) |
| `REFUSE_PEEK` | A read of a `Sealed` value by a guest def (an elim, a fold or a projection), or an `opOk` field that does not check. | P1, P2, Q-S6-2 (a), Q-S6-3 (a) |
| `REFUSE_SAFETY` | A G1 field does not check (t <= f or a repeated party). | G1, Q-S5-9 (a) |
| `REFUSE_CENSOR` | A G2 field does not check (n - f < t). | G2, Q-S5-9 (a) |
| `REFUSE_FORK` | A G3 field does not check (2ta - n <= f). | G3, Q-S5-9 (a) |
| `REFUSE_DEADLINE` | A `prOrder` field does not check (the stamp end is not before the release). | Q-S6-9 (a) |
| `REFUSE_APPROX` | A declaration or a name is an approximate word: `ckks`, `approx`, `approximate`, `float` or `double` (an exact name match). | T3, Q-S8-8 (a) |
| `REFUSE_WORD` | A guest program names the `Word` type, a `Word` op or a `Word` literal. Only `domain/domain.lang` and `langc --kit` may. | Q-S1-7 (a), Q-S8-3 (a) |
| `REFUSE_NOIR` | `langc noir` finds two closed `Params` definitions with the same Noir name (`n_char`), or a committee size `n` or threshold `t` outside `u32` (guard). | T2, Q-S12-1 (a) |
| `REFUSE_DEPTH` | `langc tfhe` finds a closed `Params` reserve that does not fit in `--bits W` (`reserve < 0` or `W < 64 && reserve >= 2^W`) or a circuit exceeding `65536` gates (`TFHE_GATE_MAX`). | T3, F1, Q-S13-1 (a) |
| `REFUSE_BRISTOL` | `langc bristol` finds zero or ambiguous closed `Params` (without `--params`), an unknown `--params NAME`, an auction reserve outside `0 .. 2^W - 1`, an out-of-range tally committee size `n` or negative `ta`, or a circuit exceeding `65536` gates (`BRISTOL_GATE_MAX`). | T4, Q-S14-1 (a) |

## 8. Route

### 8.1 Kernel

Port a Cubical TT kernel (Q-S0-14), then add R0 (section 2) and the
classes check of R1 (section 3). Survey first: SAME, CHANGED,
SOURCE-ONLY.

S8a adds four kernel parts for the crypto prelude (`src/front/core.h`,
`src/front/check.c`, `src/front/eval.c`, `src/front/lower.c`):

- Two C builtins, `feMulC md a b` (Q-S8a-6 (a)) and `ptMulC md k p`
  (Q-S8a-7 (a)). Each one is `VIS_WORD`: only `domain/domain.lang` and
  `langc --kit` can name it. The guest defs `feMul` and `ptMul` stay the
  spec, and oracle rows compare each builtin with its spec. The Wasm
  lowering applies the spec def to the arguments, so Wasm runs the spec.
- The open `wEq` rule (Q-S8a-8 (a)). `wEq x y` gives `inr unit` when x
  and y have the same form, also when they are open. The test is bounded
  (depth 64, 4096 nodes) and uses no fuel.
- The sealed defs (Q-S8a-9 (a)): `hsMsg` and `schnorrCheck`. An
  application of a sealed def to all its arguments unfolds only when each
  argument is closed. Otherwise it stays neutral (`OP_DEF_APP`), and
  conversion compares two such terms by the def and the arguments. Thus
  the check does not run Poseidon or the curve on open values (the
  `eaOk` binder in `entryVerdict`). A value with more than 65536 nodes
  counts as closed. At most 4 defs can be sealed (`SEAL_MAX`).
- The memo (Q-S8a-10 (a)). The machine keeps each closed sealed
  application and its value, at most 256 rows (`SEAL_MEMO_MAX`). A second
  application of the same def to the same argument words uses the value
  and no fuel. The memo-ok rule: before the list-bound walk, the check
  marks each sealed def, and a sealed def whose body reaches a
  `LIST_BOUNDS` family gets no memo. Thus a memo hit hides no list from
  the bound check (Q-S4-6 (a), Q-S5-7 (a), Q-S6-7 (a)).

A test fails when each part is off (S8a mutants, 9 of 9 killed): the
guest `schnorrCheck` (the 7 `scCheck` oracle rows), the C `sc_verify`
(the `build/cryptotool` self-check), `ptMulC` (the `ck` rows of
`test/crypto/crypto.lang`), the `wEq` rule (`test/check/weq-open.lang`
and the domain def `feEqRefl`), the seal (`entryVerdict` in the domain
check) and the memo (the 3 main examples in guest mode give
`EVAL_FUEL`).

S8b adds three kernel parts (`src/front/core.h`, `src/front/check.c`,
`src/front/eval.c`, `src/front/lower.c`):

- The C builtin `pairCheckC` (Q-S8b-1 (a), Q-S8b-8 (a)), `VIS_WORD` as
  the S8a builtins (the check row `test/check/pair-check-c.lang`). It
  gives yes when the product of the pairings of its points is 1. First it
  checks that each point is on its curve and that each G2 point is in the
  subgroup of order r. The guest def `pairCheck` (the tower Fp2, Fp6 and
  Fp12, the Miller loop and the final exponentiation) stays the spec. The
  Wasm lowering applies the spec, so Wasm runs the spec. No gate row runs
  the pairing in Wasm (OI-17, OI-38).
- The third sealed def, `g16Verify` (3 of `SEAL_MAX` 4). `pairCheck` has
  no seal: no guest def gives it open points, because `g16Verify` calls
  `pairCheckC`, and a C builtin does not unfold on an open argument.
- The fuel (Q-S8b-15 (a), Q-S8b-19 (a)). `check_program` gives each
  declaration a fresh `EVAL_FUEL_STEPS`, which is 40000000 (20000000
  before S8b). A law field that uses all the fuel gives `EVAL_FUEL`, not
  the law refusal (`test/check/fuel-law.lang`).

A test fails when each part is off (S8b mutants, 29 of 29 KILLED). At
the close, 10 mutants: the root and commitment publics of `elgVrf`
swapped, a wrong price elim in `outcomeVrf` and a wrong index in
`shareVrf` (the rows `vrfElig`, `vrfOutcome` and `vrfShare` of
`test/crypto/g16.lang`); two Frobenius constants swapped (2 of the 16
`test/crypto/pair-spec.lang` rows); the fuel back at 20000000 (the check
of `examples/log.lang`); no fresh fuel for each declaration (`slashValid`
in `examples/sealed.lang`); one golden proof for both bids
(`slashValid`); the C want of each g16 row set to yes (10 of the 18
rows); one digit of the fixture commitment (`admitValid`); one public of
a golden proof (the `noir` gate line). During the build, 19 mutants: the
law-field fuel rule; the EIP-197 and Fp12 rows of the C oracle (2); the
Frobenius and Miller value rows (2); the golden check (4 data and 3 code
mutants); the chain rows (4); the public below r check; the second
eligibility witness; the canonical coordinate check.

### 8.2 The five targets

- T1 (primary): one Wasm module for `admit`, `slash`, `release`,
  `outcome`, `authorize`, `amendCheck`, `paramsAt` and `replay`. `gaveld` reads
  a log, the bids and the certificates, runs the module and prints the
  verdicts. The crypto is in the module: the guest prelude of section
  4.2 (Q-S0-13 (b), Q-S1-3 (b), Q-S1-4 (b)). `gaveld` has no crypto code
  and no crypto import. In member mode the module also runs the WRK
  rounds of one member (Q-S1-2 (b)). The Wasm engine of `gaveld` is its
  own C99 interpreter (Q-S0-15 (a)), built in S10 at `host/engine.c` and
  `host/wasmread.c` (ported from ratify-lang 08cfe5d with the 4 i64 ops,
  8 MiB module bound and 16384-page memory bound). Differential rows run
  under node and wasmtime, plus 4 engine load refusal rows and 8 engine
  vs node rows via `build/enginetool` (one row per T1 entry, Q-S10-5 (a)).
- T2: the eligibility relation of Alg 2 (statement (root_s, hu, cm);
  witnesses rho_u, A_u, the Merkle path, tx), the auction-outcome proof
  (Q-S0-9 (a)) and the TFHE share relation (Q-S1-8 (a)), in Noir
  (Q-S0-10 (a)), built in S12 (`docs/NOIR-RELATIONS.md`, Q-S12-1 to
  Q-S12-9 (a)): `langc [--kit] noir PROG` (`src/front/noir.{c,h}`) emits
  `noir/gavel/src/lib.nr` (`r_elig`, `r_outcome` with 4th public `bids_cm`
  per OI-47 and `noSale = (0, 0)` per OI-44, `r_share` with LWE test
  defaults per OI-16, and `RULE_`/`RESERVE_`/`N_`/`T_` globals per closed
  `Params` def), imported by `noir/{elig,outcome,share}` with 6 KAT files
  from `build/cryptotool noirkat DIR` and bytes-only gate goldens (Z4;
  local `nargo 1.0.0` runs outside the gate, Q-S12-3 (a)).
- T3: the FHE compare circuit for winner and price over encrypted bids
  (Q-S0-11 (a)), with a static depth bound (F1). `REFUSE_APPROX` for CKKS.
  The module checks each decryption share by its Noir proof (Q-S1-4 (b),
  Q-S1-8 (a), Z5).
- T4: Bristol Fashion Boolean circuits for winner and price and for the
  amendment tally, for the WRK protocol (Q-S0-12 (b), Q-S1-1 (b)), circuit
  export built in S14 (`docs/BRISTOL-CIRCUIT.md`, Q-S14-1 to Q-S14-6):
  `langc [--kit] bristol PROG [--kind auction|tally] [--params NAME] [--bids M]
  [--bits W]` (`src/front/bristol.{c,h}`) emits KU Leuven Bristol Fashion
  text over `{AND, XOR, INV}` only (1-AND-per-bit comparator and mux for
  auction, `(n - hw(n))`-AND column-compression popcount for tally, strict
  topological wire IDs and tail outputs, `REFUSE_BRISTOL` before stdout),
  verified by `build/bristoltool` (`test/bristoltool.c`: strict format/DAG
  checks on all circuits, 64-way exhaustive simulation when `inputs <= 12`).
  The in-module WRK party program is built in S14b (`docs/WRK-PROTOCOL.md`,
  Q-S1-2 (b), Q-S14b-1 to Q-S14b-8): `domain/wrk.lang` exports 34 pure per-step
  entries for all 5 WRK stages (init, Chou-Orlandi Base OT on BN254 G1, KOS15
  COT, `LaAND`/`aAND` preprocessing with bucketing `B = 3`, TCCR garbling,
  evaluation and I/O decode) over flat share types in `domain/domain.lang`
  (closing `OI-15` and `OI-31`), verified in memory by `build/wrktool`
  (`test/wrktool.c`, zero crypto in C). M1 remains ASSUMED.
- T5: the JSON report, built in S11 (`docs/REPORT-JSON.md`, Q-S11-1 to
  Q-S11-8 (a)): `langc [--kit] report PROG` (`src/front/report.c`,
  `src/jsonout.c`, `host/jsonin.c`, `host/jcs.c`) writes RFC 8785 (JCS)
  JSON Lines with the program law counts and leak tags (`OI-10`, `OI-14`),
  the closed `Params` facts (G1 to G3 margins), the closed `Outcome`
  facts and each `Log` height with its `paramsAt` fields and `replay`
  verdict.

### 8.3 Four C entry points

design sec 7, `Q-S17-1 (a)` and `Q-S18-1 (a)`. `langc`, `langc mcp`,
`langc serve` and `gaveld` are separate entry points. Keep their
responsibilities separate: `langc mcp` (`src/mcp.c`, `Q-S17-1 (a)`) and
`langc serve` (`src/serve.c`, `src/x402.c`, `src/b64.c`, `Q-S18-1 (a)`)
are linked into `build/langc` as separate subcommands built by TinyCC with
zero external dependencies; `gaveld` is a separate binary (`host/gaveld.c`).
`langc mcp` and `langc serve` expose the same five tools: `check`, `fmt`,
`explain`, `list-base`, `show-law`. `langc serve` always runs in guest mode
(`CHECK_GUEST`) and refuses `--kit serve` with `USAGE` exit 2 (`D-S18-2`).

`gaveld` has two modes. Replay mode is built in S10 (`host/gaveld.c`,
compiled with `$(CC) -O2`, Q-S10-9 (a)): it reads a hex text case file
of sparse `B:H,...` groups (`params`, `amend`, `slash`, `admit`,
`release` and `outcome`), runs the T1 module on `host/engine.c` and
prints one verdict line per entry. It holds no secret. Member mode
(Q-S1-2 (b)) is not built yet (planned for S14c): it runs the WRK
rounds of one member. It opens TCP links to the
other members, with TLS by a proxy (Q-S1-9 (b), M2). It reads 32 bytes
from the OS (getentropy) for each run as the module seed (Q-S1-10 (a),
M3). The seed and the member state stay in memory for the run only.

### 8.4 The x402 route

`langc serve` (`Q-S0-16`, `Q-S18-1..8 (a)`, `docs/SERVE.md`): JSON POST
routes for the five tools (`/v1/tools/{check,fmt,explain,list-base,show-law}`),
stateless MCP HTTP at `POST /mcp` (pinned to `2025-11-25`, `Origin` 403 and
`MCP-Protocol-Version` 400 checks, HTTP 402 payment flow without the x402
MCP `_meta` transport per `Q-S18-8 (a)` 2026-12-08) and free `GET /health`.
Unpaid calls receive HTTP 402 with `PAYMENT-REQUIRED` and a matching x402 v2
`exact` JSON body listing `$0.01` (`10000` atomic USDC) and the CAIP-2
network (`eip155:8453` or `eip155:84532`). The facilitator client in
`src/x402.c` is C99 + POSIX TCP `http://` only with zero external
dependencies (NO libcurl, `Q-S18-1 (a)`), restricted to loopback
`127.0.0.1` or `localhost` (`D-S18-3`; a local TLS proxy fronts an HTTPS
facilitator), ported from `rampart-lang` `a14f8ef` (`D-S18-1`). The payTo
address (`--pay-to` / `GAVEL_PAY_TO`), facilitator URL (`--facilitator` /
`GAVEL_FACILITATOR_URL`) and network (`--network` / `GAVEL_NETWORK`) are
USER inputs with no defaults; `langc serve` exits 2 without them (`OI-12`).
With `--count-log PATH`, it appends a local 7-column 6-state TSV with no
PII; nothing leaves the host (`Q-S0-22`, `Q-S18-8 (a)`).

### 8.5 The demo

A committee of 4 members, t = 3, f = 1, ta = 3 (G1 margin 2, G2 margin 0,
G3 margin 1). Built in S10 (`test/demo/D1.txt` to `D8.txt` and `.want`)
with one second-price auction, reserve 1, and two bidders (A and B, using
the 2 golden Noir proofs, no new Noir run, Q-S10-7 (a)), generated from
the probe image evals with no C generator (Q-S10-19 (a)). `gaveld` wants
`params` as record 1 (S10 F1), so D5 and D6 start with `params` before
`release`. The 8 rows are: D1 admitted bid (`1 admit valid`), D2 late bid
at height 2 (`1 admit invalid late`), D3 bad proof with `bidA` and
`proofB` (`1 admit invalid badProof`, Q-S10-20 (a)), D4 double bid slash
(`1 slash valid`), D5 early release spliced with `certE` at height 1
(`1 release refused`, Q-S10-22 (a)), D6 release and outcome on bids 2 and
3 (`1 release valid`, `2 outcome 1 1 2`), D7 amendment to first price
(`1 amend valid`; no new certificate needed, OI-46), and D8 D1 with kind
`admit` changed to `bid` (`- invalid malformed`).

## 9. Agent adoption

The request asks for seven items (block 1) and gives four advice items
(block 2) so that agents reach for gavel-lang when it fits. Each item has
one deliverable and one slice. USER marks a step that only the USER can
do.

| Item | Pasted line | Deliverable | Slice |
|---|---|---|---|
| A1 | "one canonical form per operation and a langc fmt canonical printer" | `langc [--kit] fmt [--check] PROG` (Q-S15-1 (a), Q-S15-2 (a)): parser keeps all spellings, `fmt` prints one canonical form (`Sigma (x : A) B`, split binder groups, merged `fun`, minimal parentheses, decimal `Nat`, `0x` + 8 lowercase hex digits + `w` for `Word`, 100-byte break width, all `--` comments kept, `fmt_validate` size/reparse check, no repo `.lang` rewritten). Gate (`Q-S15-3 (a)`, `Q-S15-5 (a)`, `Q-S15-6 (a1)`): idempotent (`48` files), `5` golden texts, not-canonical, usage, `PARSE_DEPTH` validate refusal, `10` fixed `langc ir` byte-identity rows, plus position-free AST dump rows in `build/fronttool`. | S15 (DONE) |
| A2 | "langc check --json, giving fix hints and progress counts (parsed, typed, laws discharged)" | `langc [--kit] check --json PROG` and `check PROG --json` (Q-S16-1..5 (a)): one RFC 8785 (JCS) JSON line with `diagnostics` (7 fixed keys `code`, `def`, `expected`, `fix`, `found`, `message`, `span`; 71-row fix-hint table in `src/front/codes.c`; `expected`/`found` on `PARSE_EXPECT`, `TYPE_MISMATCH`, `PATH_END`/`PATH_UIP`, cleared on `law_field`) and `progress` (`parsed`, `typed`, shared section 6 counts `10/13/2/6 = 31`). Gate: `18` golden rows + flag-order parity, `13/13` refusal-code fix coverage, `5` exit-2 usage/missing rows, `3` `reporttool --check-json` write-error rows, plus `fronttool` unit tests. `docs/CHECK-JSON.md`. | S16 (DONE) |
| A3 | "a SKILL.md with 3 to 5 graded examples" | `skills/gavel-lang/SKILL.md`: G1 a second-price auction, G2 a reserve and a tie, G3 a slash by evidence, G4 an amendment of the auction rule, G5 the demo. DONE in S20 (`Q-S20-1 (a)`, `D-S20-s4-1`): the 5 standalone canonical guest-mode files `examples/skill/g1-second-price.lang` to `g5-demo.lang`, quoted verbatim, with 24 checked output rows, checked by `build/skilltool`. | S20 (DONE) |
| A4 | "an MCP server written in TinyCC (langc mcp)" | `langc [--kit] mcp` (Q-S17-1..4 (a), D-S17-5..9): JSON-RPC 2.0 NDJSON over stdio built into `build/langc` by TinyCC (`src/mcp.{h,c}`, `src/front/plantab.{h,c}`, `src/main.c`), protocol pin `2025-11-25`, 1 MiB line cap, 16 MiB request arena, 256 MiB reply arena, RFC 8785 JCS lines, `SIGPIPE` ignored (exit 2 on write error), stateless lifecycle, 5 tools (`check`, `fmt`, `explain`, `list-base`, `show-law`) with `additionalProperties: false` and `path` XOR `source`, plus CLI verbs `explain`, `list-base`, `show-law`. `docs/MCP.md`, `test/mcptool.c`, `test/mcp/` (9 pairs), `test/fronttool.c` (`check_s17_plantab`), 9 gate lines. | S17 (DONE) |
| A5 | "AGENTS.md and a README table saying when to use the language" | `AGENTS.md` and the README table. DRAFT at S0, final at S20 (`Q-S20-3 (a)`, DONE). | S0, S20 (DONE) |
| A6 | "a token-count comparison against Python and Rust" | G1 to G5 and the demo in three languages, equal outputs, `docs/TOKEN-BASELINE.md` (Q-S0-26, `Q-S21-1..5 (a)`, `D-S21-s4-1`). DONE in S21: the 10 `langc eval` rows of G1..G5 (G5 is the demo in guest mode) in `.lang`, Python (`test/baseline/*.py`) and Rust (`test/baseline/rust/`); `make check-baseline` printed `token outputs: 10 of 10` in S21. It now prints `5 of 5` for the Python programs: the Rust files are fixed text, and their outputs were last compared on 2026-12-11. The offline estimate `ceil(bytes / 4)` in `docs/TOKEN-BASELINE.md` gives Python `2.40x` and Rust `3.57x` the `.lang` estimate; `build/tokcount` checks it offline in `make check`. `make tokens` (the API `count_tokens` route) is wired and fails closed without a key; the live run is `OI-50`. | S21 (DONE) |
| A7 | "List where agents look. That means an MCP server entry in the public registries, an OpenAPI description, and the price in the 402 response." | `server.json` (Q-S0-19), `openapi.yaml` (Q-S0-20), the 402 body (section 8.4, `docs/SERVE.md`, DONE in S18); `server.json` and `openapi.yaml` DONE in S19, checked by `build/metatool`. Registry submission: USER. | S18 (402 DONE), S19 (DONE) |
| B1 | block 2 item 1 (agent-consumable and payable) | `langc serve` behind x402 (offline DONE in S18; test-network row built and tested offline in S18b, live run withdrawn by `Q-S18b-8 (a)`); the SKILL.md of A3 (DONE in S20); the final `SPEC.md`, `probe/CAPABILITY.md` and `docs/VALIDATION.md` (DONE in S22, `Q-S22-1 (a)`, `Q-S22-4 (a)`). | S18 (DONE), S18b (DONE), S20 (DONE), S22 (DONE) |
| B2 | block 2 item 2 (discovery and funding signals) | `.github/FUNDING.yml`, `funding.json`, `llms.txt` (Q-S0-21), DONE in S19, checked by `build/metatool`; AGENTS.md. | S19 (DONE) |
| B3 | block 2 item 3 (agent-native funding rails) | Candidate milestones in this plan only (Q-S0-23, `Q-S22-2 (a)`, `### Candidate milestones (B3)` below, M1..M5). Any AgentFund campaign: USER. | S22 (DONE) |
| B4 | block 2 item 4 (frame the value in agent terms) | README section "What an agent gets" (Q-S0-24), DONE in S20 from measured S1..S19 facts (`Q-S20-3 (a)`). | S20 (DONE) |

USER steps: deploy `langc serve`, its public TLS reverse proxy, and a local
TLS proxy fronting an HTTPS facilitator (`Q-S18-1 (a)`, `D-S18-3`); give
the facilitator URL, the network and the payTo address (the test-network
row `make check-testnet` is not a USER step: its live run is withdrawn
by `Q-S18b-8 (a)`, and an operator can do the run with the operator's
own inputs, `docs/SERVE.md`); deploy the TLS proxy of each member
(`Q-S1-9 (b)`); publish `server.json` to the MCP Registry; list the
endpoint in x402 discovery surfaces; run any AgentFund campaign; make the
repo public.

### Candidate milestones (B3)

These are candidate milestones after M0 (`Q-S0-23 (a)`, `Q-S22-2 (a)`).
They are candidates only: they are not funded, not scheduled, and not part
of `make check`. The USER runs any AgentFund campaign.

| Milestone | Scope | Deliverable | Acceptance |
|---|---|---|---|
| M1: Live API token counts | Closes `OI-50` | Run `make tokens` with the USER key, replace the offline estimate block in `docs/TOKEN-BASELINE.md` with the live counts, and update the estimate compare in `test/gate.sh`. | `make tokens` (USER key), then `make check-baseline` and `make check` pass. |
| M2: Production Groth16 setup and 4-public `outcomeVrf` | Closes `OI-39`, `OI-47` | Replace the S8b test keys with keys from a production setup, and bind `bids_cm` in the guest `outcomeVrf` to match `noir/outcome`. | `make check` passes with the T2 rows on the new keys. |
| M3: Bind `amTo` in `amendMsg` and add a `noSale` attestation | Closes `OI-46`, `OI-44` | Bind the new `Params` hash in `amendMsg`, define a distinct attestation message for `noSale`, and refresh the fixtures and the T1 rows. | `make check` passes with the refreshed fixtures. |
| M4: Bristol tally arena lift above `n = 256` | Closes `OI-48` | Measure and reduce the `langc` arena use of `langc --kit bristol --kind tally`. | `n = 512` and `n = 1024` pass inside the arena limit, and `make check` passes. |
| M5: Live Base Sepolia x402 run, or MCP release packages and remotes | Exercises `OI-19` or closes `OI-49` | An operator runs `make check-testnet` with the operator's own inputs and 0 secrets in git, or `server.json` gets release `packages` and hosted `remotes` and `build/metatool` checks them. | The operator run passes, or `build/metatool --check` passes with the new fields. |

## 10. Tests

The dev-language rule (ruling 10-09) holds (Q-S0-25 (b)): unit and integration
tests in C (host) and in gavel-lang (guest). No new node, Python or shell
harness. The kit's node differential stays.

- The kit gate rows, with the R0 change of the trap row (OI-4).
- One check row for each code of section 7, and one `fix` row at A2.
- Eval rows for each operation of section 4.2 on closed data.
- Law rows for G1 to G3 on the demo committee, A1, A2, A4 on bid lists.
- `test/notraptool.c` on each module; differential rows under node and
  wasmtime (T1).
- Golden files for T2 to T5. T5 is covered from S11 (`test/report/*.lang`
  and `.json`, 5 rows including `refused.lang`, plus `build/reporttool`
  3 write-error rows and `build/jsontool` 5 escape rows); T2 is covered
  from S12 (`test/noir/auction.{lang,nr}`, `test/noir/none.{lang,nr}`,
  `test/noir/refuse/clash.lang`, `noir/gavel/src/lib.nr`, 6 KAT files
  from `build/cryptotool noirkat DIR` and `noir io`, with offline
  `nargo 1.0.0` 37/37 tests outside the gate, Q-S12-3 (a)); T3 and T4
  stay for later slices.
- x402 offline (S18, `Q-S18-9 (a)`): `build/servetool` against local
  `build/langc serve` and `build/x402stub` on `127.0.0.1` port 0 with no
  shell and no external network (`make check`, 7 kept lines).
- x402 on the test network (`Q-S0-25 (b)`, `Q-S18-10 (a)`, `Q-S18-11 (a)`,
  `Q-S18b-1..8 (a)`): a separate fail-closed target `make check-testnet`
  (`build/servetool --testnet`, S18b) does 4 checks against local
  `langc serve` and a Base Sepolia facilitator (via a local TLS proxy)
  with a pre-signed `PAYMENT-SIGNATURE` value in `GAVEL_X402_PAYMENT`
  (spend cap `10000`, 20 input checks before the first request,
  pass/fail rows only, no hex-prefix value in any output per
  `Q-S18b-5 (a)`) and fails when the network or an input is absent
  (`OI-19`). It is not in `make check`. No live run is recorded and none
  is planned: the live run is withdrawn (`Q-S18b-8 (a)`). `make check`
  stays offline and has the 8 S18b rows below.
- Prelude rows (Q-S1-3 (b)): each prelude operation against quorum-lang
  `src/crypto` as a C oracle on fixed vectors.
- WRK rows (Q-S1-2 (b)): n `gaveld` members in member mode on local TCP
  links. The outputs equal the clear `outcome`.
- Formatter rows (S15, A1, Q-S15-1..5 (a), Q-S15-6 (a1)): `build/fronttool`
  runs position-free AST dump comparisons (`fmt_dump`, `dump_differs`,
  `fmt_dumps` over all 48 files of `domain/*.lang`, `examples/*.lang`,
  `examples/seed/*.lang`, `test/crypto/*.lang`) plus 5 `fmt_limit` rows;
  `test/gate.sh` runs the S15 block (5 kept lines: `fmt idempotent: 48
  checked`, `fmt texts: 5 checked` against `test/fmt/{and,comment,forms,width,word}.{lang,canon}`,
  `fmt not canonical: 1 checked` on `test/fmt/check.lang`, `fmt usage: 1
  checked`, `fmt same ir: 10 checked` on the fixed 10-file non-empty IR list,
  plus a generated 1001-binder grouped Pi `PARSE_DEPTH` validate refusal check;
  `< 5 s` solo CPU target).
- Check JSON rows (S16, A2, Q-S16-1..5 (a)): `build/fronttool` (`check_s16_front`)
  checks all 71 rows of `src/front/codes.c` (sorted, unique, ASCII, unknown
  returns `NULL`), lex spans, parse `expected`/`found`, `check_program_progress`,
  binder `TYPE_MISMATCH`, `PATH_END`, `law_field` clearing, and failing-domain
  zero-laws; `test/gate.sh` runs the S16 block (4 kept lines: `json rows: 18
  checked` against `test/json/*.json` with empty stderr and flag-order parity,
  `json codes: 13 of 13`, `json usage: 5 checked` exit 2 rows, and
  `check json write errors: 3 checked` via `build/reporttool --check-json`;
  `< 5 s` solo CPU target).
- MCP server and authoring CLI rows (S17, A4, Q-S17-1..4 (a), D-S17-5..9):
  `build/fronttool` (`check_s17_plantab`) checks all 31 law rows (unique ids,
  ASCII, 10/13/2/6 kind counts, proofs on `DISCHARGED` only, unknown -> `NULL`)
  and all 31 base rows (21 types + 10 ops, unique names, ASCII) in
  `src/front/plantab.c`; `build/mcptool` checks 9 golden `test/mcp/*.{in,out}`
  exchanges and 3 `--write-errors` stdout cases (writable exit 0, read-only
  exit 2, closed pipe exit 2); `test/gate.sh` runs the S17 block (9 kept lines:
  `mcp rows: 9 checked`, `mcp negatives: 4 checked`, `mcp tools: 5 checked`,
  `mcp long line: 2 checked`, `mcp arena line: 1 checked`, `mcp write errors:
  3 checked`, `explain codes: 71 checked`, `law rows: 31 checked`, `base names:
  31 checked`, plus 5 CLI usage refusals; `< 5 s` solo CPU target).
- HTTP server and x402 rows (S18, `Q-S18-1..9 (a)`, `D-S18-1..10`):
  `build/servetool` and `build/x402stub` (TinyCC, loopback `127.0.0.1` port
  0, no shell, no external network) run in the `test/gate.sh` S18 block (7
  kept lines: `serve unit: 7 passed`, `serve startup: 7 of 7`,
  `serve routes: 11 of 11`, `serve http: 6 passed`, `serve x402: 7 passed`,
  `serve count log: 1 of 1`, `serve negatives: 8 of 8`; solo S18 block CPU
  `0.56 s`, `< 5 s` target); standalone `build/servetool --stub` checks
  `build/x402stub` (`serve stub: 5 passed`).
- Test-network rows, offline (S18b, `Q-S18b-6 (a)`, `D-S18b-1..6`): the
  `test/gate.sh` S18b block adds 8 kept lines (`76 + 8 = 84`) with
  `build/x402stub` as the facilitator and no external network:
  `serve testnet selftest: 4 of 4`, `serve testnet stub stats: 1 of 1`,
  `serve testnet count log: 1 of 1`, `serve testnet stop rule: 1 of 1`,
  `serve testnet guards: 35 of 35`, `serve testnet redaction: 1 of 1`
  (`build/servetool --testnet-selftest`),
  `serve testnet absent input: 1 of 1` (`build/servetool --testnet` with
  the 3 inputs not set) and `serve testnet negatives: 4 of 4`
  (`build/servetool --testnet-negative KIND`). The block also fails on a
  hex prefix in the output. Solo S18b block CPU `0.09 s`. The S18b u5
  hand mutant run has 20 of 25 KILLED (3 equivalent survivors, 2
  survivors at the limit of the test oracle).
- Agent skill rows (S20, A3, `Q-S20-1 (a)`, `D-S20-s4-1`, `D-S20-s5-1`):
  `build/skilltool` (`test/skilltool.c`, the 18th binary, a C99 port)
  checks `skills/gavel-lang/SKILL.md` against the 5 examples
  `examples/skill/g1-second-price.lang` to `g5-demo.lang` and runs the 3
  negative fixtures `test/skill/changed-quote.md`, `test/skill/no-text.md`
  and `test/skill/bad-exit.md`. The `test/gate.sh` S20 `skill` block adds
  4 kept lines (`91 + 4 = 95`): `skill checks: 5 of 5`, `skill quotes: 5
  of 5`, `skill outputs: 24 of 24`, `skill negatives: 3 of 3`. Solo S20
  block CPU `6.25 s` (budget `7.0 s`, `D-S20-s5-1`). The S20 u5 hand
  mutant run has 39 of 55 KILLED, each as predicted (13 survivors are
  paired guard-necessity proofs, 3 survivors are at the limit of the
  oracle of the 3-fixture port).
- Token rows (S21, A6, `Q-S21-1..5 (a)`, `D-S21-s4-1`): `build/tokcount`
  (`test/tokcount.c` and the test-only `test/sha256.c`, the 19th binary,
  a C99 port) checks the SHA-256 hashes and the estimate of the 15
  counted files in `docs/TOKEN-BASELINE.md`. The `test/gate.sh` S21
  `tokens` block adds 2 kept lines (`95 + 2 = 97`): `token report hashes:
  15 of 15` and `token estimate: passed`. The negative fixture
  `test/token/bad-hash.md` (1 changed hash) must give 1 `FAIL` line and
  exit 1; it has no kept line. `make check-baseline` (not part of `make
  check`) printed `token outputs: 10 of 10` in S21. It now prints `5 of 5`:
  the Rust files are fixed text, and their outputs were last compared on
  2026-12-11. The S21 u5 hand mutant run has 41 of 57 KILLED, each as predicted (14 survivors are paired
  guard-necessity proofs, 2 survivors are at the limit of the oracle of
  the 1-fixture port).
- Close verification (S22, M0 close, `Q-S22-1..6 (a)`): `llms.txt` grows
  from 19 to 23 links (`SPEC.md`, `probe/CAPABILITY.md`, `docs/STATUS.md`,
  `docs/VALIDATION.md`), `test/metatool.c` extends `LLMS_CORE` from 11 to
  15, drops `LLMS_DRAFTS` and updates `unit_llms` (`build/metatool --unit`:
  `meta unit: 6 passed`; `--check`: 4 of 4; all 5 `--negative` kinds
  rejected; `make check-clang` 0 warnings). `test/gate.sh` stays untouched
  at 97 kept lines and 19 binaries. The S22 u4 copy-tree hand mutant run
  (`W/s22/u4-mutants.md`, M1..M8 across `llms.txt`, `test/metatool.c` and
  `SPEC.md`) has `8 of 8` KILLED. The S22 u6 final close gate (`make -B
  check`, quiet host, 4 GiB fail-closed RSS guard) has rc 0, guard none,
  0 B make stderr, 97 of 97 kept lines, 19 binaries (18 byte-equal to
  S21, `build/metatool` at its S22 hash), 1225.3 s children CPU (inside
  the 1380 s budget), 1325.5 s wall and 1348048 KiB peak tree RSS; `make
  check-baseline` has `token outputs: 10 of 10`.

## 11. Port sources

| Source | What | Where |
|---|---|---|
| lang-template 5265a2a | the tcc-wasm kit | `hosts/tcc-wasm` |
| ratify-lang a46d5df, 71f2c22, 796f442, 08cfe5d | a46d5df (S2, Q-S0-14 (a), Q-S2-1 (a)): the Cubical TT kernel, a port of permit-lang 3d47120 without R0, the affine layer and the domain words: `src/front/`, `src/main.c`, `test/fronttool.c`, `test/pathtool.c`, `test/review.sh`, `test/gate.sh`, `domain/domain.lang` and the kernel rows. 71f2c22 (S3): the R0 reading, `REFUSE_PARTIAL`, `src/wasmop.h`, the no-trap Wasm writer, `test/notraptool.c`, the trap row. 796f442: R1, the governance layer, the Wasm engine; not its host-import ABI (Q-S0-13 (b)). 08cfe5d (S10, S11, S12): the Wasm engine (`host/engine.{c,h}`, `host/wasmread.{c,h}`), the RFC 8785 JSON/JCS layer (`src/jsonout.{c,h}`, `host/jsonin.{c,h}`, `host/jcs.{c,h}`, originally permit-lang), `test/jsontool.c`, `test/reporttool.c`, the `report.c` / `docs/REPORT-JSON.md` pattern, and the S13 Noir library-export form (`src/front/noir.{c,h}`, `noir/` lib + bin package layout, bytes-only gate, `docs/NOIR-RELATIONS.md`, Q-S12-1 (a), Q-S12-3 (a)) | docs/PLAN.md; seed 55310c5 docs/PLAN.md lines 43 to 128; S2 surveyed the kernel; S3 surveys the R0 delta; S10 and S11 port 08cfe5d; S12 follows 08cfe5d S13 Noir lib form |
| sealed-lang 30d4d5f | the eligibility relation, hu, cm, `slashUsr` on chain | SPEC.md |
| quorum-lang 8d1a113 | `src/crypto` (bn254, elgamal, bgw, dkg): the reference of the guest prelude and a C oracle in the gate (Q-S1-3 (b)) | src/crypto |
| Wang, Ranellucci, Katz (CCS 2017) | WRK authenticated garbling (Q-S1-1 (b)); no sibling source | the paper |
| permit-lang b7e1228 | `langc mcp`, `check --json`, SKILL.md, the token comparison | docs/PLAN.md |
| mandate-lang 33556e9 | the x402 route | docs/VALIDATION.md line 51, test/run/mandate-x402.script |
| auction-lang 0c599f1 | the auction laws (theorem names) | Lean sources |
| pontoon-lang f9aeaf0 | S15 (`Q-S15-1..3 (a)`): canonical printer `src/front/fmt.{c,h}`, comment recording in `src/front/lexer.{h,c}` (without `REFUSE_CKKS`), declaration end positions in `src/front/ast.h` and `src/front/parser.c`, `fmt` CLI in `src/main.c`, position-free AST dump helpers in `test/fronttool.c`, and S15 gate block shape in `test/gate.sh` | `src/front/fmt.{c,h}`, `src/main.c`, `test/fronttool.c`, `test/gate.sh` |
| rampart-lang a14f8ef | S18 (`D-S18-1`, `Q-S18-1..9 (a)`): Base64 `src/b64.{h,c}`, x402 v2 wire layer and plain HTTP/1.1 POSIX TCP facilitator client `src/x402.{h,c}`, HTTP/1.1 server and count log `src/serve.{h,c}`, loopback facilitator stub `test/x402stub.c`, integration harness `test/servetool.c`, and `docs/SERVE.md` shape; adapted for gavel-lang's 5 tools at `$0.01`, `GAVEL_*` envs with required `--network`, `USAGE`/`IO` startup diagnostics, `--kit serve` refusal, and new `/mcp` `Origin` and `MCP-Protocol-Version` checks (`D-S18-9`) | `src/b64.{h,c}`, `src/x402.{h,c}`, `src/serve.{h,c}`, `test/x402stub.c`, `test/servetool.c`, `docs/SERVE.md` |

## 12. Slices

One session for each slice: scope, gate, mutants, docs, close.

| Slice | Work | Status |
|---|---|---|
| S0 | Seed from tcc-wasm, DESIGN.md and the digest, this plan, README table, AGENTS.md; gate EXIT 0; seed commit; private repo | DONE |
| S1 | The USER rules section 14 and Q-S1-1 to Q-S1-10. Section 1 has the rulings. | DONE |
| S2 | Port the ratify-lang Cubical TT kernel (8.1, Q-S0-14 (a), Q-S2-1 (a) to Q-S2-4 (a)): ratify-lang a46d5df, name edits only, no R0. Gate: 29 examples, 17 parse refusals, 154 check refusals, 10 kit-only refusals, 1 time hint, 78 evals, 1 build refusal; the review, domain and path regressions pass. Mutants M1 (path ends), M2 (glue face), M3 (universe level): KILLED. | DONE |
| S3 | Port the ratify-lang 71f2c22 R0 delta (Q-S3-1 (a), Q-S3-2 (a)): R0 in the kernel and the Wasm writer, `REFUSE_PARTIAL`, `src/wasmop.h`, `test/notraptool.c`, the trap row (OI-4). `src/front/lower.c`, `src/wasm.c` and `src/ir.h` are back in the build, with the IR rows, the Wasm modules and the differential cases (OI-20). Gate: 30 examples, 17 parse refusals, 158 check refusals, 10 kit-only refusals, 1 time hint, 79 evals, 1 build, 1 ir lowered, 5 ir refusals, 2 ir lowerings, 4 notrap modules, 7 notrap bad rows, 10 spine evals, 33 Wasm modules valid, 998 differential cases with 0 mismatches; the review, domain and path regressions pass. These are the 71f2c22 counts: the 71f2c22 `test/gate.sh` line 287 has `test/ir/proof-trap.lang` in the Wasm and differential rows (an earlier ratify-lang S3 run had 32 modules and 958 cases). Mutants M1, M2 (`REFUSE_PARTIAL`), M3 (the div guard of the no-trap tool), M4 (`flag_norm`): KILLED. M5 (the `br_table` default) and M6 (the IF condition): equivalent. | DONE |
| S4 | `Amount`, `Bids`, `Rule`, `Outcome`, `outcome` (Q-S4-1 (a) to Q-S4-7 (a)); A1, A2, A4 in `domain/domain.lang`; `REFUSE_AMOUNT`, `REFUSE_BOUND`; the kernel slot `DaoOutcome` (OI-23). Gate: 32 examples, 17 parse refusals, 163 check refusals, 10 kit-only refusals, 1 time hint, 83 evals, 1 build, 1 ir lowered, 5 ir refusals, 2 ir lowerings, 4 notrap modules, 7 notrap bad rows, 10 spine evals, 35 Wasm modules valid, 998 differential cases with 0 mismatches; the review, domain and path regressions pass. `test/gate.sh` builds a Wasm module for each `examples/*.lang` file, so the two new examples add two modules. Mutants M1 (the `REFUSE_AMOUNT` site), M2 (the `REFUSE_BOUND` site), M3 (`amMax`, A1), M4 (`bdSecond`, A2), M5 (the `bdArg` tie-break, A4): KILLED. | DONE |
| S5 | `Hash`, `Party`, `Members`, `Committee`, `Certificate`, `Params`, `checkCert`, `outcomeOf` and the Size and Sum words (Q-S5-1 (a) to Q-S5-11 (a)); G1 to G3 as proof fields (`cmSafe`, `cmCensor`, `prFork`); `REFUSE_SAFETY`, `REFUSE_CENSOR`, `REFUSE_FORK` (Q-S5-9 (a)); the committee half of `REFUSE_BOUND` (`COMMITTEE_BOUND` 1024). Gate: 34 examples, 17 parse refusals, 169 check refusals, 10 kit-only refusals, 1 time hint, 89 evals, 1 build, 1 ir lowered, 5 ir refusals, 2 ir lowerings, 4 notrap modules, 7 notrap bad rows, 10 spine evals, 37 Wasm modules valid, 998 differential cases with 0 mismatches; the review, domain and path regressions pass. Changes against S4: examples 32 to 34 (`examples/committee.lang`, `examples/committee-bound-edge.lang`), check refusals 163 to 169 (6 rows), evals 83 to 89 (6 committee rows), Wasm modules 35 to 37 (the 2 new examples); all other counts are the same. Mutants M1 (the `REFUSE_SAFETY` mapping), M2 (the `REFUSE_CENSOR` mapping), M3 (the `REFUSE_FORK` mapping), M4 (`COMMITTEE_BOUND` 1025), M5 (G1 `f <= t`), M6 (G2 with f dropped), M7 (G3 with `ta` for `ta + ta`): M1 to M7 KILLED (7/7). | DONE |
| S6 | `Slot`, `Height`, `AucID`, `Root`, `Handle`, `Commitment`, `Deposit`, `EligibilityProof`, `Sealed`, `SealedBid`, `Reason`, `Verdict`, `elgVrf`, `admit`, `slash`, `Opening`, `release`; the deadline fields of `Params` (`prSlot`, `prStampEnd`, `prRelease`, `prOrder`); P2, P3; `REFUSE_PEEK`, `REFUSE_DEADLINE`; the sealed and handle bounds (Q-S6-1 (b) to Q-S6-9 (a)). Gate: 36 examples, 17 parse refusals, 177 check refusals, 10 kit-only refusals, 1 time hint, 104 evals, 1 build, 1 ir lowered, 5 ir refusals, 2 ir lowerings, 4 notrap modules, 7 notrap bad rows, 10 spine evals, 39 Wasm modules valid, 998 differential cases with 0 mismatches; the review, domain and path regressions pass. Changes against S5: examples 34 to 36 (`examples/sealed.lang`, `examples/sealed-bound-edge.lang`), check refusals 169 to 177 (8 rows), evals 89 to 104 (15 sealed rows), Wasm modules 37 to 39; all other counts are the same. Mutants M1 (the `REFUSE_PEEK` site), M2 (the `prOrder` code), M3 (the `opOk` code), M4 (`openMsg` at the stamp end), M5 (`slash` without the equal-commitment test), M6 (`htLe` for `htLt`), M7 (`SEALED_BID_BOUND` 1025), M8 (`HANDLE_BOUND` 1025): M1 to M8 KILLED (8/8). | DONE |
| S7 | `Ballot`, `Ballots`, `Amendment`, `authorize`, `amendCheck`, `Entry`, `Log` (CM), `append`, `paramsAt`, `Machine` (CC), `Verdicts`, `replay`, `slashedOf` (Q-S7-1 (a) to Q-S7-10 (a)); G4 (`appendNilL`, `appendNilR`, `appendAssoc`), G5, P3 on the log (`p3Replay`); `REFUSE_REC` renamed `REFUSE_FIXPOINT`, `REFUSE_TIME` renamed `REFUSE_CLOCK`; the ballot half of `REFUSE_BOUND` (`BALLOT_BOUND` 1024); a linear `szLe`. The S7 word is `amendCheck`, not `amend`: the DAO prelude word `amend` (`src/front/front.c`) gave `REFUSE_NAME` (rule R4) in the regimes and oneuse examples. Gate: 37 examples, 17 parse refusals, 182 check refusals, 10 kit-only refusals, 1 time hint, 115 evals, 1 build, 1 ir lowered, 5 ir refusals, 2 ir lowerings, 4 notrap modules, 7 notrap bad rows, 10 spine evals, 40 Wasm modules valid, 998 differential cases with 0 mismatches; the review, domain and path regressions pass. Changes against S6: examples 36 to 37 (`examples/log.lang`), check refusals 177 to 182 (`amend-self`, `bound-ballots`, `time-deadline`, `time-expires`, `time-timeout`), evals 104 to 115 (11 log rows), Wasm modules 39 to 40; all other counts are the same. Mutants M1 (the `REFUSE_FIXPOINT` site), M2 (the `eaOk` code), M3 (the `deadline` time word), M4 (`append`, cons case: a domain load failure), M5 (`paramsAt` at height 0), M6 (`entryVerdict` slash case), M7 (`entrySlashed`), M8 (`BALLOT_BOUND` 1025): M1 to M8 KILLED (8/8). | DONE |
| S8 | `Word` and its native ops, `REFUSE_WORD`, the `SwapWord` rename, the Fr and Fp field, the C oracle, `REFUSE_APPROX`, the ASSUMED rows (Q-S8-1 (a) to Q-S8-9 (a)). Four units: u1 the `SwapWord` rename and the machine `Word` (CORE_WORD, VAL_WORD, ops, literals, `REFUSE_WORD`, the Wasm i32 lowering, `examples/crypto.lang` with 15 Word defs); u2 the field (`Fe` of 8 Words, `FeMod`, `frMod`, `fpMod`, `feAdd`, `feSub`, `feMul`, `feToMont`, `feFromMont`, `fePow`, `feInv`, `Fr`, `Fp`); u3 the C oracle (`src/crypto` from quorum-lang 8d1a113, `test/cryptotool.c`, `test/crypto/crypto.lang`, 424 rows); u4 `REFUSE_APPROX` (the list from ratify-lang 2aaaac6, four sites). Cost: `feMul` 9182 eval steps; the `frInv` eval row 3713353 steps and 303.4 MiB, under `EVAL_FUEL_STEPS` (20M at S8, 40M from S8b) and the 1 GiB arena. Gate: 38 examples, 18 parse refusals, 186 check refusals, 10 kit-only refusals, 1 time hint, 150 evals, 424 crypto oracle rows with 0 mismatches, 41 Wasm modules valid, 1846 differential cases with 0 mismatches; the other counts are the S7 counts. Changes against S7: examples 37 to 38, parse refusals 17 to 18, check refusals 182 to 186, evals 115 to 150, the new crypto oracle line, Wasm modules 40 to 41, differential cases 998 to 1846. Two old rows named a def `double` and now name it `twice` (`test/check/amount-elim.lang`, `test/fronttool.c`). Mutants M1 (the `REFUSE_WORD` site), M2 (the `APPROX_WORDS` list), M3 (the `frMod` n0 constant), M4 (`w_mulhi`), M5 (the `LEX_WORD_RANGE` test): M1 to M5 KILLED (5/5). | DONE |
| S8a | Poseidon circomlib t=3, keccak-256, `Pt1` with a Jacobian scalar multiply, `schnorrCheck`, `party (ptKey : Pt1)`, the certificate entry (ctR, ctS), the message words poseidon2(tag, poseidon2(x, y)), oracle rows in `test/crypto/crypto.lang`, `schnorr.c` from ratify-lang (closes OI-25 and OI-30). Built (Q-S8a-1 (a) to Q-S8a-10 (a)): the builtins `feMulC` and `ptMulC`; keccak-256 (`keccakF`, `kcChallenge`); Poseidon (`poseidon2`, the constants as data); `Pt1` and `ptMul`; `schnorrCheck` (the C check `sc_verify` is in `test/cryptotool.c`; there is no `schnorr.c` copy); `szToFe`, `hsMsg`, `hsOf`; the fixtures; the switch of `Hash` (Fe tag), `Party` (Pt1 key) and `Certificate` (signed entries); `szPair` and `szTri` out; the open `wEq` rule, the sealed defs and the memo. Gate: 501 oracle rows with 0 mismatches, 190 check refusals, 152 evals, 42 Wasm modules, 1910 differential cases, about 400 to 650 s. Mutants: 9 of 9 KILLED. | DONE |
| S8b | The crypto prelude part 2 (Q-S1-4 (b)): the BN254 pairing and the Noir verifier (`elgVrf`, the outcome proof, the TFHE share proof); the run time (OI-17). Built (Q-S8b-1 (a) to Q-S8b-20 (a)): the C builtin `pairCheckC` with the on-curve and G2 subgroup checks; the guest spec (the tower Fp2, Fp6 and Fp12, the Miller loop, the final exponentiation, `pairCheck`; `mdGate2` keeps the spec stuck at check time); `g16Verify` (sealed; the MSM with `ptMulC`, then one check of 4 pairs) with the families `G16Vk`, `G16Pubs` and `G16Ics`; the keys `eligVk`, `outcomeVk` and `shareVk` as domain data; `EligibilityProof := elgProof (epA : Pt1) (epB : Pt2) (epC : Pt1)` and `elgVrf` on Groth16 (closes OI-28); `OutcomeProof` with `outcomeVrf`, and `ShareProof` with `shareVrf`; the golden files in `test/noir/` (the Alg 2 eligibility circuit with 2 proofs, stub outcome and share circuits; the generation tools are not in the gate); `build/cryptotool noir NAME DIR` (the C Groth16 check and the key converter); the C pairing oracle with the EIP-197 known answers of revm-precompile 32.1.0; a fresh fuel for each declaration and `EVAL_FUEL_STEPS` 40M; the examples use the golden statements. There is no `amToFe` word: `outcomeVrf` is the fifth `Amount` reader. Gate: 537 oracle rows with 0 mismatches, `noir: 4 golden proofs passed`, 192 check refusals, 152 evals, 42 Wasm modules, 1910 differential cases, about 420 to 630 s of CPU time for one run. Mutants: 29 of 29 KILLED. New open items: OI-37, OI-38, OI-39. | DONE |
| S8c | The crypto prelude part 3: ChaCha20 and the seed input (Q-S1-10 (a)), the MPC output check. Built (Q-S8c-2 to Q-S8c-5): ChaCha20 of RFC 8439 as guest defs over `Word` (`CcSt`, `ccQr`, `ccDbl`, `ccRounds`, `ccBlock`, `ccBlockOf`; no C builtin); the family `Seed` (`seed8`, 8 Words) and `sdExpand` (key = the seed, counter = the block index, nonce = (stream tag, 0, 0)); `ccGate` keeps a block stuck at check time while the first seed word is open; the C ChaCha20 oracle in `test/cryptotool.c` with the RFC 8439 known answers of the sections 2.1.1, 2.3.2 and 2.4.2, and 34 rows in `test/crypto/chacha.lang`; `outcomeAtt`, the n-of-n attestation check of the MPC output (each member signs the outcome message hsMsg (3, auction tag, hsMsg (4, winner handle, price)); it rejects noncanonical winner handles and is the sixth `Amount` reader); the fixture OuA and 10 rows in `test/crypto/att.lang`. The checker, the lowering and the Wasm entry do not change. Gate: 581 oracle rows with 0 mismatches; the other counts are the S8b counts. Mutants: 7 of 8 KILLED (M1 `ccRn10` with 9 steps, M2 a rotate of `ccQr`, M3 the argument order of `sdExpand`, M5 a rotate of the C oracle, A1 `mbLen` to `cmT`, A2 the price out of the message, A3 the tag 3 to 1); no gate row sees M4 (`ccGate` with `wEq w w`, OI-43). New open items: OI-40 to OI-45. | DONE |
| S9a | T1 part 1a (Q-S9-5 (a)): the kernel lowering to Wasm with `outcome` as the first entry, no crypto. Built (Q-S9-1 to Q-S9-3, Q-S9-6 to Q-S9-8, Q-S9-39): the run-time `elim`, the bounded walk, the input ABI (the exported memory and the host region), `Amount` and `Size` as one `i64` word (`amSucc` on a run-time Amount gives `REFUSE_LOWER`), the status (1 = a list count above 1024) and the out words, the kit wrapper `outcomeT1` in `domain/t1.lang`, the refusal of an entry named `memory` in a module with a host-form entry, a list argument form in `langc eval`, and the host form in `test/run-wasm.mjs`. Gate: 48 Wasm modules valid, 2747 differential cases, 18 differential and 5 golden T1 rows, all with 0 mismatches; 8 ir refusals. Mutants: 15 of 17 KILLED (M1 to M10, M10b, M12, M13, M15, M16); M11 (the walk stop) and M14 (the `VAL_PI` item) are accepted survivors. | DONE |
| S9b | T1 part 1b: admit, slash, release, authorize and amendCheck as T1 entries (the crypto prelude in Wasm). Built (Q-S9-4 (a), Q-S9-9 (b), Q-S9-10 (a), Q-S9-11 (b), Q-S9b-u2-1 to Q-S9b-u6-5): the C builtins `keccakFC` and `poseidonPermC`; emitted Wasm kernels for `feMulC`, `keccakFC`, `poseidonPermC`, `ptMulC` and `pairCheckC`, with a fixed scratch area (4096 bytes, 65536 bytes in a module with the pairing kernel); the eval Amount limit 256 (eval skips an `ih` that the step does not use); the fixed-slot entry form with the status 1 (a bound or tag guard) and the status 2 (a law fails, `Sum Unit R`); the T1 wrappers `admitT1`, `slashT1`, `releaseT1`, `authorizeT1` and `amendCheckT1` in `domain/t1.lang`; a closed `Certificate` with more than 1024 entries gives `REFUSE_BOUND` (Q-S9b-u4a-3); a slot entry with a list result writes the count word at byte 64 + 8 * S of the host region (S = the slot words before the out-list slot), then the elements, and the host reads the list only on the status 0 (on the walk status 1 the element words are partly written); an enum or `Sum Unit Unit` slot word at or above its constructor count gives the status 1, tested before the body. Gate GREEN (the CPU of record is 941.6 s, USER s42). Mutants: 40 KILLED, 3 recorded survivors (AM2, DEC8IDX, D4SUM). | DONE |
| S9c | T1 part 1c: paramsAt and replay (the Log). Built (Q-S9c-1 to Q-S9c-14, O-s1-1 (a)): the step entry form (one T1 call for each log entry; the host keeps the current Params and the slashed Handles between calls), `paramsAtT1` (the Params at height h + 1 from the Params at h and entry h; an amend entry runs `amendCheck`, status 2 on a failure) and `replayT1` (the slash step: the Verdict and the next Handles) in `domain/t1.lang`. The kernel writes a slot result as an image in the layout of its slot parameter (`paramsAtT1`: 16393 words at byte 794864; `replayT1`: 8195 words); `test/run-wasm.mjs` reads it with the call word `mem:B:N`. A program def with a slot parameter and a Sum or non-word family result is a named refusal in the kit modes abi, ir and build (O-s1-1 (a), Q-S9c-12 (a)). The kernel has no log bound (Q-S9c-5 (a), OI-36). Gate GREEN: 51 Wasm modules, 4315 differential cases, 49 differential and 12 golden T1 rows, 47 differential and 7 golden slot rows, all with 0 mismatches (the CPU of record is 736.4 s at load 8 to 42, s20). Mutants (the u6 kit record): 11 of 11 KILLED (P1 to P7, R1 to R4); 6 of them (P3, P5, P6, P7, R3, R4) die only by the IR head row (Q-S9c-16, default (a)). | DONE |
| S10 | T1 part 2: `gaveld`, the Wasm engine (Q-S0-15), the demo D1 to D8. Built (Q-S10-1 to Q-S10-23): own C99 Wasm engine (`host/engine.c`, `host/engine.h`, `host/wasmread.c`, `host/wasmread.h`) ported from ratify-lang 08cfe5d with the 4 i64 ops (`I64_AND`, `I64_XOR`, `I64_SHL`, `I64_SHR_U`), 8 MiB module bound and 16384-page (1 GiB) memory bound; `test/enginetool.c` and `build/enginetool` (`$(CC) -O2`, Q-S10-9 (a)); `host/gaveld.c` and `build/gaveld` in replay mode (sparse `B:H,...` groups at absolute bases, 6 kinds `params`, `amend`, `slash`, `admit`, `release` and `outcome`, full memory clear before each call, `ENTRY_MAX` 4096, `LINE_CAP` 2 MiB); `test/engine/`, `test/gaveld/` (4 closed-log and 11 malformed rows), `test/demo/D1` to `D8` (2 bidders, probe plus `demo.py`, Q-S10-19 (a)), and the `slashT1` golden row in `test/ir/t1-rows.txt` (Q-S10-10 (a)). Gate GREEN: 51 Wasm modules, 4315 differential cases, 1568 kernel wasmtime cases, 49 differential and 13 golden T1 rows (8 abi, 7 ir), 4 engine load refusals, 8 engine rows, 15 gaveld rows, 8 demo rows, 47 differential and 7 golden slot rows (17 abi, 6 ir, 2 locals), all with 0 mismatches (the CPU of record is 1045.0 s at load 10 to 12, s17). Mutants (u6): 23 of 26 KILLED, 3 SURVIVED, 0 INVALID (Engine 6/7, gaveld core 11/13, U3/demo 6/6); documented survivors `E5` (`load_word` byte 7), `G3` (`parse_group` upper span tail) and `G6` (`step_amend` `p_img` update) per Q-S10-23 (a). New open item: OI-46. | DONE |
| S11 | T5: the JSON report, `docs/REPORT-JSON.md`. Built (Q-S11-1 to Q-S11-8 (a)): RFC 8785 (JCS) JSON layer ported from ratify-lang 08cfe5d (`src/jsonout.{c,h}`, `host/jsonin.{c,h}`, `host/jcs.{c,h}`), `langc [--kit] report PROG` (`src/front/report.{c,h}`, `src/main.c`), `test/report/` (4 golden pairs `empty`, `params`, `outcome`, `log` plus `refused.lang`), `test/reporttool.c` (`build/reporttool`, 2 write-error rows), `test/jsontool.c` (`build/jsontool`, 5 escape rows) and `docs/REPORT-JSON.md`. Gate block (`test/gate.sh:641-681`) alone: 1.05 s real, 0.98 s CPU, 201 MiB RSS (< 10 s, Q-S11-4 (a)). Full u4 gate GREEN on `3afbe9b` (first full gate on committed `host/gaveld.c`): adds `report rows: 5 checked`, `report write errors: 2 checked` and `json escapes: 5 checked` (33 kept lines, 0 failures); children CPU 816.7 s (within 1080 s budget, Q-S11-4 (a); drop from 1045.0 s cause not measured), peak tree RSS 2597584 kB. Mutants (u5, M1 to M10): 10 of 10 KILLED, 0 SURVIVED, 0 INVALID. OI-10 and OI-14 stated in `program.leaks` and `docs/REPORT-JSON.md`. | DONE |
| S12 | T2: the ZK relation export (Q-S0-9 (a), Q-S0-10 (a)) and the TFHE share relation (Q-S1-8 (a)), `docs/NOIR-RELATIONS.md`. Built (Q-S12-1 to Q-S12-9 (a)): `langc [--kit] noir PROG` (`src/front/noir.{c,h}`, `src/main.c`, sharing `report_params` in `src/front/report.{c,h}`, ratify-lang `08cfe5d` S13 lib form) emitting `RULE_`/`RESERVE_`/`N_`/`T_` globals per closed `Params` def and `r_elig`, `r_outcome` (`bids_cm` 4th public OI-47, `noSale = (0, 0)` OI-44) and `r_share` (centered `|e| <= bnd`, `k = wrap + 1`, `share_cm`, LWE test defaults OI-16), `REFUSE_NOIR` on name clashes or `u32` overflow; packages `noir/{gavel,elig,outcome,share}`; `build/cryptotool noirkat DIR` (6 KAT files); goldens `test/noir/auction.{lang,nr}`, `none.{lang,nr}`, `refuse/clash.lang`; S8b `test/noir/{elig,elig2,outcome,share}` untouched. Gate block (`test/gate.sh:682-751`) alone (u2): 1.35 s real, 1.29 s CPU, 183 MB max RSS (< 10 s, Q-S12-4 (a)). Offline `nargo 1.0.0` validation (u3, outside gate, Q-S12-3 (a)): 13 steps rc 0, 0 warnings, 36/36 tests (elig 7, outcome 13, share 16), ACIR/Brillig 7595/0, 10226/17, 13336/8 (expression width not measured), peak 248.2 MiB max RSS, 16.458 s wall / 17.360 s nargo CPU, S8b Prover cross-check 0 mismatches. Full u4 gate GREEN on `343e313`: adds `noir rows: 2 checked`, `noir refusals: 1 checked`, `noir package: 1 checked`, `noir io: 1 checked`, `noir kat: 6 checked` (38 kept lines, 0 failures); children CPU 853.2 s (within 1080 s budget, Q-S12-4 (a); S11 close 944.7 s), wall 948.4 s, peak tree RSS 2109984 kB, 0 warnings. Full u7 close gate GREEN (`EXIT 0`, `CMP rc 0` vs `gate-s12-u4-want.txt`, 0 warnings, peak tree RSS 2831696 kB, children CPU 1113.3 s / wall 1368.6 s, +33.3 s over 1080 s under two concurrent gates, cause not measured, USER accepted). Mutants (u5): C/KAT 10/10 testable KILLED, 0 SURVIVED, 2 NOT TESTABLE (`C11`, `C12`); Noir emitter 26/27 KILLED, 1 SURVIVED (`D10` `assert(N <= 65536)` in `noir/gavel/src/lib.nr`, real total 27, `N = 65537` test fit not measured). Review validation: the zero-handle, zero-price sale regression fails before the fix and passes with the fix; 37/37 Noir tests and all 3 witness fixtures pass. New open item: OI-47. | DONE |
| S13 | T3: the FHE compare circuit, the depth bound (F1), the share checks (Q-S1-4 (b), OI-16), `docs/TFHE-CIRCUIT.md`. Built (Q-S13-1 to Q-S13-6 (a)): `langc [--kit] tfhe PROG [--bids M] [--bits W]` (`src/front/tfhe.{c,h}`, `src/main.c`, defaults `M = 8`, `W = 16`, ranges `2..1024`, `1..64`, RFC 8785 JCS JSONL with `program.tfhe_params` and `circuit` per closed `Params` def); balanced tournament tree + prefix comparator (`emit_gt`), constant folding, static F1 bootstrap depth bound `B(rule, M, W)` (`NOT` cost 0, two-input gates cost 1), `REFUSE_DEPTH` on `reserve >= 2^W` or `gate_count > 65536` before stdout, `SIGPIPE` IO guard; pinned CGGI 128-bit parameters `V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128` (`LWE_N = 918`, `Q = 2^64`, `B = 2^46`, keygen `EXTERNAL`, closing OI-16) emitted in `program.tfhe_params` and `src/front/noir.c` (`TFHE_LWE_N/Q/B`, `tfhe_params_in_range` in `noir/share/src/main.nr`); `build/tfhetool` (`test/tfhetool.c`) independent JCS/schema/depth verifier + 64-way bit-parallel clear Boolean simulator (`8 circuits, 12564 vectors, 0 mismatches`, exhaustive on `small2`/`small3`, edge + 512 random on `auction`/`zero`); goldens `test/tfhe/{auction,zero,none,small2,small3}.jsonl` and `refuse/resbig.lang`; guest `DecShare`, `DecShares` (`DEC_SHARE_BOUND = 1024` in `src/front/check.c`, `test/check/dec-shares-bound.lang`), `dsHas`, `dsCountFrom`, `checkShares` (`test/crypto/share-check.lang`, 5 evals; OI-45 `crypto.lang` check `+0.01 s`), T1 `shareVrfT1` (`domain/t1.lang`, 592 slot bytes `64..656`, `test/ir/t1-rows.txt` +2 D/+1 E/+1 I), `gaveld` `KIND_SHARE` (`host/gaveld.c`, standalone `share`, `test/gaveld/share.{txt,want}`). Solo S13 gate block (u2): `1.90 s` CPU (`2.69 s` real, `180.8 MiB`). Offline `nargo 1.0.0` (u3): 14/14 checks rc 0, 0 warnings, 38/38 tests (elig 7, outcome 14, share 17), ACIR/Brillig 7595/0, 10241/17, 13336/8, peak `234 MiB`; standalone `tfhetool` `0.057 s` CPU (`69.8 MiB`). u4c root-caused a 4 GiB tree RSS cap hit in `t1 rows` to Node `v23.10.0` Liftoff allocating `8.71 GiB` compiling `admitT1` (identical in HEAD and S13); USER ruled Option (b) switching `test/gate.sh` t1 node batches from `--liftoff --no-wasm-tier-up` to `--no-liftoff` (superseding S9b `D-u5-3`). Full u4 gate GREEN on `ab468e6`: 43 kept lines (`EXIT 0`, 0 failures, 0 warnings), children CPU `774.1 s` (within 1080 s budget), wall `801.1 s`, peak tree RSS `1963536 kB` (`1.87 GiB`). u7 close gate GREEN on `ab468e6` (after u6 docs): `EXIT 0`, `CMP rc 0` vs the u4 kept lines (`07cae934`, 43 lines), 0 failures, 0 warnings, children CPU `832.8 s` (within 1080 s budget, two other repo gates running), wall `923.6 s`, peak tree RSS `1865664 kB` (`1.78 GiB`), binaries byte-identical before and after `make -B`. Mutants (u5, copy-tree): 30/30 KILLED, 0 SURVIVED, 0 INVALID (`T1..T12` 12/12 incl. 6/6 live `tfhetool` kills; `S1..S5` 5/5; `D1..D5` 5/5; `G1..G3` 3/3; `N1..N5` 5/5 incl. 4/4 `nargo` kills). | DONE |
| S14 | T4: the Bristol Fashion circuits for WRK (Q-S1-1 (b)), `docs/BRISTOL-CIRCUIT.md`. Built (Q-S14-1 to Q-S14-6): `langc [--kit] bristol PROG [--kind auction\|tally] [--params NAME] [--bids M] [--bits W]` (`src/front/bristol.{c,h}`, `src/main.c`, sharing `report_params`, defaults `--kind auction`, `M = 8` in `2..1024`, `W = 16` in `1..64`) emitting KU Leuven Bristol Fashion `{AND, XOR, INV}` circuits with 1-AND-per-bit Kolesnikov-Schneider comparator and Free-XOR mux (T3 auction semantics, A4 tie-break, `secondPrice` reserve floor), `(n - hw(n))`-AND column-compression tally popcount (`sum >= ta`, `ta > n` single constant-0 gate), lazy `zero = XOR(0, 0)` tail alignment, `REFUSE_BRISTOL` before stdout, and `SIGPIPE` IO guard; `build/bristoltool` (`test/bristoltool.c`, `tcc` + `check-clang`) strict format/DAG verifier on all circuits + 64-way exhaustive simulation when `inputs <= 12` (`Q-S14-4 (b)`); 7 fixtures and 16 goldens under `test/bristol/` (totals: 7272 gates, 2829 ANDs, 11042 vectors, 150992 bytes). Solo S14 + usage block (u2): `2.51 s` CPU (`2.66 s` real, `175.6 MiB`), 0 FAIL. Standalone verification (u3): T3 vs T4 vs Python oracle `10880` exhaustive vectors, 0 mismatches; `M = 2, W = 64` 4 circuits structural pass; tally `--kit` scaling `n = 12` exhaustive (`4096` vectors), `n = 13` structural, `n = 256` (`0.633 s` CPU, `574.0 MiB`), `n = 512`/`1024` rc `1` `langc: OOM: com: the arena limit is reached` (which allocation fills the arena: not measured); `ta = 0` unreachable under G1-G3. Full u4 gate GREEN on `23cf008`: 47 kept lines (s13 43 + 4 bristol lines: `bristol rows: 16`, `bristol refusals: 5`, `bristol io: 1`, `bristol sim: 16 circuits, 11042 vectors, 0 mismatches`), `EXIT 0`, 0 failures, 0 warnings, children CPU `975.3 s` (within 1080 s budget), wall `1080.2 s`, peak tree RSS `1279824 KiB` (`1.22 GiB`), binaries unchanged. Mutants (u5, copy-tree): `34/35` KILLED, `1` SURVIVED, `0` BUILD_FAIL, `0` GUARD_FAIL (`B1..B20` 20/20 incl. 16/16 live `bristoltool` semantic kills; `M1..M3` 3/3; `V1..V5, C1..C5` 9/10 with `V4` weakened `parse_gate_2in` DAG guard surviving per `Q-S14-4 (b)` no negative parser tests; `G1..G2` 2/2). `OI-31` updated to "until S14b"; `OI-47` kept open (`Q-S14-5 (a)`); `V4` accepted (`Q-S14-7 (a)`); new `OI-48` committee arena limit (`Q-S14-8 (a)`). Close gate (u7) on `23cf008` (after u6 docs): `EXIT 0`, `CMP rc 0` vs the u4 kept lines (`af7690fc`, 47 lines), 0 failures, 0 warnings, children CPU `771.8 s` (within 1080 s budget), wall `799.0 s`, peak tree RSS `1944528 KiB` (`1.85 GiB`), binaries byte-identical before and after `make -B`. | DONE |
| S14b | T4 part 2: the WRK party program in the module (Q-S1-2 (b)), `docs/WRK-PROTOCOL.md`. Built (Q-S14b-1 to Q-S14b-8): WRK prelude and concrete share types (`WrkCode`, `Block128`, `PeerBlocks`, `PeerBits`, `ABit`, `ATriple`, `GarbledRow`, `GarbledGate`, `WrkWire`, `Word32`) appended to `domain/domain.lang` (lines 1967-2932, `Sealed` untouched for T1 replay, check-time loop gating `wrkGateBlk`/`wrkGateW32`); dedicated `domain/wrk.lang` module (`1,859,248 B`, 34 pure exports, `0` Wasm imports, `44` functions, `2` Wasm pages, `build/notraptool` `0` traps, `domain/t1.lang` unchanged at `7,569,350 B`) implementing Stage 0 init, Stage 1 Chou-Orlandi Base OT on BN254 G1 (`ptMulC`, precomputed `a^2*G`, `keccakFC` `0x4b570001w`), Stage 2 KOS15 COT (`sdExpand` 4-chunk ChaCha20 PRG, `32x32` tiled transpose, `GF(2^128)` check), Stage 3 `LaAND`/`aAND` + coin-flip bucketing `B = 3`, and Stages 4-5 TCCR garbling/eval/I/O decode; `build/wrktool` (`test/wrktool.c`, `cc -std=c99 -O2 -Wall -Werror`, `make check-clang` 0 warnings, links `host/engine.c` + `host/wasmread.c`, zero crypto in C except test-only `gf128_mul_ref` in `kat`) with `kat`/`run`/`suite`; `test/gate.sh` adds 3 WRK kept lines (`wrk build: 1 module, 0 traps`, `wrk kat: 36 checked, 0 mismatches`, `wrk suite: 9 honest, 22 tamper, 0 mismatches`, 50 total kept lines, post-s8 want `W/s14b/gate-s14b-s8-want.txt`). Solo block (u2 pre-s8, `19 tamper`): `34.09 s` CPU (`34.71 s` real, `262.8 MiB` RSS; s2b ruling `(a)` kept full suite); standalone after s8 (`22 tamper`): `kat` `4.65 u + 0.12 s`, `suite` `35.19 u + 0.49 s` (post-s8 solo block not measured). Standalone verification (u3): full 128-bit Base OT (`--baseot full`, `B = 3`) PASS for `single-fp` (`n = 2`, `111.42 s` real / `17.9 MiB`), `small2-fp` (`n = 3`, `324.31 s` / `25.2 MiB`), `tally4` (`n = 4`, `673.81 s` / `32.3 MiB`, `~0.42 s/OT`); `tally7` (`n = 7`), `auction-fp` (`n = 2, 3`), custom seed, malformed refusals before Wasm load; 34 rows x 5 engines 0 mismatches; `OI-48` `langc` RSS (`check-wrk` `188.0 MiB`, `build-wrk` `262.9 MiB`, `build-t1` `658.6 MiB`, `n = 256` tally `0.47 s` CPU / `457.7 MiB`). Full u4 gate GREEN (pre-s8 `19 tamper`): `EXIT 0`, `guard none`, 50 kept lines, `1032.0 s` children CPU (within `1080 s` budget), `1068.8 s` wall, `1389008 KiB` (`1.32 GiB`) peak tree RSS, binaries unchanged. Copy-tree mutants (u5, 32 mutants, `0` KILLED_BUILD, `0` GUARD_FAIL, `0` TREE_DRIFT): s7 `23/32` KILLED (`W1..W6` 6/6, `D1..D14` 12/14, `H1..H8` 3/8, `G1..G4` 2/4, peak `272000 KiB`), then s8 ruling `(b)` closed all 5 real test gaps (`D3` regression golden pin, `D7` pinned `wrkOpenVerify` gate rows, `H1` 2-output gate row refusal, `H3`/`H4` `preproc bad slot 0..2`), rerun `5/5` KILLED -> `28/32` KILLED (the 4 remaining survivors `G3, G4, H7, H8` are expected; the other 27 mutants were last run at s7). Closes `OI-15` and `OI-31`, updates `OI-41` and `OI-48`, keeps `OI-39`/`OI-47` open and section 6 counts `10/13/2/6` unchanged. Close gate (u7) on `c622701` (after s8 fixes and u6 docs): `EXIT 0`, `CMP rc 0` vs `W/s14b/gate-s14b-s8-want.txt` (`bb06209c`, 50 lines), `guard none`, 0 failures, 0 warnings, children CPU `1042.9 s` (`831.9 u + 211.0 s`, within `1080 s` budget), wall `1089.3 s`, peak tree RSS `1394608 KiB` (`1.33 GiB`), all 12 `build/` binaries byte-identical before and after `make -B`. | DONE |
| S14c | `gaveld` member mode: the TCP links (Q-S1-9 (b)), the OS seed (Q-S1-10 (a), M3), and single-member WRK protocol rounds driving `wrk.wasm` via `host/engine.c` (Q-S14c-1 to Q-S14c-10). Built: shared zero-crypto macro-free `host/wrk_common.{h,c}` (extracted from `test/wrktool.c`, adding `wrk_zero`, LE helpers, exact hex parsers, `call_open_verify`, `wrk_coin_permute`); `host/wrk_net.{h,c}` (isolated `_DARWIN_C_SOURCE`/`_POSIX_C_SOURCE`, `gaveld member` CLI, `getentropy(32)` fail-closed exit `1` + test-only `--seed` and `--baseot-fixture`, `i < j` TCP accept/dial with `127.0.0.1:0` + `--ready-file`, 40-byte LE `GVWK` v1 framing for `HELLO` + 19 WRK messages, `word_count <= 131072`, `poll()` timeout `late = 1` path, `KOS_U -> KOS_CHI_SEED` and LA/Coin commit-before-open barriers, OI-18 output map, `wrk_zero` on all exit paths); 2-line `member` dispatch in `host/gaveld.c` (replay byte-identical across all 16 `test/gaveld/*` and 8 `test/demo/D1..D8` rows); `test/wrktool.c` refactored onto `host/wrk_common.h` + `baseot-fixture` subcommand (kat/suite/run byte-identical); checked-in real Chou-Orlandi Base OT fixtures `test/gaveld-member/baseot-n{2,3,4}-p*.bin` + `seeds.txt`; C99 loopback harness `build/membertool` (`test/membertool.c`, `cc -std=c99 -O2 -Wall -Werror`, `make check-clang` 0 warnings) with 6 honest rows (`n = 2, 3, 4`), 14 live-relay OI-18 fault rows (5 live `getentropy(32)` Base OT slot-0 + 9 frame/barrier/MAC/commit), 3 CLI/fixture refusal rows, and `--full` mode (`make check-member-full`: 4 honest real 128-bit Base OT TCP rows for `n = 2, 3`, `gaveld member full: 4 honest, 0 mismatches`, u3 `522.26 s` wall under load); `test/gate.sh` adds 1 kept line (`gaveld member: 6 honest, 17 fault, 0 mismatches`, 51 total kept lines, want `W/s14c/gate-s14c-u4-want.txt` `72a9be77`). Full u4 gate GREEN (`make -B check` under 4 GiB RSS guard, `Q-S14c-5 (a)` `1320 s` budget): `EXIT 0`, `guard none`, 51 kept lines (diff vs `77bf72c` baseline adds only `gaveld member`), 0 failures, 0 warnings, children CPU `1153.2 s` (`887.5 u + 265.7 s`, within `1320 s` budget), wall `1231.3 s`, peak tree RSS `1313488 KiB` (`1.25 GiB`), all 7 binary pins byte-identical to u3. Copy-tree mutants (u5, `W/s14c/u5/u5-results.tsv` `39b25dd2`, 20 single-site mutants across all 10 classes `(a)..(j)` and `host/wrk_net.c`, `host/gaveld.c`, `host/wrk_common.c`, `CONTROL-PRE`/`CONTROL-POST` PASS, `0` INVALID): `15/20` KILLED (`host/wrk_net.c` `11/13`, `host/gaveld.c` `2/2`, `host/wrk_common.c` `2/5`), `5` SURVIVED (4 `UNOBSERVABLE`: `M11` `getentropy` error return, `M12` `wrk_zero`, `M17` symmetric `wrk_coin_permute`, `M18` `call_open_verify` bit under `late = 1`; 1 `GAP`: `M04` `check_hello_hdr` magic check accepted per `Q-S14c-10 (a)` since `M01` kills `validate_frame_hdr` magic check). Closes `OI-18` and `OI-41`; keeps `OI-39`, `OI-47`, `OI-48` open and section 6 counts `10/13/2/6 = 31` unchanged. | DONE |
| S15 | A1: canonical forms and `langc fmt` (`Q-S15-1..5 (a)`, `Q-S15-6 (a1)`). Ported from `pontoon-lang` `f9aeaf0` without `REFUSE_CKKS`: `src/front/fmt.{h,c}` (minimal parentheses by precedence, one name per binder group, merged `fun`, `Sigma (x : A) B`, decimal `Nat`, `0x` + 8 lowercase hex digits + `w` for `Word`, 100-byte break width, blank line between declaration blocks and none before `and`, all `--` comments preserved, `fmt_validate` `FMT_SIZE` + reparse check); comment side table in `src/front/lexer.{h,c}`; `Decl.end_line`/`end_col` in `src/front/ast.h` and `src/front/parser.c`; `CMD_FMT`, `run_fmt`, `first_diff_line`, usage line, and `&& diag.set` guard in `src/main.c` (`langc [--kit] fmt [--check] PROG` and `fmt PROG --check`, stdout only, exit `0`/`1`/`2`, `--kit` accepted with no effect, no `-`/`-w`/`-o`, no repo `.lang` rewritten); `src/front/fmt.c` wired into `FRONT` in `Makefile` (links into `langc`, `fronttool`, `pathtool`). Tests: `test/fronttool.c` adds `fmt_dump`, `dump_differs`, 5 `fmt_limit` rows, and `fmt_dumps` over all 48 files of F (`domain/*.lang`, `examples/*.lang`, `examples/seed/*.lang`, `test/crypto/*.lang`); `test/fmt/` adds 11 files (`check.lang`, `{and,comment,forms,width,word}.{lang,canon}`); `test/gate.sh` adds the S15 block (5 kept lines: `fmt idempotent: 48 checked`, `fmt texts: 5 checked`, `fmt not canonical: 1 checked`, `fmt usage: 1 checked`, `fmt same ir: 10 checked` on the fixed 10-file non-empty IR list per `Q-S15-5 (a)`, plus the generated 1001-binder grouped Pi `PARSE_DEPTH` validate refusal check per `Q-S15-6 (a1)`; solo S15 block on R: `3.760 s` CPU, `4.038 s` wall, `< 5 s` CPU target, `solo failures: 0`). Baseline gate on `8f47bb4` (`Q-S15-4 (a)`): `EXIT 0`, `guard none`, `0 B` mkerr, `51` kept lines identical to `W/s14c/gate-s14c-u4-want.txt` (`72a9be77`), `1101.8 s` children CPU (`872.0 u + 229.7 s`, within `1320 s`), `1182.7 s` wall, `1370080 KiB` peak tree RSS. Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, `56` kept lines (`W/s15/gate-s15-u4-want.txt` `31e64ea5`, diff vs baseline adds only the 5 S15 lines), `0` failures, `0` warnings (`make check-clang` rc 0), `1144.9 s` children CPU (`898.8 u + 246.1 s`, within `1320 s`), `1216.4 s` wall, `1282096 KiB` (`1.22 GiB`) peak tree RSS, `build/langc` `aa8faeaf`, `build/fronttool` `ba190951`, `build/pathtool` `37bdfa78`. Copy-tree mutants (u5, `W/s15/u5/u5-results.tsv` `c3462178`, `W/s15/u5-REPORT.md` `d89de94e`, 17 single-site mutants across `fmt.c`, `main.c`, `fronttool.c` after `Q-S15-6 (a1)`, 459 ps samples, 0 guard events): `17/17` KILLED, `0` LIVE, 2 controls (`m00`, `m99`) PASS. Keeps `OI-39`, `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged. | DONE |
| S16 | A2: `langc check --json` (`Q-S16-1..6 (a)`). Implemented `Span` + `diag_fail_at`/`diag_fail_expect`/`diag_clear_expect` in `src/front/base.{h,c}` (text `diag_print` unchanged); 71-row byte-sorted fix-hint table `src/front/codes.{h,c}` (all 70 emitted codes in `src/` plus `REFUSE_FORMER`, USER-approved texts in S16 s5); `Span def_span` in `src/front/core.h`; exact lex spans in `src/front/lexer.c` (all 6 sites); token spans and `expected`/`found` in `src/front/parser.c`; `def_span` propagation in `src/front/eval.c`; `GAVEL_LAWS_*` constants, `CheckProgress`, `check_program_progress`, `expect`/binder/`end_fail` `expected`/`found`, and `law_field` clearing in `src/front/check.{h,c}` (`src/front/report.c` reuses `GAVEL_LAWS_*`); RFC 8785 (JCS) writer `src/front/checkjson.{h,c}`; CLI `langc [--kit] check [--json] PROG` and `check PROG --json` in `src/main.c` (`-` path rejected as `USAGE`, `SIGPIPE` ignored before `out_line` + `fflush`, exit `0`/`1`/`2`, empty stderr on JSON exit `1`); wired `codes.c` into `FRONT` and `checkjson.c` into `REPORT` in `Makefile`; `docs/CHECK-JSON.md`. Tests: `test/fronttool.c` adds `check_s16_front`; `test/reporttool.c` adds `--check-json` (0/2/2 write errors); `test/json/` adds `expect.txt` + 18 golden `.json` files; `test/gate.sh` adds the S16 block (4 kept lines: `json rows: 18 checked`, `json codes: 13 of 13`, `json usage: 5 checked`, `check json write errors: 3 checked`; solo S16 block on R: `3.190 s` CPU, `< 5 s` target, `solo fail: 0`). Baseline gate on `4bcf9a9` (`Q-S16-6 (a)`): `EXIT 0`, `guard none`, `0 B` mkerr, `56` kept lines identical to `W/s15/gate-s15-u4-want.txt` (`31e64ea5`), `1161.3 s` children CPU (`895.5 u + 265.8 s`, within `1320 s`), `1238.3 s` wall, `1570048 KiB` peak tree RSS. Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, `60` kept lines (`W/s16/gate-s16-u4-want.txt` `f40885d9`, diff vs baseline adds only the 4 S16 lines), `0` failures, `0` warnings (`make check-clang` rc 0), `1091.8 s` children CPU (`873.8 u + 218.0 s`, within `1320 s`), `1157.8 s` wall, `1465968 KiB` (`1.40 GiB`) peak tree RSS (`4020` samples), `build/langc` `70c8b303`, `build/fronttool` `6767da54`, `build/reporttool` `feab15db` (`W/s16/u4-bins.sha1` `f63bc0c2`). Copy-tree mutants (u5, `W/s16/u5/u5-results.tsv` `fb90b4d2`, `W/s16/u5-REPORT.md` `e6aac945`, 14 single-site mutants `M01..M14` across `base.c`, `codes.c`, `lexer.c`, `parser.c`, `check.c`, `checkjson.c`, `main.c`, `352` ps samples, `0` guard events, `78.0 s` children CPU): `14/14` KILLED, `0` LIVE, controls `m00` PASS and `m99` KILLED. Keeps `OI-39`, `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged. | DONE |
| S17 | A4: `langc mcp` (`Q-S17-1..4 (a)`, `D-S17-5..9`). Implemented static PLAN tables `src/front/plantab.{h,c}` (31 verbatim section 6 law rows, 10 DISCHARGED proof declaration lists approved as written by the USER in S17 s5, 31 section 4 base names); stdio JSON-RPC 2.0 NDJSON server `src/mcp.{h,c}` (`_POSIX_C_SOURCE 200809L` for `open_memstream`, protocol pin `2025-11-25`, `serverInfo` `gavel-lang`/`S17`, 1 MiB line cap, 16 MiB request arena, 256 MiB reply arena, RFC 8785 JCS reply lines via `out_line`, stateless lifecycle, batch arrays and invalid ids refused with `-32600`, 5 tools `check`, `fmt`, `explain`, `list-base`, `show-law` with `additionalProperties: false` and `path` XOR `source`, `isError` + optional stderr content item 2); CLI verbs `langc [--kit] explain CODE`, `list-base`, `show-law [LAW]`, and `mcp` (`SIGPIPE` ignored, exit `0`/`2`) in `src/main.c`; wired `plantab.c` into `FRONT`, `mcp.c` into `SRC`, and `build/mcptool` into `Makefile`; `docs/MCP.md` (recording MCP `2026-07-28` as open item). Tests: `test/fronttool.c` adds `check_s17_plantab`; `test/mcptool.c` checks `test/mcp/*.{in,out}` (9 pairs, 18 files) and `--write-errors` (0/2/2); `test/gate.sh` adds the S17 block (9 kept lines: `mcp rows: 9 checked`, `mcp negatives: 4 checked`, `mcp tools: 5 checked`, `mcp long line: 2 checked`, `mcp arena line: 1 checked`, `mcp write errors: 3 checked`, `explain codes: 71 checked`, `law rows: 31 checked`, `base names: 31 checked`, plus 5 CLI usage refusals; solo S17 block on R: `2.037 s` CPU, `< 5 s` target, `solo_fail=0`). Baseline gate on `5a840e3` (`D-S17-9`): `EXIT 0`, `guard none`, `0 B` mkerr, `60` kept lines identical to `W/s16/gate-s16-u4-want.txt` (`f40885d9`), `1178.1 s` children CPU (`913.2 u + 264.8 s`, within `1320 s`), `1309.8 s` wall, `1161056 KiB` peak tree RSS (`4392` samples). Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, `69` kept lines (`W/s17/gate-s17-u4-want.txt` `052fabca`, diff vs baseline adds only the 9 S17 lines), `0` failures, `0` warnings (`make check-clang` rc 0), `1107.5 s` children CPU (`873.4 u + 234.1 s`, within `1320 s`), `1170.5 s` wall, `1336992 KiB` (`1.28 GiB`) peak tree RSS (`4054` samples), `build/langc` `71d58f20`, `build/fronttool` `f03baeb0`, `build/mcptool` `4f8e1180` (`W/s17/u4-bins.sha1` `9e2a4c3c`). Copy-tree mutants (u5, `W/s17/u5/u5-results.tsv` `d271b795`, `W/s17/u5-REPORT.md` `3570b503`, 25 single-site mutants `M01..M25` across `mcp.h`, `mcp.c`, `main.c`, `plantab.c`, `401` ps samples, `0` guard events, `78.0 s` children CPU): `25/25` KILLED, `0` LIVE, controls `m00` PASS and `m99` KILLED. Keeps `OI-39`, `OI-47`, `OI-48` OPEN and section 6 counts `10/13/2/6 = 31` unchanged. | DONE |
| S18 | Offline `langc serve`: HTTP routes, stateless `/mcp`, x402 v2, loopback stub facilitator, count log (`Q-S18-1..12 (a)`, `Q-S18-8 (a)` 2026-12-08, `D-S18-1..10`, ported from `rampart-lang` `a14f8ef`). Implemented `src/b64.{h,c}` (strict RFC 4648 Base64); `src/x402.{h,c}` (x402 v2 `exact` at `$0.01` = `10000` atomic USDC on `base`/`eip155:8453` and `base-sepolia`/`eip155:84532`, local `D-S18-5` pre-check, plain HTTP/1.1 POSIX TCP facilitator client restricted to `127.0.0.1`/`localhost` with 30 s deadline and 64 KiB reply cap, 63-byte sanitized refusal reasons, NO libcurl); `src/mcp.{h,c}` (`McpConfig.allow_path` + exported `mcp_handle`, stdio byte-equal); `src/serve.{h,c}` (`GET /health` `"S18"`, `POST /v1/tools/{check,fmt,explain,list-base,show-law}`, stateless `POST /mcp` pinned `2025-11-25` with `Origin` 403 and `MCP-Protocol-Version` 400 checks and HTTP 402 without `_meta`, required `--pay-to`/`GAVEL_PAY_TO`, `--facilitator`/`GAVEL_FACILITATOR_URL`, `--network`/`GAVEL_NETWORK` with `USAGE`/`IO` diags, opt-in `--count-log` 7-column 6-state TSV with no PII); `CMD_SERVE` in `src/main.c` (`CHECK_GUEST`, `--kit serve` exit 2); `Makefile` (`build/x402stub`, `build/servetool` in `check` and `check-clang`); `docs/SERVE.md`. Tests: `test/x402stub.c`, `test/servetool.c` (8 modes, loopback port 0, no shell), `test/gate.sh` S18 block (7 kept lines: `serve unit: 7 passed`, `serve startup: 7 of 7`, `serve routes: 11 of 11`, `serve http: 6 passed`, `serve x402: 7 passed`, `serve count log: 1 of 1`, `serve negatives: 8 of 8`; solo S18 block CPU `0.56 s`, `< 5 s` target). Baseline gate on `806ca5c` (`D-S17-9`): `EXIT 0`, `guard none`, `0 B` mkerr, `69` kept lines identical to `W/s17/gate-s17-u4-want.txt` (`052fabca`), `1128.8 s` children CPU (`887.5 u + 241.3 s`), `1208.9 s` wall, `1578832 KiB` peak tree RSS (`4160` samples). Full u4 gate GREEN (`make -B check` under 4 GiB fail-closed RSS guard): `EXIT 0`, `guard none`, `0 B` mkerr, `76` kept lines (`W/s18/gate-s18-u4-want.txt` `1e570ed4`, 69 non-serve lines byte-equal to `052fabca`, 7 serve lines in `W/s18/u4-gate-want.txt` `5896b212`), `0` failures, `0` warnings (`make check-clang` rc 0), `1070.3 s` children CPU (`859.0 u + 211.3 s`, within `1320 s` budget), `1102.6 s` wall, `1388608 KiB` (`1.32 GiB`) peak tree RSS (`3878` samples), `build/langc` `a670a8c5`, `build/servetool` `c739e933`, `build/x402stub` `d9e34377` (`W/s18/u4-bins.sha1`). Hand mutants (u5, `W/s18/u5-mutants.md`, `W/s18/u5-run.json` `e9740ff1`, 12 design mutants across 14 rows): `12/12` KILLED by a `serve ` kept line, all 14 reverts clean, clean pre/post controls; extra variant 4b (`src/serve.c:594`) survived (needs memstream `fclose` failure at `src/mcp.c:353`, not measured by fault injection). Closes `OI-1`, enforces `OI-12`, scopes `OI-19` to S18b; keeps `OI-39`, `OI-47`, `OI-48` and MCP `2026-07-28` OPEN and section 6 counts `10/13/2/6 = 31` unchanged. | DONE |
| S18b | The Base Sepolia test-network row, built and tested offline (`Q-S18-10 (a)`, `Q-S18-11 (a)`, `Q-S18-12 (a)`, `Q-S18b-1..8 (a)`, `D-S18b-1..6`, ported from the `rampart-lang` S19 row): `build/servetool --testnet` and the fail-closed `make check-testnet` (4 checks on `POST /v1/tools/list-base`, `base-sepolia`/`eip155:84532` only, inputs `GAVEL_PAY_TO`, `GAVEL_FACILITATOR_URL` via a local TLS proxy on `127.0.0.1` and the pre-signed `GAVEL_X402_PAYMENT`, spend cap `10000` atomic units, 20 input checks P1..P20 before the first request with P10 and P12 in the exact letter case, stop rule, count-log checks, pass/fail rows only with no hex-prefix value in any output); `build/servetool --testnet-selftest` and 4 `--testnet-negative` kinds (`testnet-mainnet`, `testnet-overcap`, `testnet-replay`, `testnet-leak`); `test/gate.sh` S18b block (8 kept lines, list in section 10; solo block CPU `0.09 s`, max RSS `10.0 MiB`); `docs/SERVE.md` section `The public test-network row`. Edits only in `test/servetool.c`, `Makefile`, `test/gate.sh` and the docs; `src/` is byte-equal to S18. Baseline gate on `2ce08ac`: `76` kept lines identical to `W/s18/gate-s18-u4-want.txt` (`1e570ed4`). Full u4 gate GREEN (`make -B check`): `rc 0`, `guard none`, `84` kept lines identical to `W/s18b/gate-s18b-u4-want.txt` (`7f87cb65`, 76 base lines byte-equal), `0` failures, `1208.6 s` children CPU, `1376496 KiB` peak tree RSS, `build/langc` `a670a8c5`, `build/servetool` `47fddc2b`, `build/x402stub` `d9e34377` (15 of 16 binaries equal to the baseline; only `build/servetool` changed). Hand mutants (u5, `W/s18b/u5-mutants.md` `65f37ae1`, `W/s18b/u5-run.json` `1d5232e9`, 25 mutants across the targets M1..M9 in `test/servetool.c`): `20/25` KILLED, each target and each of the 8 kept lines with 1 or more kills; 5 SURVIVED (3 equivalent: M1b, M4f, M6a; 2 at the limit of the test oracle: M4a, M9b). Live run WITHDRAWN on 2026-12-08 (`Q-S18b-8 (a)`, as `rampart-lang` `417d39f`): the project does no live run of the row and records none; an operator can run `make check-testnet` with the operator's own inputs. Updates `OI-19`; `Q-S18b-5 (a)` supersedes the transaction hash logging of `Q-S1-6 (a)`. | DONE (live run WITHDRAWN) |
| S19 | A7 and B2: `server.json`, `openapi.yaml`, `llms.txt`, `funding.json`, `.github/FUNDING.yml` (`Q-S19-1..4 (a)`, `Q-S19-5a/b/c (a)`, ported from `rampart-lang` `a14f8ef`). `build/metatool` (`test/metatool.c`, the 17th binary): `--unit` (6 units), `--check` of the 5 files (`meta server: 1 of 1`, `meta openapi: 7 of 7`, `meta llms: 1 of 1`, `meta funding: 1 of 1`) and 5 `--negative` kinds; OI-5 rule (no unverified hex address) in each file, with diagnostics that give the byte offset only. `Makefile` wiring and `check-clang` line; `test/gate.sh` S19 `meta` block (6 kept lines, 91 in total). Edits only in the 5 new files, `test/metatool.c`, `Makefile`, `test/gate.sh` and the docs; `src/` is byte-equal to S18b. Baseline gate on `765662c`: 84 kept lines. Full u4 gate GREEN (`make -B check`): 91 kept lines identical to `W/s19/gate-s19-u4-want.txt` (`989f0713`), 16 of 17 binaries equal to the baseline (new `build/metatool`), `check-clang` 0 warnings. Hand mutants (u5 and u5b, `W/s19/u5-mutants.md`, `W/s19/u5-run.json`, 55 mutants across the targets M1..M9): `46/55` KILLED, each target and each of the 6 new kept lines with 1 or more kills; 9 SURVIVED, each wanted (design-equivalent or control proofs); 0 diagnostics with a raw 40-digit hex address. Closes `OI-2` and `OI-3`; opens `OI-49`. | DONE |
| S20 | A3, A5, B1 (the SKILL.md part) and B4 (`Q-S20-1..4 (a)`, `D-S20-s4-1`, `D-S20-s5-1`): `skills/gavel-lang/SKILL.md` with the 5 standalone canonical guest-mode examples `examples/skill/g1-second-price.lang` to `g5-demo.lang` (G1 a second-price auction, G2 a reserve and a tie, G3 a slash by evidence, G4 an amendment of the auction rule, G5 the demo) and `R = 24` checked output rows; `build/skilltool` (`test/skilltool.c`, the 18th binary) with 3 negative fixtures in `test/skill/`; the final `README.md` ("What an agent gets", the "When to reach for gavel-lang" table) and `AGENTS.md`; `llms.txt` (18 links) and `test/metatool.c` (`LLMS_CORE`, `LLMS_DRAFTS`, `unit_llms`); `Makefile` wiring and `check-clang` line; `test/gate.sh` S20 `skill` block (4 kept lines, 95 in total). `src/` is byte-equal to `1653aa4`; the section 6 counts and the open items do not change. Baseline gate on `1653aa4`: 91 kept lines, 17 binaries. Full u4 gate GREEN (`make -B check`): rc 0, 95 kept lines identical to `W/s20/gate-s20-u4-want.txt` (`77b96a85`), 18 binaries pinned (`W/s20/u4-bins.sha1`), children CPU `1149.3 s` (budget `1320 s`), peak RSS `1295232 KiB`; solo S20 block CPU `6.25 s` (budget `7.0 s`). Hand mutants (u5, `W/s20/u5-mutants.md`, `W/s20/u5-run.json`, 55 mutants across the targets M1..M5): 55 of 55 as predicted, `39/55` KILLED, each target and each of the 4 new kept lines with 1 or more kills; 16 SURVIVED, each wanted (13 paired guard-necessity proofs, 3 at the limit of the 3-fixture oracle). The close gate (u7, `make -B check`) is GREEN: rc 0, guard none, 0 B mkerr, 95 kept lines identical to `W/s20/gate-s20-u4-want.txt` (`77b96a85`), 18 of 18 binaries identical to `W/s20/u4-bins.sha1` (`f1c7f8b3`), children CPU `1145.9 s` (budget `1320 s`), peak RSS `1929104 KiB`, `check-clang` 0 warnings, `doc-check.pl` 0 problems. | DONE |
| S21 | A6: the token comparison (`Q-S21-1..5 (a)`, `D-S21-s4-1`): the 10 `langc eval` rows of G1..G5 in Python (`test/baseline/g1-second-price.py` to `g5-demo.py`, stdlib only) and Rust (`test/baseline/rust/`, std only, 0 dependencies), byte-equal to `build/langc eval` (`make check-baseline`: `token outputs: 10 of 10`); `docs/TOKEN-BASELINE.md` with the offline estimate `ceil(bytes / 4)` of the 15 counted files (`.lang` 8619 B / 2156, Python 20679 B / 5172 = `2.40x`, Rust 30758 B / 7690 = `3.57x`); `build/tokcount` (`test/tokcount.c` with the test-only `test/sha256.c` and `test/sha256.h`, the 19th binary) with 1 negative fixture `test/token/bad-hash.md`; `make tokens` wired and not run (`OI-50`); `llms.txt` (19 links) and `test/metatool.c` (`LLMS_CORE` 11); `Makefile` wiring and `check-clang` line; `test/gate.sh` S21 `tokens` block (2 kept lines, 97 in total). `src/` and the other frozen files are byte-equal to `5b39af5`; the section 6 counts do not change; opens `OI-50`. Baseline gate on `5b39af5`: 95 kept lines, 18 binaries. Full u4 gate GREEN (`make -B check`): rc 0, guard none, 0 B mkerr, 97 kept lines identical to `W/s21/gate-s21-u4-want.txt` (`57f4266c`), 19 binaries pinned (`W/s21/u4-bins.sha1`, `66f468fa`), children CPU `1253.1 s` (budget `1380 s`), peak tree RSS `1223728 KiB`. Hand mutants (u5, `W/s21/u5-mutants.md`, `W/s21/u5-run.json`, 57 mutants across the targets M1..M6): 57 of 57 as predicted, `41/57` KILLED; 16 SURVIVED, each wanted (14 paired guard-necessity proofs, 2 at the limit of the 1-fixture oracle). The close gate (u7, `make -B check`, run at host load 20 by USER choice after 4 quiet-host wait misses) is GREEN on every check except CPU: rc 0, guard none, 0 B mkerr, 97 kept lines identical to `W/s21/gate-s21-u4-want.txt` (`57f4266c`), 19 of 19 binaries identical to `W/s21/u4-bins.sha1` (`66f468fa`), children CPU `1453.5 s` (over the quiet-host budget `1380 s` because of the host load, accepted by the USER at the S21 s10 close; u4 on a quiet host `1253.1 s`), peak RSS `1511808 KiB`, `check-clang` 0 warnings, `doc-check.pl` 0 problems. | DONE |
| S22 | M0 close (`Q-S22-1..6 (a)`): finalized `SPEC.md` (10 sections), `probe/CAPABILITY.md` (10 sections and Consequences for M0) and `docs/VALIDATION.md` (M0 summary and 31-row S0 to S22 slice table); B3 candidate milestones M1..M5 in section 9 (`Q-S0-23 (a)`, `Q-S22-2 (a)`, candidates only); narrow M0-close status refresh in `README.md` and `AGENTS.md`; `llms.txt` (19 to 23 links) and `test/metatool.c` (`LLMS_CORE` 11 to 15, `LLMS_DRAFTS` removed, `unit_llms` updated, `build/metatool` rebuilt); `docs/PLAN.md` (lead status, `Q-S22-1..6 (a)`, B1/B3, sec 10/12, 50-OI close tally at end of sec 13) and `docs/STATUS.md` updated. All other 638 of 647 tracked files (including `src/`, `host/`, `domain/`, `Makefile`, `test/gate.sh`, `server.json`, `openapi.yaml`, `funding.json` and all S21 files) stay byte-equal to `b253e4c`; sections 4 and 6 (`10/13/2/6 = 31`) stay untouched; versions stay frozen (`0.1.0`/`S17`); `test/gate.sh` stays at 97 kept lines and 19 binaries. Hand mutants (u4, `W/s22/u4-mutants.md`, M1..M8 in a copy tree outside R): `8/8` KILLED (M1..M4 missing `llms.txt` links, M5 `LLMS_CORE` drop, M6 `bad-llms-link` corrupt, M7 `SPEC.md` U+2014, M8 `llms.txt` `2025-11-25` drop). u6 final close gate (`make -B check`, quiet host, 4 GiB fail-closed RSS guard): rc 0, guard none, 0 B make stderr, 97/97 kept lines, 19 binaries (18 byte-equal to S21, `build/metatool` at its S22 hash), 1225.3 s children CPU (inside the 1380 s budget), 1325.5 s wall, 1348048 KiB peak tree RSS; `make check-baseline`: `token outputs: 10 of 10`; frozen-file SHA-1 audit: 638/638 tracked files byte-equal to `b253e4c`. | DONE |

Design notes from S6:

- DN-1 (the P1 site). The sealed read check records operations while
  elaborating the written type and body of the def. Quoted types and
  generated proof cores can unfold domain defs (`slOut`, `release`), and
  a use of a domain def is not a read by the program def. Scanning those
  normal forms made the S5 fronttool row `settle` (`slOut` under `Trunc1`)
  and a `refl` proof about `release` give `REFUSE_PEEK`. Regression rows
  also keep direct reads refused in annotations and under `Trunc1`.
- DN-2 (against Q-S6-8 (a)). The Cantor code stays. The arena overflow (an
  out-of-memory at 1 GiB in `admitLate` and `open-early`) came from the S5
  word `szEq`. Its inner elim step called `ih`, and the evaluator computes
  `ih` eagerly, so the time grows very fast: `szEq` on 14 passes, and on 44
  it fills the arena. `szEq` now reads y with two new linear words, `szIsZ`
  and `szDec`. `szEqRefl` still checks by `ih`. The same shape was in
  `szLe`. S7 made `szLe` linear (Q-S7-9 (a), OI-34 CLOSED).

Design notes from S7:

- DN-3 (the word `amendCheck`). The DAO prelude has a word `amend`
  (`src/front/front.c`). A domain word with the same name gave
  `REFUSE_NAME` (rule R4) in 11 eval rows of the regimes and oneuse
  examples. The S7 word is `amendCheck`.
- DN-4 (literal Amounts in `examples/log.lang`). A guest program cannot
  apply `amSucc` to a value that is not a literal: the check gives
  `REFUSE_AMOUNT`. The Params `setup2` and `setupOI` use literal Amounts.
- DN-5 (no inner `ih`). The S7 words never call `ih` in the step of an
  inner elim on a recursive family: the evaluator computes the inner `ih`
  at every level. They branch on `szIsZ` and call `ih` once, as `szEq`.

## 13. Open items

- OI-1 CLOSED at S18 (`Q-S18-5 (a)`, `docs/SERVE.md`). Fixed at x402 v2
  (`x402Version` 2, scheme `exact`, headers `PAYMENT-REQUIRED` /
  `PAYMENT-SIGNATURE` / `PAYMENT-RESPONSE`, CAIP-2 `eip155:8453` and
  `eip155:84532`, `amount` `"10000"`).
- OI-2 CLOSED at S19 (`Q-S19-1 (a)`). `server.json` uses the MCP Registry
  `$schema` `2025-12-11`; the package type is not set: `packages` and
  `remotes` are omitted at S19 (`OI-49`).
- OI-3 CLOSED at S19 (`Q-S19-2 (a)`). `funding.json` uses `$schema` and
  `version` `v1.1.1`; `build/metatool --check` examines it.
- OI-4 CLOSED at S3. The kit row "a trap is equal to a trap" (section 2)
  is gone: in the Wasm and differential rows a `trap` line is a FAIL. The
  row `pick 2 4 9` gives 4 and does not trap: the entry sets a Flag
  argument above 1 to 1 (`flag_norm` in `src/wasm.c`). Mutant M4 kills it.
- OI-5 The paper text says the proof shows the deposit is active; the
  displayed relation has no activity term (digest, sec 5.3).
- OI-6 The paper text lists AucID as a witness; Alg 2 does not (digest).
  S8b makes AucID a private witness of the eligibility circuit (Q-S8b-13
  (c), OI-37).
- OI-7 The slashUsr signature has no slot argument; signCom passes one
  (digest, Alg 1).
- OI-8 The paper gives no leaf encoding, node hash, Poseidon parameters or
  field encoding of hu, cm and root (digest, sec 6). T2 must fix them.
  S8 fixes the field encoding (Q-S8-4 (a)): 8 Words, Montgomery inside,
  canonical at each boundary. Poseidon is ruled for S8a (Q-S8-5 (a)).
  S8b fixes the Merkle encoding of the golden eligibility circuit
  (Q-S8b-11 (a), Q-S8b-14 (a)): the hash is hsMsg(tag, x, y), the depth is
  8, and the tags are 3 leaf, 4 node, 5 handle, 6 commitment and 7 secret.
  S12 T2 uses the same `hs_msg` and depth-8 Merkle encoding with tags 3 to
  7 and adds tags 8 (`TAG_BID`), 10 (`TAG_SHARE`), 11 (`TAG_KEY`) and 12
  (`TAG_CT`); tag 9 is unused (`docs/NOIR-RELATIONS.md`, Q-S12-5 (a),
  Q-S12-7 (a)).
- OI-9 Committee loss can freeze the system. Recovery needs a clock. Not a
  v1 feature (ratify-lang OI-1).
- OI-10 The outcome leaks the winner and the price. Stated in T5 (S11,
  Q-S11-8 (a), `program` line `"leaks":["OI-10","OI-14"]` and
  `docs/REPORT-JSON.md`).
- OI-11 The views hold only up to indistinguishability (P1, Z1 to Z3).
  They stay ASSUMED.
- OI-12 Enforced in code at S18 (`Q-S18-7 (a)`, `docs/SERVE.md`):
  `--pay-to`/`GAVEL_PAY_TO`, `--facilitator`/`GAVEL_FACILITATOR_URL` and
  `--network`/`GAVEL_NETWORK` have no defaults and exit 2 (`USAGE`) when
  absent; supplying deploy values remains a USER step.
- OI-13 The TLS proxy and the deploy are USER steps.
- OI-14 WRK has no guaranteed output: one corrupt member can abort the T4
  run (Q-S1-1 (b)). An aborted auction is a loss of liveness, not of
  safety. Stated in T5 (S11, Q-S11-8 (a), `program` line
  `"leaks":["OI-10","OI-14"]` and `docs/REPORT-JSON.md`).
- OI-15 CLOSED at S14b (Q-S14b-2 (a), `docs/WRK-PROTOCOL.md`). Pinned WRK
  primitives in `domain/domain.lang` and `domain/wrk.lang` (zero `src/wasm.c`
  changes): Chou-Orlandi Base OT on BN254 G1 (`ptMulC`, precomputed `a^2*G`,
  `keccakFC` tag `0x4b570001w`), KOS15 COT (`sdExpand` ChaCha20 PRG tag
  `0x57524b04w`, `32x32` tiled transpose `wrkTranspose32`, `GF(2^128)` check
  `x^128 + x^7 + x^2 + x + 1`), domain-separated Keccak-256 (`keccakFC` tags
  `0x4b570002w`..`0x4b570005w`) for `HaAND`/`LaAND`/commit/TCCR garbling, and
  ChaCha20 (`sdExpand` tags `0x57524b01w`..`0x57524b07w`) for PRF and seed
  expansion.
- OI-16 CLOSED at S13 (Q-S13-3 (a), `docs/TFHE-CIRCUIT.md`). Pinned CGGI
  128-bit parameters `V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128`
  over `Z/2^64` (`LWE_N = 918`, `GLWE_K = 1`, `POLY_N = 2048`, `Q = 2^64`,
  `KS = (4, 4)`, `PBS = (23, 1)`, threshold share noise bound
  `B = 2^46 = 70368744177664`, keygen `EXTERNAL`) are emitted in T3
  `program.tfhe_params` and T2 `noir/gavel/src/lib.nr` (`TFHE_LWE_N/Q/B`,
  checked by `tfhe_params_in_range` in `noir/share/src/main.nr`), while
  `LWE_N = 8`, `LWE_Q = 2^32`, `LWE_B = 2^10` remain the fast Noir test
  profile (`docs/NOIR-RELATIONS.md`).
- OI-17 MEASURED in part at S8b (Q-S8b-1 (a)). With the C builtin
  `pairCheckC`, one closed `g16Verify` row takes 0.2 to 0.6 s of CPU time
  under the C99 interpreter. The guest spec of the pairing does not fit
  the arena (OI-38), so its run time is not measured. Q-S9-4 (a) changes
  the S9b route: Wasm runs an emitted pairing kernel, not the spec.
  MEASURED at S9b (s78, the tool start included): one `g16Verify` row
  (g16E) takes 0.26 to 0.28 s of CPU time in `langc eval`, 0.63 to 0.72 s
  in wasmtime and about 1.7 s in node.
- OI-18 CLOSED at S14c (Q-S14c-1 (a), Q-S14c-2 (a), `docs/WRK-PROTOCOL.md`,
  `docs/host/README.md`). In `gaveld member` mode (`host/wrk_net.c`), a lost
  TCP link prints `invalid malformed lost_link` (exit `0`), a `poll()` round
  timeout invokes `wrk.wasm` with `late = 1` and prints `invalid late timeout`
  (exit `0`), and any bad frame header, `HELLO` mismatch, parameter error,
  out-of-order round/barrier violation, bad curve point/message, bad MAC, or
  bad commitment opening prints `invalid malformed <detail>` (`bad_frame`,
  `bad_hello`, `bad_params`, `bad_round`, `bad_message`, `bad_mac`,
  `bad_commit`, exit `0`). Local I/O, fixture, engine, or `getentropy(32)`
  faults write stderr and exit `1`; CLI usage errors exit `2`.
- OI-19 Scoped at S18 (`Q-S18-10 (a)`, `Q-S18-11 (a)`): `make check` stays
  offline (loopback stub only); only `make check-testnet` (S18b) needs the
  network and the USER test inputs (`GAVEL_PAY_TO`, `GAVEL_FACILITATOR_URL`
  via local TLS proxy, and a pre-signed `PAYMENT-SIGNATURE` env var). A
  sandboxed session running `check-testnet` needs the facilitator host on
  its network allowlist. Updated at S18b: the pre-signed value is in
  `GAVEL_X402_PAYMENT` (`Q-S18b-2 (a)`); a session does not run
  `make check-testnet` (`Q-S18b-4 (a)`); the live run is withdrawn
  (`Q-S18b-8 (a)`), thus no project step needs the network. An operator
  who runs the target needs the network, the local TLS proxy and the 3
  inputs (`docs/SERVE.md`).
- OI-20 CLOSED at S3. The gate gap from S2 to S3 (Q-S2-2 (a)) is gone:
  `src/front/lower.c`, `src/wasm.c` and `src/ir.h` are back in the build,
  and the gate has the IR rows, 33 Wasm modules and 998 differential cases
  with 0 mismatches (the kit had 13 modules and 813 cases).
- OI-21 `Amount` is a unary family in the kernel (Q-S4-1 (a)). A program
  uses only `amLe`, `amSelect`, `amMax` and `amMin`, so T1 can lower
  `Amount` to a fixed-width word with only these four operations. The T1
  slice fixes the width and the input check.
  S9a: one unsigned `i64` word (Q-S9-2 (a)); the four operations are
  word operations in the lowering, and the unary defs stay the spec for
  the laws. `amSucc` on a run-time Amount gives `REFUSE_LOWER`, because a
  word wraps at 2^64 and the unary spec does not.
- OI-22 An open bid list (an input) passes the check at any length; only a
  closed `Bids` value with more than 1024 bids gives `REFUSE_BOUND`
  (Q-S4-6 (a)). The T1 entry bounds the input list (S9).
  S9a: `outcomeT1` bounds each list input at 1024 (Q-S9-3 (a)); above it
  the entry returns the status 1, with no trap (Q-S9-6 (a)).
- OI-23 The kernel signature slot `Outcome` is `DaoOutcome` from S4
  (Q-S4-3 (a)): in `src/front/check.c`, in the DAO prelude of
  `src/front/front.c` and in 23 `.lang` files. A port from ratify-lang or
  permit-lang must apply the same rename.
- OI-24 STATED at S7 (Q-S7-8 (a)). G3 sets no upper law on ta (Q-S5-11
  (a)). A ta above n - f stops the amendments by the honest members: a loss
  of liveness, not of safety. There is no law and no refusal. The row
  `setupOI` in `examples/log.lang` shows it: `authorize` on all n - f
  honest yes ballots gives `inl unit`.
- OI-25 CLOSED at S8a (Q-S8-6 (a)). The `Party` key is a BN254 G1 point
  `Pt1`, and each certificate entry holds a signature (`ctR`, `ctS`).
  `ctHas` runs `schnorrCheck` on the entries of the signer (Q-S5-4 (a),
  Q-S8-6 (a)).
- OI-26 An open committee (an input) passes the check at any size; only a
  closed `Members` value with more than 1024 members gives `REFUSE_BOUND`
  (Q-S5-7 (a)). S9b: each T1 list input keeps the bound 1024 (Q-S9b-u4-3),
  and a count above it gives the status 1. A closed `Certificate` with
  more than 1024 entries gives `REFUSE_BOUND` (Q-S9b-u4a-3).
- OI-27 CLOSED at S6. `Params` has the deadline fields `prSlot`,
  `prStampEnd` and `prRelease` and the proof field `prOrder`, and `release`
  takes an `Opening` with the proof field `opOk` (Q-S6-1 (b), Q-S6-2 (a)).
- OI-28 CLOSED at S8b (Q-S8b-3 (b), Q-S8b-4 (b)). `EligibilityProof` is
  `elgProof (epA : Pt1) (epB : Pt2) (epC : Pt1)`, a Groth16 proof, and
  `elgVrf` runs `g16Verify eligVk` on the root, the handle and the
  commitment. The ideal record of Q-S6-5 (a) is gone.
- OI-29 CLOSED at S7. `replay` takes `Handles`, the slashed set, from the
  Log (Q-S7-4 (a)). `admit` keeps its S6 signature, and `entryVerdict`
  calls it with the handles so far.
- OI-30 CLOSED at S8a (Q-S8-5 (a)). Each message is `hash (hsMsg t x
  y)`, and `hsMsg t x y` is poseidon2(t, poseidon2(x, y)) on Fr. `szPair`
  and `szTri` are out (Q-S6-8 (a)).
- OI-31 CLOSED at S14b (Q-S6-3 (a), Q-S14-5 (a), Q-S14b-5 (a)). `Sealed` stays
  untouched as the clear denotation for T1 replay (`release`, `REFUSE_PEEK`,
  `test/gaveld/*`, `test/demo/*`); S13 adds the T3 TFHE compare circuit and
  threshold decryption share checks (`docs/TFHE-CIRCUIT.md`), S14 adds the T4
  Bristol Fashion circuits (`docs/BRISTOL-CIRCUIT.md`), and S14b adds the
  in-module WRK party program (`domain/wrk.lang`, `docs/WRK-PROTOCOL.md`) and
  concrete WRK share types (`Block128`, `PeerBlocks`, `PeerBits`, `ABit`,
  `ATriple`, `GarbledRow`, `GarbledGate`, `WrkWire`) in `domain/domain.lang`.
- OI-32 The root certificate of a slot is not yet an argument of `admit`
  (design/DESIGN.md line 33).
- OI-33 `slash` has a new `Root` argument (Q-S6-4 (a)). OI-7 stays open for
  the slot argument of `slashUsr`.
- OI-34 CLOSED at S7. `szLe` has the linear form of `szIsZ` and `szDec`
  (Q-S7-9 (a)). The S5 and S6 rows stay green.
- OI-35 A release is outside the Log (Q-S7-1 (a)). The Log has the
  amendments, the slashes and the bid claims. A later slice can add a
  release entry.
- OI-36 The indexed `Log` has no bound: a closed `Log` value of any length
  passes the check. `Verdicts` has no bound too. Only `Ballots` has one
  (Q-S7-10 (a)). The T1 step entries of S9c take no log list, so no T1
  entry bounds the log; the host fold in `gaveld` (built in S10, up to
  4096 records per case file) reads the log (Q-S9c-1 (a), Q-S9c-5 (a)).
- OI-37 AucID is a private witness of the eligibility circuit (Q-S8b-13
  (c)); the statement is the root, the handle and the commitment. Thus a
  deposit can get a second handle with a second AucID, and the P3 slash
  does not catch it.
- OI-38 A full guest pairing (`pairCheck`) does not fit the 1 GiB arena of
  the evaluator. The gate compares the spec with the C oracle on value
  rows and short chain rows (`test/crypto/pair-spec.lang`), and
  `g16Verify` calls `pairCheckC`. S9b does not run the spec in Wasm: Wasm
  runs an emitted pairing kernel (Q-S9-4 (a), OI-17), so the 1 GiB arena
  limit stays.
- OI-39 The Groth16 keys in `domain/domain.lang` and `test/noir/` are for
  tests only (Q-S8b-10 (a)): the phase-2 entropy is fixed, so the setup
  gives no soundness against a person who knows it. The outcome and share
  circuits are stubs (Q-S8b-7 (b)). The generation script and its tools
  are not in the repo. A deploy needs the real circuits and the keys of a
  real setup. S12 adds the real T2 Noir relations in
  `noir/{gavel,elig,outcome,share}` while leaving the S8b test keys and
  stub circuits in `test/noir/` untouched (Q-S12-1 (a)).
- OI-40 `sdExpand` gives Words only (Q-S8c-2). There is no sampler of a
  field element or of a bounded number from the stream. A slice that
  needs one must add it.
- OI-41 CLOSED at S14c (Q-S14b-4 (a), Q-S14c-3 (a), M3). `domain/wrk.lang`
  accepts an explicit 8-`Word` (32 B) `Seed` slot input with zero Wasm imports;
  `build/wrktool` supplies deterministic test seeds by default (`--seed HEX`
  override), and `gaveld member` (`host/wrk_net.c`) obtains a fresh 32-byte OS
  seed from `getentropy(32)` per run and fails closed (stderr + exit `1`, no
  fallback) on error, with optional test-only `--seed HEX`.
- OI-42 `outcomeAtt` needs a signature of each of the n members (Q-S8c-4).
  design/DESIGN.md line 38 says "t attestations", and that text is not
  changed. Thus one absent member stops the attestation of an MPC
  outcome.
- OI-43 No gate row sees the `ccGate` guard. With `wEq w w` in the place
  of `wEq w 0w`, each row value is the same and only the check cost
  changes (2774 check steps against 179066 for
  `test/crypto/chacha.lang`). The gate has no cost rule.
- OI-44 There is no attestation message for `noSale`. `outcomeAtt` takes
  an auction, a winner handle and a price, as `outcomeVrf` does. In S12
  `r_outcome` encodes `noSale` as `winner = 0` and `price = 0`
  (Q-S12-6 (a), `docs/NOIR-RELATIONS.md`).
- OI-45 The check of a closed term `feToMont frMod (hsMsg ...)` calculates
  the hash, and each row of a kit file checks the full file. The def
  `msgOuA` added 47% to the CPU time of each row of
  `test/crypto/crypto.lang`, so the outcome rows are in
  `test/crypto/att.lang`. A helper def with a binder did not remove the
  cost.
- OI-46 `amendMsg a` is `hash (hsMsg 2 (amTag a) 0)`
  (`domain/domain.lang:1752`). It does not read `amTo a` (the new
  `Params`) or the ballots, so one certificate and 4 yes ballots for
  tag 0 authorize any `Params` change with tag 0 (S10 U3 O1). A later
  slice should bind a hash of `amTo a` in `amendMsg`, which changes the
  guest, the AmA fixtures, `examples/log.lang` and the T1 rows.
- OI-47 `noir/outcome` exposes 4 public inputs (`auc_id`, `winner`,
  `price`, `bids_cm`, binding the live bids via a tag-8 Poseidon hash
  chain seeded by `auc_id`, Q-S12-5 (a)), while guest `outcomeVrf` takes
  3 publics (`auc_id`, `winner`, `price`). Renumbered from `OI-45` at S12
  s7 (`Q-S12-9 (a)`) to avoid colliding with S8c `OI-45` and S10 `OI-46`.
  Kept open after S14 (`Q-S14-5 (a)`): neither S13 nor S14 modified guest
  `outcomeVrf` or the S8b test keys (`OI-39`) (`docs/NOIR-RELATIONS.md`).
- OI-48 The committee size of a Bristol tally circuit is limited by the
  `langc` arena (Q-S14-8 (a)). In S14 u3 under `langc --kit bristol`
  (`t = 1, f = 0, ta = n / 2 + 1`, distinct `fe` keys), `n = 256` passes
  (`0.633 s` CPU, `574.0 MiB` RSS, `1271` gates), but `n = 512` and
  `n = 1024` exit 1 with `langc: OOM: com: the arena limit is reached`
  (`641.7 MiB` and `698.1 MiB` RSS). Which allocation fills the arena is
  not measured, and `n = 256` is the largest size measured to pass. In S14b u3
  after appending the WRK prelude to `domain/domain.lang`, `langc --kit check`
  on `domain/wrk.lang` took `0.22 s` / `188.0 MiB` RSS, `build` on
  `domain/wrk.lang` took `0.45 s` / `262.9 MiB`, `build` on `domain/t1.lang`
  took `1.36 s` / `658.6 MiB` (`7,569,350 B` unchanged), and the `n = 256`
  tally check (with members renamed `mem1..mem256` because `m31` is now a
  `Word32` field under rule R4) passed in `0.55 s` real / `0.47 s` CPU /
  `457.7 MiB` max RSS (`1271` gates, `27079 B`, cause of lower RSS vs S14 not
  measured). A later slice measures the arena use of the committee check, then
  raises the limit or reduces the use (`docs/BRISTOL-CIRCUIT.md`,
  `docs/WRK-PROTOCOL.md`).
- OI-49 `server.json` has no `packages` and no `remotes` entry
  (`Q-S19-1 (a)`). Add `packages` when a release artifact with its SHA-256
  exists, and `remotes` when a hosted endpoint exists; then extend
  `build/metatool --check`.
- OI-50 The live `make tokens` run is not done (`Q-S21-2 (a)`). It needs
  an Anthropic API Console key (`ANTHROPIC_API_KEY`) and `curl`. It runs
  `make check-baseline`, takes the newest model from `GET /v1/models`,
  and sends 16 `POST /v1/messages/count_tokens` requests (the 15 files
  and the frame message `x`, which is subtracted). Until then
  `docs/TOKEN-BASELINE.md` gives only the offline estimate
  `ceil(bytes / 4)`. When API counts replace the estimate block, update
  the estimate compare in the `test/gate.sh` `tokens` block.

M0 close tally (S22, `Q-S22-6 (a)`): 50 items total (`OI-1` to `OI-50`):
`16 CLOSED` (`OI-1`, `OI-2`, `OI-3`, `OI-4`, `OI-15`, `OI-16`, `OI-18`,
`OI-20`, `OI-25`, `OI-27`, `OI-28`, `OI-29`, `OI-30`, `OI-31`, `OI-34`,
`OI-41`), `4` enforced/measured/scoped/stated (`OI-12` enforced, `OI-17`
measured in part, `OI-19` scoped with live run withdrawn, `OI-24` stated),
and `30` open/standing (`OI-5` to `OI-11`, `OI-13`, `OI-14`, `OI-21` to
`OI-23`, `OI-26`, `OI-32`, `OI-33`, `OI-35` to `OI-40`, `OI-42` to
`OI-50`). All 34 unclosed items remain documented M0 limits (candidate
post-M0 follow-ups are in section 9, `### Candidate milestones (B3)`).

## 14. Questions for the USER (S0)

Each question has a recommendation (rec). S1 ruled each one; section 1
has the rulings. The rulings that are not (a) raised Q-S1-1 to Q-S1-10,
which S1 asked and ruled; section 1 has them too.

- Q-S0-1 RULED (a). Amount arithmetic. (a) rec: compare, select, max and second max
  only. (b) Bounded add and sub with a static bound obligation.
- Q-S0-2 RULED (a). Rejections. (a) rec: `Verdict = valid | invalid Reason` with the
  eight reasons of section 2. (b) `Bool` only, and the host prints the
  reason.
- Q-S0-3 RULED (a). R1 classes. (a) rec: the table of section 3 (`Log` CM, `Machine`
  CC, `List` CM, `Sealed` and `Share` the identity CM at base types,
  `Proof` and `Protocol` base sorts). (b) `Protocol` as a CM too.
- Q-S0-4 RULED (a). The role map. (a) rec: design sec 2. (b) A variant that the USER
  names.
- Q-S0-5 RULED (a). Base types. (a) rec: the list of section 4.1. (b) No `Slot`: one
  root for each auction.
- Q-S0-6 RULED (a). Governance. (a) rec: one `Params` record, t-of-n amendments, the
  amend rule can amend itself, order by log height. (b) The auction rule is
  fixed for each `AucID`.
- Q-S0-7 RULED (a). The price list. (a) rec: a deploy setting, not in `Params`. (b) In
  `Params`.
- Q-S0-8 RULED (a). Hash. (a) rec: abstract `Hash`; Poseidon at T2 and, by Q-S0-13 (b), in the crypto prelude, not in `gaveld`.
  (b) Poseidon fixed in the language.
- Q-S0-9 RULED (a). Proof of the outcome. (a) rec: a T2 proof of the auction outcome
  (the paper has an auction proof, Table 1). (b) t attestations of correct
  evaluation.
- Q-S0-10 RULED (a). T2 format. (a) rec: Noir (the USER ruled Noir for ratify-lang,
  Q-S0-13 (b), 2026-11-03). (b) arkworks R1CS for Groth16 on BN254 (the
  paper's system).
- Q-S0-11 RULED (a). T3 scheme. (a) rec: TFHE (integer compare is native). (b) BFV.
- Q-S0-12 RULED (b). T4. (a) rec: Bristol Fashion only; the MPC protocol and its
  corruption model are EXTERNAL (M1). (b) Pin one MPC protocol in this
  plan.
- Q-S0-13 RULED (b). Crypto location. (a) rec: C in `gaveld` behind a fixed
  host-import ABI, a port of quorum-lang `src/crypto` (ratify-lang Q-S1-1
  (a)). (b) In the module.
- Q-S0-14 RULED (a). Kernel source. (a) rec: the ratify-lang kernel (the permit-lang
  kernel without the affine layer, ratify-lang Q-S0-10 (a)). (b) The
  permit-lang kernel. (c) Extend the kit checker in place.
- Q-S0-15 RULED (a). Wasm engine in `gaveld`. (a) rec: the own C99 interpreter
  (ratify-lang Q-S0-11 (a)); node and wasmtime are oracles in the gate.
  (b) Vendor wasm3. (c) The wasmtime C API.
- Q-S0-16 RULED (a). `langc serve` routes. (a) rec: JSON POST routes for the five
  tools and MCP streamable HTTP at `/mcp`, each behind x402. (b) Only
  `/mcp`.
- Q-S0-17 RULED (a). Price in the 402 response. (a) rec: $0.01 for check, fmt,
  explain, list-base and show-law; $0.05 for build (T1 module); $0.20 for
  the T2 to T4 exports. (b) A flat $0.01. (c) A USER price list. The
  pasted range is $0.01 to $0.20.
- Q-S0-18 RULED (a). Network. (a) rec: USDC on Base mainnet; base-sepolia in tests.
  (b) A network that the USER names.
- Q-S0-19 RULED (a). Registry entry (`server.json`, name
  `io.github.MavenRain/gavel-lang`). (a) rec: a `packages` entry (a bundle
  of the stdio `langc mcp` from a GitHub release) and a `remotes` entry
  (streamable HTTP at the `langc serve` `/mcp` URL, after the USER
  deploys it). (b) `remotes` only. (c) `packages` only.
- Q-S0-20 RULED (a). OpenAPI. (a) rec: `openapi.yaml` 3.1; each route lists its 402
  response with the x402 body schema and the price. (b) 3.0.
- Q-S0-21 RULED (a). Funding files. (a) rec: `.github/FUNDING.yml` (`github:
  [MavenRain]`), `funding.json`, `llms.txt`; no
  `.well-known/ai-donate.json` (no published standard). (b) Ship
  `ai-donate.json` too.
- Q-S0-22 RULED (a). Measurement. (a) rec: `langc serve` writes a local count log;
  nothing leaves the host. (b) None.
- Q-S0-23 RULED (a). AgentFund and the human channels. (a) rec: this plan lists
  candidate milestones only; the USER runs any campaign. (b) None.
- Q-S0-24 RULED (a). Agent framing. (a) rec: a README section "What an agent gets" in
  ROI terms (fewer failed runs, cheaper verification). (b) No section.
- Q-S0-25 RULED (b). Tests. (a) rec: C and gavel-lang tests, a stub facilitator in C,
  the kit node differential stays. (b) Also a test against a public
  test-network facilitator (the network in the gate).
- Q-S0-26 RULED (a). Token comparison. (a) rec: the permit-lang ruling (count_tokens,
  equal outputs). (b) An offline tokenizer.
- Q-S0-27 RULED (a). Law counts. (a) rec: the four buckets of section 6;
  `laws_discharged` counts DISCHARGED rows only. (b) One `laws_total` for
  all rows.
- Q-S0-28 RULED (a). Refusal codes. (a) rec: the eleven codes of section 7. (b) Fewer
  codes: one `REFUSE_PARAMS` for G1 to G3.
