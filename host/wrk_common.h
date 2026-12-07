/* wrk_common.h: Shared WRK host slot marshalling, Wasm wrappers, and Bristol
 * parser used by gaveld member mode and test/wrktool.c.
 * Zero crypto in C; zero platform feature macros; zero mutable globals.
 */
#ifndef GAVEL_WRK_COMMON_H
#define GAVEL_WRK_COMMON_H

#include <stddef.h>
#include <stdint.h>

#include "engine.h"

enum {
  WRK_N_MAX = 8,
  WRK_KAPPA = 128,
  WRK_SLOTS_BASE = 64,
  WRK_GATES_MAX = 65536,
  WRK_WIRES_MAX = 131072
};

typedef enum {
  WRK_OK = 0,
  WRK_BAD_PARAMS = 1,
  WRK_BAD_ROUND = 2,
  WRK_BAD_MESSAGE = 3,
  WRK_BAD_MAC = 4,
  WRK_BAD_COMMIT = 5,
  WRK_LATE_MESSAGE = 6,
  WRK_ERR_ENGINE = 99
} WrkCode;

typedef struct { uint32_t w[4]; } Blk128;
typedef struct { Blk128 b[WRK_N_MAX]; } PeerBlks;
typedef struct { uint32_t bit[WRK_N_MAX]; } PeerBits;
typedef struct { uint32_t bit; PeerBlks mac; PeerBlks key; } ABit;
typedef struct { ABit x; ABit y; ABit z; } ATriple;
typedef struct { uint32_t bit; Blk128 mac0; PeerBlks slots; } GarbRow;
typedef struct { GarbRow row[4]; } GarbGate;
typedef struct { ABit mask; Blk128 label0; uint32_t hat; PeerBlks active; } WrkWire;
typedef struct { uint32_t w[8]; } Fe256;
typedef struct { Fe256 x; Fe256 y; } Pt1;
typedef struct { uint32_t w[8]; } Seed8;
typedef struct { uint32_t m[32]; } Word32;

typedef enum { BF_AND = 0, BF_XOR = 1, BF_INV = 2 } BfOp;
typedef struct { BfOp op; uint32_t a; uint32_t b; uint32_t out; } BfGate;
typedef struct {
  uint32_t num_gates;
  uint32_t num_wires;
  uint32_t num_in;
  uint32_t num_out;
  uint32_t num_ands;
  BfGate *gates;
} BfCircuit;

typedef struct {
  unsigned init;
  unsigned base_ot_recv;
  unsigned base_ot_send;
  unsigned ot_ext_recv_col;
  unsigned ot_ext_send_col;
  unsigned ot_ext_recv_col4;
  unsigned ot_ext_send_col4;
  unsigned transpose32;
  unsigned gf128_mul;
  unsigned ot_check_step;
  unsigned ot_check_verify;
  unsigned open_verify;
  unsigned ha_and_send;
  unsigned ha_and_recv;
  unsigned ha_and_combine;
  unsigned la_compute_l;
  unsigned la_check_send;
  unsigned la_check_recv;
  unsigned la_combine_phi;
  unsigned commit;
  unsigned la_verify;
  unsigned coin_combine;
  unsigned bucket_step;
  unsigned abit_xor;
  unsigned abit_xor_const;
  unsigned wire_xor;
  unsigned wire_inv;
  unsigned and_prepare;
  unsigned garble_and;
  unsigned eval_and;
  unsigned input_mask;
  unsigned input_label;
  unsigned output_decode;
  unsigned sample_block;
} WrkFns;

typedef struct {
  Engine eng;
  WrkFns fn;
  uint32_t me;
  uint32_t n;
  Blk128 delta;
  Fe256 a_sec;
  Pt1 a_pub;
  Pt1 aa_pub;
  Seed8 seed_ot;
  Seed8 seed_pre;
  Seed8 seed_garb;
  Blk128 ot_k0[WRK_N_MAX][WRK_KAPPA];
  Blk128 ot_k1[WRK_N_MAX][WRK_KAPPA];
  Blk128 ot_kd[WRK_N_MAX][WRK_KAPPA];
  ABit *abits;
  uint32_t nabits;
  WrkWire *wires;
  uint32_t nwires;
} WrkParty;

typedef struct {
  Engine *e;
  uint64_t pos;
  int ok;
} SlotCur;


enum {
  WRK_TAG_KOS_CHI = 0x57524b05u,
  WRK_TAG_BITS = 0x57524b06u,
  WRK_TAG_COIN = 0x57524b07u,
  WRK_TAG_KOS_PAD = 0x57524b0au,
  WRK_BOTF_MAGIC = 0x46544f42u,
  WRK_BOTF_VER = 1u,
  WRK_BOTF_HDR_BYTES = 48u
};

void wrk_zero(void *ptr, size_t len);

void wrk_put_le16(unsigned char *p, uint16_t v);
void wrk_put_le32(unsigned char *p, uint32_t v);
void wrk_put_le64(unsigned char *p, uint64_t v);
uint16_t wrk_get_le16(const unsigned char *p);
uint32_t wrk_get_le32(const unsigned char *p);
uint64_t wrk_get_le64(const unsigned char *p);

int parse_seed_hex_exact(const char *s, Seed8 *out);
int parse_blk_hex_exact(const char *s, Blk128 *out);

unsigned char *read_all(const char *path, size_t *out_len);
int hex_nibble(char c);
int parse_seed_hex(const char *s, Seed8 *out);
int parse_u32_str(const char *s, uint32_t *out);
int blk_eq(Blk128 a, Blk128 b);
uint32_t blk_bit(Blk128 b, uint32_t idx);
void blk_zero(Blk128 *b);
void sc_begin(SlotCur *c, Engine *e);
void sc_put_u32(SlotCur *c, uint32_t v);
void sc_put_blk(SlotCur *c, const Blk128 *b);
void sc_put_pblks(SlotCur *c, const PeerBlks *p);
void sc_put_pbits(SlotCur *c, const PeerBits *p);
void sc_put_abit(SlotCur *c, const ABit *a);
void sc_put_atriple(SlotCur *c, const ATriple *t);
void sc_put_grow(SlotCur *c, const GarbRow *r);
void sc_put_wire(SlotCur *c, const WrkWire *w);
void sc_put_fe(SlotCur *c, const Fe256 *f);
void sc_put_pt1(SlotCur *c, const Pt1 *p);
void sc_put_seed(SlotCur *c, const Seed8 *s);
void sc_put_w32(SlotCur *c, const Word32 *m);
int sc_call_img(SlotCur *c, unsigned func);
int sc_call_out(SlotCur *c, unsigned func, uint64_t *out, unsigned nout);
uint32_t sc_get_u32(SlotCur *c);
void sc_get_blk(SlotCur *c, Blk128 *b);
void sc_get_pblks(SlotCur *c, PeerBlks *p);
void sc_get_abit(SlotCur *c, ABit *a);
void sc_get_atriple(SlotCur *c, ATriple *t);
void sc_get_grow(SlotCur *c, GarbRow *r);
void sc_get_ggate(SlotCur *c, GarbGate *g);
void sc_get_wire(SlotCur *c, WrkWire *w);
void sc_get_fe(SlotCur *c, Fe256 *f);
void sc_get_pt1(SlotCur *c, Pt1 *p);
void sc_get_seed(SlotCur *c, Seed8 *s);
void sc_get_w32(SlotCur *c, Word32 *m);
int bind_fns(const Engine *e, WrkFns *f);

int party_load(WrkParty *p, const unsigned char *wasm, size_t len, uint32_t me, uint32_t n);
void party_free(WrkParty *p);
void party_reset_run(WrkParty *p);

WrkCode call_init(WrkParty *p, const Seed8 *sd, const Blk128 *sid, uint32_t me, uint32_t n);
WrkCode call_base_ot_recv(WrkParty *p, uint32_t phase, uint32_t late, const Seed8 *sd,
                                 const Blk128 *sid, uint32_t me, uint32_t n, uint32_t peer,
                                 uint32_t bit_idx, uint32_t choice, const Pt1 *peer_a,
                                 Pt1 *out_b, Blk128 *out_key);
WrkCode call_base_ot_send(WrkParty *p, uint32_t phase, uint32_t late, const Fe256 *a_sec,
                                 const Pt1 *a_pub, const Pt1 *aa_pub, const Blk128 *sid,
                                 uint32_t me, uint32_t n, uint32_t peer, uint32_t bit_idx,
                                 const Pt1 *peer_b, Blk128 *k0, Blk128 *k1);
WrkCode call_ot_ext_recv_col(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                    uint32_t col, uint32_t chunk, const Blk128 *k0, const Blk128 *k1,
                                    const Blk128 *x_chunk, Blk128 *t_col, Blk128 *u_col);
WrkCode call_ot_ext_send_col(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                    uint32_t col, uint32_t chunk, uint32_t delta_bit,
                                    const Blk128 *k_delta, const Blk128 *u_col, Blk128 *q_col);
WrkCode call_ot_ext_recv_col4(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                     uint32_t col, uint32_t grp, const Blk128 *k0, const Blk128 *k1,
                                     const Blk128 x[4], Blk128 t[4], Blk128 u[4]);
WrkCode call_ot_ext_send_col4(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                     uint32_t col, uint32_t grp, uint32_t delta_bit,
                                     const Blk128 *k_delta, const Blk128 u[4], Blk128 q[4]);
int call_transpose32(WrkParty *p, const Word32 *in, Word32 *out);
int call_gf128_mul(WrkParty *p, const Blk128 *a, const Blk128 *b, Blk128 *out);
WrkCode call_ot_check_step(WrkParty *p, const Blk128 *sid, const Blk128 *chi_seed,
                                  uint32_t batch_idx, uint32_t is_padding, uint32_t is_sender, uint32_t xbits4,
                                  const Blk128 *r0, const Blk128 *r1, const Blk128 *r2,
                                  const Blk128 *r3, const Blk128 *acc_x, const Blk128 *acc_tq,
                                  Blk128 *out_x, Blk128 *out_tq);
WrkCode call_ot_check_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *delta,
                                    const Blk128 *acc_q, const Blk128 *x_hat, const Blk128 *t_hat);
WrkCode call_open_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *delta,
                         const Blk128 *key_from_peer, uint32_t bit, const Blk128 *mac);
WrkCode call_ha_and_send(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t tix,
                                uint32_t me, uint32_t n, uint32_t peer, const Blk128 *delta,
                                uint32_t y_bit, const Blk128 *key_x, uint32_t *s_bit, uint32_t *d_bit);
WrkCode call_ha_and_recv(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                uint32_t tix, uint32_t me, uint32_t n, uint32_t peer,
                                uint32_t x_bit, const Blk128 *mac_x, uint32_t d_bit, uint32_t *t_bit);
WrkCode call_ha_and_combine(WrkParty *p, uint32_t me, uint32_t n, uint32_t x_bit,
                                   uint32_t y_bit, uint32_t r_bit, const PeerBits *s_bits,
                                   const PeerBits *t_bits, uint32_t *z_bit, uint32_t *e_bit);
WrkCode call_la_compute_l(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                                 const ABit *ab, Blk128 *out_l);
WrkCode call_la_check_send(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t tix,
                                  uint32_t me, uint32_t n, uint32_t peer, const Blk128 *delta,
                                  const Blk128 *ly, const Blk128 *key_x, Blk128 *s_blk, Blk128 *d_blk);
WrkCode call_la_check_recv(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                  uint32_t tix, uint32_t me, uint32_t n, uint32_t peer,
                                  uint32_t x_bit, const Blk128 *mac_x, const Blk128 *d_blk,
                                  Blk128 *t_blk);
WrkCode call_la_combine_phi(WrkParty *p, uint32_t me, uint32_t n, uint32_t x_bit,
                                   const Blk128 *lz, const Blk128 *ly, const PeerBlks *s_blks,
                                   const PeerBlks *t_blks, Blk128 *out_phi);
WrkCode call_commit(WrkParty *p, const Blk128 *sid, uint32_t kind, uint32_t idx,
                           uint32_t party, const Blk128 *val, Blk128 *c0, Blk128 *c1);
WrkCode call_la_verify(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                              uint32_t tix, uint32_t n, const PeerBlks *c0s, const PeerBlks *c1s,
                              const PeerBlks *phis);
WrkCode call_coin_combine(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                                 uint32_t idx, uint32_t n, const PeerBlks *c0s, const PeerBlks *c1s,
                                 const PeerBlks *rhos, Blk128 *out_rho);
WrkCode call_bucket_step(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                                const Blk128 *delta, const ATriple *acc, const ATriple *nxt,
                                const PeerBits *open_bits, const PeerBlks *open_macs, ATriple *out);
int call_abit_xor(WrkParty *p, const ABit *a, const ABit *b, ABit *out);
WrkCode call_abit_xor_const(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                                   uint32_t cbit, const ABit *a, ABit *out);
int call_wire_xor(WrkParty *p, const WrkWire *u, const WrkWire *v, WrkWire *out);
WrkCode call_wire_inv(WrkParty *p, uint32_t me, uint32_t n, const Blk128 *delta,
                             const WrkWire *u, WrkWire *out);
WrkCode call_and_prepare(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                                const Blk128 *delta, const ABit *lam_u, const ABit *lam_v,
                                const ABit *lam_w, const ATriple *tri, const PeerBits *d_bits,
                                const PeerBits *e_bits, const PeerBlks *d_macs,
                                const PeerBlks *e_macs, ABit out_r[4]);
WrkCode call_garble_and(WrkParty *p, uint32_t phase, const Blk128 *sid, uint32_t me,
                               uint32_t n, uint32_t and_idx, const Blk128 *delta,
                               const Blk128 *lu0, const Blk128 *lv0, const Blk128 *lw0,
                               const ABit r[4], GarbGate *out_gate);
WrkCode call_eval_and(WrkParty *p, uint32_t phase, uint32_t late, const Blk128 *sid,
                             uint32_t n, uint32_t and_idx, const Blk128 *delta0, uint32_t u_hat,
                             uint32_t v_hat, const PeerBlks *lu, const PeerBlks *lv,
                             const ABit *r_pq, const GarbRow rows[7], uint32_t *w_hat,
                             PeerBlks *lw);
WrkCode call_input_mask(WrkParty *p, uint32_t phase, uint32_t late, uint32_t me, uint32_t n,
                               const Blk128 *delta, const ABit *lam, uint32_t x_bit,
                               const PeerBits *pbits, const PeerBlks *pmacs, uint32_t *x_hat);
WrkCode call_input_label(WrkParty *p, uint32_t phase, uint32_t me, uint32_t n,
                                const Blk128 *delta, const Blk128 *l0, uint32_t x_hat,
                                Blk128 *active);
WrkCode call_output_decode(WrkParty *p, uint32_t phase, uint32_t late, uint32_t n,
                                  const Blk128 *delta0, const ABit *lam, uint32_t w_hat,
                                  const PeerBits *pbits, const PeerBlks *pmacs, uint32_t *out_bit);
WrkCode call_sample_block(WrkParty *p, const Seed8 *sd, uint32_t tg, uint32_t ix,
                                 Blk128 out[4]);
int bf_load(const char *path, BfCircuit *c);
void bf_free(BfCircuit *c);

int transpose_128x128(WrkParty *p, const Blk128 cols[128], Blk128 rows[128]);
uint32_t x_bits4_at(const Blk128 *x_chunks, uint32_t row_base);
int wrk_coin_permute(WrkParty *p, const Blk128 *sid, const Blk128 *rho, uint32_t n_raw,
                     uint32_t *perm);
int protocol_bit_count(const BfCircuit *c, uint32_t bucket_b, uint32_t *out);

#endif
