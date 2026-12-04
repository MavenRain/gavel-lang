mod kat;

use gavel::{LWE_B, LWE_N, LWE_Q, TFHE_LWE_B, TFHE_LWE_N, TFHE_LWE_Q, r_share};

fn main(
    auc_id: pub Field,
    idx: pub Field,
    share_cm: pub Field,
    a: [u64; LWE_N],
    b: u64,
    s: [u64; LWE_N],
    e: Field,
    k: Field,
    d: u64,
) {
    r_share(LWE_Q, LWE_B, auc_id, idx, share_cm, a, b, s, e, k, d);
}

#[test]
fn share_pos() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_POS,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_POS,
        kat::D_POS,
    );
}

#[test]
fn share_neg() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_NEG,
        kat::A_NEG,
        kat::B_NEG,
        kat::S_NEG,
        kat::E_NEG,
        kat::K_NEG,
        kat::D_NEG,
    );
}

#[test]
fn share_edge() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_EM,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_EM,
        kat::K_EM,
        kat::D_EM,
    );
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_EP,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_EP,
        kat::K_EP,
        kat::D_EP,
    );
}

#[test(should_fail)]
fn q_1() {
    r_share(
        1,
        0,
        kat::AUC_ID,
        kat::IDX,
        kat::CM_ZERO,
        [0; LWE_N],
        0,
        [0; LWE_N],
        0,
        1,
        0,
    );
}

#[test(should_fail)]
fn q_big() {
    r_share(
        18446744073709551617,
        LWE_B,
        kat::AUC_ID,
        kat::IDX,
        kat::CM_ZERO,
        [0; LWE_N],
        0,
        [0; LWE_N],
        0,
        1,
        0,
    );
}

#[test(should_fail)]
fn bnd_q() {
    r_share(
        LWE_Q,
        4294967296,
        kat::AUC_ID,
        kat::IDX,
        kat::CM_ZERO,
        [0; LWE_N],
        0,
        [0; LWE_N],
        0,
        1,
        0,
    );
}

#[test(should_fail)]
fn a_range() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_AR,
        kat::A_BAD,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_AR,
        kat::D_POS,
    );
}

#[test(should_fail)]
fn s_range() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_SR,
        kat::A_POS,
        kat::B_POS,
        kat::S_BAD,
        kat::E_POS,
        kat::K_SR,
        kat::D_POS,
    );
}

#[test(should_fail)]
fn b_range() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_BR,
        kat::A_POS,
        kat::B_BAD,
        kat::S_POS,
        kat::E_POS,
        kat::K_POS,
        kat::D_POS,
    );
}

#[test(should_fail)]
fn d_range() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_DR,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_DR,
        kat::D_BAD,
    );
}

#[test(should_fail)]
fn noise_neg() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_NN,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_NN,
        kat::K_NN,
        kat::D_NN,
    );
}

#[test(should_fail)]
fn noise_hi() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_NH,
        [0; LWE_N],
        0,
        [0; LWE_N],
        kat::E_NH,
        kat::K_NH,
        kat::D_NH,
    );
}

#[test(should_fail)]
fn noise_pos() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_NP,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_NP,
        kat::K_NP,
        kat::D_NP,
    );
}

#[test(should_fail)]
fn k_wrap() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_DP1,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_WRAP,
        kat::D_DP1,
    );
}

#[test(should_fail)]
fn eq_bad() {
    main(
        kat::AUC_ID,
        kat::IDX,
        kat::CM_DP1,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_POS,
        kat::D_DP1,
    );
}

#[test(should_fail)]
fn idx_bad() {
    main(
        kat::AUC_ID,
        kat::IDX + 1,
        kat::CM_POS,
        kat::A_POS,
        kat::B_POS,
        kat::S_POS,
        kat::E_POS,
        kat::K_POS,
        kat::D_POS,
    );
}

#[test]
fn tfhe_params_in_range() {
    assert(TFHE_LWE_N <= 65536);
    assert(TFHE_LWE_Q >= 2);
    assert(TFHE_LWE_Q <= 0x10000000000000000);
    assert((TFHE_LWE_B as u128) < TFHE_LWE_Q);
}
