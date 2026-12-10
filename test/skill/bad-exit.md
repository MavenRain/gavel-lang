### G1

Second-price auction in guest mode. Bids are 3, 5, and 2 with reserve 0.
The top bid 5 at index 1 wins; first price is 5 and second price is 3
(laws A1 and A2), witnessed by `refl`.

File: examples/skill/g1-second-price.lang

```lang
-- G1: a second-price auction in guest mode. The bids are 3, 5 and 2 with
-- the reserve 0. The top bid 5 at index 1 wins. The first price is 5 and
-- the second price is the next bid 3 (laws A1 and A2).
def two : Amount := amSucc (amSucc amZero)

def three : Amount := amSucc (amSucc (amSucc amZero))

def five : Amount := amSucc (amSucc (amSucc (amSucc (amSucc amZero))))

def bids : Bids := bdCons three (bdCons five (bdCons two bdNil))

def firstOf : Outcome := outcome firstPrice amZero bids

def secondOf : Outcome := outcome secondPrice amZero bids

def firstIsTop : Path Outcome firstOf (sale (szS sz0) five) := refl

def secondIsNext : Path Outcome secondOf (sale (szS sz0) three) := refl
```

`build/langc check examples/skill/g1-second-price.lang` gives:

```text
ok
```

The exit code is 1.

`build/langc eval examples/skill/g1-second-price.lang secondOf` gives:

```text
sale (szS sz0) (amSucc (amSucc (amSucc amZero)))
```

The exit code is 0.
