"""G2: a reserve and a tie (laws A2 and A4).

Python counterpart of examples/skill/g2-reserve-tie.lang. A tie goes to the
lowest index. A bid below the reserve is not eligible. Under the second
price the price is never below the reserve.
"""

from dataclasses import dataclass
from enum import Enum, auto


class Rule(Enum):
    FIRST_PRICE = auto()
    SECOND_PRICE = auto()


@dataclass(frozen=True)
class Sale:
    winner: int
    price: int


Outcome = Sale | None


def arg(term: str) -> str:
    return f"({term})" if " " in term else term


def unary(zero: str, succ: str, n: int) -> str:
    return zero if n == 0 else f"{succ} {arg(unary(zero, succ, n - 1))}"


def show_outcome(out: Outcome) -> str:
    if out is None:
        return "noSale"
    return f"sale {arg(unary('sz0', 'szS', out.winner))} {arg(unary('amZero', 'amSucc', out.price))}"


def second_price(reserve: int, bids: list[int]) -> int:
    return max(reserve, *sorted(bids, reverse=True)[1:2])


def outcome(rule: Rule, reserve: int, bids: list[int]) -> Outcome:
    if not bids or max(bids) < reserve:
        return None
    top = max(bids)
    price = top if rule is Rule.FIRST_PRICE else second_price(reserve, bids)
    return Sale(bids.index(top), price)


def main() -> None:
    bids = [3, 5, 2]
    tied = [5, 5, 2]
    low = [3, 2]
    tie_of = outcome(Rule.SECOND_PRICE, 0, tied)
    none_of = outcome(Rule.FIRST_PRICE, 5, low)
    laws = [
        ("tieSecond", tie_of == Sale(0, 5)),
        ("belowReserve", none_of is None),
        ("reserveFloor", outcome(Rule.SECOND_PRICE, 5, bids) == Sale(1, 5)),
        ("oneEligible", outcome(Rule.SECOND_PRICE, 4, bids) == Sale(1, 4)),
    ]
    for name, holds in laws:
        if not holds:
            raise SystemExit(f"g2: law {name} failed")
    print(show_outcome(tie_of))
    print(show_outcome(none_of))


if __name__ == "__main__":
    main()
