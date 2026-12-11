"""G5: the demo (docs/PLAN.md section 8.5).

Python counterpart of examples/skill/g5-demo.lang. The committee has n = 4,
t = 3, f = 1 and ta = 3, the rule is secondPrice with the reserve 1, and the
bids are 2 (hA) and 3 (hB). The rows: an admitted bid, a late bid, a bad
proof, a double-bid slash, an authorized release with its outcome, an
amendment to firstPrice, and a log replay. The proofs and signatures are
modeled: a proof is valid when its publics equal the checked root, handle
and commitment, and a signature is valid when its signer and message match.
"""

from dataclasses import dataclass
from enum import Enum, auto


class Rule(Enum):
    FIRST_PRICE = auto()
    SECOND_PRICE = auto()


class Reason(Enum):
    BAD_CERT = "badCert"
    BAD_PROOF = "badProof"
    LATE = "late"
    SLASHED = "slashed"
    NOT_ACCEPTED = "notAccepted"


Verdict = Reason | None  # None is valid; a Reason is invalid with that reason.


@dataclass(frozen=True)
class Sale:
    winner: int
    price: int


Outcome = Sale | None


@dataclass(frozen=True)
class Party:
    key: int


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


@dataclass(frozen=True)
class Stamp:
    commitment: Commitment
    height: int


@dataclass(frozen=True)
class Open:
    auction: int
    height: int


@dataclass(frozen=True)
class Amend:
    tag: int


Message = Stamp | Open | Amend


@dataclass(frozen=True)
class Sig:
    signer: Party
    message: Message


Certificate = tuple[tuple[Party, Sig], ...]


@dataclass(frozen=True)
class Committee:
    members: tuple[Party, ...]
    t: int
    f: int


@dataclass(frozen=True)
class Params:
    rule: Rule
    reserve: int
    committee: Committee
    amend_t: int
    slot: int
    stamp_end: int
    release: int


@dataclass(frozen=True)
class Ballot:
    voter: Party
    topic: Amend
    yes: bool


@dataclass(frozen=True)
class Amendment:
    tag: int
    to: Params
    ballots: tuple[Ballot, ...]


@dataclass(frozen=True)
class Sealed:
    amount: int  # only release reads it


@dataclass(frozen=True)
class SealedBid:
    handle: Handle
    commitment: Commitment
    proof: Proof
    bid: Sealed


@dataclass(frozen=True)
class Opening:
    auction: int
    params: Params
    cert: Certificate


@dataclass(frozen=True)
class EnAmend:
    frm: Params
    to: Params
    tag: int
    ballots: tuple[Ballot, ...]
    cert: Certificate


@dataclass(frozen=True)
class EnSlash:
    at: Params
    root: Root
    handle: Handle
    c: Commitment
    e: Proof
    d: Commitment
    f: Proof


@dataclass(frozen=True)
class EnAdmit:
    at: Params
    root: Root
    bid: SealedBid
    height: int
    cert: Certificate


Entry = EnAmend | EnSlash | EnAdmit


def arg(term: str) -> str:
    return f"({term})" if " " in term else term


def unary(zero: str, succ: str, n: int) -> str:
    return zero if n == 0 else f"{succ} {arg(unary(zero, succ, n - 1))}"


def show_outcome(out: Outcome) -> str:
    if out is None:
        return "noSale"
    return f"sale {arg(unary('sz0', 'szS', out.winner))} {arg(unary('amZero', 'amSucc', out.price))}"


def show_verdict(v: Verdict) -> str:
    return "valid" if v is None else f"invalid {v.value}"


def show_verdicts(vs: list[Verdict]) -> str:
    if not vs:
        return "vdNil"
    return f"vdCons {arg(show_verdict(vs[0]))} {arg(show_verdicts(vs[1:]))}"


def first_failure(checks: list[tuple[bool, Reason]]) -> Verdict:
    return next((why for fails, why in checks if fails), None)


def second_price(reserve: int, bids: list[int]) -> int:
    return max(reserve, *sorted(bids, reverse=True)[1:2])


def outcome(rule: Rule, reserve: int, bids: list[int]) -> Outcome:
    if not bids or max(bids) < reserve:
        return None
    top = max(bids)
    price = top if rule is Rule.FIRST_PRICE else second_price(reserve, bids)
    return Sale(bids.index(top), price)


def signed_by(signers: tuple[Party, ...], message: Message) -> Certificate:
    return tuple((p, Sig(p, message)) for p in signers)


def ct_has(p: Party, message: Message, cert: Certificate) -> bool:
    return any(signer == p and sig == Sig(p, message) for signer, sig in cert)


def check_cert(c: Committee, message: Message, cert: Certificate) -> bool:
    return c.t <= sum(ct_has(q, message, cert) for q in c.members)


def bl_has(p: Party, topic: Amend, ballots: tuple[Ballot, ...]) -> bool:
    return any(b.voter == p and b.topic == topic and b.yes for b in ballots)


def authorize(p: Params, topic: Amend, ballots: tuple[Ballot, ...]) -> bool:
    return p.amend_t <= sum(bl_has(q, topic, ballots) for q in p.committee.members)


def amend_msg(a: Amendment) -> Amend:
    return Amend(a.tag)


def amend_check(p: Params, a: Amendment, cert: Certificate) -> Verdict:
    message = amend_msg(a)
    return first_failure([
        (not authorize(p, message, a.ballots), Reason.NOT_ACCEPTED),
        (not check_cert(p.committee, message, cert), Reason.BAD_CERT),
    ])


def elg_vrf(r: Root, h: Handle, c: Commitment, e: Proof) -> bool:
    return e == Proof(r, h, c)


def admit(p: Params, slashed: tuple[Handle, ...], r: Root, b: SealedBid, height: int, cert: Certificate) -> Verdict:
    return first_failure([
        (height > p.stamp_end, Reason.LATE),
        (not check_cert(p.committee, Stamp(b.commitment, height), cert), Reason.BAD_CERT),
        (b.handle in slashed, Reason.SLASHED),
        (not elg_vrf(r, b.handle, b.commitment, b.proof), Reason.BAD_PROOF),
    ])


def slash(r: Root, h: Handle, c: Commitment, e: Proof, d: Commitment, f: Proof) -> Verdict:
    return first_failure([
        (c == d, Reason.NOT_ACCEPTED),
        (not (elg_vrf(r, h, c, e) and elg_vrf(r, h, d, f)), Reason.BAD_PROOF),
    ])


def release(o: Opening, bids: list[SealedBid]) -> list[int]:
    return [b.bid.amount for b in bids]


def outcome_of(p: Params, bids: list[int]) -> Outcome:
    return outcome(p.rule, p.reserve, bids)


def step(entry: Entry, slashed: tuple[Handle, ...]) -> tuple[Verdict, tuple[Handle, ...]]:
    match entry:
        case EnAmend():
            return None, slashed
        case EnSlash(_, r, h, c, e, d, f):
            verdict = slash(r, h, c, e, d, f)
            return verdict, ((h, *slashed) if verdict is None else slashed)
        case EnAdmit(at, r, bid, height, cert):
            return admit(at, slashed, r, bid, height, cert), slashed


def replay(log: list[Entry], slashed: tuple[Handle, ...] = ()) -> list[Verdict]:
    if not log:
        return []
    verdict, slashed = step(log[0], slashed)
    return [verdict, *replay(log[1:], slashed)]


def open_ok(o: Opening) -> bool:
    return check_cert(o.params.committee, Open(o.auction, o.params.release), o.cert)


def entry_ok(e: EnAmend) -> bool:
    return amend_check(e.frm, Amendment(e.tag, e.to, e.ballots), e.cert) is None


def committee_ok(c: Committee) -> list[tuple[str, bool]]:
    n = len(c.members)
    return [("cmSafe", len(set(c.members)) == n and c.f < c.t), ("cmCensor", c.t + c.f <= n)]


def params_ok(p: Params) -> list[tuple[str, bool]]:
    c = p.committee
    return [
        ("prFork", len(c.members) + c.f < p.amend_t + p.amend_t),
        ("prOrder", p.stamp_end < p.release),
    ]


def main() -> None:
    members = tuple(Party(k) for k in range(1, 5))
    p0, p1, p2, p3 = members
    board = Committee(members, 3, 1)
    setup = Params(Rule.SECOND_PRICE, 1, board, 3, 0, 1, 2)
    auc = 1
    root_a = Root("eligPub0")
    root_b = Root("hs2")
    h_a = Handle("eligPub1")
    h_b = Handle("hs2")
    cm_a = Commitment("eligPub2")
    cm_b = Commitment("elig2Pub2")
    proof_a = Proof(root_a, h_a, cm_a)
    proof_b = Proof(root_a, h_a, cm_b)
    bid_a = SealedBid(h_a, cm_a, proof_a, Sealed(2))
    bid_b = SealedBid(h_b, cm_b, proof_b, Sealed(3))
    # D1 to D3: three members certify the stamp of cmA at height 1.
    cert_a = signed_by((p0, p1, p2), Stamp(cm_a, 1))
    admit_valid = admit(setup, (), root_a, bid_a, 1, cert_a)
    admit_late = admit(setup, (), root_a, bid_a, 2, signed_by((p0, p1, p2), Stamp(cm_a, 2)))
    admit_bad_proof = admit(setup, (), root_b, bid_a, 1, cert_a)
    # D4: two bids of the handle hA with different commitments.
    slash_valid = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_b)
    # D6: three members certify the release at height 2.
    open_a = Opening(auc, setup, signed_by((p1, p2, p3), Open(auc, 2)))
    opened_of = outcome_of(setup, release(open_a, [bid_a, bid_b]))
    # D7: four yes ballots and four signers change the rule to firstPrice.
    setup_first = Params(Rule.FIRST_PRICE, 1, board, 3, 0, 1, 2)
    topic_a = amend_msg(Amendment(0, setup_first, ()))
    ballots_a = tuple(Ballot(p, topic_a, True) for p in members)
    cert_am = signed_by(members, Amend(0))
    amend_valid = amend_check(setup, Amendment(0, setup_first, ballots_a), cert_am)
    # The log: the amendment, a slash of hA, then a claim of the slashed hA.
    entry_rule = EnAmend(setup, setup_first, 0, ballots_a, cert_am)
    replay_demo = replay([
        entry_rule,
        EnSlash(setup_first, root_a, h_a, cm_a, proof_a, cm_b, proof_b),
        EnAdmit(setup_first, root_a, bid_a, 1, cert_a),
    ])
    p3_demo = replay([EnSlash(setup_first, root_a, h_a, cm_a, proof_a, cm_a, proof_a)])
    laws = committee_ok(board) + params_ok(setup) + params_ok(setup_first) + [
        ("opOk", open_ok(open_a)),
        ("eaOk", entry_ok(entry_rule)),
        ("admitValid", admit_valid is None),
        ("admitLate", admit_late is Reason.LATE),
        ("admitBadProof", admit_bad_proof is Reason.BAD_PROOF),
        ("slashValid", slash_valid is None),
        ("amendValid", amend_valid is None),
        ("p3Demo", p3_demo == [Reason.NOT_ACCEPTED]),
    ]
    for name, holds in laws:
        if not holds:
            raise SystemExit(f"g5: law {name} failed")
    print(show_outcome(opened_of))
    print(show_verdicts(replay_demo))


if __name__ == "__main__":
    main()
