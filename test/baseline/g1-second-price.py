"""G1: a second-price auction (laws A1 and A2).

Python counterpart of examples/skill/g1-second-price.lang. The bids are 3,
5 and 2 with the reserve 0. The top bid 5 at index 1 wins. The first price
is 5 and the second price is the next bid 3.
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
    first_of = outcome(Rule.FIRST_PRICE, 0, bids)
    second_of = outcome(Rule.SECOND_PRICE, 0, bids)
    if first_of != Sale(1, 5):
        raise SystemExit("g1: law firstIsTop failed")
    if second_of != Sale(1, 3):
        raise SystemExit("g1: law secondIsNext failed")
    print(show_outcome(second_of))


if __name__ == "__main__":
    main()
