//! G3: a slash by evidence (law P3).
//! Rust counterpart of examples/skill/g3-slash.lang. proofA and proofB are
//! the eligibility proofs of two bids with the same deposit and handle hA
//! and different commitments. Every bad case gives a Verdict, never a
//! runtime error. Equal commitments are not evidence (law P3). The proofs
//! are modeled: a proof is valid when its publics equal the checked root,
//! handle and commitment.

use std::process::ExitCode;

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
enum Reason {
    BadProof,
    NotAccepted,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Verdict {
    Valid,
    Invalid(Reason),
}

impl Reason {
    fn name(self) -> &'static str {
        match self {
            Self::BadProof => "badProof",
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

fn elg_vrf(root: Root, handle: Handle, commitment: Commitment, proof: Proof) -> bool {
    proof
        == Proof {
            root,
            handle,
            commitment,
        }
}

fn slash(r: Root, h: Handle, c: Commitment, e: Proof, d: Commitment, f: Proof) -> Verdict {
    first_failure(&[
        (c == d, Reason::NotAccepted),
        (!(elg_vrf(r, h, c, e) && elg_vrf(r, h, d, f)), Reason::BadProof),
    ])
}

fn main() -> ExitCode {
    let root_a = Root("eligPub0");
    let h_a = Handle("eligPub1");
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
    let slash_valid = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_b);
    let slash_same = slash(root_a, h_a, cm_a, proof_a, cm_a, proof_a);
    let slash_bad_proof = slash(root_a, h_a, cm_a, proof_a, cm_b, proof_a);
    let laws = [("p3Same", slash_same == Verdict::Invalid(Reason::NotAccepted))];
    laws.iter().find(|(_, holds)| !holds).map_or_else(
        || {
            [slash_valid, slash_same, slash_bad_proof]
                .iter()
                .for_each(|v| println!("{}", v.render()));
            ExitCode::SUCCESS
        },
        |(name, _)| {
            eprintln!("g3: law {name} failed");
            ExitCode::FAILURE
        },
    )
}
