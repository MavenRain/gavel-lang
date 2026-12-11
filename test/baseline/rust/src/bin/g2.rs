//! G2: a reserve and a tie (laws A2 and A4).
//! Rust counterpart of examples/skill/g2-reserve-tie.lang. A tie goes to
//! the lowest index. A bid below the reserve is not eligible. Under the
//! second price the price is never below the reserve.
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
    let tied = [Amount(5), Amount(5), Amount(2)];
    let low = [Amount(3), Amount(2)];
    let tie_of = outcome(Rule::SecondPrice, Amount(0), &tied);
    let none_of = outcome(Rule::FirstPrice, Amount(5), &low);
    let laws = [
        ("tieSecond", tie_of == Outcome::Sale(Size(0), Amount(5))),
        ("belowReserve", none_of == Outcome::NoSale),
        (
            "reserveFloor",
            outcome(Rule::SecondPrice, Amount(5), &bids) == Outcome::Sale(Size(1), Amount(5)),
        ),
        (
            "oneEligible",
            outcome(Rule::SecondPrice, Amount(4), &bids) == Outcome::Sale(Size(1), Amount(4)),
        ),
    ];
    laws.iter().find(|(_, holds)| !holds).map_or_else(
        || {
            println!("{}", tie_of.render());
            println!("{}", none_of.render());
            ExitCode::SUCCESS
        },
        |(name, _)| {
            eprintln!("g2: law {name} failed");
            ExitCode::FAILURE
        },
    )
}
