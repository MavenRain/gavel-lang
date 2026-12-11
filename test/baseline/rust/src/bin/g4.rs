//! G4: an amendment of the auction rule (laws G1, G2, G3 and G5).
//! Rust counterpart of examples/skill/g4-amend.lang. The committee has
//! n = 4, t = 3, f = 1 and the amend threshold ta = 3. The checks of the
//! committee and the params stand in place of the refl fields of the guest
//! file (G1, G2, G3 and the deadline order). Four yes ballots and four
//! signers change the rule from secondPrice to firstPrice. The log row is
//! valid only when its amendment check is valid, and params_at gives the
//! rule at each height (G5). The signatures are modeled: a signature is
//! valid when its signer and message match.
#![allow(dead_code)]

use std::collections::HashSet;
use std::process::ExitCode;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Amount(usize);

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Size(usize);

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Height(usize);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Slot(usize);

#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
struct Party(u8);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Amend(Size);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Sig {
    signer: Party,
    message: Amend,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Rule {
    FirstPrice,
    SecondPrice,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Reason {
    BadCert,
    NotAccepted,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Verdict {
    Valid,
    Invalid(Reason),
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
    topic: Amend,
    vote: Vote,
}

#[derive(Clone, Debug)]
struct Amendment {
    tag: Size,
    to: Params,
    ballots: Vec<Ballot>,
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
struct Log {
    entries: Vec<EnAmend>,
    end: Params,
}

impl Reason {
    fn name(self) -> &'static str {
        match self {
            Self::BadCert => "badCert",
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

fn first_failure(checks: &[(bool, Reason)]) -> Verdict {
    checks
        .iter()
        .find(|(fails, _)| *fails)
        .map_or(Verdict::Valid, |(_, why)| Verdict::Invalid(*why))
}

fn signed_by(signers: &[Party], message: Amend) -> Vec<(Party, Sig)> {
    signers
        .iter()
        .map(|p| (*p, Sig { signer: *p, message }))
        .collect()
}

fn ct_has(p: Party, message: Amend, cert: &[(Party, Sig)]) -> bool {
    cert.iter()
        .any(|(signer, sig)| *signer == p && *sig == Sig { signer: p, message })
}

fn check_cert(c: &Committee, message: Amend, cert: &[(Party, Sig)]) -> bool {
    c.t.0 <= c.members.iter().filter(|q| ct_has(**q, message, cert)).count()
}

fn bl_has(p: Party, topic: Amend, ballots: &[Ballot]) -> bool {
    ballots
        .iter()
        .any(|b| b.voter == p && b.topic == topic && b.vote == Vote::Yes)
}

fn authorize(p: &Params, topic: Amend, ballots: &[Ballot]) -> bool {
    let members = &p.committee.members;
    p.amend_t.0 <= members.iter().filter(|q| bl_has(**q, topic, ballots)).count()
}

fn amend_msg(a: &Amendment) -> Amend {
    Amend(a.tag)
}

fn amend_check(p: &Params, a: &Amendment, cert: &[(Party, Sig)]) -> Verdict {
    let message = amend_msg(a);
    first_failure(&[
        (!authorize(p, message, &a.ballots), Reason::NotAccepted),
        (!check_cert(&p.committee, message, cert), Reason::BadCert),
    ])
}

fn entry_ok(e: &EnAmend) -> bool {
    let amendment = Amendment {
        tag: e.tag,
        to: e.to.clone(),
        ballots: e.ballots.clone(),
    };
    amend_check(&e.from, &amendment, &e.cert) == Verdict::Valid
}

fn params_at(log: &Log, height: Height) -> &Params {
    log.entries.get(height.0).map_or(&log.end, |e| &e.from)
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
    let members = vec![Party(1), Party(2), Party(3), Party(4)];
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
    let cert_am = signed_by(&members, Amend(Size(0)));
    let am_rule = Amendment {
        ballots: ballots_a.clone(),
        ..no_ballots.clone()
    };
    let amend_valid = amend_check(&setup, &am_rule, &cert_am);
    let amend_no_ballots = amend_check(&setup, &no_ballots, &cert_am);
    let log_rule = Log {
        entries: vec![EnAmend {
            from: setup.clone(),
            to: setup_first.clone(),
            tag: Size(0),
            ballots: ballots_a,
            cert: cert_am,
        }],
        end: setup_first.clone(),
    };
    let laws: Vec<(&str, bool)> = committee_ok(&board)
        .into_iter()
        .chain(params_ok(&setup))
        .chain(params_ok(&setup_first))
        .chain([
            ("eaOk", log_rule.entries.iter().all(entry_ok)),
            (
                "ruleAt0",
                params_at(&log_rule, Height(0)).rule == Rule::SecondPrice,
            ),
            (
                "ruleAt1",
                params_at(&log_rule, Height(1)).rule == Rule::FirstPrice,
            ),
        ])
        .collect();
    laws.iter().find(|(_, holds)| !holds).map_or_else(
        || {
            println!("{}", amend_valid.render());
            println!("{}", amend_no_ballots.render());
            ExitCode::SUCCESS
        },
        |(name, _)| {
            eprintln!("g4: law {name} failed");
            ExitCode::FAILURE
        },
    )
}
