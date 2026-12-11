"""G4: an amendment of the auction rule (laws G1, G2, G3 and G5).

Python counterpart of examples/skill/g4-amend.lang. The committee has n = 4,
t = 3, f = 1 and the amend threshold ta = 3. The checks of the committee and
the params stand in place of the refl fields of the guest file (G1, G2, G3
and the deadline order). Four yes ballots and four signers change the rule
from secondPrice to firstPrice. The log row is valid only when its amendment
check is valid, and params_at gives the rule at each height (G5). The
signatures are modeled: a signature is valid when its signer and message
match.
"""

from dataclasses import dataclass
from enum import Enum, auto


class Rule(Enum):
    FIRST_PRICE = auto()
    SECOND_PRICE = auto()


class Reason(Enum):
    BAD_CERT = "badCert"
    NOT_ACCEPTED = "notAccepted"


Verdict = Reason | None  # None is valid; a Reason is invalid with that reason.


@dataclass(frozen=True)
class Party:
    key: int


@dataclass(frozen=True)
class Amend:
    tag: int


@dataclass(frozen=True)
class Sig:
    signer: Party
    message: Amend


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
class EnAmend:
    frm: Params
    to: Params
    tag: int
    ballots: tuple[Ballot, ...]
    cert: Certificate


@dataclass(frozen=True)
class Log:
    entries: tuple[EnAmend, ...]
    end: Params


def show_verdict(v: Verdict) -> str:
    return "valid" if v is None else f"invalid {v.value}"


def first_failure(checks: list[tuple[bool, Reason]]) -> Verdict:
    return next((why for fails, why in checks if fails), None)


def signed_by(signers: tuple[Party, ...], message: Amend) -> Certificate:
    return tuple((p, Sig(p, message)) for p in signers)


def ct_has(p: Party, message: Amend, cert: Certificate) -> bool:
    return any(signer == p and sig == Sig(p, message) for signer, sig in cert)


def check_cert(c: Committee, message: Amend, cert: Certificate) -> bool:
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


def entry_ok(e: EnAmend) -> bool:
    return amend_check(e.frm, Amendment(e.tag, e.to, e.ballots), e.cert) is None


def params_at(log: Log, height: int) -> Params:
    return log.entries[height].frm if height < len(log.entries) else log.end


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
    board = Committee(members, 3, 1)
    setup = Params(Rule.SECOND_PRICE, 1, board, 3, 0, 1, 2)
    setup_first = Params(Rule.FIRST_PRICE, 1, board, 3, 0, 1, 2)
    topic_a = amend_msg(Amendment(0, setup_first, ()))
    ballots_a = tuple(Ballot(p, topic_a, True) for p in members)
    cert_am = signed_by(members, Amend(0))
    amend_valid = amend_check(setup, Amendment(0, setup_first, ballots_a), cert_am)
    amend_no_ballots = amend_check(setup, Amendment(0, setup_first, ()), cert_am)
    log_rule = Log((EnAmend(setup, setup_first, 0, ballots_a, cert_am),), setup_first)
    laws = committee_ok(board) + params_ok(setup) + params_ok(setup_first) + [
        ("eaOk", all(entry_ok(e) for e in log_rule.entries)),
        ("ruleAt0", params_at(log_rule, 0).rule is Rule.SECOND_PRICE),
        ("ruleAt1", params_at(log_rule, 1).rule is Rule.FIRST_PRICE),
    ]
    for name, holds in laws:
        if not holds:
            raise SystemExit(f"g4: law {name} failed")
    print(show_verdict(amend_valid))
    print(show_verdict(amend_no_ballots))


if __name__ == "__main__":
    main()
