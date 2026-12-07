/* wrk_common.c: Shared WRK host slot marshalling, Wasm wrappers, and Bristol
 * parser extracted from test/wrktool.c.
 * Zero crypto in C; zero platform feature macros; zero mutable globals.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wrk_common.h"

void wrk_zero(void *ptr, size_t len) {
  volatile unsigned char *p = (volatile unsigned char *)ptr;
  while (len > 0u) {
    *p++ = 0u;
    len--;
  }
}

void wrk_put_le16(unsigned char *p, uint16_t v) {
  p[0] = (unsigned char)(v & 0xffu);
  p[1] = (unsigned char)((v >> 8u) & 0xffu);
}

void wrk_put_le32(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)(v & 0xffu);
  p[1] = (unsigned char)((v >> 8u) & 0xffu);
  p[2] = (unsigned char)((v >> 16u) & 0xffu);
  p[3] = (unsigned char)((v >> 24u) & 0xffu);
}

void wrk_put_le64(unsigned char *p, uint64_t v) {
  wrk_put_le32(p, (uint32_t)(v & 0xffffffffu));
  wrk_put_le32(p + 4, (uint32_t)(v >> 32u));
}

uint16_t wrk_get_le16(const unsigned char *p) {
  return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

uint32_t wrk_get_le32(const unsigned char *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
         ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

uint64_t wrk_get_le64(const unsigned char *p) {
  uint64_t lo = (uint64_t)wrk_get_le32(p);
  uint64_t hi = (uint64_t)wrk_get_le32(p + 4);
  return lo | (hi << 32u);
}

/* ---- File and hex utilities ---- */

unsigned char *read_all(const char *path, size_t *out_len) {
  FILE *f = fopen(path, "rb");
  long n = -1;
  unsigned char *buf = NULL;
  *out_len = 0;
  if (f == NULL)
    return NULL;
  n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  buf = (n > 0 && fseek(f, 0, SEEK_SET) == 0) ? malloc((size_t)n) : NULL;
  *out_len = (buf != NULL && fread(buf, 1, (size_t)n, f) == (size_t)n) ? (size_t)n : 0;
  fclose(f);
  return *out_len > 0 ? buf : (free(buf), (unsigned char *)NULL);
}

int hex_nibble(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F')
    return 10 + (c - 'A');
  return -1;
}

int parse_seed_hex(const char *s, Seed8 *out) {
  size_t len = strlen(s);
  uint32_t i;
  memset(out, 0, sizeof *out);
  if (len == 0 || len > 64 || (len & 1u) != 0)
    return 0;
  for (i = 0; i < (uint32_t)(len / 2); i++) {
    int hi = hex_nibble(s[2 * i]);
    int lo = hex_nibble(s[2 * i + 1]);
    uint32_t byte_val;
    if (hi < 0 || lo < 0)
      return 0;
    byte_val = (uint32_t)((hi << 4) | lo);
    out->w[i / 4u] |= byte_val << (8u * (i % 4u));
  }
  return 1;
}

int parse_u32_str(const char *s, uint32_t *out) {
  char *end = NULL;
  unsigned long v;
  if (s == NULL || s[0] < '0' || s[0] > '9')
    return 0;
  v = strtoul(s, &end, 10);
  if (end == s || *end != '\0' || v > 0xfffffffful)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

int blk_eq(Blk128 a, Blk128 b) {
  return a.w[0] == b.w[0] && a.w[1] == b.w[1] && a.w[2] == b.w[2] && a.w[3] == b.w[3];
}

uint32_t blk_bit(Blk128 b, uint32_t idx) {
  return (b.w[idx >> 5u] >> (idx & 31u)) & 1u;
}

void blk_zero(Blk128 *b) {
  memset(b, 0, sizeof *b);
}

/* ---- Slot serialization helpers ---- */

void sc_begin(SlotCur *c, Engine *e) {
  memset(e->memory, 0, (size_t)e->memory_size);
  c->e = e;
  c->pos = WRK_SLOTS_BASE;
  c->ok = 1;
}

void sc_put_u32(SlotCur *c, uint32_t v) {
  c->ok = c->ok && engine_put_word(c->e, c->pos, (uint64_t)v);
  c->pos += 8u;
}

void sc_put_blk(SlotCur *c, const Blk128 *b) {
  uint32_t i;
  for (i = 0; i < 4u; i++)
    sc_put_u32(c, b->w[i]);
}

void sc_put_pblks(SlotCur *c, const PeerBlks *p) {
  uint32_t i;
  for (i = 0; i < WRK_N_MAX; i++)
    sc_put_blk(c, &p->b[i]);
}

void sc_put_pbits(SlotCur *c, const PeerBits *p) {
  uint32_t i;
  for (i = 0; i < WRK_N_MAX; i++)
    sc_put_u32(c, p->bit[i]);
}

void sc_put_abit(SlotCur *c, const ABit *a) {
  sc_put_u32(c, a->bit);
  sc_put_pblks(c, &a->mac);
  sc_put_pblks(c, &a->key);
}

void sc_put_atriple(SlotCur *c, const ATriple *t) {
  sc_put_abit(c, &t->x);
  sc_put_abit(c, &t->y);
  sc_put_abit(c, &t->z);
}

void sc_put_grow(SlotCur *c, const GarbRow *r) {
  sc_put_u32(c, r->bit);
  sc_put_blk(c, &r->mac0);
  sc_put_pblks(c, &r->slots);
}

void sc_put_wire(SlotCur *c, const WrkWire *w) {
  sc_put_abit(c, &w->mask);
  sc_put_blk(c, &w->label0);
  sc_put_u32(c, w->hat);
  sc_put_pblks(c, &w->active);
}

void sc_put_fe(SlotCur *c, const Fe256 *f) {
  uint32_t i;
  for (i = 0; i < 8u; i++)
    sc_put_u32(c, f->w[i]);
}

void sc_put_pt1(SlotCur *c, const Pt1 *p) {
  sc_put_fe(c, &p->x);
  sc_put_fe(c, &p->y);
}

void sc_put_seed(SlotCur *c, const Seed8 *s) {
  uint32_t i;
  for (i = 0; i < 8u; i++)
    sc_put_u32(c, s->w[i]);
}

void sc_put_w32(SlotCur *c, const Word32 *m) {
  uint32_t i;
  for (i = 0; i < 32u; i++)
    sc_put_u32(c, m->m[i]);
}

int sc_call_img(SlotCur *c, unsigned func) {
  uint64_t status = 1u;
  EngineResult r;
  if (!c->ok)
    return 0;
  r = engine_call(c->e, func, NULL, 0u, &status);
  c->ok = (r == ENGINE_OK && status == 0u);
  return c->ok;
}

int sc_call_out(SlotCur *c, unsigned func, uint64_t *out, unsigned nout) {
  uint64_t status = 1u;
  EngineResult r;
  unsigned i;
  if (!c->ok)
    return 0;
  r = engine_call(c->e, func, NULL, 0u, &status);
  c->ok = (r == ENGINE_OK && status == 0u);
  for (i = 0; c->ok && i < nout; i++)
    c->ok = engine_word(c->e, (uint64_t)i * 8u, &out[i]);
  return c->ok;
}

uint32_t sc_get_u32(SlotCur *c) {
  uint64_t v = 0u;
  c->ok = c->ok && engine_word(c->e, c->pos, &v);
  c->pos += 8u;
  return (uint32_t)v;
}

void sc_get_blk(SlotCur *c, Blk128 *b) {
  uint32_t i;
  for (i = 0; i < 4u; i++)
    b->w[i] = sc_get_u32(c);
}

void sc_get_pblks(SlotCur *c, PeerBlks *p) {
  uint32_t i;
  for (i = 0; i < WRK_N_MAX; i++)
    sc_get_blk(c, &p->b[i]);
}

void sc_get_abit(SlotCur *c, ABit *a) {
  a->bit = sc_get_u32(c);
  sc_get_pblks(c, &a->mac);
  sc_get_pblks(c, &a->key);
}

void sc_get_atriple(SlotCur *c, ATriple *t) {
  sc_get_abit(c, &t->x);
  sc_get_abit(c, &t->y);
  sc_get_abit(c, &t->z);
}

void sc_get_grow(SlotCur *c, GarbRow *r) {
  r->bit = sc_get_u32(c);
  sc_get_blk(c, &r->mac0);
  sc_get_pblks(c, &r->slots);
}

void sc_get_ggate(SlotCur *c, GarbGate *g) {
  uint32_t i;
  for (i = 0; i < 4u; i++)
    sc_get_grow(c, &g->row[i]);
}

void sc_get_wire(SlotCur *c, WrkWire *w) {
  sc_get_abit(c, &w->mask);
  sc_get_blk(c, &w->label0);
  w->hat = sc_get_u32(c);
  sc_get_pblks(c, &w->active);
}

void sc_get_fe(SlotCur *c, Fe256 *f) {
  uint32_t i;
  for (i = 0; i < 8u; i++)
    f->w[i] = sc_get_u32(c);
}

void sc_get_pt1(SlotCur *c, Pt1 *p) {
  sc_get_fe(c, &p->x);
  sc_get_fe(c, &p->y);
}

void sc_get_seed(SlotCur *c, Seed8 *s) {
  uint32_t i;
  for (i = 0; i < 8u; i++)
    s->w[i] = sc_get_u32(c);
}

void sc_get_w32(SlotCur *c, Word32 *m) {
  uint32_t i;
  for (i = 0; i < 32u; i++)
    m->m[i] = sc_get_u32(c);
}

/* ---- Module loading and export binding ---- */

int bind_fns(const Engine *e, WrkFns *f) {
  int ok = 1;
  ok = ok && engine_find(e, "wrkInit", &f->init);
  ok = ok && engine_find(e, "wrkBaseOtRecv", &f->base_ot_recv);
  ok = ok && engine_find(e, "wrkBaseOtSend", &f->base_ot_send);
  ok = ok && engine_find(e, "wrkOtExtRecvCol", &f->ot_ext_recv_col);
  ok = ok && engine_find(e, "wrkOtExtSendCol", &f->ot_ext_send_col);
  ok = ok && engine_find(e, "wrkOtExtRecvCol4", &f->ot_ext_recv_col4);
  ok = ok && engine_find(e, "wrkOtExtSendCol4", &f->ot_ext_send_col4);
  ok = ok && engine_find(e, "wrkTranspose32", &f->transpose32);
  ok = ok && engine_find(e, "wrkGf128Mul", &f->gf128_mul);
  ok = ok && engine_find(e, "wrkOtCheckStep", &f->ot_check_step);
  ok = ok && engine_find(e, "wrkOtCheckVerify", &f->ot_check_verify);
  ok = ok && engine_find(e, "wrkOpenVerify", &f->open_verify);
  ok = ok && engine_find(e, "wrkHaAndSend", &f->ha_and_send);
  ok = ok && engine_find(e, "wrkHaAndRecv", &f->ha_and_recv);
  ok = ok && engine_find(e, "wrkHaAndCombine", &f->ha_and_combine);
  ok = ok && engine_find(e, "wrkLaComputeL", &f->la_compute_l);
  ok = ok && engine_find(e, "wrkLaCheckSend", &f->la_check_send);
  ok = ok && engine_find(e, "wrkLaCheckRecv", &f->la_check_recv);
  ok = ok && engine_find(e, "wrkLaCombinePhi", &f->la_combine_phi);
  ok = ok && engine_find(e, "wrkCommit", &f->commit);
  ok = ok && engine_find(e, "wrkLaVerify", &f->la_verify);
  ok = ok && engine_find(e, "wrkCoinCombine", &f->coin_combine);
  ok = ok && engine_find(e, "wrkBucketStep", &f->bucket_step);
  ok = ok && engine_find(e, "wrkABitXor", &f->abit_xor);
  ok = ok && engine_find(e, "wrkABitXorConst", &f->abit_xor_const);
  ok = ok && engine_find(e, "wrkWireXor", &f->wire_xor);
  ok = ok && engine_find(e, "wrkWireInv", &f->wire_inv);
  ok = ok && engine_find(e, "wrkAndPrepare", &f->and_prepare);
  ok = ok && engine_find(e, "wrkGarbleAnd", &f->garble_and);
  ok = ok && engine_find(e, "wrkEvalAnd", &f->eval_and);
  ok = ok && engine_find(e, "wrkInputMask", &f->input_mask);
  ok = ok && engine_find(e, "wrkInputLabel", &f->input_label);
  ok = ok && engine_find(e, "wrkOutputDecode", &f->output_decode);
  ok = ok && engine_find(e, "wrkSampleBlock", &f->sample_block);
  return ok;
}


int parse_seed_hex_exact(const char *s, Seed8 *out) {
  if (s == NULL || strlen(s) != 64u)
    return 0;
  return parse_seed_hex(s, out);
}

int parse_blk_hex_exact(const char *s, Blk128 *out) {
  uint32_t i;
  memset(out, 0, sizeof *out);
  if (s == NULL || strlen(s) != 32u)
    return 0;
  for (i = 0; i < 16u; i++) {
    int hi = hex_nibble(s[2u * i]);
    int lo = hex_nibble(s[2u * i + 1u]);
    uint32_t byte_val;
    if (hi < 0 || lo < 0)
      return 0;
    byte_val = (uint32_t)((hi << 4) | lo);
    out->w[i / 4u] |= byte_val << (8u * (i % 4u));
  }
  return 1;
}

int party_load(WrkParty *p, const unsigned char *wasm, size_t len, uint32_t me, uint32_t n) {
  memset(p, 0, sizeof *p);
  p->me = me;
  p->n = n;
  if (engine_load(&p->eng, wasm, len, NULL) != ENGINE_OK)
    return 0;
  if (!bind_fns(&p->eng, &p->fn)) {
    party_free(p);
    return 0;
  }
  return 1;
}

void party_free(WrkParty *p) {
  if (p->abits != NULL)
    wrk_zero(p->abits, (size_t)p->nabits * sizeof(ABit));
  if (p->wires != NULL)
    wrk_zero(p->wires, (size_t)p->nwires * sizeof(WrkWire));
  if (p->eng.memory != NULL && p->eng.memory_size > 0u)
    wrk_zero(p->eng.memory, (size_t)p->eng.memory_size);
  free(p->abits);
  free(p->wires);
  engine_free(&p->eng);
  wrk_zero(p, sizeof *p);
}

void party_reset_run(WrkParty *p) {
  if (p->abits != NULL)
    wrk_zero(p->abits, (size_t)p->nabits * sizeof(ABit));
  if (p->wires != NULL)
    wrk_zero(p->wires, (size_t)p->nwires * sizeof(WrkWire));
  free(p->abits);
  free(p->wires);
  p->abits = NULL;
  p->nabits = 0u;
  p->wires = NULL;
  p->nwires = 0u;
}

/* ---- Thin Wasm entry wrappers ---- */

WrkCode call_init(WrkParty *p, const Seed8 *sd, const Blk128 *sid, uint32_t me, uint32_t n) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_seed(&c, sd);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  if (!sc_call_img(&c, p->fn.init))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, &p->delta);
  sc_get_fe(&c, &p->a_sec);
  sc_get_pt1(&c, &p->a_pub);
  sc_get_pt1(&c, &p->aa_pub);
  sc_get_seed(&c, &p->seed_ot);
  sc_get_seed(&c, &p->seed_pre);
  sc_get_seed(&c, &p->seed_garb);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_base_ot_recv(WrkParty *p, uint32_t phase, uint32_t late, const Seed8 *sd,
                                 const Blk128 *sid, uint32_t me, uint32_t n, uint32_t peer,
                                 uint32_t bit_idx, uint32_t choice, const Pt1 *peer_a,
                                 Pt1 *out_b, Blk128 *out_key) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_seed(&c, sd);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_u32(&c, bit_idx);
  sc_put_u32(&c, choice);
  sc_put_pt1(&c, peer_a);
  if (!sc_call_img(&c, p->fn.base_ot_recv))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_pt1(&c, out_b);
  sc_get_blk(&c, out_key);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_base_ot_send(WrkParty *p, uint32_t phase, uint32_t late, const Fe256 *a_sec,
                                 const Pt1 *a_pub, const Pt1 *aa_pub, const Blk128 *sid,
                                 uint32_t me, uint32_t n, uint32_t peer, uint32_t bit_idx,
                                 const Pt1 *peer_b, Blk128 *k0, Blk128 *k1) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_fe(&c, a_sec);
  sc_put_pt1(&c, a_pub);
  sc_put_pt1(&c, aa_pub);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_u32(&c, bit_idx);
  sc_put_pt1(&c, peer_b);
  if (!sc_call_img(&c, p->fn.base_ot_send))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, k0);
  sc_get_blk(&c, k1);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_ot_ext_recv_col(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                    uint32_t col, uint32_t chunk, const Blk128 *k0, const Blk128 *k1,
                                    const Blk128 *x_chunk, Blk128 *t_col, Blk128 *u_col) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, col);
  sc_put_u32(&c, chunk);
  sc_put_blk(&c, k0);
  sc_put_blk(&c, k1);
  sc_put_blk(&c, x_chunk);
  if (!sc_call_img(&c, p->fn.ot_ext_recv_col))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, t_col);
  sc_get_blk(&c, u_col);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_ot_ext_send_col(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                    uint32_t col, uint32_t chunk, uint32_t delta_bit,
                                    const Blk128 *k_delta, const Blk128 *u_col, Blk128 *q_col) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, col);
  sc_put_u32(&c, chunk);
  sc_put_u32(&c, delta_bit);
  sc_put_blk(&c, k_delta);
  sc_put_blk(&c, u_col);
  if (!sc_call_img(&c, p->fn.ot_ext_send_col))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, q_col);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_ot_ext_recv_col4(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                     uint32_t col, uint32_t grp, const Blk128 *k0, const Blk128 *k1,
                                     const Blk128 x[4], Blk128 t[4], Blk128 u[4]) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, col);
  sc_put_u32(&c, grp);
  sc_put_blk(&c, k0);
  sc_put_blk(&c, k1);
  for (i = 0; i < 4u; i++)
    sc_put_blk(&c, &x[i]);
  if (!sc_call_img(&c, p->fn.ot_ext_recv_col4))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  for (i = 0; i < 4u; i++)
    sc_get_blk(&c, &t[i]);
  for (i = 0; i < 4u; i++)
    sc_get_blk(&c, &u[i]);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_ot_ext_send_col4(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                     uint32_t col, uint32_t grp, uint32_t delta_bit,
                                     const Blk128 *k_delta, const Blk128 u[4], Blk128 q[4]) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, col);
  sc_put_u32(&c, grp);
  sc_put_u32(&c, delta_bit);
  sc_put_blk(&c, k_delta);
  for (i = 0; i < 4u; i++)
    sc_put_blk(&c, &u[i]);
  if (!sc_call_img(&c, p->fn.ot_ext_send_col4))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  for (i = 0; i < 4u; i++)
    sc_get_blk(&c, &q[i]);
  return c.ok ? code : WRK_ERR_ENGINE;
}

int call_transpose32(WrkParty *p, const Word32 *in, Word32 *out) {
  SlotCur c;
  sc_begin(&c, &p->eng);
  sc_put_w32(&c, in);
  if (!sc_call_img(&c, p->fn.transpose32))
    return 0;
  sc_get_w32(&c, out);
  return c.ok;
}

int call_gf128_mul(WrkParty *p, const Blk128 *a, const Blk128 *b, Blk128 *out) {
  SlotCur c;
  uint64_t words[5];
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_blk(&c, a);
  sc_put_blk(&c, b);
  if (!sc_call_out(&c, p->fn.gf128_mul, words, 5u) || words[0] != 0u)
    return 0;
  for (i = 0; i < 4u; i++)
    out->w[i] = (uint32_t)words[i + 1u];
  return 1;
}

WrkCode call_ot_check_step(WrkParty *p, const Blk128 *sid, const Blk128 *chi_seed,
                                  uint32_t batch_idx, uint32_t is_padding, uint32_t is_sender, uint32_t xbits4,
                                  const Blk128 *r0, const Blk128 *r1, const Blk128 *r2,
                                  const Blk128 *r3, const Blk128 *acc_x, const Blk128 *acc_tq,
                                  Blk128 *out_x, Blk128 *out_tq) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_blk(&c, sid);
  sc_put_blk(&c, chi_seed);
  sc_put_u32(&c, batch_idx);
  sc_put_u32(&c, is_padding);
  sc_put_u32(&c, is_sender);
  sc_put_u32(&c, xbits4);
  sc_put_blk(&c, r0);
  sc_put_blk(&c, r1);
  sc_put_blk(&c, r2);
  sc_put_blk(&c, r3);
  sc_put_blk(&c, acc_x);
  sc_put_blk(&c, acc_tq);
  if (!sc_call_img(&c, p->fn.ot_check_step))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, out_x);
  sc_get_blk(&c, out_tq);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_ot_check_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *delta,
                                    const Blk128 *acc_q, const Blk128 *x_hat, const Blk128 *t_hat) {
  SlotCur c;
  uint64_t out[1];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, delta);
  sc_put_blk(&c, acc_q);
  sc_put_blk(&c, x_hat);
  sc_put_blk(&c, t_hat);
  if (!sc_call_out(&c, p->fn.ot_check_verify, out, 1u))
    return WRK_ERR_ENGINE;
  return (WrkCode)out[0];
}

WrkCode call_open_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *delta,
                         const Blk128 *key_from_peer, uint32_t bit, const Blk128 *mac) {
  SlotCur c;
  uint64_t out[1];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, delta);
  sc_put_blk(&c, key_from_peer);
  sc_put_u32(&c, bit);
  sc_put_blk(&c, mac);
  if (!sc_call_out(&c, p->fn.open_verify, out, 1u))
    return WRK_ERR_ENGINE;
  return (WrkCode)out[0];
}

WrkCode call_ha_and_send(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t tix,
                                uint32_t me, uint32_t n, uint32_t peer, const Blk128 *delta,
                                uint32_t y_bit, const Blk128 *key_x, uint32_t *s_bit, uint32_t *d_bit) {
  SlotCur c;
  uint64_t out[4];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, tix);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_blk(&c, delta);
  sc_put_u32(&c, y_bit);
  sc_put_blk(&c, key_x);
  if (!sc_call_out(&c, p->fn.ha_and_send, out, 4u) || out[0] != 0u)
    return WRK_ERR_ENGINE;
  *s_bit = (uint32_t)out[2];
  *d_bit = (uint32_t)out[3];
  return (WrkCode)out[1];
}

WrkCode call_ha_and_recv(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                uint32_t tix, uint32_t me, uint32_t n, uint32_t peer,
                                uint32_t x_bit, const Blk128 *mac_x, uint32_t d_bit, uint32_t *t_bit) {
  SlotCur c;
  uint64_t out[3];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, tix);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_u32(&c, x_bit);
  sc_put_blk(&c, mac_x);
  sc_put_u32(&c, d_bit);
  if (!sc_call_out(&c, p->fn.ha_and_recv, out, 3u) || out[0] != 0u)
    return WRK_ERR_ENGINE;
  *t_bit = (uint32_t)out[2];
  return (WrkCode)out[1];
}

WrkCode call_ha_and_combine(WrkParty *p, uint32_t me, uint32_t n, uint32_t x_bit,
                                   uint32_t y_bit, uint32_t r_bit, const PeerBits *s_bits,
                                   const PeerBits *t_bits, uint32_t *z_bit, uint32_t *e_bit) {
  SlotCur c;
  uint64_t out[4];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, x_bit);
  sc_put_u32(&c, y_bit);
  sc_put_u32(&c, r_bit);
  sc_put_pbits(&c, s_bits);
  sc_put_pbits(&c, t_bits);
  if (!sc_call_out(&c, p->fn.ha_and_combine, out, 4u) || out[0] != 0u)
    return WRK_ERR_ENGINE;
  *z_bit = (uint32_t)out[2];
  *e_bit = (uint32_t)out[3];
  return (WrkCode)out[1];
}

WrkCode call_la_compute_l(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                                 const ABit *ab, Blk128 *out_l) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_u32(&c, ab->bit);
  sc_put_pblks(&c, &ab->mac);
  sc_put_pblks(&c, &ab->key);
  if (!sc_call_img(&c, p->fn.la_compute_l))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, out_l);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_la_check_send(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t tix,
                                  uint32_t me, uint32_t n, uint32_t peer, const Blk128 *delta,
                                  const Blk128 *ly, const Blk128 *key_x, Blk128 *s_blk, Blk128 *d_blk) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, tix);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_blk(&c, delta);
  sc_put_blk(&c, ly);
  sc_put_blk(&c, key_x);
  if (!sc_call_img(&c, p->fn.la_check_send))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, s_blk);
  sc_get_blk(&c, d_blk);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_la_check_recv(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                  uint32_t tix, uint32_t me, uint32_t n, uint32_t peer,
                                  uint32_t x_bit, const Blk128 *mac_x, const Blk128 *d_blk,
                                  Blk128 *t_blk) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, tix);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, peer);
  sc_put_u32(&c, x_bit);
  sc_put_blk(&c, mac_x);
  sc_put_blk(&c, d_blk);
  if (!sc_call_img(&c, p->fn.la_check_recv))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, t_blk);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_la_combine_phi(WrkParty *p, uint32_t me, uint32_t n, uint32_t x_bit,
                                   const Blk128 *lz, const Blk128 *ly, const PeerBlks *s_blks,
                                   const PeerBlks *t_blks, Blk128 *out_phi) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, x_bit);
  sc_put_blk(&c, lz);
  sc_put_blk(&c, ly);
  sc_put_pblks(&c, s_blks);
  sc_put_pblks(&c, t_blks);
  if (!sc_call_img(&c, p->fn.la_combine_phi))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, out_phi);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_commit(WrkParty *p, const Blk128 *sid, uint32_t kind, uint32_t idx,
                           uint32_t party, const Blk128 *val, Blk128 *c0, Blk128 *c1) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, kind);
  sc_put_u32(&c, idx);
  sc_put_u32(&c, party);
  sc_put_blk(&c, val);
  if (!sc_call_img(&c, p->fn.commit))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, c0);
  sc_get_blk(&c, c1);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_la_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                              uint32_t tix, uint32_t n, const PeerBlks *c0s, const PeerBlks *c1s,
                              const PeerBlks *phis) {
  SlotCur c;
  uint64_t out[1];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, tix);
  sc_put_u32(&c, n);
  sc_put_pblks(&c, c0s);
  sc_put_pblks(&c, c1s);
  sc_put_pblks(&c, phis);
  if (!sc_call_out(&c, p->fn.la_verify, out, 1u))
    return WRK_ERR_ENGINE;
  return (WrkCode)out[0];
}

WrkCode call_coin_combine(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                 uint32_t idx, uint32_t n, const PeerBlks *c0s, const PeerBlks *c1s,
                                 const PeerBlks *rhos, Blk128 *out_rho) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, idx);
  sc_put_u32(&c, n);
  sc_put_pblks(&c, c0s);
  sc_put_pblks(&c, c1s);
  sc_put_pblks(&c, rhos);
  if (!sc_call_img(&c, p->fn.coin_combine))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, out_rho);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_bucket_step(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                                const Blk128 *delta, const ATriple *acc, const ATriple *nxt,
                                const PeerBits *open_bits, const PeerBlks *open_macs, ATriple *out) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_atriple(&c, acc);
  sc_put_atriple(&c, nxt);
  sc_put_pbits(&c, open_bits);
  sc_put_pblks(&c, open_macs);
  if (!sc_call_img(&c, p->fn.bucket_step))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_atriple(&c, out);
  return c.ok ? code : WRK_ERR_ENGINE;
}

int call_abit_xor(WrkParty *p, const ABit *a, const ABit *b, ABit *out) {
  SlotCur c;
  sc_begin(&c, &p->eng);
  sc_put_abit(&c, a);
  sc_put_abit(&c, b);
  if (!sc_call_img(&c, p->fn.abit_xor))
    return 0;
  sc_get_abit(&c, out);
  return c.ok;
}

WrkCode call_abit_xor_const(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                                   uint32_t cbit, const ABit *a, ABit *out) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_u32(&c, cbit);
  sc_put_abit(&c, a);
  if (!sc_call_img(&c, p->fn.abit_xor_const))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_abit(&c, out);
  return c.ok ? code : WRK_ERR_ENGINE;
}

int call_wire_xor(WrkParty *p, const WrkWire *u, const WrkWire *v, WrkWire *out) {
  SlotCur c;
  sc_begin(&c, &p->eng);
  sc_put_wire(&c, u);
  sc_put_wire(&c, v);
  if (!sc_call_img(&c, p->fn.wire_xor))
    return 0;
  sc_get_wire(&c, out);
  return c.ok;
}

WrkCode call_wire_inv(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                             const WrkWire *u, WrkWire *out) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_wire(&c, u);
  if (!sc_call_img(&c, p->fn.wire_inv))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_wire(&c, out);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_and_prepare(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                                const Blk128 *delta, const ABit *lam_u, const ABit *lam_v,
                                const ABit *lam_w, const ATriple *tri, const PeerBits *d_bits,
                                const PeerBits *e_bits, const PeerBlks *d_macs,
                                const PeerBlks *e_macs, ABit out_r[4]) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_abit(&c, lam_u);
  sc_put_abit(&c, lam_v);
  sc_put_abit(&c, lam_w);
  sc_put_atriple(&c, tri);
  sc_put_pbits(&c, d_bits);
  sc_put_pbits(&c, e_bits);
  sc_put_pblks(&c, d_macs);
  sc_put_pblks(&c, e_macs);
  if (!sc_call_img(&c, p->fn.and_prepare))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  for (i = 0; i < 4u; i++)
    sc_get_abit(&c, &out_r[i]);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_garble_and(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t me,
                               uint32_t n, uint32_t and_idx, const Blk128 *delta,
                               const Blk128 *lu0, const Blk128 *lv0, const Blk128 *lw0,
                               const ABit r[4], GarbGate *out_gate) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_u32(&c, and_idx);
  sc_put_blk(&c, delta);
  sc_put_blk(&c, lu0);
  sc_put_blk(&c, lv0);
  sc_put_blk(&c, lw0);
  for (i = 0; i < 4u; i++)
    sc_put_abit(&c, &r[i]);
  if (!sc_call_img(&c, p->fn.garble_and))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_ggate(&c, out_gate);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_eval_and(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                             uint32_t n, uint32_t and_idx, const Blk128 *delta0, uint32_t u_hat,
                             uint32_t v_hat, const PeerBlks *lu, const PeerBlks *lv,
                             const ABit *r_pq, const GarbRow rows[7], uint32_t *w_hat,
                             PeerBlks *lw) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_blk(&c, sid);
  sc_put_u32(&c, n);
  sc_put_u32(&c, and_idx);
  sc_put_blk(&c, delta0);
  sc_put_u32(&c, u_hat);
  sc_put_u32(&c, v_hat);
  sc_put_pblks(&c, lu);
  sc_put_pblks(&c, lv);
  sc_put_abit(&c, r_pq);
  for (i = 0; i < 7u; i++)
    sc_put_grow(&c, &rows[i]);
  if (!sc_call_img(&c, p->fn.eval_and))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  *w_hat = sc_get_u32(&c);
  sc_get_pblks(&c, lw);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_input_mask(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                               const Blk128 *delta, const ABit *lam, uint32_t x_bit,
                               const PeerBits *pbits, const PeerBlks *pmacs, uint32_t *x_hat) {
  SlotCur c;
  uint64_t out[3];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_abit(&c, lam);
  sc_put_u32(&c, x_bit);
  sc_put_pbits(&c, pbits);
  sc_put_pblks(&c, pmacs);
  if (!sc_call_out(&c, p->fn.input_mask, out, 3u) || out[0] != 0u)
    return WRK_ERR_ENGINE;
  *x_hat = (uint32_t)out[2];
  return (WrkCode)out[1];
}

WrkCode call_input_label(WrkParty *p, uint32_t phase, uint32_t me, uint32_t n,
                                const Blk128 *delta, const Blk128 *l0, uint32_t x_hat,
                                Blk128 *active) {
  SlotCur c;
  WrkCode code;
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, me);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta);
  sc_put_blk(&c, l0);
  sc_put_u32(&c, x_hat);
  if (!sc_call_img(&c, p->fn.input_label))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  sc_get_blk(&c, active);
  return c.ok ? code : WRK_ERR_ENGINE;
}

WrkCode call_output_decode(WrkParty *p, uint32_t phase, uint32_t late, uint32_t n,
                                  const Blk128 *delta0, const ABit *lam, uint32_t w_hat,
                                  const PeerBits *pbits, const PeerBlks *pmacs, uint32_t *out_bit) {
  SlotCur c;
  uint64_t out[3];
  sc_begin(&c, &p->eng);
  sc_put_u32(&c, phase);
  sc_put_u32(&c, late);
  sc_put_u32(&c, n);
  sc_put_blk(&c, delta0);
  sc_put_abit(&c, lam);
  sc_put_u32(&c, w_hat);
  sc_put_pbits(&c, pbits);
  sc_put_pblks(&c, pmacs);
  if (!sc_call_out(&c, p->fn.output_decode, out, 3u) || out[0] != 0u)
    return WRK_ERR_ENGINE;
  *out_bit = (uint32_t)out[2];
  return (WrkCode)out[1];
}

WrkCode call_sample_block(WrkParty *p, const Seed8 *sd, uint32_t tg, uint32_t ix,
                                 Blk128 out[4]) {
  SlotCur c;
  WrkCode code;
  uint32_t i;
  sc_begin(&c, &p->eng);
  sc_put_seed(&c, sd);
  sc_put_u32(&c, tg);
  sc_put_u32(&c, ix);
  if (!sc_call_img(&c, p->fn.sample_block))
    return WRK_ERR_ENGINE;
  code = (WrkCode)sc_get_u32(&c);
  for (i = 0; i < 4u; i++)
    sc_get_blk(&c, &out[i]);
  return c.ok ? code : WRK_ERR_ENGINE;
}

/* ---- Strict Bristol Fashion parser and clear simulator ---- */

static int next_line(const char **cur, const char *end, const char **line, size_t *len) {
  const char *p = *cur;
  const char *nl;
  if (p >= end)
    return 0;
  nl = memchr(p, '\n', (size_t)(end - p));
  *line = p;
  *len = nl != NULL ? (size_t)(nl - p) : (size_t)(end - p);
  *cur = nl != NULL ? nl + 1 : end;
  return 1;
}

static int take_tok_u32(const char **p, const char *end, uint32_t *out) {
  const char *s = *p;
  uint64_t val = 0u;
  while (s < end && *s == ' ')
    s++;
  if (s >= end || *s < '0' || *s > '9')
    return 0;
  while (s < end && *s >= '0' && *s <= '9') {
    val = val * 10u + (uint64_t)(*s - '0');
    if (val > 0xffffffffull)
      return 0;
    s++;
  }
  if (s < end && *s != ' ')
    return 0;
  *out = (uint32_t)val;
  *p = s;
  return 1;
}

static int parse_sum_line(const char *line, size_t len, uint32_t *sum_out) {
  const char *p = line;
  const char *end = line + len;
  uint32_t cnt = 0u;
  uint32_t i;
  uint64_t tot = 0u;
  if (!take_tok_u32(&p, end, &cnt) || cnt == 0u || cnt > WRK_WIRES_MAX)
    return 0;
  for (i = 0; i < cnt; i++) {
    uint32_t w = 0u;
    if (!take_tok_u32(&p, end, &w) || w == 0u)
      return 0;
    tot += w;
    if (tot > WRK_WIRES_MAX)
      return 0;
  }
  while (p < end && *p == ' ')
    p++;
  if (p != end)
    return 0;
  *sum_out = (uint32_t)tot;
  return 1;
}

static int parse_gate_op(const char *p, const char *end, uint32_t nin, BfOp *op) {
  size_t len;
  while (p < end && *p == ' ')
    p++;
  len = (size_t)(end - p);
  if (nin == 2u && len == 3u && memcmp(p, "AND", 3u) == 0) {
    *op = BF_AND;
    return 1;
  }
  if (nin == 2u && len == 3u && memcmp(p, "XOR", 3u) == 0) {
    *op = BF_XOR;
    return 1;
  }
  if (nin == 1u && len == 3u && memcmp(p, "INV", 3u) == 0) {
    *op = BF_INV;
    return 1;
  }
  return 0;
}

static int parse_gate_row(const char *line, size_t len, uint32_t want_out, BfGate *g) {
  const char *p = line;
  const char *end = line + len;
  uint32_t nin = 0u;
  uint32_t nout = 0u;
  uint32_t a = 0u;
  uint32_t b = 0u;
  uint32_t out = 0u;
  if (!take_tok_u32(&p, end, &nin) || !take_tok_u32(&p, end, &nout) || nout != 1u)
    return 0;
  if (!take_tok_u32(&p, end, &a))
    return 0;
  if (nin == 2u && !take_tok_u32(&p, end, &b))
    return 0;
  if (!take_tok_u32(&p, end, &out) || out != want_out)
    return 0;
  if (a >= out || (nin == 2u && b >= out))
    return 0;
  if (!parse_gate_op(p, end, nin, &g->op))
    return 0;
  g->a = a;
  g->b = nin == 2u ? b : 0u;
  g->out = out;
  return 1;
}

int bf_load(const char *path, BfCircuit *c) {
  size_t sz = 0;
  unsigned char *raw = read_all(path, &sz);
  const char *cur;
  const char *end;
  const char *line = NULL;
  size_t llen = 0;
  const char *p;
  uint32_t g;
  memset(c, 0, sizeof *c);
  if (raw == NULL)
    return 0;
  cur = (const char *)raw;
  end = cur + sz;
  if (!next_line(&cur, end, &line, &llen))
    return (free(raw), 0);
  p = line;
  if (!take_tok_u32(&p, line + llen, &c->num_gates) || !take_tok_u32(&p, line + llen, &c->num_wires) || p != line + llen)
    return (free(raw), 0);
  if (c->num_gates < 1u || c->num_gates > WRK_GATES_MAX)
    return (free(raw), 0);
  if (!next_line(&cur, end, &line, &llen) || !parse_sum_line(line, llen, &c->num_in))
    return (free(raw), 0);
  if (!next_line(&cur, end, &line, &llen) || !parse_sum_line(line, llen, &c->num_out))
    return (free(raw), 0);
  if (c->num_wires != c->num_in + c->num_gates || c->num_out > c->num_gates)
    return (free(raw), 0);
  if (!next_line(&cur, end, &line, &llen) || llen != 0u)
    return (free(raw), 0);
  c->gates = calloc(c->num_gates, sizeof *c->gates);
  if (c->gates == NULL)
    return (free(raw), 0);
  for (g = 0; g < c->num_gates; g++) {
    if (!next_line(&cur, end, &line, &llen) || !parse_gate_row(line, llen, c->num_in + g, &c->gates[g]))
      return (free(c->gates), c->gates = NULL, free(raw), 0);
    c->num_ands += c->gates[g].op == BF_AND ? 1u : 0u;
  }
  free(raw);
  return cur == end;
}

void bf_free(BfCircuit *c) {
  free(c->gates);
  memset(c, 0, sizeof *c);
}

/* ---- 128x128 tiled transpose via Wasm wrkTranspose32 ---- */

int transpose_128x128(WrkParty *p, const Blk128 cols[128], Blk128 rows[128]) {
  uint32_t cw;
  uint32_t rw;
  for (cw = 0; cw < 4u; cw++) {
    for (rw = 0; rw < 4u; rw++) {
      Word32 in_t;
      Word32 out_t;
      uint32_t k;
      for (k = 0; k < 32u; k++)
        in_t.m[k] = cols[cw * 32u + k].w[rw];
      if (!call_transpose32(p, &in_t, &out_t))
        return 0;
      for (k = 0; k < 32u; k++)
        rows[rw * 32u + k].w[cw] = out_t.m[k];
    }
  }
  return 1;
}

uint32_t x_bits4_at(const Blk128 *x_chunks, uint32_t row_base) {
  uint32_t ch = row_base >> 7u;
  uint32_t off = row_base & 127u;
  uint32_t w = x_chunks[ch].w[off >> 5u];
  return (w >> (off & 31u)) & 0xfu;
}

int wrk_coin_permute(WrkParty *p, const Blk128 *sid, const Blk128 *rho, uint32_t n_raw,
                     uint32_t *perm) {
  Blk128 rnd[4];
  Seed8 pseed;
  uint32_t k;
  memset(rnd, 0, sizeof rnd);
  for (k = 0; k < 4u; k++) {
    pseed.w[k] = rho->w[k];
    pseed.w[k + 4u] = sid->w[k];
  }
  for (k = 0; k < n_raw; k++)
    perm[k] = k;
  for (k = n_raw; k > 1u; k--) {
    uint32_t idx = n_raw - k;
    uint32_t rword;
    uint32_t swap_i;
    uint32_t tmp;
    if ((idx & 15u) == 0u && call_sample_block(p, &pseed, WRK_TAG_COIN, idx >> 4u, rnd) != WRK_OK) {
      wrk_zero(&pseed, sizeof pseed);
      wrk_zero(rnd, sizeof rnd);
      return 0;
    }
    rword = rnd[(idx >> 2u) & 3u].w[idx & 3u];
    swap_i = rword % k;
    tmp = perm[k - 1u];
    perm[k - 1u] = perm[swap_i];
    perm[swap_i] = tmp;
  }
  wrk_zero(&pseed, sizeof pseed);
  wrk_zero(rnd, sizeof rnd);
  return 1;
}

int protocol_bit_count(const BfCircuit *c, uint32_t bucket_b, uint32_t *out) {
  uint64_t raw_triples = (uint64_t)c->num_ands * bucket_b;
  uint64_t need = c->num_in + c->num_ands + 3u * raw_triples;
  /* Leave room for rounding to a 128-row block and appending the padding block. */
  if (need > UINT32_MAX - 255u || raw_triples > SIZE_MAX / WRK_N_MAX / sizeof(ATriple))
    return 0;
  *out = (uint32_t)need;
  return 1;
}
