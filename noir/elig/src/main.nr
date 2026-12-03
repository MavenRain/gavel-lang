mod kat;

use gavel::{DEPTH, TAG_HANDLE, hs_msg, r_elig};

fn main(
    root_s: pub Field,
    hu: pub Field,
    cm: pub Field,
    rho_u: Field,
    auc_id: Field,
    a_u: Field,
    path: [Field; DEPTH],
    bits: [Field; DEPTH],
    tx: Field,
) {
    r_elig(root_s, hu, cm, rho_u, auc_id, a_u, path, bits, tx);
}

#[test]
fn honest() {
    main(
        kat::ROOT_S,
        kat::HU,
        kat::CM,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        kat::PATH,
        kat::BITS,
        kat::TX,
    );
}

#[test]
fn honest2() {
    main(
        kat::ROOT_S,
        kat::HU,
        kat::CM2,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        kat::PATH,
        kat::BITS,
        kat::TX2,
    );
}

#[test]
fn poseidon_kat() {
    assert(hs_msg(1, 2, 3) == kat::HS_KAT);
    assert(hs_msg(TAG_HANDLE, kat::RHO_U, kat::AUC_ID) == kat::HU);
}

#[test(should_fail)]
fn root_bad() {
    let mut path = kat::PATH;
    path[0] = path[0] + 1;
    main(
        kat::ROOT_S,
        kat::HU,
        kat::CM,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        path,
        kat::BITS,
        kat::TX,
    );
}

#[test(should_fail)]
fn hu_bad() {
    main(
        kat::ROOT_S,
        kat::HU + 1,
        kat::CM,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        kat::PATH,
        kat::BITS,
        kat::TX,
    );
}

#[test(should_fail)]
fn cm_bad() {
    main(
        kat::ROOT_S,
        kat::HU,
        kat::CM + 1,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        kat::PATH,
        kat::BITS,
        kat::TX,
    );
}

#[test(should_fail)]
fn bit_2() {
    main(
        kat::ROOT_BIT2,
        kat::HU,
        kat::CM,
        kat::RHO_U,
        kat::AUC_ID,
        kat::A_U,
        kat::PATH,
        kat::BITS_BIT2,
        kat::TX,
    );
}
