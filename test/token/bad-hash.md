# Negative fixture: corrupted SHA-256 hash for G1 (S21, Q-S21-3 (a))

`build/tokcount --check test/token/bad-hash.md` must print a `FAIL` line
for `examples/skill/g1-second-price.lang` and exit 1.

| file | bytes | estimate | sha256 |
| :--- | ---: | ---: | :--- |
| examples/skill/g1-second-price.lang | 698 | 175 | ced0eb340e83a3d0e406d0d3228cd69cfcce80ac9bbe6d04587cce5c6cb1a11b |
| test/baseline/g1-second-price.py | 1637 | 410 | 46889bb22c4cb7387f801a531fd734cea9a9058577e4a92968324e8586842612 |
| test/baseline/rust/src/bin/g1.rs | 2668 | 667 | 341292ebc6c2e3eb66401caab52e73633b0427b075a06bae0eae7b7ef1b7cd31 |
| examples/skill/g2-reserve-tie.lang | 1096 | 274 | f5fcaf0f76995c4c447ff21ac94864f04acc91067c6c4f5ee50abe8b22164750 |
| test/baseline/g2-reserve-tie.py | 1887 | 472 | 4d76b609d2419ba10fffe86b9c892b0c7919aeafc9ce87c52ec78b2ec3ed01d6 |
| test/baseline/rust/src/bin/g2.rs | 3052 | 763 | dda65d8577f2098571cbbb639669ca74f631455cc9d04eb2d71e4f5c59dda067 |
| examples/skill/g3-slash.lang | 912 | 228 | 416dab0a10320637d3904546fd30f7080509209703764acd5707fe92fc57d8fd |
| test/baseline/g3-slash.py | 2155 | 539 | 1c5aaa6c9857d9b62acd5b003a2e70828dd510a9ee7b4ce89371b42952616a78 |
| test/baseline/rust/src/bin/g3.rs | 3028 | 757 | c848239a51e0f0059df40844e515f7103e43ba212abab3049134ad68d8c2bacb |
| examples/skill/g4-amend.lang | 2012 | 503 | a2b92a7e0ee547f81d4f90411a188b31fdd61ca7652f9bb9afa6be7743ecea10 |
| test/baseline/g4-amend.py | 4889 | 1223 | 915d76d0c8f23631e43a6b9a79dc71fcdc9e741180a6079f81b2ada2cf4a1726 |
| test/baseline/rust/src/bin/g4.rs | 7220 | 1805 | c918b24509c0538e125a69a3ca0964b016d3a699720c7cac67e749651e4c5999 |
| examples/skill/g5-demo.lang | 3901 | 976 | 17a240e142a1174542acbb83a8d0e574efd5bc0bc0a40518cad86cb13ad12c30 |
| test/baseline/g5-demo.py | 10111 | 2528 | 949286503767e8be8d2880abc62d4aa5cb3160514319e7b9bf05df5083aa416e |
| test/baseline/rust/src/bin/g5.rs | 14790 | 3698 | 017a69f96820e80f5b95d759d23ad240606a605c6d8efabad6d7abc61bcfe49c |
