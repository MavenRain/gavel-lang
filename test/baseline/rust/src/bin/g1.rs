//! G1: a second-price auction (laws A1 and A2).
//! Rust counterpart of examples/skill/g1-second-price.lang. The bids are 3,
//! 5 and 2 with the reserve 0. The top bid 5 at index 1 wins. The first
//! price is 5 and the second price is the next bid 3.
#![allow(dead_code)]

use std::process::ExitCode;

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Amount(usize);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct Size(usize);

#[derive(Clone, Copy)]
enum Rule {
    FirstPrice,
    SecondPrice,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Outcome {
    NoSale,
    Sale(Size, Amount),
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

fn main() -> ExitCode {
    let bids = [Amount(3), Amount(5), Amount(2)];
    let first_of = outcome(Rule::FirstPrice, Amount(0), &bids);
    let second_of = outcome(Rule::SecondPrice, Amount(0), &bids);
    let laws = [
        ("firstIsTop", first_of == Outcome::Sale(Size(1), Amount(5))),
        ("secondIsNext", second_of == Outcome::Sale(Size(1), Amount(3))),
    ];
    laws.iter().find(|(_, holds)| !holds).map_or_else(
        || {
            println!("{}", second_of.render());
            ExitCode::SUCCESS
        },
        |(name, _)| {
            eprintln!("g1: law {name} failed");
            ExitCode::FAILURE
        },
    )
}
