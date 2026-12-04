// The T2 relations of gavel-lang as Noir (S12, Q-S0-9 (a), Q-S0-10 (a),
// Q-S1-8 (a)): r_elig, r_outcome and r_share over the BN254 scalar field
// with the circomlib Poseidon of OI-8. `langc noir PROG` writes this text.
// Do not edit it: the gate compares it byte for byte.
use poseidon::poseidon::bn254::hash_2;

// The hsMsg tags (OI-8, Q-S8b-11 (a), Q-S8b-14 (a)). 8, 10, 11 and 12 are
// new at S12 (Q-S12-5 (a), Q-S12-7 (a)); 9 is not used.
pub global TAG_LEAF: Field = 3;
pub global TAG_NODE: Field = 4;
pub global TAG_HANDLE: Field = 5;
pub global TAG_COMMIT: Field = 6;
pub global TAG_SECRET: Field = 7;
pub global TAG_BID: Field = 8;
pub global TAG_SHARE: Field = 10;
pub global TAG_KEY: Field = 11;
pub global TAG_CT: Field = 12;
pub global DEPTH: u32 = 8;

// The bid bound of noir/outcome, and the fast test profile of
// noir/share (LWE_N = 8, LWE_Q = 2^32, LWE_B = 2^10; Q-S12-2 (a), Q-S13-3 (a)).
pub global BIDS_M: u32 = 8;
pub global LWE_N: u32 = 8;
pub global LWE_Q: u128 = 4294967296;
pub global LWE_B: u64 = 1024;

// Production CGGI 128-bit TFHE parameters (S13, Q-S13-3 (a), OI-16 closed):
// V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128 over Z/2^64, threshold
// share noise bound 2^46 (fits n <= 1024 under Delta/2 = 2^58); keygen EXTERNAL.
pub global TFHE_LWE_N: u32 = 918;
pub global TFHE_LWE_Q: u128 = 18446744073709551616;
pub global TFHE_LWE_B: u64 = 70368744177664;

// For each closed Params def P (Q-S12-8 (a)): RULE_<P> is 0 for firstPrice
// and 1 for secondPrice, RESERVE_<P> the reserve, N_<P> the committee size
// and T_<P> the threshold.
pub global RULE_FP: u8 = 0;
pub global RESERVE_FP: u64 = 3;
pub global N_FP: u32 = 4;
pub global T_FP: u32 = 3;
pub global RULE_SP: u8 = 1;
pub global RESERVE_SP: u64 = 3;
pub global N_SP: u32 = 4;
pub global T_SP: u32 = 3;

// hsMsg (t, x, y) = poseidon2 (t, poseidon2 (x, y)) (OI-8).
pub fn hs_msg(t: Field, x: Field, y: Field) -> Field {
    hash_2([t, hash_2([x, y])])
}

// bits[i] is the index bit at level i (level 0 is the leaf). Bit 0: the
// current node is the left child. Bit 1: the current node is the right child.
pub fn merkle_root(leaf: Field, path: [Field; DEPTH], bits: [Field; DEPTH]) -> Field {
    let mut cur = leaf;
    for i in 0..DEPTH {
        let b = bits[i];
        assert(b * (1 - b) == 0);
        let sib = path[i];
        let left = cur + b * (sib - cur);
        let right = sib + b * (cur - sib);
        cur = hs_msg(TAG_NODE, left, right);
    }
    cur
}

// r_elig: the eligibility relation of Alg 2. Statement (root_s, hu, cm);
// auc_id is a witness (OI-6, OI-37). C_u is computed here.
pub fn r_elig(root_s: Field, hu: Field, cm: Field, rho_u: Field, auc_id: Field, a_u: Field, path: [Field; DEPTH], bits: [Field; DEPTH], tx: Field) {
    let c_u = hs_msg(TAG_SECRET, rho_u, 0);
    let leaf = hs_msg(TAG_LEAF, a_u, c_u);
    assert(merkle_root(leaf, path, bits) == root_s);
    assert(hs_msg(TAG_HANDLE, rho_u, auc_id) == hu);
    assert(hs_msg(TAG_COMMIT, tx, c_u) == cm);
}

// r_outcome: the guest outcome (rule, reserve, the first count bids). The
// winner is the handle of the lowest index of a top bid; first price is the
// top bid, second price is max (reserve, second highest bid with
// multiplicity). noSale (no bid, or every bid below the reserve) is
// winner = 0 and price = 0 (Q-S12-6 (a), OI-44). bids_cm binds the bids:
// the chain h = hs_msg (8, h, hs_msg (8, handle, amount)) from h = auc_id
// (Q-S12-5 (a), OI-47).
pub fn r_outcome<let M: u32>(rule: u8, reserve: u64, auc_id: Field, winner: Field, price: u64, bids_cm: Field, count: u32, handles: [Field; M], amounts: [u64; M]) {
    assert(rule < 2);
    assert(count <= M);
    let mut acc = auc_id;
    let mut top: u64 = 0;
    let mut sec: u64 = 0;
    let mut win: Field = 0;
    for i in 0..M {
        let live = i < count;
        let a = amounts[i];
        let first = live & ((i == 0) | (a > top));
        let other = if first { top } else { a };
        sec = if live & (other > sec) { other } else { sec };
        top = if first { a } else { top };
        win = if first { handles[i] } else { win };
        let bid = hs_msg(TAG_BID, handles[i], a as Field);
        acc = if live { hs_msg(TAG_BID, acc, bid) } else { acc };
    }
    assert(acc == bids_cm);
    let sale = (count != 0) & (top >= reserve);
    let second = if sec > reserve { sec } else { reserve };
    let want = if rule == 0 { top } else { second };
    assert(!sale | (win != 0) | (want != 0));
    assert(winner == if sale { win } else { 0 });
    assert(price == if sale { want } else { 0 });
}

// The hash chain of xs under the tag t, from 0.
pub fn chain<let N: u32>(t: Field, xs: [u64; N]) -> Field {
    let mut h: Field = 0;
    for j in 0..N {
        h = hs_msg(t, h, xs[j] as Field);
    }
    h
}

// r_share: d is the TFHE LWE partial decryption of the ciphertext (a, b)
// under the key share s with the centered noise e, |e| <= bnd: d = <a, s>
// + e mod q, 0 <= d < q. k is the wrap count plus 1, so k >= 0 for every
// honest e (Q-S12-7 (a)). share_cm folds auc_id, idx, the key commitment
// chain (11, s), the ciphertext commitment and d. q, bnd and N are
// parameters (Q-S12-2 (a)); the defaults are LWE_* (OI-16).
pub fn r_share<let N: u32>(q: u128, bnd: u64, auc_id: Field, idx: Field, share_cm: Field, a: [u64; N], b: u64, s: [u64; N], e: Field, k: Field, d: u64) {
    assert(N <= 65536);
    assert(q >= 2);
    assert(q <= 18446744073709551616);
    assert((bnd as u128) < q);
    let mut acc: Field = 0;
    for j in 0..N {
        assert((a[j] as u128) < q);
        assert((s[j] as u128) < q);
        acc += (a[j] as Field) * (s[j] as Field);
    }
    assert((b as u128) < q);
    assert((d as u128) < q);
    let eb = e + (bnd as Field);
    eb.assert_max_bit_size::<65>();
    assert((eb as u128) <= 2 * (bnd as u128));
    k.assert_max_bit_size::<144>();
    assert(acc + e + (q as Field) == (d as Field) + k * (q as Field));
    let key_cm = chain(TAG_KEY, s);
    let ct_cm = hs_msg(TAG_CT, chain(TAG_CT, a), b as Field);
    let left = hs_msg(TAG_SHARE, auc_id, idx);
    let right = hs_msg(TAG_SHARE, key_cm, hs_msg(TAG_SHARE, ct_cm, d as Field));
    assert(hs_msg(TAG_SHARE, left, right) == share_cm);
}
