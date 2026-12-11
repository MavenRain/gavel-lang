"""G3: a slash by evidence (law P3).

Python counterpart of examples/skill/g3-slash.lang. proofA and proofB are the
eligibility proofs of two bids with the same deposit and handle hA and
different commitments. Every bad case gives a Verdict, never a runtime
error. Equal commitments are not evidence (law P3). The proofs are modeled:
a proof is valid when its publics equal the checked root, handle and
commitment.
"""

from dataclasses import dataclass
from enum import Enum


class Reason(Enum):
    BAD_PROOF = "badProof"
    NOT_ACCEPTED = "notAccepted"


Verdict = Reason | None  # None is valid; a Reason is invalid with that reason.


@dataclass(frozen=True)
class Root:
    tag: str


@dataclass(frozen=True)
class Handle:
    tag: str


@dataclass(frozen=True)
class Commitment:
    tag: str


@dataclass(frozen=True)
class Proof:
    root: Root
    handle: Handle
    commitment: Commitment


def show_verdict(v: Verdict) -> str:
    return "valid" if v is None else f"invalid {v.value}"


def first_failure(checks: list[tuple[bool, Reason]]) -> Verdict:
    return next((why for fails, why in checks if fails), None)


def elg_vrf(r: Root, h: Handle, c: Commitment, e: Proof) -> bool:
    return e == Proof(r, h, c)


def slash(r: Root, h: Handle, c: Commitment, e: Proof, d: Commitment, f: Proof) -> Verdict:
    return first_failure([
        (c == d, Reason.NOT_ACCEPTED),
        (not (elg_vrf(r, h, c, e) and elg_vrf(r, h, d, f)), Reason.BAD_PROOF),
    ])


def main() -> None:
    root_a = Root("eligPub0")
    h_a = Handle("eligPub1")
    cm_a = Commitment("eligPub2")
    cm_b = Commitment("elig2Pub2")
    proof_a = Proof(root_a, h_a, cm_a)
    proof_b = Proof(root_a, h_a, cm_b)
    slash_valid = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_b)
    slash_same = slash(root_a, h_a, cm_a, proof_a, cm_a, proof_a)
    slash_bad_proof = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_a)
    if slash_same is not Reason.NOT_ACCEPTED:
        raise SystemExit("g3: law p3Same failed")
    print(show_verdict(slash_valid))
    print(show_verdict(slash_same))
    print(show_verdict(slash_bad_proof))


if __name__ == "__main__":
    main()
