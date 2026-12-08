/* Static PLAN section 4 (base names) and section 6 (law rows) tables (S17). */
#include "front/plantab.h"

#include <string.h>

static const char *const PROOFS_P2[] = {"Opening", "release", NULL};
static const char *const PROOFS_P3[] = {"p3Slash", "p3Replay", NULL};
static const char *const PROOFS_G1[] = {"Committee", NULL};
static const char *const PROOFS_G2[] = {"Committee", NULL};
static const char *const PROOFS_G3[] = {"Params", NULL};
static const char *const PROOFS_G4[] = {"appendNilL", "appendNilR", "appendAssoc", NULL};
static const char *const PROOFS_G5[] = {"Entry", "paramsAt", NULL};
static const char *const PROOFS_A1[] = {"a1Bid", "a1Price", "a1Sale", NULL};
static const char *const PROOFS_A2[] = {"a2Second", "a2Floor", "a2Top", NULL};
static const char *const PROOFS_A4[] = {"a4", "outcome", NULL};

/* Verbatim rows from docs/PLAN.md section 6 (lines 558-588). */
static const LawRow LAWS[] = {
  {"P1",
   "Hiding: no party learns a bid before the release",
   LAW_ASSUMED,
   "ASSUMED",
   "scheme security (FHE, MPC, commitment)",
   NULL},
  {"P2",
   "Simultaneous release: an `Opening` needs t certificates of `openMsg` at `prRelease`",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the type of `release`: the proof field `opOk` of `Opening` (Q-S6-2 (a))",
   PROOFS_P2},
  {"P3",
   "No free bid withdrawal: a slash on two equal commitments is never valid",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the path law `p3Slash` on `slash` (Q-S6-4 (a)); on the log, the path law `p3Replay` on `replay` (Q-S7-4 (a))",
   PROOFS_P3},
  {"P4",
   "Handle uniqueness for each deposit and auction",
   LAW_ASSUMED,
   "ASSUMED",
   "collision resistance (paper Lemma 14)",
   NULL},
  {"P5",
   "Completeness: an honest eligible bid is admitted",
   LAW_ASSUMED,
   "ASSUMED",
   "proof-system completeness (paper Lemma 12)",
   NULL},
  {"Z1",
   "Knowledge soundness of pi^m",
   LAW_ASSUMED,
   "ASSUMED",
   "proof system; the paper states no such assumption",
   NULL},
  {"Z2",
   "Threshold decryption matches the ideal",
   LAW_ASSUMED,
   "ASSUMED",
   "noise flooding proof",
   NULL},
  {"Z3",
   "dec(eval g cs) = g(dec cs) at T1",
   LAW_ASSUMED,
   "ASSUMED",
   "scheme correctness",
   NULL},
  {"G1",
   "Safety: t > f",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the type of `Committee` (a proof field)",
   PROOFS_G1},
  {"G2",
   "Censorship resistance: n - f >= t",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the type of `Committee` (a proof field)",
   PROOFS_G2},
  {"G3",
   "Fork freedom of the amend rule: 2ta - n > f",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the type of `Params` (a proof field on ta) (ratify-lang O5)",
   PROOFS_G3},
  {"G4",
   "`nil` is the unit, `append` is associative",
   LAW_DISCHARGED,
   "DISCHARGED",
   "the Log is a category: `lgNil` is a unit and `append` is associative, by the path defs `appendNilL`, `appendNilR` and `appendAssoc` (paths by induction, ratify-lang TCM-E; Q-S7-5 (a))",
   PROOFS_G4},
  {"G5",
   "Causality: an entry reads only earlier `Params`",
   LAW_DISCHARGED,
   "DISCHARGED",
   "by construction: the `enAmend` proof field reads only the earlier Params; `paramsAt` gives the Params at a height of the log (Q-S7-3 (a), Q-S7-5 (a), ratify-lang O10)",
   PROOFS_G5},
  {"G6",
   "At most one entry for each height",
   LAW_EXTERNAL,
   "EXTERNAL",
   "G3 and honest single signing (ratify-lang O11)",
   NULL},
  {"A1",
   "First price: the winner bid is at least each bid; the price is the winner bid",
   LAW_DISCHARGED,
   "DISCHARGED",
   "path by induction on the list",
   PROOFS_A1},
  {"A2",
   "Second price: the price is the larger of the reserve and the second highest eligible bid, at most the winner bid (Q-S4-5 (a))",
   LAW_DISCHARGED,
   "DISCHARGED",
   "path by induction on the list",
   PROOFS_A2},
  {"A3",
   "Under second price, a true bid is a dominant strategy",
   LAW_EXTERNAL,
   "EXTERNAL",
   "auction-lang theorem (name only)",
   NULL},
  {"A4",
   "Tie-break: equal top bids give the lowest index",
   LAW_DISCHARGED,
   "DISCHARGED",
   "definition of `outcome`",
   PROOFS_A4},
  {"F1",
   "FHE exactness for `outcome`",
   LAW_AT_TARGET,
   "AT TARGET (T3)",
   "a static depth bound for each circuit",
   NULL},
  {"Z4",
   "The T2 relation is the guest relation",
   LAW_AT_TARGET,
   "AT TARGET (T2)",
   "golden files (`noir/gavel/src/lib.nr` and `test/noir/{auction,none}.nr` from `langc noir`, `noir/{elig,outcome,share}` KATs from `build/cryptotool noirkat DIR`, plus offline `nargo 1.0.0` 37/37 tests; `noir/outcome` has 4 publics vs guest `outcomeVrf` 3, OI-47; Q-S12-1 to Q-S12-9 (a))",
   NULL},
  {"M1",
   "MPC security and the corruption model",
   LAW_ASSUMED,
   "ASSUMED",
   "the WRK proof (Wang, Ranellucci, Katz, CCS 2017): malicious, up to n - 1 corrupt members, abort possible (Q-S1-1 (b))",
   NULL},
  {"M2",
   "Private, authenticated channels between members",
   LAW_EXTERNAL,
   "EXTERNAL",
   "the TLS proxy of each member (Q-S1-9 (b))",
   NULL},
  {"M3",
   "The OS seed is uniform and fresh for each run",
   LAW_ASSUMED,
   "ASSUMED",
   "getentropy (Q-S1-10 (a)); the guest takes the seed as a `Seed` of 8 Words and expands it with `sdExpand` (Q-S8c-2); S14b `build/wrktool` supplies deterministic test seeds (`--seed HEX` override), and S14c `gaveld member` supplies `getentropy(32)` per run with fail-closed exit `1` on error (Q-S14c-3 (a), `OI-41` closed)",
   NULL},
  {"Z5",
   "Soundness of the TFHE share proof",
   LAW_ASSUMED,
   "ASSUMED",
   "proof system (Q-S1-8 (a))",
   NULL},
  {"K1",
   "Poseidon is collision resistant",
   LAW_ASSUMED,
   "ASSUMED",
   "the S8a def of Poseidon (Q-S8-5 (a), Q-S8-8 (a))",
   NULL},
  {"K2",
   "keccak-256 is a random oracle for the Schnorr challenge",
   LAW_ASSUMED,
   "ASSUMED",
   "the S8a def of `schnorrCheck` (Q-S8-6 (a), Q-S8-8 (a))",
   NULL},
  {"K3",
   "Schnorr is EUF-CMA under discrete log on BN254 G1",
   LAW_ASSUMED,
   "ASSUMED",
   "the S8a def of `schnorrCheck` (Q-S8-6 (a), Q-S8-8 (a))",
   NULL},
  {"K4",
   "Groth16 on BN254 is knowledge sound",
   LAW_ASSUMED,
   "ASSUMED",
   "the S8b def of `g16Verify` (Q-S8b-2 (a))",
   NULL},
  {"K5",
   "The Groth16 setup of each circuit is honest",
   LAW_EXTERNAL,
   "EXTERNAL",
   "the setup of a deploy; the keys of `test/noir/` are for tests only (Q-S8b-10 (a), OI-39)",
   NULL},
  {"E1",
   "The Word and field ops equal the C oracle on the vectors",
   LAW_EXTERNAL,
   "EXTERNAL",
   "`crypto oracle: 581 rows, 0 mismatches` (`build/cryptotool`, `src/crypto` from quorum-lang 8d1a113; Q-S8-7 (a), Q-S8-9 (a))",
   NULL},
  {"E2",
   "The guest pairing spec, the guest Groth16 verifier and the C check agree on the vectors and the golden proofs",
   LAW_EXTERNAL,
   "EXTERNAL",
   "the 16 rows of `test/crypto/pair-spec.lang`, the 18 rows of `test/crypto/g16.lang`, `noir: 4 golden proofs passed`, the EIP-197 known answers in the `build/cryptotool` self-check (Q-S8b-6 (a), Q-S8b-20 (a))",
   NULL}
};

/* Base names from docs/PLAN.md section 4.1 (21 types) and 4.2 (10 ops). */
static const BaseRow BASES[] = {
  {"AucID", BASE_TYPE},
  {"Slot", BASE_TYPE},
  {"Height", BASE_TYPE},
  {"Hash", BASE_TYPE},
  {"Root", BASE_TYPE},
  {"Handle", BASE_TYPE},
  {"Commitment", BASE_TYPE},
  {"Deposit", BASE_TYPE},
  {"EligibilityProof", BASE_TYPE},
  {"Amount", BASE_TYPE},
  {"SealedBid", BASE_TYPE},
  {"Party", BASE_TYPE},
  {"Committee", BASE_TYPE},
  {"Certificate", BASE_TYPE},
  {"Verdict", BASE_TYPE},
  {"Reason", BASE_TYPE},
  {"Outcome", BASE_TYPE},
  {"Params", BASE_TYPE},
  {"Amendment", BASE_TYPE},
  {"Ballot", BASE_TYPE},
  {"Log", BASE_TYPE},
  {"checkCert", BASE_OP},
  {"elgVrf", BASE_OP},
  {"admit", BASE_OP},
  {"slash", BASE_OP},
  {"release", BASE_OP},
  {"outcome", BASE_OP},
  {"authorize", BASE_OP},
  {"amendCheck", BASE_OP},
  {"paramsAt", BASE_OP},
  {"replay", BASE_OP}
};

size_t law_count(void) {
  return sizeof LAWS / sizeof LAWS[0];
}

const LawRow *law_row(size_t index) {
  return index < law_count() ? &LAWS[index] : NULL;
}

const LawRow *law_find(const char *id) {
  size_t i;
  size_t n = law_count();
  if (id == NULL)
    return NULL;
  for (i = 0; i < n; i++) {
    if (strcmp(LAWS[i].id, id) == 0)
      return &LAWS[i];
  }
  return NULL;
}

size_t base_count(void) {
  return sizeof BASES / sizeof BASES[0];
}

const BaseRow *base_row(size_t index) {
  return index < base_count() ? &BASES[index] : NULL;
}
