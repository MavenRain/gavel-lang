//! G5: the demo (docs/PLAN.md section 8.5).
//! Rust counterpart of examples/skill/g5-demo.lang. The committee has
//! n = 4, t = 3, f = 1 and ta = 3, the rule is secondPrice with the reserve
//! 1, and the bids are 2 (hA) and 3 (hB). The rows: an admitted bid, a late
//! bid, a bad proof, a double-bid slash, an authorized release with its
//! outcome, an amendment to firstPrice, and a log replay. The proofs and
//! signatures are modeled: a proof is valid when its publics equal the
//! checked root, handle and commitment, and a signature is valid when its
//! signer and message match.
#![allow(dead_code)]

use std::collections::HashSet;
use std::process::ExitCode;

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Amount(usize);

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Size(usize);

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Height(usize);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Slot(usize);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct AucId(usize);

#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
struct Party(u8);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Root(&'static str);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Handle(&'static str);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Commitment(&'static str);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Proof {
    root: Root,
    handle: Handle,
    commitment: Commitment,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Message {
    Stamp(Commitment, Height),
    Open(AucId, Height),
    Amend(Size),
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Sig {
    signer: Party,
    message: Message,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Rule {
    FirstPrice,
    SecondPrice,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Reason {
    BadCert,
    BadProof,
    Late,
    Slashed,
    NotAccepted,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Verdict {
    Valid,
    Invalid(Reason),
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Outcome {
    NoSale,
    Sale(Size, Amount),
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Vote {
    Yes,
    No,
}

#[derive(Clone, Debug)]
struct Committee {
    members: Vec<Party>,
    t: Size,
    f: Size,
}

#[derive(Clone, Debug)]
struct Params {
    rule: Rule,
    reserve: Amount,
    committee: Committee,
    amend_t: Size,
    slot: Slot,
    stamp_end: Height,
    release: Height,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Ballot {
    voter: Party,
    topic: Message,
    vote: Vote,
}

#[derive(Clone, Debug)]
struct Amendment {
    tag: Size,
    to: Params,
    ballots: Vec<Ballot>,
}

/// A sealed bid amount: only `Opening::release` reads it.
#[derive(Clone, Copy, Debug)]
struct Sealed(Amount);

#[derive(Clone, Copy, Debug)]
struct SealedBid {
    handle: Handle,
    commitment: Commitment,
    proof: Proof,
    bid: Sealed,
}

#[derive(Clone, Debug)]
struct Opening {
    auction: AucId,
    params: Params,
    cert: Vec<(Party, Sig)>,
}

#[derive(Clone, Debug)]
struct EnAmend {
    from: Params,
    to: Params,
    tag: Size,
    ballots: Vec<Ballot>,
    cert: Vec<(Party, Sig)>,
}

#[derive(Clone, Debug)]
struct EnSlash {
    at: Params,
    root: Root,
    handle: Handle,
    c: Commitment,
    e: Proof,
    d: Commitment,
    f: Proof,
}

#[derive(Clone, Debug)]
struct EnAdmit {
    at: Params,
    root: Root,
    bid: SealedBid,
    height: Height,
    cert: Vec<(Party, Sig)>,
}

#[derive(Clone, Debug)]
enum Entry {
    Amend(EnAmend),
    Slash(EnSlash),
    Admit(EnAdmit),
}

fn arg(term: String) -> String {
    if term.contains(' ') {
        format!("({term})")
    } else {
        term
    }
}

fn unary(zero: &str, succ: &str, n: usize) -> String {
    (0..n).fold(zero.to_string(), |acc, _| format!("{succ} {}", arg(acc)))
}

impl Outcome {
    fn render(self) -> String {
        match self {
            Self::NoSale => "noSale".to_string(),
            Self::Sale(Size(winner), Amount(price)) => format!(
                "sale {} {}",
                arg(unary("sz0", "szS", winner)),
                arg(unary("amZero", "amSucc", price))
            ),
        }
    }
}

impl Reason {
    fn name(self) -> &'static str {
        match self {
            Self::BadCert => "badCert",
            Self::BadProof => "badProof",
            Self::Late => "late",
            Self::Slashed => "slashed",
            Self::NotAccepted => "notAccepted",
        }
    }
}

impl Verdict {
    fn render(self) -> String {
        match self {
            Self::Valid => "valid".to_string(),
            Self::Invalid(why) => format!("invalid {}", why.name()),
        }
    }
}

fn render_verdicts(verdicts: &[Verdict]) -> String {
    verdicts.iter().rev().fold("vdNil".to_string(), |acc, v| {
        format!("vdCons {} {}", arg(v.render()), arg(acc))
    })
}

fn first_failure(checks: &[(bool, Reason)]) -> Verdict {
    checks
        .iter()
        .find(|(fails, _)| *fails)
        .map_or(Verdict::Valid, |(_, why)| Verdict::Invalid(*why))
}

fn top(bids: &[Amount]) -> Amount {
    bids.iter().copied().max().unwrap_or(Amount(0))
}

fn second_price(reserve: Amount, bids: &[Amount]) -> Amount {
    bids.split_first().map_or(reserve, |(head, tail)| {
        (*head).min(top(tail)).max(second_price(reserve, tail))
    })
}

fn outcome(rule: Rule, reserve: Amount, bids: &[Amount]) -> Outcome {
    bids.iter()
        .copied()
        .max()
        .filter(|best| reserve <= *best)
        .map_or(Outcome::NoSale, |best| {
            let winner = Size(bids.iter().position(|bid| *bid == best).unwrap_or(0));
            let price = match rule {
                Rule::FirstPrice => best,
                Rule::SecondPrice => second_price(reserve, bids),
            };
            Outcome::Sale(winner, price)
        })
}

fn signed_by(signers: &[Party], message: Message) -> Vec<(Party, Sig)> {
    signers
        .iter()
        .map(|p| (*p, Sig { signer: *p, message }))
        .collect()
}

fn ct_has(p: Party, message: Message, cert: &[(Party, Sig)]) -> bool {
    cert.iter()
        .any(|(signer, sig)| *signer == p && *sig == Sig { signer: p, message })
}

fn check_cert(c: &Committee, message: Message, cert: &[(Party, Sig)]) -> bool {
    c.t.0 <= c.members.iter().filter(|q| ct_has(**q, message, cert)).count()
}

fn bl_has(p: Party, topic: Message, ballots: &[Ballot]) -> bool {
    ballots
        .iter()
        .any(|b| b.voter == p && b.topic == topic && b.vote == Vote::Yes)
}

fn authorize(p: &Params, topic: Message, ballots: &[Ballot]) -> bool {
    let members = &p.committee.members;
    p.amend_t.0 <= members.iter().filter(|q| bl_has(**q, topic, ballots)).count()
}

fn amend_msg(a: &Amendment) -> Message {
    Message::Amend(a.tag)
}

fn amend_check(p: &Params, a: &Amendment, cert: &[(Party, Sig)]) -> Verdict {
    let message = amend_msg(a);
    first_failure(&[
        (!authorize(p, message, &a.ballots), Reason::NotAccepted),
        (!check_cert(&p.committee, message, cert), Reason::BadCert),
    ])
}

fn elg_vrf(root: Root, handle: Handle, commitment: Commitment, proof: Proof) -> bool {
    proof
        == Proof {
            root,
            handle,
            commitment,
        }
}

fn admit(
    p: &Params,
    slashed: &[Handle],
    r: Root,
    b: SealedBid,
    height: Height,
    cert: &[(Party, Sig)],
) -> Verdict {
    let stamp = Message::Stamp(b.commitment, height);
    first_failure(&[
        (height > p.stamp_end, Reason::Late),
        (!check_cert(&p.committee, stamp, cert), Reason::BadCert),
        (slashed.contains(&b.handle), Reason::Slashed),
        (!elg_vrf(r, b.handle, b.commitment, b.proof), Reason::BadProof),
    ])
}

fn slash(r: Root, h: Handle, c: Commitment, e: Proof, d: Commitment, f: Proof) -> Verdict {
    first_failure(&[
        (c == d, Reason::NotAccepted),
        (!(elg_vrf(r, h, c, e) && elg_vrf(r, h, d, f)), Reason::BadProof),
    ])
}

impl Opening {
    fn release(&self, bids: &[SealedBid]) -> Vec<Amount> {
        bids.iter().map(|b| b.bid.0).collect()
    }
}

fn outcome_of(p: &Params, bids: &[Amount]) -> Outcome {
    outcome(p.rule, p.reserve, bids)
}

fn step(entry: &Entry, slashed: &[Handle]) -> (Verdict, Option<Handle>) {
    match entry {
        Entry::Amend(_) => (Verdict::Valid, None),
        Entry::Slash(s) => {
            let verdict = slash(s.root, s.handle, s.c, s.e, s.d, s.f);
            (verdict, (verdict == Verdict::Valid).then_some(s.handle))
        }
        Entry::Admit(a) => (
            admit(&a.at, slashed, a.root, a.bid, a.height, &a.cert),
            None,
        ),
    }
}

fn replay(log: &[Entry]) -> Vec<Verdict> {
    log.iter()
        .fold(
            (Vec::<Verdict>::new(), Vec::<Handle>::new()),
            |(verdicts, slashed), entry| {
                let (verdict, added) = step(entry, &slashed);
                (
                    verdicts.into_iter().chain([verdict]).collect(),
                    added.into_iter().chain(slashed).collect(),
                )
            },
        )
        .0
}

fn open_ok(o: &Opening) -> bool {
    let message = Message::Open(o.auction, o.params.release);
    check_cert(&o.params.committee, message, &o.cert)
}

fn entry_ok(e: &EnAmend) -> bool {
    let amendment = Amendment {
        tag: e.tag,
        to: e.to.clone(),
        ballots: e.ballots.clone(),
    };
    amend_check(&e.from, &amendment, &e.cert) == Verdict::Valid
}

fn committee_ok(c: &Committee) -> [(&'static str, bool); 2] {
    let n = c.members.len();
    let distinct = c.members.iter().collect::<HashSet<_>>().len() == n;
    [
        ("cmSafe", distinct && c.f < c.t),
        ("cmCensor", c.t.0 + c.f.0 <= n),
    ]
}

fn params_ok(p: &Params) -> [(&'static str, bool); 2] {
    let c = &p.committee;
    [
        ("prFork", c.members.len() + c.f.0 < p.amend_t.0 + p.amend_t.0),
        ("prOrder", p.stamp_end < p.release),
    ]
}

fn main() -> ExitCode {
    let [p0, p1, p2, p3] = [Party(1), Party(2), Party(3), Party(4)];
    let members = vec![p0, p1, p2, p3];
    let board = Committee {
        members: members.clone(),
        t: Size(3),
        f: Size(1),
    };
    let setup = Params {
        rule: Rule::SecondPrice,
        reserve: Amount(1),
        committee: board.clone(),
        amend_t: Size(3),
        slot: Slot(0),
        stamp_end: Height(1),
        release: Height(2),
    };
    let auc = AucId(1);
    let root_a = Root("eligPub0");
    let root_b = Root("hs2");
    let h_a = Handle("eligPub1");
    let h_b = Handle("hs2");
    let cm_a = Commitment("eligPub2");
    let cm_b = Commitment("elig2Pub2");
    let proof_a = Proof {
        root: root_a,
        handle: h_a,
        commitment: cm_a,
    };
    let proof_b = Proof {
        commitment: cm_b,
        ..proof_a
    };
    let bid_a = SealedBid {
        handle: h_a,
        commitment: cm_a,
        proof: proof_a,
        bid: Sealed(Amount(2)),
    };
    let bid_b = SealedBid {
        handle: h_b,
        commitment: cm_b,
        proof: proof_b,
        bid: Sealed(Amount(3)),
    };
    // D1 to D3: three members certify the stamp of cmA at height 1.
    let cert_a = signed_by(&[p0, p1, p2], Message::Stamp(cm_a, Height(1)));
    let cert_late = signed_by(&[p0, p1, p2], Message::Stamp(cm_a, Height(2)));
    let admit_valid = admit(&setup, &[], root_a, bid_a, Height(1), &cert_a);
    let admit_late = admit(&setup, &[], root_a, bid_a, Height(2), &cert_late);
    let admit_bad_proof = admit(&setup, &[], root_b, bid_a, Height(1), &cert_a);
    // D4: two bids of the handle hA with different commitments.
    let slash_valid = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_b);
    // D6: three members certify the release at height 2.
    let open_a = Opening {
        auction: auc,
        params: setup.clone(),
        cert: signed_by(&[p1, p2, p3], Message::Open(auc, Height(2))),
    };
    let opened_of = outcome_of(&setup, &open_a.release(&[bid_a, bid_b]));
    // D7: four yes ballots and four signers change the rule to firstPrice.
    let setup_first = Params {
        rule: Rule::FirstPrice,
        ..setup.clone()
    };
    let no_ballots = Amendment {
        tag: Size(0),
        to: setup_first.clone(),
        ballots: Vec::new(),
    };
    let topic_a = amend_msg(&no_ballots);
    let ballots_a: Vec<Ballot> = members
        .iter()
        .map(|p| Ballot {
            voter: *p,
            topic: topic_a,
            vote: Vote::Yes,
        })
        .collect();
    let cert_am = signed_by(&members, Message::Amend(Size(0)));
    let am_rule = Amendment {
        ballots: ballots_a.clone(),
        ..no_ballots
    };
    let amend_valid = amend_check(&setup, &am_rule, &cert_am);
    // The log: the amendment, a slash of hA, then a claim of the slashed hA.
    let entry_rule = EnAmend {
        from: setup.clone(),
        to: setup_first.clone(),
        tag: Size(0),
        ballots: ballots_a,
        cert: cert_am,
    };
    let slash_a = EnSlash {
        at: setup_first.clone(),
        root: root_a,
        handle: h_a,
        c: cm_a,
        e: proof_a,
        d: cm_b,
        f: proof_b,
    };
    let replay_demo = replay(&[
        Entry::Amend(entry_rule.clone()),
        Entry::Slash(slash_a.clone()),
        Entry::Admit(EnAdmit {
            at: setup_first.clone(),
            root: root_a,
            bid: bid_a,
            height: Height(1),
            cert: cert_a,
        }),
    ]);
    let p3_demo = replay(&[Entry::Slash(EnSlash {
        d: cm_a,
        f: proof_a,
        ..slash_a
    })]);
    let laws: Vec<(&str, bool)> = committee_ok(&board)
        .into_iter()
        .chain(params_ok(&setup))
        .chain(params_ok(&setup_first))
        .chain([
            ("opOk", open_ok(&open_a)),
            ("eaOk", entry_ok(&entry_rule)),
            ("admitValid", admit_valid == Verdict::Valid),
            ("admitLate", admit_late == Verdict::Invalid(Reason::Late)),
            (
                "admitBadProof",
                admit_bad_proof == Verdict::Invalid(Reason::BadProof),
            ),
            ("slashValid", slash_valid == Verdict::Valid),
            ("amendValid", amend_valid == Verdict::Valid),
            (
                "p3Demo",
                p3_demo == [Verdict::Invalid(Reason::NotAccepted)],
            ),
        ])
        .collect();
    laws.iter().find(|(_, holds)| !holds).map_or_else(
        || {
            println!("{}", opened_of.render());
            println!("{}", render_verdicts(&replay_demo));
            ExitCode::SUCCESS
        },
        |(name, _)| {
            eprintln!("g5: law {name} failed");
            ExitCode::FAILURE
        },
    )
}
