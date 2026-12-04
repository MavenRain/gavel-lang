/* The T3 TFHE Boolean compare circuit export of `langc tfhe` (S13).
   See docs/TFHE-CIRCUIT.md.

   Static depth bound proof sketch (F1, Q-S13-2 (a)):
     clog2(x) = ceil(log2(x)) for x >= 1, clog2(0) = 0
     C(W)     = 1 + 2 * clog2(W)
     H        = clog2(M)
     d_top(h) = 1 + h * (C(W) + 4)

     B(firstPrice, M, W)  = d_top(H) + C(W) + 2
     B(secondPrice, M, W) = d_top(H) + 2 * C(W) + 5

   Bootstrap depth (two-input gates cost 1; NOT costs 0):
   - Prefix comparator emit_gt on len bits increases depth by at most C(len):
     base len = 1 adds 1 (AND); each recursive merge adds 2 (AND, OR).
   - Leaf (h = 0): d(has) = 0, d(top) = 1 = d_top(0), d(win) = 0, d(sec) = 0.
   - Tournament merge at height h >= 1 with children of height <= h - 1:
       d(gt) <= d_top(h - 1) + C(W)
       d(has) <= h <= d_top(h)
       d(r_wins) <= max(h - 1, d_top(h - 1) + C(W) + 1) + 1 = d_top(h - 1) + C(W) + 2
       d(top), d(win) <= d(r_wins) + 2 = d_top(h)
     For secondPrice: d(child.sec) <= d(r_wins), so
       d(cand1), d(cand2) <= d_top(h), d(c1_gt) <= d_top(h) + C(W),
       d(sec) <= d_top(h) + C(W) + 2.
   - Final stage at root height H >= 1:
       d(ge_res) <= d_top(H) + C(W), d(sale) <= d_top(H) + C(W) + 1,
       d(winner) <= d_top(H) + C(W) + 2.
     firstPrice: d(price) <= d(sale) + 1 = B(firstPrice, M, W).
     secondPrice: d(ge_sr) <= d_top(H) + 2 * C(W) + 2,
       d(p_raw) <= d_top(H) + 2 * C(W) + 4,
       d(price) <= d_top(H) + 2 * C(W) + 5 = B(secondPrice, M, W).
   Constant folding only preserves or lowers wire depth. */
#ifndef GAVEL_FRONT_TFHE_H
#define GAVEL_FRONT_TFHE_H

#include <stdint.h>
#include <stdio.h>

#include "front/core.h"

#define TFHE_GATE_MAX 65536u
#define TFHE_BIDS_MIN 2u
#define TFHE_BIDS_MAX 1024u
#define TFHE_BIDS_DEF 8u
#define TFHE_BITS_MIN 1u
#define TFHE_BITS_MAX 64u
#define TFHE_BITS_DEF 16u
#define TFHE_IDX_BITS_MAX 10u

#define TFHE_K0 0xFFFFFFFEu
#define TFHE_K1 0xFFFFFFFFu

/* Pinned CGGI 128-bit TFHE parameters (Q-S13-3 (a), OI-16 closed). */
#define TFHE_PARAM_SET "V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128"
#define TFHE_PARAM_KEYGEN "EXTERNAL"
#define TFHE_PARAM_LWE_N 918u
#define TFHE_PARAM_GLWE_K 1u
#define TFHE_PARAM_POLY_N 2048u
#define TFHE_PARAM_Q_TEXT "18446744073709551616"
#define TFHE_PARAM_Q_BITS 64u
#define TFHE_PARAM_KS_BASE_LOG 4u
#define TFHE_PARAM_KS_LEVEL 4u
#define TFHE_PARAM_PBS_BASE_LOG 23u
#define TFHE_PARAM_PBS_LEVEL 1u
#define TFHE_PARAM_SECURITY_BITS 128u
#define TFHE_PARAM_NOISE_BOUND 70368744177664LL
#define TFHE_PARAM_NOISE_BOUND_BITS 46u

typedef enum {
  TFHE_AND,
  TFHE_OR,
  TFHE_XOR,
  TFHE_NAND,
  TFHE_NOR,
  TFHE_XNOR,
  TFHE_NOT
} TfheOp;

typedef enum {
  TFHE_FIRST_PRICE = 0,
  TFHE_SECOND_PRICE = 1
} TfheRule;

typedef struct {
  TfheOp op;
  uint32_t a;
  uint32_t b;
} TfheGate;

typedef struct {
  const char *name;
  const char *rule_name;
  TfheRule rule;
  int64_t reserve;
  uint32_t bids;
  uint32_t bid_bits;
  uint32_t idx_bits;
  uint32_t inputs;
  uint32_t gate_count;
  uint32_t not_count;
  uint32_t depth;
  uint32_t bound;
  TfheGate *gates;
  uint32_t sale;
  uint32_t winner[TFHE_IDX_BITS_MAX];
  uint32_t price[TFHE_BITS_MAX];
} TfheCircuit;

/* ceil(log2(x)) for x >= 1, 0 for x == 0. */
uint32_t tfhe_clog2(uint32_t x);

/* Closed-form static bootstrap depth bound B(rule, bids, bid_bits) for F1. */
uint32_t tfhe_depth_bound(TfheRule rule, uint32_t bids, uint32_t bid_bits);

/* Builds and validates the T3 TFHE compare circuit for every closed program
   Params definition on M, then writes RFC 8785 (JCS) JSON Lines to FILE.
   All refusals (REFUSE_DEPTH) happen before the first byte is written.
   Returns 1, or 0 after a diagnostic. */
int report_tfhe(Machine *m, uint32_t bids, uint32_t bid_bits, FILE *file);

#endif
