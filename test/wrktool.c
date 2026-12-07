/* wrktool: S14b WRK authenticated garbling host driver and verifier.
 * Links host/engine.c and host/wasmread.c; runs n isolated Engine instances
 * over in-memory links against wrk.wasm with zero crypto in C (except the
 * isolated test-only gf128_mul_ref oracle in kat mode).
 *
 * Usage:
 *   wrktool kat WRK_WASM
 *   wrktool run WRK_WASM CIRCUIT --n N [--bucket B] [--baseot full|sample]
 *               [--seed HEX] --in BITSTR
 *   wrktool suite WRK_WASM [--full-baseot]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "wrk_common.h"

static uint8_t bf_eval_op(BfOp op, uint8_t a, uint8_t b) {
  switch (op) {
    case BF_AND: return (uint8_t)(a & b);
    case BF_XOR: return (uint8_t)(a ^ b);
    case BF_INV: return (uint8_t)(a ^ 1u);
  }
  return 0u;
}

static int bf_eval_clear(const BfCircuit *c, const uint8_t *in_bits, uint8_t *out_bits) {
  uint8_t *w = calloc(c->num_wires, 1u);
  uint32_t i;
  if (w == NULL)
    return 0;
  for (i = 0; i < c->num_in; i++)
    w[i] = (uint8_t)(in_bits[i] & 1u);
  for (i = 0; i < c->num_gates; i++)
    w[c->gates[i].out] = bf_eval_op(c->gates[i].op, w[c->gates[i].a], w[c->gates[i].b]);
  for (i = 0; i < c->num_out; i++)
    out_bits[i] = w[c->num_wires - c->num_out + i];
  free(w);
  return 1;
}

/* ---- Independent test-only GF(2^128) reference (used only in kat) ---- */

static Blk128 gf128_mul_ref(Blk128 a, Blk128 b) {
  Blk128 res = {{0u, 0u, 0u, 0u}};
  Blk128 v = b;
  uint32_t i;
  for (i = 0; i < 128u; i++) {
    uint32_t mask = 0u - blk_bit(a, i);
    uint32_t carry = v.w[3] >> 31u;
    uint32_t c_mask = 0u - carry;
    uint32_t k;
    for (k = 0; k < 4u; k++)
      res.w[k] ^= v.w[k] & mask;
    v.w[3] = (v.w[3] << 1u) | (v.w[2] >> 31u);
    v.w[2] = (v.w[2] << 1u) | (v.w[1] >> 31u);
    v.w[1] = (v.w[1] << 1u) | (v.w[0] >> 31u);
    v.w[0] = (v.w[0] << 1u) ^ (0x87u & c_mask);
  }
  return res;
}

/* ---- Stage 1..5 WRK protocol helpers ---- */

static int run_base_ot_slot(WrkParty *ot_recv, WrkParty *ot_send, const Blk128 *sid, uint32_t bit_idx) {
  Pt1 b_pt;
  Blk128 key_c;
  Blk128 k0;
  Blk128 k1;
  uint32_t choice = blk_bit(ot_send->delta, bit_idx);
  WrkCode c_r = call_base_ot_recv(ot_send, 1u, 0u, &ot_send->seed_ot, sid, ot_send->me, ot_send->n,
                                  ot_recv->me, bit_idx, choice, &ot_recv->a_pub, &b_pt, &key_c);
  WrkCode c_s;
  if (c_r != WRK_OK)
    return 0;
  c_s = call_base_ot_send(ot_recv, 1u, 0u, &ot_recv->a_sec, &ot_recv->a_pub, &ot_recv->aa_pub,
                          sid, ot_recv->me, ot_recv->n, ot_send->me, bit_idx, &b_pt, &k0, &k1);
  if (c_s != WRK_OK)
    return 0;
  if (!blk_eq(key_c, choice ? k1 : k0) || blk_eq(k0, k1))
    return 0;
  ot_recv->ot_k0[ot_send->me][bit_idx] = k0;
  ot_recv->ot_k1[ot_send->me][bit_idx] = k1;
  ot_send->ot_kd[ot_recv->me][bit_idx] = key_c;
  return 1;
}

static int run_base_ot_stage(WrkParty *ps, uint32_t n, const Blk128 *sid, int full_baseot) {
  uint32_t i;
  uint32_t j;
  for (i = 0; i < n; i++) {
    for (j = 0; j < n; j++) {
      uint32_t c;
      if (i == j)
        continue;
      for (c = 0; c < WRK_KAPPA; c++) {
        int real_ot = full_baseot || (c == 0u && ((i == 0u && j == 1u) || (i == 1u && j == 0u)));
        Blk128 samp[4];
        uint32_t choice;
        if (real_ot && !run_base_ot_slot(&ps[i], &ps[j], sid, c))
          return 0;
        if (real_ot)
          continue;
        if (call_sample_block(&ps[i], &ps[i].seed_ot, 0x57524b10u ^ j, c, samp) != WRK_OK)
          return 0;
        choice = blk_bit(ps[j].delta, c);
        ps[i].ot_k0[j][c] = samp[0];
        ps[i].ot_k1[j][c] = samp[1];
        ps[j].ot_kd[i][c] = choice ? samp[1] : samp[0];
      }
    }
  }
  return 1;
}

static int run_kos15_pair(WrkParty *recv, WrkParty *send, const Blk128 *sid,
                          const Blk128 *x_chunks, uint32_t data_chunks, uint32_t n_need) {
  uint32_t n_chunks = data_chunks + 1u;
  uint32_t total_rows = n_chunks * 128u;
  uint32_t data_batches = (n_need + 3u) / 4u;
  Blk128 *t_rows = calloc(total_rows, sizeof *t_rows);
  Blk128 *q_rows = calloc(total_rows, sizeof *q_rows);
  Blk128 padding[4];
  Blk128 chi_samp[4];
  Blk128 acc_x;
  Blk128 acc_t;
  Blk128 acc_q;
  Blk128 dummy_x;
  uint32_t ch;
  uint32_t b;
  uint32_t r;
  WrkCode vc;
  if (t_rows == NULL || q_rows == NULL)
    return (free(t_rows), free(q_rows), 0);
  /* Keep the authenticated choices common across peers and blind each check independently. */
  if (call_sample_block(recv, &recv->seed_pre, 0x57524b0au, send->me, padding) != WRK_OK)
    return (free(t_rows), free(q_rows), 0);
  for (ch = 0; ch < n_chunks; ch += 4u) {
    Blk128 t_cols[4][128];
    Blk128 q_cols[4][128];
    Blk128 x4[4];
    uint32_t k;
    uint32_t col;
    memset(x4, 0, sizeof x4);
    for (k = 0; k < 4u && ch + k < n_chunks; k++)
      x4[k] = ch + k == data_chunks ? padding[0] : x_chunks[ch + k];
    for (col = 0; col < 128u; col++) {
      Blk128 t4[4];
      Blk128 u4[4];
      Blk128 q4[4];
      uint32_t dbit = blk_bit(send->delta, col);
      if (call_ot_ext_recv_col4(recv, 2u, 0u, sid, col, ch >> 2u, &recv->ot_k0[send->me][col],
                                &recv->ot_k1[send->me][col], x4, t4, u4) != WRK_OK)
        return (free(t_rows), free(q_rows), 0);
      if (call_ot_ext_send_col4(send, 2u, 0u, sid, col, ch >> 2u, dbit, &send->ot_kd[recv->me][col],
                                u4, q4) != WRK_OK)
        return (free(t_rows), free(q_rows), 0);
      for (k = 0; k < 4u && ch + k < n_chunks; k++) {
        t_cols[k][col] = t4[k];
        q_cols[k][col] = q4[k];
      }
    }
    for (k = 0; k < 4u && ch + k < n_chunks; k++) {
      if (!transpose_128x128(recv, t_cols[k], &t_rows[(ch + k) * 128u]))
        return (free(t_rows), free(q_rows), 0);
      if (!transpose_128x128(send, q_cols[k], &q_rows[(ch + k) * 128u]))
        return (free(t_rows), free(q_rows), 0);
    }
  }
  if (call_sample_block(send, &send->seed_pre, 0x57524b05u, recv->me, chi_samp) != WRK_OK)
    return (free(t_rows), free(q_rows), 0);
  blk_zero(&acc_x);
  blk_zero(&acc_t);
  blk_zero(&acc_q);
  blk_zero(&dummy_x);
  for (b = 0; b < data_batches + 32u; b++) {
    uint32_t is_padding = b >= data_batches;
    uint32_t batch_idx = is_padding ? b - data_batches : b;
    uint32_t base = b * 4u;
    uint32_t xb4 = is_padding ? x_bits4_at(padding, batch_idx * 4u) : x_bits4_at(x_chunks, base);
    if (is_padding)
      base = data_chunks * 128u + batch_idx * 4u;
    if (call_ot_check_step(recv, sid, &chi_samp[0], batch_idx, is_padding, 0u, xb4, &t_rows[base], &t_rows[base + 1u],
                           &t_rows[base + 2u], &t_rows[base + 3u], &acc_x, &acc_t, &acc_x, &acc_t) != WRK_OK)
      return (free(t_rows), free(q_rows), 0);
    if (call_ot_check_step(send, sid, &chi_samp[0], batch_idx, is_padding, 1u, 0u, &q_rows[base], &q_rows[base + 1u],
                           &q_rows[base + 2u], &q_rows[base + 3u], &dummy_x, &acc_q, &dummy_x, &acc_q) != WRK_OK)
      return (free(t_rows), free(q_rows), 0);
  }
  vc = call_ot_check_verify(send, 2u, 0u, &send->delta, &acc_q, &acc_x, &acc_t);
  if (vc != WRK_OK)
    return (free(t_rows), free(q_rows), 0);
  for (r = 0; r < n_need; r++) {
    recv->abits[r].mac.b[send->me] = t_rows[r];
    send->abits[r].key.b[recv->me] = q_rows[r];
  }
  free(t_rows);
  free(q_rows);
  return 1;
}

static int run_kos15_stage(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t n_need) {
  uint32_t n_chunks = (n_need + 127u) / 128u;
  Blk128 *x_all = calloc((size_t)n * n_chunks, sizeof *x_all);
  uint32_t i;
  uint32_t j;
  if (x_all == NULL)
    return 0;
  for (i = 0; i < n; i++) {
    uint32_t ch;
    uint32_t r;
    ps[i].abits = calloc(n_need, sizeof *ps[i].abits);
    ps[i].nabits = n_need;
    if (ps[i].abits == NULL)
      return (free(x_all), 0);
    for (ch = 0; ch < n_chunks; ch += 4u) {
      Blk128 blk4[4];
      uint32_t k;
      if (call_sample_block(&ps[i], &ps[i].seed_pre, 0x57524b06u, ch / 4u, blk4) != WRK_OK)
        return (free(x_all), 0);
      for (k = 0; k < 4u && ch + k < n_chunks; k++)
        x_all[i * n_chunks + ch + k] = blk4[k];
    }
    for (r = 0; r < n_need; r++)
      ps[i].abits[r].bit = blk_bit(x_all[i * n_chunks + (r >> 7u)], r & 127u);
  }
  for (i = 0; i < n; i++) {
    for (j = 0; j < n; j++) {
      if (i == j)
        continue;
      if (!run_kos15_pair(&ps[i], &ps[j], sid, &x_all[i * n_chunks], n_chunks, n_need))
        return (free(x_all), 0);
    }
  }
  free(x_all);
  return 1;
}

static int run_ha_la_triple(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t tix,
                            const ABit x_in[WRK_N_MAX], const ABit y_in[WRK_N_MAX],
                            const ABit r_in[WRK_N_MAX], ATriple out_tri[WRK_N_MAX]) {
  PeerBits s_bits[WRK_N_MAX];
  PeerBits t_bits[WRK_N_MAX];
  uint32_t e_all = 0u;
  Blk128 ly[WRK_N_MAX];
  Blk128 lz[WRK_N_MAX];
  PeerBlks s_blks[WRK_N_MAX];
  PeerBlks t_blks[WRK_N_MAX];
  PeerBlks com0s;
  PeerBlks com1s;
  PeerBlks phis;
  uint32_t i;
  uint32_t j;
  memset(s_bits, 0, sizeof s_bits);
  memset(t_bits, 0, sizeof t_bits);
  memset(s_blks, 0, sizeof s_blks);
  memset(t_blks, 0, sizeof t_blks);
  memset(&com0s, 0, sizeof com0s);
  memset(&com1s, 0, sizeof com1s);
  memset(&phis, 0, sizeof phis);
  for (j = 0; j < n; j++) {
    for (i = 0; i < n; i++) {
      uint32_t sb = 0u;
      uint32_t db = 0u;
      uint32_t tb = 0u;
      if (i == j)
        continue;
      if (call_ha_and_send(&ps[j], 3u, sid, tix, j, n, i, &ps[j].delta, y_in[j].bit,
                           &x_in[j].key.b[i], &sb, &db) != WRK_OK)
        return 0;
      if (call_ha_and_recv(&ps[i], 3u, 0u, sid, tix, i, n, j, x_in[i].bit,
                           &x_in[i].mac.b[j], db, &tb) != WRK_OK)
        return 0;
      s_bits[j].bit[i] = sb;
      t_bits[i].bit[j] = tb;
    }
  }
  for (i = 0; i < n; i++) {
    uint32_t zb = 0u;
    uint32_t eb = 0u;
    if (call_ha_and_combine(&ps[i], i, n, x_in[i].bit, y_in[i].bit, r_in[i].bit,
                            &s_bits[i], &t_bits[i], &zb, &eb) != WRK_OK)
      return 0;
    e_all ^= eb;
  }
  for (i = 0; i < n; i++) {
    out_tri[i].x = x_in[i];
    out_tri[i].y = y_in[i];
    if (call_abit_xor_const(&ps[i], i, n, &ps[i].delta, e_all, &r_in[i], &out_tri[i].z) != WRK_OK)
      return 0;
    if (call_la_compute_l(&ps[i], i, n, &ps[i].delta, &out_tri[i].y, &ly[i]) != WRK_OK)
      return 0;
    if (call_la_compute_l(&ps[i], i, n, &ps[i].delta, &out_tri[i].z, &lz[i]) != WRK_OK)
      return 0;
  }
  for (j = 0; j < n; j++) {
    for (i = 0; i < n; i++) {
      Blk128 sb;
      Blk128 db;
      Blk128 tb;
      if (i == j)
        continue;
      if (call_la_check_send(&ps[j], 3u, sid, tix, j, n, i, &ps[j].delta, &ly[j],
                             &out_tri[j].x.key.b[i], &sb, &db) != WRK_OK)
        return 0;
      if (call_la_check_recv(&ps[i], 3u, 0u, sid, tix, i, n, j, out_tri[i].x.bit,
                             &out_tri[i].x.mac.b[j], &db, &tb) != WRK_OK)
        return 0;
      s_blks[j].b[i] = sb;
      t_blks[i].b[j] = tb;
    }
  }
  for (i = 0; i < n; i++) {
    if (call_la_combine_phi(&ps[i], i, n, out_tri[i].x.bit, &lz[i], &ly[i],
                            &s_blks[i], &t_blks[i], &phis.b[i]) != WRK_OK)
      return 0;
    if (call_commit(&ps[i], sid, 0u, tix, i, &phis.b[i], &com0s.b[i], &com1s.b[i]) != WRK_OK)
      return 0;
  }
  for (i = 0; i < n; i++) {
    if (call_la_verify(&ps[i], 3u, 0u, sid, tix, n, &com0s, &com1s, &phis) != WRK_OK)
      return 0;
  }
  return 1;
}

static int run_coin_permute(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t n_raw,
                            uint32_t *perm) {
  PeerBlks rhos;
  PeerBlks c0s;
  PeerBlks c1s;
  Blk128 rho;
  uint32_t i;
  memset(&rhos, 0, sizeof rhos);
  memset(&c0s, 0, sizeof c0s);
  memset(&c1s, 0, sizeof c1s);
  blk_zero(&rho);
  for (i = 0; i < n; i++) {
    Blk128 samp[4];
    if (call_sample_block(&ps[i], &ps[i].seed_pre, 0x57524b07u, 0u, samp) != WRK_OK)
      return 0;
    rhos.b[i] = samp[0];
    if (call_commit(&ps[i], sid, 1u, 0u, i, &rhos.b[i], &c0s.b[i], &c1s.b[i]) != WRK_OK)
      return 0;
  }
  for (i = 0; i < n; i++) {
    Blk128 got;
    if (call_coin_combine(&ps[i], 3u, 0u, sid, 0u, n, &c0s, &c1s, &rhos, &got) != WRK_OK)
      return 0;
    if (i == 0u)
      rho = got;
    if (!blk_eq(rho, got))
      return 0;
  }
  return wrk_coin_permute(&ps[0], sid, &rho, n_raw, perm);
}

static int run_bucket_combine(WrkParty *ps, uint32_t n, ATriple *acc_n, const ATriple *nxt_n, WrkCode *why) {
  ABit d_ab[WRK_N_MAX];
  PeerBits open_bits;
  uint32_t i;
  uint32_t j;
  memset(&open_bits, 0, sizeof open_bits);
  for (i = 0; i < n; i++) {
    if (!call_abit_xor(&ps[i], &acc_n[i].y, &nxt_n[i].y, &d_ab[i]))
      return 0;
    open_bits.bit[i] = d_ab[i].bit;
  }
  for (i = 0; i < n; i++) {
    PeerBlks macs;
    ATriple res;
    memset(&macs, 0, sizeof macs);
    for (j = 0; j < n; j++)
      macs.b[j] = d_ab[j].mac.b[i];
    *why = call_bucket_step(&ps[i], 3u, 0u, i, n, &ps[i].delta, &acc_n[i], &nxt_n[i],
                            &open_bits, &macs, &res);
    if (*why != WRK_OK)
      return 0;
    acc_n[i] = res;
  }
  return 1;
}

/* bad_slot < bucket_b is a test hook: after the permutation it flips one MAC
 * word of party 0 on the y bit of the raw triple at slot bad_slot of bucket 0.
 * *why receives the code of the last bucket step. */
static int run_preproc_triples_ex(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t num_ands,
                                  uint32_t bucket_b, uint32_t *abit_cur, ATriple *out_triples,
                                  uint32_t bad_slot, WrkCode *why) {
  uint32_t n_raw = num_ands * bucket_b;
  ATriple *raw;
  uint32_t *perm;
  uint32_t t;
  uint32_t a;
  if (num_ands == 0u)
    return 1;
  raw = calloc((size_t)n_raw * WRK_N_MAX, sizeof *raw);
  perm = calloc(n_raw, sizeof *perm);
  if (raw == NULL || perm == NULL)
    return (free(raw), free(perm), 0);
  for (t = 0; t < n_raw; t++) {
    ABit x_in[WRK_N_MAX];
    ABit y_in[WRK_N_MAX];
    ABit r_in[WRK_N_MAX];
    uint32_t i;
    for (i = 0; i < n; i++) {
      x_in[i] = ps[i].abits[*abit_cur];
      y_in[i] = ps[i].abits[*abit_cur + 1u];
      r_in[i] = ps[i].abits[*abit_cur + 2u];
    }
    *abit_cur += 3u;
    if (!run_ha_la_triple(ps, n, sid, t, x_in, y_in, r_in, &raw[(size_t)t * WRK_N_MAX]))
      return (free(raw), free(perm), 0);
  }
  if (!run_coin_permute(ps, n, sid, n_raw, perm))
    return (free(raw), free(perm), 0);
  if (bad_slot < bucket_b)
    raw[(size_t)perm[bad_slot] * WRK_N_MAX].y.mac.b[1].w[0] ^= 1u;
  for (a = 0; a < num_ands; a++) {
    ATriple acc[WRK_N_MAX];
    uint32_t i;
    uint32_t k;
    for (i = 0; i < n; i++)
      acc[i] = raw[(size_t)perm[a * bucket_b] * WRK_N_MAX + i];
    for (k = 1u; k < bucket_b; k++) {
      if (!run_bucket_combine(ps, n, acc, &raw[(size_t)perm[a * bucket_b + k] * WRK_N_MAX], why))
        return (free(raw), free(perm), 0);
    }
    for (i = 0; i < n; i++)
      out_triples[a * WRK_N_MAX + i] = acc[i];
  }
  free(raw);
  free(perm);
  return 1;
}

static int run_preproc_triples(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t num_ands,
                               uint32_t bucket_b, uint32_t *abit_cur, ATriple *out_triples) {
  WrkCode why = WRK_OK;
  return run_preproc_triples_ex(ps, n, sid, num_ands, bucket_b, abit_cur, out_triples, UINT32_MAX, &why);
}

static int run_garble_and_gate(WrkParty *ps, uint32_t n, const Blk128 *sid, uint32_t and_idx,
                               uint32_t u, uint32_t v, uint32_t w, const ATriple *tri_n,
                               ABit eval_r[4], GarbGate garbled_n[WRK_N_MAX]) {
  ABit d_ab[WRK_N_MAX];
  ABit e_ab[WRK_N_MAX];
  PeerBits d_bits;
  PeerBits e_bits;
  uint32_t i;
  uint32_t j;
  memset(&d_bits, 0, sizeof d_bits);
  memset(&e_bits, 0, sizeof e_bits);
  for (i = 0; i < n; i++) {
    if (!call_abit_xor(&ps[i], &ps[i].wires[u].mask, &tri_n[i].x, &d_ab[i]))
      return 0;
    if (!call_abit_xor(&ps[i], &ps[i].wires[v].mask, &tri_n[i].y, &e_ab[i]))
      return 0;
    d_bits.bit[i] = d_ab[i].bit;
    e_bits.bit[i] = e_ab[i].bit;
  }
  for (i = 0; i < n; i++) {
    PeerBlks d_macs;
    PeerBlks e_macs;
    ABit r_tbl[4];
    memset(&d_macs, 0, sizeof d_macs);
    memset(&e_macs, 0, sizeof e_macs);
    for (j = 0; j < n; j++) {
      d_macs.b[j] = d_ab[j].mac.b[i];
      e_macs.b[j] = e_ab[j].mac.b[i];
    }
    if (call_and_prepare(&ps[i], 4u, 0u, i, n, &ps[i].delta, &ps[i].wires[u].mask,
                         &ps[i].wires[v].mask, &ps[i].wires[w].mask, &tri_n[i],
                         &d_bits, &e_bits, &d_macs, &e_macs, r_tbl) != WRK_OK)
      return 0;
    if (i == 0u) {
      memcpy(eval_r, r_tbl, 4u * sizeof(ABit));
      continue;
    }
    if (call_garble_and(&ps[i], 4u, sid, i, n, and_idx, &ps[i].delta, &ps[i].wires[u].label0,
                        &ps[i].wires[v].label0, &ps[i].wires[w].label0, r_tbl, &garbled_n[i]) != WRK_OK)
      return 0;
  }
  return 1;
}

static int run_garble_stage(WrkParty *ps, uint32_t n, const Blk128 *sid, const BfCircuit *c,
                            uint32_t *abit_cur, const ATriple *triples, ABit *eval_r,
                            GarbGate *garbled) {
  uint32_t i;
  uint32_t w;
  uint32_t g;
  uint32_t and_idx = 0u;
  for (i = 0; i < n; i++) {
    ps[i].wires = calloc(c->num_wires, sizeof *ps[i].wires);
    ps[i].nwires = c->num_wires;
    if (ps[i].wires == NULL)
      return 0;
  }
  for (w = 0; w < c->num_in; w++) {
    for (i = 0; i < n; i++) {
      Blk128 samp[4];
      ps[i].wires[w].mask = ps[i].abits[*abit_cur];
      if (i > 0u && call_sample_block(&ps[i], &ps[i].seed_garb, 0x57524b06u, w, samp) != WRK_OK)
        return 0;
      if (i > 0u)
        ps[i].wires[w].label0 = samp[0];
    }
    (*abit_cur)++;
  }
  for (g = 0; g < c->num_gates; g++) {
    BfGate gt = c->gates[g];
    if (gt.op == BF_XOR) {
      for (i = 0; i < n; i++) {
        if (!call_wire_xor(&ps[i], &ps[i].wires[gt.a], &ps[i].wires[gt.b], &ps[i].wires[gt.out]))
          return 0;
      }
      continue;
    }
    if (gt.op == BF_INV) {
      for (i = 0; i < n; i++) {
        if (call_wire_inv(&ps[i], i, n, &ps[i].delta, &ps[i].wires[gt.a], &ps[i].wires[gt.out]) != WRK_OK)
          return 0;
      }
      continue;
    }
    for (i = 0; i < n; i++) {
      Blk128 samp[4];
      ps[i].wires[gt.out].mask = ps[i].abits[*abit_cur];
      if (i > 0u && call_sample_block(&ps[i], &ps[i].seed_garb, 0x57524b06u, gt.out, samp) != WRK_OK)
        return 0;
      if (i > 0u)
        ps[i].wires[gt.out].label0 = samp[0];
    }
    (*abit_cur)++;
    if (!run_garble_and_gate(ps, n, sid, and_idx, gt.a, gt.b, gt.out,
                             &triples[and_idx * WRK_N_MAX], &eval_r[and_idx * 4u],
                             &garbled[and_idx * WRK_N_MAX]))
      return 0;
    and_idx++;
  }
  return 1;
}

static int run_eval_stage(WrkParty *ps, uint32_t n, const Blk128 *sid, const BfCircuit *c,
                          const uint8_t *in_bits, const ABit *eval_r, const GarbGate *garbled,
                          uint8_t *out_bits) {
  uint32_t w;
  uint32_t g;
  uint32_t o;
  uint32_t and_idx = 0u;
  for (w = 0; w < c->num_in; w++) {
    uint32_t owner = w % n;
    PeerBits pbits;
    PeerBlks pmacs;
    uint32_t j;
    uint32_t x_hat = 0u;
    memset(&pbits, 0, sizeof pbits);
    memset(&pmacs, 0, sizeof pmacs);
    for (j = 0; j < n; j++) {
      pbits.bit[j] = ps[j].wires[w].mask.bit;
      pmacs.b[j] = ps[j].wires[w].mask.mac.b[owner];
    }
    if (call_input_mask(&ps[owner], 5u, 0u, owner, n, &ps[owner].delta,
                        &ps[owner].wires[w].mask, in_bits[w] & 1u, &pbits, &pmacs, &x_hat) != WRK_OK)
      return 0;
    ps[0].wires[w].hat = x_hat;
    for (j = 1u; j < n; j++) {
      if (call_input_label(&ps[j], 5u, j, n, &ps[j].delta, &ps[j].wires[w].label0,
                           x_hat, &ps[0].wires[w].active.b[j]) != WRK_OK)
        return 0;
    }
  }
  for (g = 0; g < c->num_gates; g++) {
    BfGate gt = c->gates[g];
    if (gt.op == BF_XOR) {
      if (!call_wire_xor(&ps[0], &ps[0].wires[gt.a], &ps[0].wires[gt.b], &ps[0].wires[gt.out]))
        return 0;
      continue;
    }
    if (gt.op == BF_INV) {
      if (call_wire_inv(&ps[0], 0u, n, &ps[0].delta, &ps[0].wires[gt.a], &ps[0].wires[gt.out]) != WRK_OK)
        return 0;
      continue;
    }
    {
      uint32_t u_hat = ps[0].wires[gt.a].hat;
      uint32_t v_hat = ps[0].wires[gt.b].hat;
      uint32_t pq = (u_hat << 1u) | v_hat;
      GarbRow rows[7];
      uint32_t k;
      memset(rows, 0, sizeof rows);
      for (k = 1u; k < n; k++)
        rows[k - 1u] = garbled[and_idx * WRK_N_MAX + k].row[pq];
      if (call_eval_and(&ps[0], 5u, 0u, sid, n, and_idx, &ps[0].delta, u_hat, v_hat,
                        &ps[0].wires[gt.a].active, &ps[0].wires[gt.b].active,
                        &eval_r[and_idx * 4u + pq], rows, &ps[0].wires[gt.out].hat,
                        &ps[0].wires[gt.out].active) != WRK_OK)
        return 0;
      and_idx++;
    }
  }
  for (o = 0; o < c->num_out; o++) {
    uint32_t wire = c->num_wires - c->num_out + o;
    PeerBits pbits;
    PeerBlks pmacs;
    uint32_t j;
    uint32_t bit = 0u;
    memset(&pbits, 0, sizeof pbits);
    memset(&pmacs, 0, sizeof pmacs);
    for (j = 1u; j < n; j++) {
      pbits.bit[j] = ps[j].wires[wire].mask.bit;
      pmacs.b[j] = ps[j].wires[wire].mask.mac.b[0];
    }
    if (call_output_decode(&ps[0], 5u, 0u, n, &ps[0].delta, &ps[0].wires[wire].mask,
                           ps[0].wires[wire].hat, &pbits, &pmacs, &bit) != WRK_OK)
      return 0;
    out_bits[o] = (uint8_t)(bit & 1u);
  }
  return 1;
}

static int wrk_run_after_ot(WrkParty *ps, uint32_t n, const BfCircuit *c, uint32_t bucket_b,
                            const Blk128 *sid, const uint8_t *in_bits, uint8_t *out_bits,
                            clock_t *t3, clock_t *t4, clock_t *t5, clock_t *t6) {
  uint32_t n_need;
  uint32_t abit_cur = 0u;
  ATriple *triples = NULL;
  ABit *eval_r = NULL;
  GarbGate *garbled = NULL;
  int ok = 1;
  uint32_t i;
  if (!protocol_bit_count(c, bucket_b, &n_need))
    return 0;
  for (i = 0; i < n; i++)
    party_reset_run(&ps[i]);
  ok = run_kos15_stage(ps, n, sid, n_need > 0u ? n_need : 1u);
  *t3 = clock();
  if (ok && c->num_ands > 0u) {
    triples = calloc((size_t)c->num_ands * WRK_N_MAX, sizeof *triples);
    eval_r = calloc((size_t)c->num_ands * 4u, sizeof *eval_r);
    garbled = calloc((size_t)c->num_ands * WRK_N_MAX, sizeof *garbled);
    ok = triples != NULL && eval_r != NULL && garbled != NULL;
  }
  ok = ok && run_preproc_triples(ps, n, sid, c->num_ands, bucket_b, &abit_cur, triples);
  *t4 = clock();
  ok = ok && run_garble_stage(ps, n, sid, c, &abit_cur, triples, eval_r, garbled);
  *t5 = clock();
  ok = ok && run_eval_stage(ps, n, sid, c, in_bits, eval_r, garbled, out_bits);
  *t6 = clock();
  free(triples);
  free(eval_r);
  free(garbled);
  for (i = 0; i < n; i++)
    party_reset_run(&ps[i]);
  return ok;
}

static int wrk_run_protocol(const unsigned char *wasm, size_t wasm_len, const BfCircuit *c,
                            uint32_t n, uint32_t bucket_b, int full_baseot,
                            const Seed8 *base_seed, const Blk128 *sid,
                            const uint8_t *in_bits, uint8_t *out_bits, int show_time) {
  WrkParty ps[WRK_N_MAX];
  uint32_t loaded = 0u;
  int ok = 1;
  uint32_t i;
  clock_t t0 = clock();
  clock_t t1;
  clock_t t2;
  clock_t t3 = t0;
  clock_t t4 = t0;
  clock_t t5 = t0;
  clock_t t6 = t0;
  if (n < 2u || n > WRK_N_MAX || bucket_b < 1u)
    return 0;
  for (i = 0; ok && i < n; i++) {
    Seed8 s = *base_seed;
    s.w[0] ^= i;
    s.w[7] ^= 0x57524b00u + i;
    ok = party_load(&ps[i], wasm, wasm_len, i, n);
    loaded += ok ? 1u : 0u;
    ok = ok && (call_init(&ps[i], &s, sid, i, n) == WRK_OK);
  }
  t1 = clock();
  ok = ok && run_base_ot_stage(ps, n, sid, full_baseot);
  t2 = clock();
  ok = ok && wrk_run_after_ot(ps, n, c, bucket_b, sid, in_bits, out_bits, &t3, &t4, &t5, &t6);
  if (show_time) {
    double cps = (double)CLOCKS_PER_SEC;
    fprintf(stderr, "wrk timing (s): load+init=%.3f baseot=%.3f kos15=%.3f preproc=%.3f garble=%.3f eval=%.3f\n",
            (double)(t1 - t0) / cps, (double)(t2 - t1) / cps, (double)(t3 - t2) / cps,
            (double)(t4 - t3) / cps, (double)(t5 - t4) / cps, (double)(t6 - t5) / cps);
  }
  for (i = 0; i < loaded; i++)
    party_free(&ps[i]);
  return ok;
}

/* ---- Subcommand: kat ---- */

static int kat_gf128(WrkParty *p, uint32_t *checked, uint32_t *mismatches) {
  static const Blk128 vec_a[6] = {
    {{0u, 0u, 0u, 0u}},
    {{1u, 0u, 0u, 0u}},
    {{2u, 0u, 0u, 0u}},
    {{0x80000000u, 0u, 0u, 0u}},
    {{0x12345678u, 0x9abcdef0u, 0x0fedcba9u, 0x87654321u}},
    {{0xffffffffu, 0x00ff00ffu, 0xdeadbeefu, 0xcafebabeu}}
  };
  static const Blk128 vec_b[6] = {
    {{0x11223344u, 0x55667788u, 0x99aabbcdu, 0xeeff0011u}},
    {{0xa5a5a5a5u, 0x5a5a5a5au, 0x3c3c3c3cu, 0xc3c3c3c3u}},
    {{0u, 0u, 0u, 0x80000000u}},
    {{2u, 0u, 0u, 0u}},
    {{0x01020304u, 0x05060708u, 0x090a0b0cu, 0x0d0e0f10u}},
    {{0xf0e1d2c3u, 0xb4a59687u, 0x78695a4bu, 0x3c2d1e0fu}}
  };
  Blk128 ab;
  Blk128 ba;
  Blk128 ac;
  Blk128 bc;
  Blk128 b_xor_c;
  Blk128 lhs;
  Blk128 rhs;
  Blk128 zero = {{0u, 0u, 0u, 0u}};
  uint32_t i;
  for (i = 0; i < 6u; i++) {
    Blk128 got;
    Blk128 want = gf128_mul_ref(vec_a[i], vec_b[i]);
    if (!call_gf128_mul(p, &vec_a[i], &vec_b[i], &got))
      return 0;
    (*checked)++;
    *mismatches += blk_eq(got, want) ? 0u : 1u;
  }
  if (!call_gf128_mul(p, &vec_a[4], &vec_b[4], &ab) || !call_gf128_mul(p, &vec_b[4], &vec_a[4], &ba))
    return 0;
  (*checked)++;
  *mismatches += blk_eq(ab, ba) ? 0u : 1u;
  for (i = 0; i < 4u; i++)
    b_xor_c.w[i] = vec_b[4].w[i] ^ vec_b[5].w[i];
  if (!call_gf128_mul(p, &vec_a[4], &b_xor_c, &lhs) || !call_gf128_mul(p, &vec_a[4], &vec_b[5], &ac))
    return 0;
  for (i = 0; i < 4u; i++)
    rhs.w[i] = ab.w[i] ^ ac.w[i];
  (*checked)++;
  *mismatches += blk_eq(lhs, rhs) ? 0u : 1u;
  if (!call_gf128_mul(p, &vec_a[5], &vec_b[5], &bc))
    return 0;
  (*checked)++;
  *mismatches += (call_ot_check_verify(p, 2u, 0u, &vec_b[5], &bc, &vec_a[5], &zero) == WRK_OK) ? 0u : 1u;
  bc.w[0] ^= 1u;
  (*checked)++;
  *mismatches += (call_ot_check_verify(p, 2u, 0u, &vec_b[5], &bc, &vec_a[5], &zero) == WRK_BAD_MAC) ? 0u : 1u;
  return 1;
}

static int kat_transpose(WrkParty *p, uint32_t *checked, uint32_t *mismatches) {
  uint32_t pat;
  for (pat = 0; pat < 4u; pat++) {
    Word32 in_m;
    Word32 tr_m;
    Word32 tr2_m;
    uint32_t r;
    uint32_t c;
    int bit_ok = 1;
    int inv_ok = 1;
    for (r = 0; r < 32u; r++) {
      uint32_t v = 0u;
      if (pat == 0u)
        v = (r == 0u) ? 2u : 0u;
      if (pat == 1u)
        v = (1u << r) | (r < 31u ? (1u << (r + 1u)) : 0u);
      if (pat == 2u)
        v = (r & 1u) ? 0xaaaa5555u : 0x5555aaaau;
      if (pat == 3u)
        v = (r * 0x9e3779b9u) ^ (r << 13u) ^ 0x13579bdfu;
      in_m.m[r] = v;
    }
    if (!call_transpose32(p, &in_m, &tr_m) || !call_transpose32(p, &tr_m, &tr2_m))
      return 0;
    for (r = 0; r < 32u; r++) {
      inv_ok = inv_ok && (tr2_m.m[r] == in_m.m[r]);
      for (c = 0; c < 32u; c++)
        bit_ok = bit_ok && (((tr_m.m[r] >> c) & 1u) == ((in_m.m[c] >> r) & 1u));
    }
    (*checked) += 2u;
    *mismatches += bit_ok ? 0u : 1u;
    *mismatches += inv_ok ? 0u : 1u;
  }
  return 1;
}

static int kat_base_ot(WrkParty *p0, WrkParty *p1, uint32_t *checked, uint32_t *mismatches) {
  static const uint32_t slots[8] = {0u, 1u, 2u, 3u, 63u, 64u, 126u, 127u};
  /* Slot 0 keys of this fixed session: a regression golden of the module
   * (recorded at S14b s8), not an independent derivation. */
  static const Blk128 pin_k0 = {{0x197465b1u, 0xa56dbfc2u, 0x311c58d1u, 0x697cf49eu}};
  static const Blk128 pin_k1 = {{0x6cddf77bu, 0x0b318e3bu, 0xa91aa7a0u, 0x20d54c16u}};
  Blk128 sid = {{0x4b415431u, 0x01020304u, 0x05060708u, 0x090a0b0cu}};
  Seed8 s0 = {{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u}};
  Seed8 s1 = {{9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u}};
  Pt1 inf_pt;
  Pt1 bad_pt;
  Pt1 out_b;
  Blk128 kc;
  Blk128 k0;
  Blk128 k1;
  uint32_t i;
  if (call_init(p0, &s0, &sid, 0u, 2u) != WRK_OK || call_init(p1, &s1, &sid, 1u, 2u) != WRK_OK)
    return 0;
  for (i = 0; i < 8u; i++) {
    uint32_t choice = i & 1u;
    WrkCode cr = call_base_ot_recv(p1, 1u, 0u, &p1->seed_ot, &sid, 1u, 2u, 0u,
                                   slots[i], choice, &p0->a_pub, &out_b, &kc);
    WrkCode cs = call_base_ot_send(p0, 1u, 0u, &p0->a_sec, &p0->a_pub, &p0->aa_pub,
                                   &sid, 0u, 2u, 1u, slots[i], &out_b, &k0, &k1);
    int ok = cr == WRK_OK && cs == WRK_OK && blk_eq(kc, choice ? k1 : k0) && !blk_eq(k0, k1);
    /* The sender and the receiver share wkpHOt, so the consistency check
     * above cannot see a changed hash domain tag; the slot 0 pin can. */
    ok = ok && (i != 0u || (blk_eq(k0, pin_k0) && blk_eq(k1, pin_k1)));
    (*checked)++;
    *mismatches += ok ? 0u : 1u;
  }
  memset(&inf_pt, 0, sizeof inf_pt);
  bad_pt = p0->a_pub;
  bad_pt.y.w[0] ^= 1u;
  (*checked) += 3u;
  *mismatches += (call_base_ot_recv(p1, 1u, 0u, &p1->seed_ot, &sid, 1u, 2u, 0u, 0u, 0u, &inf_pt, &out_b, &kc) == WRK_BAD_MESSAGE) ? 0u : 1u;
  *mismatches += (call_base_ot_recv(p1, 1u, 0u, &p1->seed_ot, &sid, 1u, 2u, 0u, 0u, 0u, &bad_pt, &out_b, &kc) == WRK_BAD_MESSAGE) ? 0u : 1u;
  *mismatches += (call_base_ot_send(p0, 1u, 0u, &p0->a_sec, &p0->a_pub, &p0->aa_pub, &sid, 0u, 2u, 1u, 0u, &p0->a_pub, &k0, &k1) == WRK_BAD_MESSAGE) ? 0u : 1u;
  return 1;
}

static int kat_ot_padding(WrkParty *p) {
  const Blk128 sid = {{1u, 2u, 3u, 4u}};
  const Blk128 chi = {{5u, 6u, 7u, 8u}};
  const Blk128 zero = {{0u, 0u, 0u, 0u}};
  uint32_t i;
  for (i = 0; i < 128u; i++) {
    Blk128 want = {{0u, 0u, 0u, 0u}};
    Blk128 rows[4] = {{{0u}}};
    Blk128 x;
    Blk128 t;
    uint32_t slot = i % 4u;
    want.w[i / 32u] = 1u << (i % 32u);
    rows[slot].w[0] = 1u;
    if (call_ot_check_step(p, &sid, &chi, i / 4u, 1u, 0u, 1u << slot,
                           &rows[0], &rows[1], &rows[2], &rows[3], &zero, &zero, &x, &t) != WRK_OK ||
        !blk_eq(x, want) || !blk_eq(t, want))
      return 0;
  }
  return 1;
}

static int kat_protocol_size(void) {
  BfCircuit c = {0};
  uint32_t need;
  c.num_in = 2u;
  c.num_ands = 1u;
  return protocol_bit_count(&c, 3u, &need) && need == 12u &&
         !protocol_bit_count(&c, UINT32_MAX, &need);
}

static int cmd_kat(const char *wasm_path) {
  size_t len = 0;
  unsigned char *wasm = read_all(wasm_path, &len);
  WrkParty p0;
  WrkParty p1;
  uint32_t checked = 0u;
  uint32_t mismatches = 0u;
  int ok;
  if (wasm == NULL) {
    fprintf(stderr, "wrktool: cannot read %s\n", wasm_path);
    return 1;
  }
  if (!party_load(&p0, wasm, len, 0u, 2u) || !party_load(&p1, wasm, len, 1u, 2u)) {
    fprintf(stderr, "wrktool: failed to load %s\n", wasm_path);
    free(wasm);
    return 1;
  }
  ok = kat_gf128(&p0, &checked, &mismatches);
  ok = ok && kat_transpose(&p0, &checked, &mismatches);
  ok = ok && kat_base_ot(&p0, &p1, &checked, &mismatches);
  checked += 2u;
  mismatches += kat_ot_padding(&p0) ? 0u : 1u;
  mismatches += kat_protocol_size() ? 0u : 1u;
  party_free(&p0);
  party_free(&p1);
  free(wasm);
  printf("wrk kat: %u checked, %u mismatches\n", checked, mismatches);
  return (ok && mismatches == 0u) ? 0 : 1;
}

/* ---- Independent clear auction and tally oracles ---- */

static void encode_bits_lsb(uint64_t v, uint32_t width, uint8_t *dst) {
  uint32_t i;
  for (i = 0; i < width; i++)
    dst[i] = (uint8_t)((v >> i) & 1u);
}

static uint64_t decode_bits_lsb(const uint8_t *src, uint32_t width) {
  uint64_t v = 0u;
  uint32_t i;
  for (i = 0; i < width; i++)
    v |= ((uint64_t)(src[i] & 1u)) << i;
  return v;
}

static void oracle_auction(int second_price, uint64_t reserve, uint32_t bids,
                           const uint8_t *live, const uint64_t *bid,
                           uint8_t *sale_out, uint32_t *win_out, uint64_t *price_out) {
  int has = 0;
  uint64_t top = 0u;
  uint32_t win = 0u;
  uint64_t sec = 0u;
  uint32_t i;
  for (i = 0; i < bids; i++) {
    if (!live[i])
      continue;
    if (!has || bid[i] > top) {
      has = 1;
      top = bid[i];
      win = i;
    }
  }
  if (!has || top < reserve) {
    *sale_out = 0u;
    *win_out = 0u;
    *price_out = 0u;
    return;
  }
  *sale_out = 1u;
  *win_out = win;
  if (!second_price) {
    *price_out = top;
    return;
  }
  for (i = 0; i < bids; i++) {
    if (live[i] && i != win && bid[i] > sec)
      sec = bid[i];
  }
  *price_out = sec > reserve ? sec : reserve;
}

/* ---- Subcommand: run ---- */

static int cmd_run(int argc, char **argv) {
  const char *wasm_path;
  const char *circ_path;
  uint32_t n = 0u;
  uint32_t bucket_b = 3u;
  int full_baseot = 0;
  int show_time = 0;
  const char *in_str = NULL;
  Seed8 seed = {{0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u,
                 0x55555555u, 0x66666666u, 0x77777777u, 0x88888888u}};
  Blk128 sid = {{0x57524b53u, 0x31346230u, 0x00010203u, 0x04050607u}};
  BfCircuit c;
  size_t wasm_len = 0;
  unsigned char *wasm = NULL;
  uint8_t *in_bits = NULL;
  uint8_t *got_bits = NULL;
  uint8_t *want_bits = NULL;
  int i;
  uint32_t k;
  uint32_t n_need;
  int ok;
  if (argc < 4) {
    fprintf(stderr, "wrktool: usage: run WRK_WASM CIRCUIT --n N [--bucket B] [--baseot full|sample] [--seed HEX] --in BITSTR\n");
    return 1;
  }
  wasm_path = argv[2];
  circ_path = argv[3];
  for (i = 4; i < argc; i++) {
    if (strcmp(argv[i], "--n") == 0 && i + 1 < argc) {
      if (!parse_u32_str(argv[++i], &n))
        return (fprintf(stderr, "wrktool: bad --n\n"), 1);
      continue;
    }
    if (strcmp(argv[i], "--bucket") == 0 && i + 1 < argc) {
      if (!parse_u32_str(argv[++i], &bucket_b) || bucket_b < 1u)
        return (fprintf(stderr, "wrktool: bad --bucket\n"), 1);
      continue;
    }
    if (strcmp(argv[i], "--baseot") == 0 && i + 1 < argc) {
      const char *mode = argv[++i];
      if (strcmp(mode, "full") == 0)
        full_baseot = 1;
      if (strcmp(mode, "sample") == 0)
        full_baseot = 0;
      if (strcmp(mode, "full") != 0 && strcmp(mode, "sample") != 0)
        return (fprintf(stderr, "wrktool: bad --baseot\n"), 1);
      continue;
    }
    if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
      if (!parse_seed_hex(argv[++i], &seed))
        return (fprintf(stderr, "wrktool: bad --seed\n"), 1);
      continue;
    }
    if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) {
      in_str = argv[++i];
      continue;
    }
    if (strcmp(argv[i], "--timing") == 0) {
      show_time = 1;
      continue;
    }
    fprintf(stderr, "wrktool: unknown option %s\n", argv[i]);
    return 1;
  }
  if (n < 2u || n > WRK_N_MAX || in_str == NULL) {
    fprintf(stderr, "wrktool: need --n (2..8) and --in BITSTR\n");
    return 1;
  }
  if (!bf_load(circ_path, &c)) {
    fprintf(stderr, "wrktool: malformed circuit %s\n", circ_path);
    return 1;
  }
  if (!protocol_bit_count(&c, bucket_b, &n_need)) {
    fprintf(stderr, "wrktool: --bucket is too large for circuit\n");
    bf_free(&c);
    return 1;
  }
  if (strlen(in_str) != c.num_in) {
    fprintf(stderr, "wrktool: --in length %lu != circuit inputs %u\n", (unsigned long)strlen(in_str), c.num_in);
    bf_free(&c);
    return 1;
  }
  in_bits = calloc(c.num_in, 1u);
  got_bits = calloc(c.num_out, 1u);
  want_bits = calloc(c.num_out, 1u);
  for (k = 0; in_bits != NULL && k < c.num_in; k++) {
    if (in_str[k] != '0' && in_str[k] != '1')
      return (fprintf(stderr, "wrktool: bad bit in --in\n"), free(in_bits), free(got_bits), free(want_bits), bf_free(&c), 1);
    in_bits[k] = (uint8_t)(in_str[k] - '0');
  }
  wasm = read_all(wasm_path, &wasm_len);
  if (wasm == NULL || in_bits == NULL || got_bits == NULL || want_bits == NULL) {
    fprintf(stderr, "wrktool: cannot read %s\n", wasm_path);
    free(wasm);
    free(in_bits);
    free(got_bits);
    free(want_bits);
    bf_free(&c);
    return 1;
  }
  ok = bf_eval_clear(&c, in_bits, want_bits);
  ok = ok && wrk_run_protocol(wasm, wasm_len, &c, n, bucket_b, full_baseot, &seed, &sid, in_bits, got_bits, show_time);
  for (k = 0; ok && k < c.num_out; k++)
    ok = ok && (got_bits[k] == want_bits[k]);
  if (ok) {
    for (k = 0; k < c.num_out; k++)
      putchar('0' + got_bits[k]);
    putchar('\n');
  }
  if (!ok)
    fprintf(stderr, "wrktool: protocol run failed or output mismatch\n");
  free(wasm);
  free(in_bits);
  free(got_bits);
  free(want_bits);
  bf_free(&c);
  return ok ? 0 : 1;
}

/* ---- Subcommand: suite (honest cases + 19 tamper/error cases) ---- */

static int suite_run_case(WrkParty *shared, const unsigned char *wasm, size_t wasm_len,
                          const BfCircuit *c, uint32_t n, int full_baseot, const Seed8 *seed,
                          const Blk128 *sid, const uint8_t *in_bits, uint8_t *out_bits) {
  clock_t t3 = 0;
  clock_t t4 = 0;
  clock_t t5 = 0;
  clock_t t6 = 0;
  if (shared != NULL && !full_baseot)
    return wrk_run_after_ot(shared, n, c, 3u, sid, in_bits, out_bits, &t3, &t4, &t5, &t6);
  return wrk_run_protocol(wasm, wasm_len, c, n, 3u, full_baseot, seed, sid, in_bits, out_bits, 0);
}

static int suite_tally_case(WrkParty *shared, const unsigned char *wasm, size_t wasm_len,
                            const char *path, uint32_t n, uint32_t threshold, const uint8_t *votes,
                            int full_baseot, uint32_t seed_id, uint32_t *honest, uint32_t *mis) {
  BfCircuit c;
  uint8_t got[4];
  uint8_t clr[4];
  uint32_t sum = 0u;
  uint32_t i;
  uint8_t want_oracle;
  Seed8 seed = {{0x20261204u + seed_id, 1u, 2u, 3u, 4u, 5u, 6u, 7u}};
  Blk128 sid = {{0x54414c30u + seed_id, 0x11111111u, 0x22222222u, 0x33333333u}};
  if (!bf_load(path, &c) || c.num_in != n || c.num_out != 1u)
    return 0;
  for (i = 0; i < n; i++)
    sum += votes[i] & 1u;
  want_oracle = sum >= threshold ? 1u : 0u;
  if (!bf_eval_clear(&c, votes, clr))
    return (bf_free(&c), 0);
  if (!suite_run_case(shared, wasm, wasm_len, &c, n, full_baseot, &seed, &sid, votes, got))
    return (bf_free(&c), 0);
  (*honest)++;
  *mis += (got[0] == clr[0] && got[0] == want_oracle) ? 0u : 1u;
  bf_free(&c);
  return 1;
}

static int suite_auction_case(WrkParty *shared, const unsigned char *wasm, size_t wasm_len,
                              const char *path, uint32_t n, int second_price, uint64_t reserve,
                              uint32_t bids, uint32_t bid_bits, uint32_t idx_bits,
                              const uint8_t *live, const uint64_t *bid, int full_baseot,
                              uint32_t seed_id, uint32_t *honest, uint32_t *mis) {
  BfCircuit c;
  uint8_t in_bits[64];
  uint8_t got[32];
  uint8_t clr[32];
  uint8_t want_sale = 0u;
  uint32_t want_win = 0u;
  uint64_t want_price = 0u;
  uint8_t got_sale;
  uint32_t got_win;
  uint64_t got_price;
  uint32_t i;
  int eq = 1;
  Seed8 seed = {{0x41554300u + seed_id, 0x10u, 0x20u, 0x30u, 0x40u, 0x50u, 0x60u, 0x70u}};
  Blk128 sid = {{0x41554353u + seed_id, 0xaaaa0000u, 0xbbbb0000u, 0xcccc0000u}};
  if (!bf_load(path, &c) || c.num_in != bids * (bid_bits + 1u) || c.num_out != 1u + idx_bits + bid_bits)
    return 0;
  for (i = 0; i < bids; i++) {
    uint32_t off = i * (bid_bits + 1u);
    in_bits[off] = live[i] & 1u;
    encode_bits_lsb(bid[i], bid_bits, &in_bits[off + 1u]);
  }
  oracle_auction(second_price, reserve, bids, live, bid, &want_sale, &want_win, &want_price);
  if (!bf_eval_clear(&c, in_bits, clr))
    return (bf_free(&c), 0);
  if (!suite_run_case(shared, wasm, wasm_len, &c, n, full_baseot, &seed, &sid, in_bits, got))
    return (bf_free(&c), 0);
  for (i = 0; i < c.num_out; i++)
    eq = eq && (got[i] == clr[i]);
  got_sale = got[0];
  got_win = (uint32_t)decode_bits_lsb(&got[1], idx_bits);
  got_price = decode_bits_lsb(&got[1u + idx_bits], bid_bits);
  eq = eq && (got_sale == want_sale && got_win == want_win && got_price == want_price);
  (*honest)++;
  *mis += eq ? 0u : 1u;
  bf_free(&c);
  return 1;
}

static void check_code(WrkCode got, WrkCode want, uint32_t *tamper, uint32_t *mis, const char *label) {
  (*tamper)++;
  if (got != want) {
    fprintf(stderr, "wrktool tamper FAIL %s: want %d got %d\n", label, (int)want, (int)got);
    (*mis)++;
  }
}

static int suite_tamper_base(WrkParty ps[2], const Blk128 *sid, uint32_t *tamper, uint32_t *mis) {
  Seed8 s0 = {{0x91u, 0x92u, 0x93u, 0x94u, 0x95u, 0x96u, 0x97u, 0x98u}};
  Seed8 s1 = {{0xa1u, 0xa2u, 0xa3u, 0xa4u, 0xa5u, 0xa6u, 0xa7u, 0xa8u}};
  Pt1 inf_pt;
  Pt1 bad_pt;
  Pt1 out_b;
  Blk128 kc;
  Blk128 k0;
  Blk128 k1;
  check_code(call_init(&ps[0], &s0, sid, 0u, 1u), WRK_BAD_PARAMS, tamper, mis, "init n=1");
  check_code(call_init(&ps[0], &s0, sid, 2u, 2u), WRK_BAD_PARAMS, tamper, mis, "init me=n");
  if (call_init(&ps[0], &s0, sid, 0u, 2u) != WRK_OK || call_init(&ps[1], &s1, sid, 1u, 2u) != WRK_OK)
    return 0;
  memset(&inf_pt, 0, sizeof inf_pt);
  bad_pt = ps[0].a_pub;
  bad_pt.y.w[0] ^= 1u;
  check_code(call_base_ot_recv(&ps[1], 1u, 0u, &ps[1].seed_ot, sid, 1u, 2u, 0u, 0u, 0u, &inf_pt, &out_b, &kc),
             WRK_BAD_MESSAGE, tamper, mis, "baseot recv inf");
  check_code(call_base_ot_recv(&ps[1], 1u, 0u, &ps[1].seed_ot, sid, 1u, 2u, 0u, 0u, 0u, &bad_pt, &out_b, &kc),
             WRK_BAD_MESSAGE, tamper, mis, "baseot recv off-curve");
  check_code(call_base_ot_recv(&ps[1], 2u, 0u, &ps[1].seed_ot, sid, 1u, 2u, 0u, 0u, 0u, &ps[0].a_pub, &out_b, &kc),
             WRK_BAD_ROUND, tamper, mis, "baseot recv wrong phase");
  check_code(call_base_ot_recv(&ps[1], 1u, 1u, &ps[1].seed_ot, sid, 1u, 2u, 0u, 0u, 0u, &ps[0].a_pub, &out_b, &kc),
             WRK_LATE_MESSAGE, tamper, mis, "baseot recv late");
  check_code(call_base_ot_send(&ps[0], 1u, 0u, &ps[0].a_sec, &ps[0].a_pub, &ps[0].aa_pub, sid, 0u, 2u, 1u, 0u, &ps[0].a_pub, &k0, &k1),
             WRK_BAD_MESSAGE, tamper, mis, "baseot send B==A");
  check_code(call_base_ot_send(&ps[0], 1u, 0u, &ps[0].a_sec, &ps[0].a_pub, &ps[0].aa_pub, sid, 0u, 2u, 1u, 0u, &bad_pt, &k0, &k1),
             WRK_BAD_MESSAGE, tamper, mis, "baseot send off-curve");
  return 1;
}

static int suite_tamper_kos(WrkParty ps[2], const Blk128 *sid, uint32_t *tamper, uint32_t *mis) {
  Blk128 x_ch = {{0x13579bdfu, 0x2468ace0u, 0xfedcba98u, 0x76543210u}};
  Blk128 t_cols[128];
  Blk128 q_cols[128];
  Blk128 q_bad_cols[128];
  Blk128 t_rows[128];
  Blk128 q_rows[128];
  Blk128 q_bad_rows[128];
  Blk128 chi = {{0x01020304u, 0x05060708u, 0x090a0b0cu, 0x0d0e0f10u}};
  Blk128 acc_x = {{0u, 0u, 0u, 0u}};
  Blk128 acc_t = {{0u, 0u, 0u, 0u}};
  Blk128 acc_q = {{0u, 0u, 0u, 0u}};
  Blk128 acc_q_bad = {{0u, 0u, 0u, 0u}};
  Blk128 dummy = {{0u, 0u, 0u, 0u}};
  Blk128 forged_t;
  uint32_t col;
  uint32_t b;
  if (!run_base_ot_stage(ps, 2u, sid, 0))
    return 0;
  for (col = 0; col < 128u; col++) {
    Blk128 u_col;
    Blk128 u_bad;
    uint32_t dbit = blk_bit(ps[1].delta, col);
    if (call_ot_ext_recv_col(&ps[0], 2u, 0u, sid, col, 0u, &ps[0].ot_k0[1][col], &ps[0].ot_k1[1][col], &x_ch, &t_cols[col], &u_col) != WRK_OK)
      return 0;
    if (call_ot_ext_send_col(&ps[1], 2u, 0u, sid, col, 0u, dbit, &ps[1].ot_kd[0][col], &u_col, &q_cols[col]) != WRK_OK)
      return 0;
    u_bad = u_col;
    u_bad.w[0] ^= (col == 0u ? 1u : 0u);
    if (call_ot_ext_send_col(&ps[1], 2u, 0u, sid, col, 0u, dbit, &ps[1].ot_kd[0][col], &u_bad, &q_bad_cols[col]) != WRK_OK)
      return 0;
  }
  if (!transpose_128x128(&ps[0], t_cols, t_rows) || !transpose_128x128(&ps[1], q_cols, q_rows) || !transpose_128x128(&ps[1], q_bad_cols, q_bad_rows))
    return 0;
  for (b = 0; b < 32u; b++) {
    uint32_t base = b * 4u;
    uint32_t xb4 = (x_ch.w[base >> 5u] >> (base & 31u)) & 0xfu;
    if (call_ot_check_step(&ps[0], sid, &chi, b, 0u, 0u, xb4, &t_rows[base], &t_rows[base + 1u], &t_rows[base + 2u], &t_rows[base + 3u], &acc_x, &acc_t, &acc_x, &acc_t) != WRK_OK)
      return 0;
    if (call_ot_check_step(&ps[1], sid, &chi, b, 0u, 1u, 0u, &q_rows[base], &q_rows[base + 1u], &q_rows[base + 2u], &q_rows[base + 3u], &dummy, &acc_q, &dummy, &acc_q) != WRK_OK)
      return 0;
    if (call_ot_check_step(&ps[1], sid, &chi, b, 0u, 1u, 0u, &q_bad_rows[base], &q_bad_rows[base + 1u], &q_bad_rows[base + 2u], &q_bad_rows[base + 3u], &dummy, &acc_q_bad, &dummy, &acc_q_bad) != WRK_OK)
      return 0;
  }
  check_code(call_ot_check_verify(&ps[1], 2u, 0u, &ps[1].delta, &acc_q_bad, &acc_x, &acc_t),
             WRK_BAD_MAC, tamper, mis, "kos flipped uCol");
  forged_t = acc_t;
  forged_t.w[0] ^= 1u;
  check_code(call_ot_check_verify(&ps[1], 2u, 0u, &ps[1].delta, &acc_q, &acc_x, &forged_t),
             WRK_BAD_MAC, tamper, mis, "kos forged tHat");
  return 1;
}

static int suite_tamper_la_and_bucket(WrkParty ps[2], const Blk128 *sid, uint32_t *tamper, uint32_t *mis) {
  ABit x[2];
  ABit y[2];
  ABit r[2];
  ATriple t0[2];
  ATriple t1[2];
  PeerBits sb_bad[2];
  PeerBits tb_bad[2];
  uint32_t e_bad = 0u;
  Blk128 ly[2];
  Blk128 lz[2];
  PeerBlks ls[2];
  PeerBlks lt[2];
  PeerBlks c0s;
  PeerBlks c1s;
  PeerBlks phis;
  PeerBlks c0_bad;
  PeerBlks phi_bad;
  ABit d_ab[2];
  PeerBits d_bits;
  PeerBlks d_macs;
  ATriple out_tri;
  uint32_t i;
  uint32_t j;
  if (!run_kos15_stage(ps, 2u, sid, 16u))
    return 0;
  for (i = 0; i < 2u; i++) {
    x[i] = ps[i].abits[0];
    y[i] = ps[i].abits[1];
    r[i] = ps[i].abits[2];
  }
  /* 1) Tampered HaAND dBit -> LaAND check returns WRK_BAD_MAC. */
  memset(sb_bad, 0, sizeof sb_bad);
  memset(tb_bad, 0, sizeof tb_bad);
  memset(ls, 0, sizeof ls);
  memset(lt, 0, sizeof lt);
  memset(&c0s, 0, sizeof c0s);
  memset(&c1s, 0, sizeof c1s);
  memset(&phis, 0, sizeof phis);
  for (j = 0; j < 2u; j++) {
    uint32_t o = 1u - j;
    uint32_t sb = 0u;
    uint32_t db = 0u;
    uint32_t tb = 0u;
    if (call_ha_and_send(&ps[j], 3u, sid, 99u, j, 2u, o, &ps[j].delta, y[j].bit, &x[j].key.b[o], &sb, &db) != WRK_OK)
      return 0;
    db ^= (j == 1u && x[0].bit == 1u) ? 1u : 0u;
    if (call_ha_and_recv(&ps[o], 3u, 0u, sid, 99u, o, 2u, j, x[o].bit, &x[o].mac.b[j], db, &tb) != WRK_OK)
      return 0;
    sb_bad[j].bit[o] = sb;
    tb_bad[o].bit[j] = tb;
  }
  for (i = 0; i < 2u; i++) {
    uint32_t zb = 0u;
    uint32_t eb = 0u;
    if (call_ha_and_combine(&ps[i], i, 2u, x[i].bit, y[i].bit, r[i].bit, &sb_bad[i], &tb_bad[i], &zb, &eb) != WRK_OK)
      return 0;
    e_bad ^= eb;
  }
  /* Ensure z != x*y even when x[0].bit == 0 by flipping broadcast e_bad if needed. */
  e_bad ^= (x[0].bit == 0u) ? 1u : 0u;
  for (i = 0; i < 2u; i++) {
    t0[i].x = x[i];
    t0[i].y = y[i];
    if (call_abit_xor_const(&ps[i], i, 2u, &ps[i].delta, e_bad, &r[i], &t0[i].z) != WRK_OK)
      return 0;
    if (call_la_compute_l(&ps[i], i, 2u, &ps[i].delta, &t0[i].y, &ly[i]) != WRK_OK)
      return 0;
    if (call_la_compute_l(&ps[i], i, 2u, &ps[i].delta, &t0[i].z, &lz[i]) != WRK_OK)
      return 0;
  }
  for (j = 0; j < 2u; j++) {
    uint32_t o = 1u - j;
    Blk128 sb;
    Blk128 db;
    Blk128 tb;
    if (call_la_check_send(&ps[j], 3u, sid, 99u, j, 2u, o, &ps[j].delta, &ly[j], &t0[j].x.key.b[o], &sb, &db) != WRK_OK)
      return 0;
    if (call_la_check_recv(&ps[o], 3u, 0u, sid, 99u, o, 2u, j, t0[o].x.bit, &t0[o].x.mac.b[j], &db, &tb) != WRK_OK)
      return 0;
    ls[j].b[o] = sb;
    lt[o].b[j] = tb;
  }
  for (i = 0; i < 2u; i++) {
    if (call_la_combine_phi(&ps[i], i, 2u, t0[i].x.bit, &lz[i], &ly[i], &ls[i], &lt[i], &phis.b[i]) != WRK_OK)
      return 0;
    if (call_commit(&ps[i], sid, 0u, 99u, i, &phis.b[i], &c0s.b[i], &c1s.b[i]) != WRK_OK)
      return 0;
  }
  check_code(call_la_verify(&ps[0], 3u, 0u, sid, 99u, 2u, &c0s, &c1s, &phis),
             WRK_BAD_MAC, tamper, mis, "laand flipped dBit");
  /* 2) Mismatched commitment C_j -> WRK_BAD_COMMIT. */
  c0_bad = c0s;
  c0_bad.b[1].w[0] ^= 1u;
  check_code(call_la_verify(&ps[0], 3u, 0u, sid, 99u, 2u, &c0_bad, &c1s, &phis),
             WRK_BAD_COMMIT, tamper, mis, "laand bad commit");
  /* 3) Forged Phi_j with valid commit -> WRK_BAD_MAC. */
  phi_bad = phis;
  phi_bad.b[1] = phis.b[0];
  phi_bad.b[1].w[0] ^= 0x10u;
  if (call_commit(&ps[1], sid, 0u, 99u, 1u, &phi_bad.b[1], &c0s.b[1], &c1s.b[1]) != WRK_OK)
    return 0;
  check_code(call_la_verify(&ps[0], 3u, 0u, sid, 99u, 2u, &c0s, &c1s, &phi_bad),
             WRK_BAD_MAC, tamper, mis, "laand forged phi");
  /* 4) Honest triples + tampered bucket d_k MAC -> WRK_BAD_MAC. */
  if (!run_ha_la_triple(ps, 2u, sid, 0u, x, y, r, t0))
    return 0;
  for (i = 0; i < 2u; i++) {
    x[i] = ps[i].abits[3];
    y[i] = ps[i].abits[4];
    r[i] = ps[i].abits[5];
  }
  if (!run_ha_la_triple(ps, 2u, sid, 1u, x, y, r, t1))
    return 0;
  memset(&d_bits, 0, sizeof d_bits);
  memset(&d_macs, 0, sizeof d_macs);
  for (i = 0; i < 2u; i++) {
    if (!call_abit_xor(&ps[i], &t0[i].y, &t1[i].y, &d_ab[i]))
      return 0;
    d_bits.bit[i] = d_ab[i].bit;
    d_macs.b[i] = d_ab[i].mac.b[0];
  }
  d_macs.b[1].w[0] ^= 1u;
  check_code(call_bucket_step(&ps[0], 3u, 0u, 0u, 2u, &ps[0].delta, &t0[0], &t1[0], &d_bits, &d_macs, &out_tri),
             WRK_BAD_MAC, tamper, mis, "bucket bad d MAC");
  /* 5) run_preproc_triples consumes every slot of a B = 3 bucket: a control
        with no bad slot passes, then a bad y MAC at slot 0, 1, 2 -> WRK_BAD_MAC. */
  {
    static const char *const labels[3] = {"preproc bad slot 0", "preproc bad slot 1", "preproc bad slot 2"};
    ATriple outs[WRK_N_MAX];
    WrkCode why = WRK_OK;
    uint32_t cur = 0u;
    if (!run_preproc_triples_ex(ps, 2u, sid, 1u, 3u, &cur, outs, UINT32_MAX, &why))
      return 0;
    for (i = 0; i < 3u; i++) {
      int rc;
      cur = 0u;
      why = WRK_OK;
      rc = run_preproc_triples_ex(ps, 2u, sid, 1u, 3u, &cur, outs, i, &why);
      check_code(rc ? WRK_OK : why, WRK_BAD_MAC, tamper, mis, labels[i]);
    }
  }
  return 1;
}

static int suite_tamper_garble_eval_io(WrkParty ps[2], const Blk128 *sid, uint32_t *tamper, uint32_t *mis) {
  ABit x[2];
  ABit y[2];
  ABit r[2];
  ATriple tri[2];
  ABit d_ab[2];
  ABit e_ab[2];
  PeerBits d_bits;
  PeerBits e_bits;
  PeerBlks d_macs;
  PeerBlks e_macs;
  PeerBlks bad_macs;
  ABit r_eval[4];
  ABit r_garb[4];
  GarbGate gg;
  GarbRow rows[7];
  PeerBlks lu;
  PeerBlks lv;
  PeerBlks lw;
  Blk128 lu0 = {{11u, 22u, 33u, 44u}};
  Blk128 lv0 = {{55u, 66u, 77u, 88u}};
  Blk128 lw0 = {{99u, 100u, 101u, 102u}};
  uint32_t out_bit = 0u;
  PeerBits pbits;
  PeerBlks pmacs;
  uint32_t i;
  for (i = 0; i < 2u; i++) {
    x[i] = ps[i].abits[6];
    y[i] = ps[i].abits[7];
    r[i] = ps[i].abits[8];
  }
  if (!run_ha_la_triple(ps, 2u, sid, 2u, x, y, r, tri))
    return 0;
  memset(&d_bits, 0, sizeof d_bits);
  memset(&e_bits, 0, sizeof e_bits);
  memset(&d_macs, 0, sizeof d_macs);
  memset(&e_macs, 0, sizeof e_macs);
  for (i = 0; i < 2u; i++) {
    if (!call_abit_xor(&ps[i], &ps[i].abits[9], &tri[i].x, &d_ab[i]))
      return 0;
    if (!call_abit_xor(&ps[i], &ps[i].abits[10], &tri[i].y, &e_ab[i]))
      return 0;
    d_bits.bit[i] = d_ab[i].bit;
    e_bits.bit[i] = e_ab[i].bit;
  }
  for (i = 0; i < 2u; i++) {
    d_macs.b[i] = d_ab[i].mac.b[0];
    e_macs.b[i] = e_ab[i].mac.b[0];
  }
  bad_macs = d_macs;
  bad_macs.b[1].w[0] ^= 1u;
  check_code(call_and_prepare(&ps[0], 4u, 0u, 0u, 2u, &ps[0].delta, &ps[0].abits[9], &ps[0].abits[10],
                              &ps[0].abits[11], &tri[0], &d_bits, &e_bits, &bad_macs, &e_macs, r_eval),
             WRK_BAD_MAC, tamper, mis, "andPrepare bad d MAC");
  if (call_and_prepare(&ps[0], 4u, 0u, 0u, 2u, &ps[0].delta, &ps[0].abits[9], &ps[0].abits[10],
                       &ps[0].abits[11], &tri[0], &d_bits, &e_bits, &d_macs, &e_macs, r_eval) != WRK_OK)
    return 0;
  for (i = 0; i < 2u; i++) {
    d_macs.b[i] = d_ab[i].mac.b[1];
    e_macs.b[i] = e_ab[i].mac.b[1];
  }
  if (call_and_prepare(&ps[1], 4u, 0u, 1u, 2u, &ps[1].delta, &ps[1].abits[9], &ps[1].abits[10],
                       &ps[1].abits[11], &tri[1], &d_bits, &e_bits, &d_macs, &e_macs, r_garb) != WRK_OK)
    return 0;
  if (call_garble_and(&ps[1], 4u, sid, 1u, 2u, 0u, &ps[1].delta, &lu0, &lv0, &lw0, r_garb, &gg) != WRK_OK)
    return 0;
  memset(&lu, 0, sizeof lu);
  memset(&lv, 0, sizeof lv);
  memset(rows, 0, sizeof rows);
  lu.b[1] = lu0;
  lv.b[1] = lv0;
  rows[0] = gg.row[0];
  rows[0].mac0.w[0] ^= 1u;
  check_code(call_eval_and(&ps[0], 5u, 0u, sid, 2u, 0u, &ps[0].delta, 0u, 0u, &lu, &lv, &r_eval[0], rows, &out_bit, &lw),
             WRK_BAD_MAC, tamper, mis, "evalAnd flipped grMac0");
  rows[0] = gg.row[0];
  rows[0].bit ^= 1u;
  check_code(call_eval_and(&ps[0], 5u, 0u, sid, 2u, 0u, &ps[0].delta, 0u, 0u, &lu, &lv, &r_eval[0], rows, &out_bit, &lw),
             WRK_BAD_MAC, tamper, mis, "evalAnd flipped grBit");
  memset(&pbits, 0, sizeof pbits);
  memset(&pmacs, 0, sizeof pmacs);
  pbits.bit[1] = ps[1].abits[9].bit;
  pmacs.b[1] = ps[1].abits[9].mac.b[0];
  pmacs.b[1].w[0] ^= 1u;
  check_code(call_input_mask(&ps[0], 5u, 0u, 0u, 2u, &ps[0].delta, &ps[0].abits[9], 1u, &pbits, &pmacs, &out_bit),
             WRK_BAD_MAC, tamper, mis, "inputMask bad MAC");
  check_code(call_output_decode(&ps[0], 5u, 0u, 2u, &ps[0].delta, &ps[0].abits[9], 1u, &pbits, &pmacs, &out_bit),
             WRK_BAD_MAC, tamper, mis, "outputDecode bad MAC");
  return 1;
}

static int run_tamper_suite(const unsigned char *wasm, size_t wasm_len, uint32_t *tamper, uint32_t *mis) {
  WrkParty ps[2];
  Blk128 sid = {{0x54414d50u, 0x10203040u, 0x50607080u, 0x90a0b0c0u}};
  int ok;
  if (!party_load(&ps[0], wasm, wasm_len, 0u, 2u) || !party_load(&ps[1], wasm, wasm_len, 1u, 2u))
    return 0;
  ok = suite_tamper_base(ps, &sid, tamper, mis);
  ok = ok && suite_tamper_kos(ps, &sid, tamper, mis);
  ok = ok && suite_tamper_la_and_bucket(ps, &sid, tamper, mis);
  ok = ok && suite_tamper_garble_eval_io(ps, &sid, tamper, mis);
  party_free(&ps[0]);
  party_free(&ps[1]);
  return ok;
}

static int suite_path(char *buf, size_t cap, const char *dir, const char *rel) {
  int n = snprintf(buf, cap, "%s/%s", dir, rel);
  return n > 0 && (size_t)n < cap;
}

static int cmd_suite(int argc, char **argv) {
  const char *wasm_path;
  const char *dir = ".";
  int full_baseot = 0;
  size_t wasm_len = 0;
  unsigned char *wasm;
  uint32_t honest = 0u;
  uint32_t tamper = 0u;
  uint32_t mis = 0u;
  char pbuf[512];
  uint8_t v_lo[4] = {1u, 0u, 1u, 0u};
  uint8_t v_hi[4] = {1u, 1u, 0u, 1u};
  uint8_t v_all[4] = {1u, 1u, 1u, 1u};
  uint8_t l_both[2] = {1u, 1u};
  uint8_t l_one[2] = {1u, 0u};
  uint64_t b_s1[2] = {2u, 1u};
  uint64_t b_nosale[2] = {2u, 1u};
  uint64_t b_fp[2] = {5u, 9u};
  uint64_t b_tie[2] = {7u, 7u};
  uint64_t b_sp_res[2] = {10u, 1u};
  uint64_t b_sp_sec[2] = {6u, 12u};
  int ok = 1;
  int ai;
  if (argc < 3) {
    fprintf(stderr, "wrktool: usage: suite WRK_WASM [--full-baseot] [--dir DIR]\n");
    return 1;
  }
  wasm_path = argv[2];
  for (ai = 3; ai < argc; ai++) {
    if (strcmp(argv[ai], "--full-baseot") == 0) {
      full_baseot = 1;
      continue;
    }
    if (strcmp(argv[ai], "--dir") == 0 && ai + 1 < argc) {
      dir = argv[++ai];
      continue;
    }
    fprintf(stderr, "wrktool: unknown suite option %s\n", argv[ai]);
    return 1;
  }
  wasm = read_all(wasm_path, &wasm_len);
  WrkParty shared[4];
  uint32_t loaded = 0u;
  uint32_t si;
  Seed8 base_sd = {{0x53554954u, 0x1111u, 0x2222u, 0x3333u, 0x4444u, 0x5555u, 0x6666u, 0x7777u}};
  Blk128 base_sid = {{0x53455455u, 0x01010101u, 0x02020202u, 0x03030303u}};
  if (wasm == NULL) {
    fprintf(stderr, "wrktool: cannot read %s\n", wasm_path);
    return 1;
  }
  for (si = 0; ok && !full_baseot && si < 4u; si++) {
    Seed8 sd = base_sd;
    sd.w[0] ^= si;
    sd.w[7] ^= 0x57524b00u + si;
    ok = party_load(&shared[si], wasm, wasm_len, si, 4u);
    loaded += ok ? 1u : 0u;
    ok = ok && (call_init(&shared[si], &sd, &base_sid, si, 4u) == WRK_OK);
  }
  ok = ok && (full_baseot || run_base_ot_stage(shared, 4u, &base_sid, 0));
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/tally4.txt") && suite_tally_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 4u, 3u, v_lo, full_baseot, 1u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/tally4.txt") && suite_tally_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 4u, 3u, v_hi, full_baseot, 2u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/tally-frozen.txt") && suite_tally_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 4u, 5u, v_all, full_baseot, 3u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/single-fp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 2u, 0, 1u, 2u, 2u, 1u, l_both, b_s1, full_baseot, 4u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/small2-fp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 3u, 0, 3u, 2u, 4u, 1u, l_both, b_nosale, full_baseot, 5u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/small2-fp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 3u, 0, 3u, 2u, 4u, 1u, l_both, b_fp, full_baseot, 6u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/small2-fp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 3u, 0, 3u, 2u, 4u, 1u, l_both, b_tie, full_baseot, 7u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/small2-sp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 4u, 1, 3u, 2u, 4u, 1u, l_one, b_sp_res, full_baseot, 8u, &honest, &mis);
  ok = ok && suite_path(pbuf, sizeof pbuf, dir, "test/bristol/small2-sp.txt") && suite_auction_case(full_baseot ? NULL : shared, wasm, wasm_len, pbuf, 4u, 1, 3u, 2u, 4u, 1u, l_both, b_sp_sec, full_baseot, 9u, &honest, &mis);
  for (si = 0; si < loaded; si++)
    party_free(&shared[si]);
  ok = ok && run_tamper_suite(wasm, wasm_len, &tamper, &mis);
  free(wasm);
  printf("wrk suite: %u honest, %u tamper, %u mismatches\n", honest, tamper, mis);
  return (ok && mis == 0u) ? 0 : 1;
}


/* ---- Subcommand: baseot-fixture (S14c test-only fixture generator) ---- */

static int write_botf_file(const char *prefix, const WrkParty *p, const Blk128 *sid) {
  char path[512];
  size_t body_slots = (size_t)(p->n - 1u) * (size_t)WRK_KAPPA;
  size_t total_len = (size_t)WRK_BOTF_HDR_BYTES + body_slots * 48u;
  unsigned char *buf;
  unsigned char *cur;
  FILE *f;
  size_t wrote;
  int closed;
  uint32_t peer;
  uint32_t c;
  uint32_t k;
  int nwr = snprintf(path, sizeof path, "%s-p%u.bin", prefix, (unsigned)p->me);
  if (nwr <= 0 || (size_t)nwr >= sizeof path)
    return 0;
  buf = malloc(total_len);
  if (buf == NULL)
    return 0;
  cur = buf;
  wrk_put_le32(cur, WRK_BOTF_MAGIC); cur += 4;
  wrk_put_le32(cur, WRK_BOTF_VER); cur += 4;
  wrk_put_le32(cur, p->me); cur += 4;
  wrk_put_le32(cur, p->n); cur += 4;
  for (k = 0; k < 4u; k++) { wrk_put_le32(cur, sid->w[k]); cur += 4; }
  for (k = 0; k < 4u; k++) { wrk_put_le32(cur, p->delta.w[k]); cur += 4; }
  for (peer = 0; peer < p->n; peer++) {
    if (peer == p->me)
      continue;
    for (c = 0; c < WRK_KAPPA; c++) {
      for (k = 0; k < 4u; k++) { wrk_put_le32(cur, p->ot_k0[peer][c].w[k]); cur += 4; }
      for (k = 0; k < 4u; k++) { wrk_put_le32(cur, p->ot_k1[peer][c].w[k]); cur += 4; }
      for (k = 0; k < 4u; k++) { wrk_put_le32(cur, p->ot_kd[peer][c].w[k]); cur += 4; }
    }
  }
  f = fopen(path, "wb");
  if (f == NULL) {
    wrk_zero(buf, total_len);
    free(buf);
    return 0;
  }
  wrote = fwrite(buf, 1u, total_len, f);
  closed = fclose(f);
  wrk_zero(buf, total_len);
  free(buf);
  return wrote == total_len && closed == 0;
}

static void print_seed_hex(const Seed8 *s) {
  uint32_t b;
  for (b = 0; b < 32u; b++)
    printf("%02x", (unsigned)((s->w[b / 4u] >> (8u * (b % 4u))) & 0xffu));
}

typedef struct {
  uint32_t n;
  Blk128 sid;
  Seed8 master;
  const char *prefix;
  int has_n;
  int has_sid;
  int has_seed;
  int has_prefix;
} BotfArgs;

static int parse_botf_pair(const char *flag, const char *val, BotfArgs *a) {
  if (strcmp(flag, "--n") == 0) {
    a->has_n = parse_u32_str(val, &a->n) && a->n >= 2u && a->n <= WRK_N_MAX;
    return a->has_n;
  }
  if (strcmp(flag, "--sid") == 0) {
    a->has_sid = parse_blk_hex_exact(val, &a->sid);
    return a->has_sid;
  }
  if (strcmp(flag, "--seed") == 0) {
    a->has_seed = parse_seed_hex_exact(val, &a->master);
    return a->has_seed;
  }
  if (strcmp(flag, "--out-prefix") == 0 && val[0] != '\0') {
    a->prefix = val;
    a->has_prefix = 1;
    return 1;
  }
  return 0;
}

static int cmd_baseot_fixture(int argc, char **argv) {
  BotfArgs a;
  unsigned char *wasm = NULL;
  size_t wasm_len = 0;
  WrkParty ps[WRK_N_MAX];
  Seed8 seeds[WRK_N_MAX];
  uint32_t loaded = 0u;
  uint32_t i;
  int ok = 1;
  int argi;
  memset(&a, 0, sizeof a);
  memset(ps, 0, sizeof ps);
  memset(seeds, 0, sizeof seeds);
  if (argc < 11) {
    fprintf(stderr, "wrktool: usage: wrktool baseot-fixture WRK_WASM --n N --sid HEX --seed HEX --out-prefix PREFIX\n");
    return 1;
  }
  for (argi = 3; argi + 1 < argc; argi += 2) {
    if (!parse_botf_pair(argv[argi], argv[argi + 1], &a))
      ok = 0;
  }
  if (!ok || argi != argc || !a.has_n || !a.has_sid || !a.has_seed || !a.has_prefix) {
    fprintf(stderr, "wrktool: bad baseot-fixture arguments\n");
    return 1;
  }
  wasm = read_all(argv[2], &wasm_len);
  if (wasm == NULL) {
    fprintf(stderr, "wrktool: cannot read %s\n", argv[2]);
    return 1;
  }
  for (i = 0; ok && i < a.n; i++) {
    seeds[i] = a.master;
    seeds[i].w[0] ^= i;
    seeds[i].w[7] ^= 0x57524b00u + i;
    ok = party_load(&ps[i], wasm, wasm_len, i, a.n);
    loaded += ok ? 1u : 0u;
    ok = ok && (call_init(&ps[i], &seeds[i], &a.sid, i, a.n) == WRK_OK);
  }
  ok = ok && run_base_ot_stage(ps, a.n, &a.sid, 1);
  for (i = 0; ok && i < a.n; i++)
    ok = write_botf_file(a.prefix, &ps[i], &a.sid);
  for (i = 0; ok && i < a.n; i++) {
    printf("p%u ", (unsigned)i);
    print_seed_hex(&seeds[i]);
    printf("\n");
  }
  for (i = 0; i < loaded; i++)
    party_free(&ps[i]);
  wrk_zero(seeds, sizeof seeds);
  wrk_zero(&a.master, sizeof a.master);
  free(wasm);
  if (!ok) {
    fprintf(stderr, "wrktool: baseot-fixture failed\n");
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "wrktool: usage: wrktool <kat|run|suite|baseot-fixture> ...\n");
    return 1;
  }
  if (strcmp(argv[1], "kat") == 0 && argc == 3)
    return cmd_kat(argv[2]);
  if (strcmp(argv[1], "run") == 0)
    return cmd_run(argc, argv);
  if (strcmp(argv[1], "suite") == 0)
    return cmd_suite(argc, argv);
  if (strcmp(argv[1], "baseot-fixture") == 0)
    return cmd_baseot_fixture(argc, argv);
  fprintf(stderr, "wrktool: bad subcommand or arguments\n");
  return 1;
}
