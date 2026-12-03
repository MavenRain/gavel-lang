mod kat;

use gavel::{BIDS_M, RESERVE_FP, RESERVE_SP, RULE_FP, RULE_SP, TAG_BID, hs_msg, r_outcome};

fn main(
    auc_id: pub Field,
    winner: pub Field,
    price: pub u64,
    bids_cm: pub Field,
    count: u32,
    handles: [Field; BIDS_M],
    amounts: [u64; BIDS_M],
) {
    r_outcome(RULE_FP, RESERVE_FP, auc_id, winner, price, bids_cm, count, handles, amounts);
}

#[test]
fn fp_tie() {
    main(kat::AUC_ID, kat::H1, 9, kat::CM_TIE, 4, kat::HANDLES_4, kat::AMOUNTS_TIE);
}

#[test]
fn sp_tie() {
    r_outcome(
        RULE_SP,
        RESERVE_SP,
        kat::AUC_ID,
        kat::H1,
        9,
        kat::CM_TIE,
        4,
        kat::HANDLES_4,
        kat::AMOUNTS_TIE,
    );
}

#[test]
fn sp_second() {
    r_outcome(
        RULE_SP,
        RESERVE_SP,
        kat::AUC_ID,
        kat::H1,
        5,
        kat::CM_SECOND,
        4,
        kat::HANDLES_4,
        kat::AMOUNTS_SECOND,
    );
}

#[test]
fn sp_single() {
    r_outcome(
        RULE_SP,
        RESERVE_SP,
        kat::AUC_ID,
        kat::H0,
        3,
        kat::CM_SINGLE,
        1,
        kat::HANDLES_1,
        kat::AMOUNTS_SINGLE,
    );
}

#[test]
fn fp_at_reserve() {
    main(kat::AUC_ID, kat::H0, 3, kat::CM_AT_RES, 1, kat::HANDLES_1, kat::AMOUNTS_AT_RES);
}

#[test]
fn no_sale_low() {
    main(kat::AUC_ID, 0, 0, kat::CM_LOW, 2, kat::HANDLES_2, kat::AMOUNTS_LOW);
}

#[test]
fn no_sale_empty() {
    main(kat::AUC_ID, 0, 0, kat::CM_EMPTY, 0, [0; BIDS_M], [0; BIDS_M]);
}

#[test(should_fail)]
fn sale_uses_no_sale_encoding() {
    let auc_id: Field = 1;
    let bid = hs_msg(TAG_BID, 0, 0);
    let bids_cm = hs_msg(TAG_BID, auc_id, bid);
    r_outcome(RULE_FP, 0, auc_id, 0, 0, bids_cm, 1, [0; BIDS_M], [0; BIDS_M]);
}

#[test(should_fail)]
fn tie_late() {
    main(kat::AUC_ID, kat::H2, 9, kat::CM_TIE, 4, kat::HANDLES_4, kat::AMOUNTS_TIE);
}

#[test(should_fail)]
fn price_bad() {
    main(kat::AUC_ID, kat::H1, 8, kat::CM_TIE, 4, kat::HANDLES_4, kat::AMOUNTS_TIE);
}

#[test(should_fail)]
fn cm_bad() {
    main(kat::AUC_ID, kat::H1, 9, kat::CM_TIE_SWAP, 4, kat::HANDLES_4, kat::AMOUNTS_TIE);
}

#[test(should_fail)]
fn count_big() {
    main(kat::AUC_ID, kat::H1, 9, kat::CM_FULL8, BIDS_M + 1, kat::HANDLES_8, kat::AMOUNTS_FULL8);
}

#[test(should_fail)]
fn rule_2() {
    r_outcome(
        2,
        RESERVE_SP,
        kat::AUC_ID,
        kat::H1,
        5,
        kat::CM_SECOND,
        4,
        kat::HANDLES_4,
        kat::AMOUNTS_SECOND,
    );
}

#[test(should_fail)]
fn low_as_sale() {
    main(kat::AUC_ID, kat::H1, 2, kat::CM_LOW, 2, kat::HANDLES_2, kat::AMOUNTS_LOW);
}
