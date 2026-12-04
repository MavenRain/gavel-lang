/* The T2 Noir library export of `langc noir` (S12). */
#include "front/noir.h"

#include <stdint.h>
#include <string.h>

#include "front/report.h"

static const char NOIR_HEAD[] =
    "// The T2 relations of gavel-lang as Noir (S12, Q-S0-9 (a), Q-S0-10 (a),\n"
    "// Q-S1-8 (a)): r_elig, r_outcome and r_share over the BN254 scalar field\n"
    "// with the circomlib Poseidon of OI-8. `langc noir PROG` writes this text.\n"
    "// Do not edit it: the gate compares it byte for byte.\n"
    "use poseidon::poseidon::bn254::hash_2;\n"
    "\n"
    "// The hsMsg tags (OI-8, Q-S8b-11 (a), Q-S8b-14 (a)). 8, 10, 11 and 12 are\n"
    "// new at S12 (Q-S12-5 (a), Q-S12-7 (a)); 9 is not used.\n"
    "pub global TAG_LEAF: Field = 3;\n"
    "pub global TAG_NODE: Field = 4;\n"
    "pub global TAG_HANDLE: Field = 5;\n"
    "pub global TAG_COMMIT: Field = 6;\n"
    "pub global TAG_SECRET: Field = 7;\n"
    "pub global TAG_BID: Field = 8;\n"
    "pub global TAG_SHARE: Field = 10;\n"
    "pub global TAG_KEY: Field = 11;\n"
    "pub global TAG_CT: Field = 12;\n"
    "pub global DEPTH: u32 = 8;\n"
    "\n"
    "// The bid bound of noir/outcome, and the fast test profile of\n"
    "// noir/share (LWE_N = 8, LWE_Q = 2^32, LWE_B = 2^10; Q-S12-2 (a), Q-S13-3 (a)).\n"
    "pub global BIDS_M: u32 = 8;\n"
    "pub global LWE_N: u32 = 8;\n"
    "pub global LWE_Q: u128 = 4294967296;\n"
    "pub global LWE_B: u64 = 1024;\n"
    "\n"
    "// Production CGGI 128-bit TFHE parameters (S13, Q-S13-3 (a), OI-16 closed):\n"
    "// V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128 over Z/2^64, threshold\n"
    "// share noise bound 2^46 (fits n <= 1024 under Delta/2 = 2^58); keygen EXTERNAL.\n"
    "pub global TFHE_LWE_N: u32 = 918;\n"
    "pub global TFHE_LWE_Q: u128 = 18446744073709551616;\n"
    "pub global TFHE_LWE_B: u64 = 70368744177664;\n"
    "\n"
    "// For each closed Params def P (Q-S12-8 (a)): RULE_<P> is 0 for firstPrice\n"
    "// and 1 for secondPrice, RESERVE_<P> the reserve, N_<P> the committee size\n"
    "// and T_<P> the threshold.\n";

static const char *const NOIR_TAIL[] = {
    "\n"
    "// hsMsg (t, x, y) = poseidon2 (t, poseidon2 (x, y)) (OI-8).\n"
    "pub fn hs_msg(t: Field, x: Field, y: Field) -> Field {\n"
    "    hash_2([t, hash_2([x, y])])\n"
    "}\n"
    "\n"
    "// bits[i] is the index bit at level i (level 0 is the leaf). Bit 0: the\n"
    "// current node is the left child. Bit 1: the current node is the right child.\n"
    "pub fn merkle_root(leaf: Field, path: [Field; DEPTH], bits: [Field; DEPTH]) -> Field {\n"
    "    let mut cur = leaf;\n"
    "    for i in 0..DEPTH {\n"
    "        let b = bits[i];\n"
    "        assert(b * (1 - b) == 0);\n"
    "        let sib = path[i];\n"
    "        let left = cur + b * (sib - cur);\n"
    "        let right = sib + b * (cur - sib);\n"
    "        cur = hs_msg(TAG_NODE, left, right);\n"
    "    }\n"
    "    cur\n"
    "}\n",
    "\n"
    "// r_elig: the eligibility relation of Alg 2. Statement (root_s, hu, cm);\n"
    "// auc_id is a witness (OI-6, OI-37). C_u is computed here.\n"
    "pub fn r_elig(root_s: Field, hu: Field, cm: Field, rho_u: Field, auc_id: Field, a_u: Field, path: [Field; DEPTH], bits: [Field; DEPTH], tx: Field) {\n"
    "    let c_u = hs_msg(TAG_SECRET, rho_u, 0);\n"
    "    let leaf = hs_msg(TAG_LEAF, a_u, c_u);\n"
    "    assert(merkle_root(leaf, path, bits) == root_s);\n"
    "    assert(hs_msg(TAG_HANDLE, rho_u, auc_id) == hu);\n"
    "    assert(hs_msg(TAG_COMMIT, tx, c_u) == cm);\n"
    "}\n",
    "\n"
    "// r_outcome: the guest outcome (rule, reserve, the first count bids). The\n"
    "// winner is the handle of the lowest index of a top bid; first price is the\n"
    "// top bid, second price is max (reserve, second highest bid with\n"
    "// multiplicity). noSale (no bid, or every bid below the reserve) is\n"
    "// winner = 0 and price = 0 (Q-S12-6 (a), OI-44). bids_cm binds the bids:\n"
    "// the chain h = hs_msg (8, h, hs_msg (8, handle, amount)) from h = auc_id\n"
    "// (Q-S12-5 (a), OI-47).\n"
    "pub fn r_outcome<let M: u32>(rule: u8, reserve: u64, auc_id: Field, winner: Field, price: u64, bids_cm: Field, count: u32, handles: [Field; M], amounts: [u64; M]) {\n"
    "    assert(rule < 2);\n"
    "    assert(count <= M);\n"
    "    let mut acc = auc_id;\n"
    "    let mut top: u64 = 0;\n"
    "    let mut sec: u64 = 0;\n"
    "    let mut win: Field = 0;\n"
    "    for i in 0..M {\n"
    "        let live = i < count;\n"
    "        let a = amounts[i];\n"
    "        let first = live & ((i == 0) | (a > top));\n"
    "        let other = if first { top } else { a };\n"
    "        sec = if live & (other > sec) { other } else { sec };\n"
    "        top = if first { a } else { top };\n"
    "        win = if first { handles[i] } else { win };\n"
    "        let bid = hs_msg(TAG_BID, handles[i], a as Field);\n"
    "        acc = if live { hs_msg(TAG_BID, acc, bid) } else { acc };\n"
    "    }\n"
    "    assert(acc == bids_cm);\n"
    "    let sale = (count != 0) & (top >= reserve);\n"
    "    let second = if sec > reserve { sec } else { reserve };\n"
    "    let want = if rule == 0 { top } else { second };\n"
    "    assert(!sale | (win != 0) | (want != 0));\n"
    "    assert(winner == if sale { win } else { 0 });\n"
    "    assert(price == if sale { want } else { 0 });\n"
    "}\n",
    "\n"
    "// The hash chain of xs under the tag t, from 0.\n"
    "pub fn chain<let N: u32>(t: Field, xs: [u64; N]) -> Field {\n"
    "    let mut h: Field = 0;\n"
    "    for j in 0..N {\n"
    "        h = hs_msg(t, h, xs[j] as Field);\n"
    "    }\n"
    "    h\n"
    "}\n"
    "\n"
    "// r_share: d is the TFHE LWE partial decryption of the ciphertext (a, b)\n"
    "// under the key share s with the centered noise e, |e| <= bnd: d = <a, s>\n"
    "// + e mod q, 0 <= d < q. k is the wrap count plus 1, so k >= 0 for every\n"
    "// honest e (Q-S12-7 (a)). share_cm folds auc_id, idx, the key commitment\n"
    "// chain (11, s), the ciphertext commitment and d. q, bnd and N are\n"
    "// parameters (Q-S12-2 (a)); the defaults are LWE_* (OI-16).\n"
    "pub fn r_share<let N: u32>(q: u128, bnd: u64, auc_id: Field, idx: Field, share_cm: Field, a: [u64; N], b: u64, s: [u64; N], e: Field, k: Field, d: u64) {\n"
    "    assert(N <= 65536);\n"
    "    assert(q >= 2);\n"
    "    assert(q <= 18446744073709551616);\n"
    "    assert((bnd as u128) < q);\n"
    "    let mut acc: Field = 0;\n"
    "    for j in 0..N {\n"
    "        assert((a[j] as u128) < q);\n"
    "        assert((s[j] as u128) < q);\n"
    "        acc += (a[j] as Field) * (s[j] as Field);\n"
    "    }\n"
    "    assert((b as u128) < q);\n"
    "    assert((d as u128) < q);\n"
    "    let eb = e + (bnd as Field);\n"
    "    eb.assert_max_bit_size::<65>();\n"
    "    assert((eb as u128) <= 2 * (bnd as u128));\n"
    "    k.assert_max_bit_size::<144>();\n"
    "    assert(acc + e + (q as Field) == (d as Field) + k * (q as Field));\n"
    "    let key_cm = chain(TAG_KEY, s);\n"
    "    let ct_cm = hs_msg(TAG_CT, chain(TAG_CT, a), b as Field);\n"
    "    let left = hs_msg(TAG_SHARE, auc_id, idx);\n"
    "    let right = hs_msg(TAG_SHARE, key_cm, hs_msg(TAG_SHARE, ct_cm, d as Field));\n"
    "    assert(hs_msg(TAG_SHARE, left, right) == share_cm);\n"
    "}\n",
};

static char n_char(char c) {
  if (c >= 'a' && c <= 'z')
    return (char)(c - 'a' + 'A');
  if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')
    return c;
  return '_';
}

static char *noir_name(Machine *m, const char *name) {
  size_t len = strlen(name);
  size_t i;
  char *buf = arena_alloc(m->arena, len + 1u);
  if (buf == NULL)
    return NULL;
  for (i = 0u; i < len; i++)
    buf[i] = n_char(name[i]);
  buf[len] = '\0';
  return buf;
}

static const char *find_clash(const ParamsRec *params, char *const *names, uint32_t i, const char *want) {
  uint32_t j;
  for (j = 0u; j < i; j++) {
    if (strcmp(names[j], want) == 0)
      return params[j].name;
  }
  return NULL;
}

static int check_param(Machine *m, const ParamsRec *params, char **names, uint32_t i) {
  const ParamsRec *p = &params[i];
  const char *prev;
  names[i] = noir_name(m, p->name);
  if (names[i] == NULL)
    return diag_fail(m->diag, "OOM", "noir", "out of memory");
  prev = find_clash(params, names, i, names[i]);
  if (prev != NULL)
    return diag_fail(m->diag, "REFUSE_NOIR", p->name,
                     "its Noir name is the Noir name of the Params def '%s'", prev);
  if (p->n < 0 || p->n > (int64_t)UINT32_MAX)
    return diag_fail(m->diag, "REFUSE_NOIR", p->name,
                     "its committee size is above the u32 range");
  if (p->t < 0 || p->t > (int64_t)UINT32_MAX)
    return diag_fail(m->diag, "REFUSE_NOIR", p->name,
                     "its threshold is above the u32 range");
  return 1;
}

static int write_str(FILE *out, const char *s) {
  return fputs(s, out) != EOF;
}

static int write_param(FILE *out, const char *name, const ParamsRec *p) {
  int rule = strcmp(p->rule, "firstPrice") == 0 ? 0 : 1;
  return fprintf(out,
                 "pub global RULE_%s: u8 = %d;\n"
                 "pub global RESERVE_%s: u64 = %lld;\n"
                 "pub global N_%s: u32 = %lld;\n"
                 "pub global T_%s: u32 = %lld;\n",
                 name, rule,
                 name, (long long)p->reserve,
                 name, (long long)p->n,
                 name, (long long)p->t) >= 0;
}

int report_noir(Machine *m, FILE *out) {
  ParamsRec *params = NULL;
  uint32_t count = 0u;
  char **names;
  uint32_t i;
  size_t k;
  int ok;
  if (!report_params(m, &params, &count))
    return 0;
  names = arena_alloc(m->arena, ((size_t)count + 1u) * sizeof *names);
  if (names == NULL)
    return diag_fail(m->diag, "OOM", "noir", "out of memory");
  for (i = 0u; i < count; i++) {
    if (!check_param(m, params, names, i))
      return 0;
  }
  ok = write_str(out, NOIR_HEAD);
  for (i = 0u; ok && i < count; i++)
    ok = write_param(out, names[i], &params[i]);
  for (k = 0u; ok && k < sizeof NOIR_TAIL / sizeof NOIR_TAIL[0]; k++)
    ok = write_str(out, NOIR_TAIL[k]);
  if (!ok || fflush(out) != 0)
    return diag_fail(m->diag, "IO", NULL, "cannot write the Noir text");
  return 1;
}
