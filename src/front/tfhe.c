/* The T3 TFHE Boolean compare circuit export of `langc tfhe` (S13). */
#include "front/tfhe.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "front/report.h"
#include "jsonout.h"

typedef enum {
  TFHE_OK = 0,
  TFHE_REFUSE_RESERVE,
  TFHE_REFUSE_GATES,
  TFHE_FAULT_SHAPE,
  TFHE_FAULT_DEPTH,
  TFHE_OOM
} TfheStatus;

typedef struct {
  uint32_t inputs;
  uint32_t count;
  uint32_t nots;
  int over;
  TfheGate *gates;
} TfheBuild;

typedef struct {
  uint32_t has;
  uint32_t top[TFHE_BITS_MAX];
  uint32_t win[TFHE_IDX_BITS_MAX];
  uint32_t sec[TFHE_BITS_MAX];
} TfheNode;

uint32_t tfhe_clog2(uint32_t x) {
  uint32_t k = 0u;
  uint32_t v;
  if (x <= 1u)
    return 0u;
  v = x - 1u;
  while (v > 0u) {
    v >>= 1u;
    k++;
  }
  return k;
}

uint32_t tfhe_depth_bound(TfheRule rule, uint32_t bids, uint32_t bid_bits) {
  uint32_t c = 1u + 2u * tfhe_clog2(bid_bits);
  uint32_t h = tfhe_clog2(bids);
  uint32_t d_top = 1u + h * (c + 4u);
  return rule == TFHE_SECOND_PRICE ? d_top + 2u * c + 5u : d_top + c + 2u;
}

static const char *tfhe_op_name(TfheOp op) {
  switch (op) {
    case TFHE_AND:  return "AND";
    case TFHE_OR:   return "OR";
    case TFHE_XOR:  return "XOR";
    case TFHE_NAND: return "NAND";
    case TFHE_NOR:  return "NOR";
    case TFHE_XNOR: return "XNOR";
    case TFHE_NOT:  return "NOT";
  }
  return "AND";
}

static uint32_t emit_gate(TfheBuild *b, TfheOp op, uint32_t a, uint32_t bv) {
  uint32_t g;
  if (b->over)
    return TFHE_K0;
  if (b->count >= TFHE_GATE_MAX) {
    b->over = 1;
    return TFHE_K0;
  }
  g = b->count++;
  b->nots += op == TFHE_NOT ? 1u : 0u;
  if (b->gates != NULL) {
    b->gates[g].op = op;
    b->gates[g].a = a;
    b->gates[g].b = bv;
  }
  return b->inputs + g;
}

static uint32_t emit_not(TfheBuild *b, uint32_t a) {
  if (a == TFHE_K0)
    return TFHE_K1;
  if (a == TFHE_K1)
    return TFHE_K0;
  return emit_gate(b, TFHE_NOT, a, a);
}

static uint32_t emit_and(TfheBuild *b, uint32_t a, uint32_t bv) {
  if (a == TFHE_K0 || bv == TFHE_K0)
    return TFHE_K0;
  if (a == TFHE_K1)
    return bv;
  if (bv == TFHE_K1 || a == bv)
    return a;
  return emit_gate(b, TFHE_AND, a, bv);
}

static uint32_t emit_or(TfheBuild *b, uint32_t a, uint32_t bv) {
  if (a == TFHE_K1 || bv == TFHE_K1)
    return TFHE_K1;
  if (a == TFHE_K0)
    return bv;
  if (bv == TFHE_K0 || a == bv)
    return a;
  return emit_gate(b, TFHE_OR, a, bv);
}

static uint32_t emit_xnor(TfheBuild *b, uint32_t a, uint32_t bv) {
  if (a == bv)
    return TFHE_K1;
  if (a == TFHE_K1)
    return bv;
  if (bv == TFHE_K1)
    return a;
  if (a == TFHE_K0)
    return emit_not(b, bv);
  if (bv == TFHE_K0)
    return emit_not(b, a);
  return emit_gate(b, TFHE_XNOR, a, bv);
}

static uint32_t emit_mux1(TfheBuild *b, uint32_t s, uint32_t ns, uint32_t x, uint32_t y) {
  uint32_t hi;
  uint32_t lo;
  if (s == TFHE_K1 || x == y)
    return x;
  if (s == TFHE_K0)
    return y;
  if (x == TFHE_K1 && y == TFHE_K0)
    return s;
  if (x == TFHE_K0 && y == TFHE_K1)
    return ns;
  hi = emit_and(b, s, x);
  lo = emit_and(b, ns, y);
  return emit_or(b, hi, lo);
}

static void emit_mux_vec(TfheBuild *b, uint32_t s, uint32_t ns,
                         const uint32_t *x, const uint32_t *y,
                         uint32_t len, uint32_t *out) {
  uint32_t i;
  for (i = 0u; i < len; i++)
    out[i] = emit_mux1(b, s, ns, x[i], y[i]);
}

static uint32_t emit_gt_bit(TfheBuild *b, uint32_t a, uint32_t bv) {
  if (a == TFHE_K0 || bv == TFHE_K1 || a == bv)
    return TFHE_K0;
  return emit_and(b, a, emit_not(b, bv));
}

static uint32_t emit_gt_leaf(TfheBuild *b, uint32_t a, uint32_t bv, int need_eq, uint32_t *eq_out) {
  if (need_eq)
    *eq_out = emit_xnor(b, a, bv);
  return emit_gt_bit(b, a, bv);
}

static uint32_t emit_gt(TfheBuild *b, const uint32_t *a, const uint32_t *bv,
                        uint32_t len, int need_eq, uint32_t *eq_out) {
  uint32_t mid;
  uint32_t gt_l;
  uint32_t gt_h;
  uint32_t eq_l = TFHE_K0;
  uint32_t eq_h = TFHE_K0;
  uint32_t low_term;
  int want_eq_h;
  if (len == 1u)
    return emit_gt_leaf(b, a[0], bv[0], need_eq, eq_out);
  mid = len / 2u;
  gt_l = emit_gt(b, a, bv, mid, need_eq, &eq_l);
  want_eq_h = need_eq || gt_l != TFHE_K0;
  gt_h = emit_gt(b, a + mid, bv + mid, len - mid, want_eq_h, &eq_h);
  low_term = gt_l == TFHE_K0 ? TFHE_K0 : emit_and(b, eq_h, gt_l);
  if (need_eq)
    *eq_out = emit_and(b, eq_h, eq_l);
  return emit_or(b, gt_h, low_term);
}

static uint32_t emit_ge_const(TfheBuild *b, const uint32_t *a, uint32_t w, uint64_t k) {
  uint32_t kv[TFHE_BITS_MAX];
  uint32_t i;
  if (k == 0u)
    return TFHE_K1;
  for (i = 0u; i < w; i++)
    kv[i] = ((k >> i) & 1u) != 0u ? TFHE_K1 : TFHE_K0;
  return emit_not(b, emit_gt(b, kv, a, w, 0, NULL));
}

static void emit_leaf(TfheBuild *b, TfheRule rule, uint32_t slot,
                      uint32_t w, uint32_t idx_bits, TfheNode *out) {
  uint32_t base = slot * (w + 1u);
  uint32_t k;
  out->has = base;
  for (k = 0u; k < w; k++)
    out->top[k] = emit_and(b, base, base + 1u + k);
  for (k = 0u; k < idx_bits; k++)
    out->win[k] = ((slot >> k) & 1u) != 0u ? TFHE_K1 : TFHE_K0;
  if (rule == TFHE_SECOND_PRICE) {
    for (k = 0u; k < w; k++)
      out->sec[k] = TFHE_K0;
  }
}

static void emit_merge_second(TfheBuild *b, uint32_t r_wins, uint32_t nr,
                              const TfheNode *left, const TfheNode *right,
                              uint32_t w, TfheNode *out) {
  uint32_t cand1[TFHE_BITS_MAX];
  uint32_t cand2[TFHE_BITS_MAX];
  uint32_t c1_gt;
  uint32_t nc1;
  emit_mux_vec(b, r_wins, nr, left->top, left->sec, w, cand1);
  emit_mux_vec(b, r_wins, nr, right->sec, right->top, w, cand2);
  c1_gt = emit_gt(b, cand1, cand2, w, 0, NULL);
  nc1 = emit_not(b, c1_gt);
  emit_mux_vec(b, c1_gt, nc1, cand1, cand2, w, out->sec);
}

static void emit_tree(TfheBuild *b, TfheRule rule, uint32_t lo, uint32_t count,
                      uint32_t w, uint32_t idx_bits, TfheNode *out) {
  uint32_t left_n;
  TfheNode left;
  TfheNode right;
  uint32_t gt;
  uint32_t r_wins;
  uint32_t nr;
  if (count == 1u) {
    emit_leaf(b, rule, lo, w, idx_bits, out);
    return;
  }
  left_n = count / 2u;
  emit_tree(b, rule, lo, left_n, w, idx_bits, &left);
  emit_tree(b, rule, lo + left_n, count - left_n, w, idx_bits, &right);
  gt = emit_gt(b, right.top, left.top, w, 0, NULL);
  r_wins = emit_and(b, right.has, emit_or(b, emit_not(b, left.has), gt));
  nr = emit_not(b, r_wins);
  out->has = emit_or(b, left.has, right.has);
  emit_mux_vec(b, r_wins, nr, right.top, left.top, w, out->top);
  emit_mux_vec(b, r_wins, nr, right.win, left.win, idx_bits, out->win);
  if (rule == TFHE_SECOND_PRICE)
    emit_merge_second(b, r_wins, nr, &left, &right, w, out);
}

static void emit_price_first(TfheBuild *b, uint32_t sale, const TfheNode *root,
                             uint32_t w, uint32_t *price) {
  uint32_t k;
  for (k = 0u; k < w; k++)
    price[k] = emit_and(b, sale, root->top[k]);
}

static void emit_price_second(TfheBuild *b, uint32_t sale, const TfheNode *root,
                              uint32_t w, uint64_t reserve, uint32_t *price) {
  uint32_t ge_sr = emit_ge_const(b, root->sec, w, reserve);
  uint32_t ngs = emit_not(b, ge_sr);
  uint32_t k;
  for (k = 0u; k < w; k++) {
    uint32_t rbit = ((reserve >> k) & 1u) != 0u ? TFHE_K1 : TFHE_K0;
    uint32_t p_raw = emit_mux1(b, ge_sr, ngs, root->sec[k], rbit);
    price[k] = emit_and(b, sale, p_raw);
  }
}

static void emit_circuit_body(TfheBuild *b, TfheCircuit *c) {
  TfheNode root;
  uint64_t res = (uint64_t)c->reserve;
  uint32_t ge_res;
  uint32_t k;
  emit_tree(b, c->rule, 0u, c->bids, c->bid_bits, c->idx_bits, &root);
  ge_res = emit_ge_const(b, root.top, c->bid_bits, res);
  c->sale = emit_and(b, root.has, ge_res);
  for (k = 0u; k < c->idx_bits; k++)
    c->winner[k] = emit_and(b, c->sale, root.win[k]);
  if (c->rule == TFHE_SECOND_PRICE) {
    emit_price_second(b, c->sale, &root, c->bid_bits, res, c->price);
    return;
  }
  emit_price_first(b, c->sale, &root, c->bid_bits, c->price);
}

static TfheStatus check_and_depth(Arena *arena, TfheCircuit *c) {
  uint32_t total = c->inputs + c->gate_count;
  uint32_t *d = arena_alloc(arena, ((size_t)total + 1u) * sizeof *d);
  uint32_t g;
  uint32_t k;
  uint32_t max_d;
  if (d == NULL)
    return TFHE_OOM;
  memset(d, 0, (size_t)c->inputs * sizeof *d);
  for (g = 0u; g < c->gate_count; g++) {
    uint32_t w = c->inputs + g;
    uint32_t a = c->gates[g].a;
    uint32_t bv = c->gates[g].b;
    uint32_t dm;
    if (a >= w || bv >= w)
      return TFHE_FAULT_SHAPE;
    dm = d[a] > d[bv] ? d[a] : d[bv];
    d[w] = c->gates[g].op == TFHE_NOT ? d[a] : dm + 1u;
  }
  if (c->sale >= total)
    return TFHE_FAULT_SHAPE;
  max_d = d[c->sale];
  for (k = 0u; k < c->idx_bits; k++) {
    if (c->winner[k] >= total)
      return TFHE_FAULT_SHAPE;
    max_d = d[c->winner[k]] > max_d ? d[c->winner[k]] : max_d;
  }
  for (k = 0u; k < c->bid_bits; k++) {
    if (c->price[k] >= total)
      return TFHE_FAULT_SHAPE;
    max_d = d[c->price[k]] > max_d ? d[c->price[k]] : max_d;
  }
  c->depth = max_d;
  return max_d > c->bound ? TFHE_FAULT_DEPTH : TFHE_OK;
}

static TfheStatus build_circuit(Arena *arena, const ParamsRec *p,
                                uint32_t bids, uint32_t bid_bits, TfheCircuit *c) {
  TfheBuild b1;
  TfheBuild b2;
  memset(c, 0, sizeof *c);
  c->name = p->name;
  c->rule_name = p->rule;
  c->rule = strcmp(p->rule, "secondPrice") == 0 ? TFHE_SECOND_PRICE : TFHE_FIRST_PRICE;
  c->reserve = p->reserve;
  c->bids = bids;
  c->bid_bits = bid_bits;
  c->idx_bits = tfhe_clog2(bids);
  c->inputs = bids * (bid_bits + 1u);
  c->bound = tfhe_depth_bound(c->rule, bids, bid_bits);
  if (p->reserve < 0)
    return TFHE_REFUSE_RESERVE;
  if (bid_bits < 64u && (uint64_t)p->reserve >= (1ULL << bid_bits))
    return TFHE_REFUSE_RESERVE;
  memset(&b1, 0, sizeof b1);
  b1.inputs = c->inputs;
  emit_circuit_body(&b1, c);
  if (b1.over)
    return TFHE_REFUSE_GATES;
  c->gates = arena_alloc(arena, ((size_t)b1.count + 1u) * sizeof *c->gates);
  if (c->gates == NULL)
    return TFHE_OOM;
  memset(&b2, 0, sizeof b2);
  b2.inputs = c->inputs;
  b2.gates = c->gates;
  emit_circuit_body(&b2, c);
  if (b2.over || b2.count != b1.count || b2.nots != b1.nots)
    return TFHE_FAULT_SHAPE;
  c->gate_count = b2.count;
  c->not_count = b2.nots;
  return check_and_depth(arena, c);
}

static int report_status(Machine *m, TfheStatus st, const TfheCircuit *c) {
  switch (st) {
    case TFHE_OK:
      return 1;
    case TFHE_REFUSE_RESERVE:
      return diag_fail(m->diag, "REFUSE_DEPTH", c->name,
                       "reserve %lld does not fit in %u bid bits",
                       (long long)c->reserve, c->bid_bits);
    case TFHE_REFUSE_GATES:
      return diag_fail(m->diag, "REFUSE_DEPTH", c->name,
                       "circuit exceeds %u gates", TFHE_GATE_MAX);
    case TFHE_FAULT_SHAPE:
      return diag_fail(m->diag, "INTERNAL", c->name, "invalid TFHE circuit wire shape");
    case TFHE_FAULT_DEPTH:
      return diag_fail(m->diag, "INTERNAL", c->name,
                       "circuit depth %u exceeds static bound %u", c->depth, c->bound);
    case TFHE_OOM:
      return diag_fail(m->diag, "OOM", c->name, "out of memory");
  }
  return 0;
}

static int out_int(JsonOut *out, int64_t v) {
  char buf[24];
  int n = snprintf(buf, sizeof buf, "%lld", (long long)v);
  return n > 0 && (size_t)n < sizeof buf && out_put(out, buf, (size_t)n);
}

static int out_u32(JsonOut *out, uint32_t v) {
  return out_int(out, (int64_t)v);
}

static int out_key_int(JsonOut *out, const char *key, int64_t v) {
  return out_text(out, ",\"") && out_text(out, key) && out_text(out, "\":") && out_int(out, v);
}

static int out_key_u32(JsonOut *out, const char *key, uint32_t v) {
  return out_key_int(out, key, (int64_t)v);
}

static int out_wire_array(JsonOut *out, const char *key, const uint32_t *wires, uint32_t len) {
  uint32_t i;
  int ok = out_text(out, ",\"") && out_text(out, key) && out_text(out, "\":[");
  for (i = 0u; ok && i < len; i++)
    ok = out_comma(out, i) && out_u32(out, wires[i]);
  return ok && out_text(out, "]");
}

static int out_gates_array(JsonOut *out, const TfheGate *gates, uint32_t len) {
  uint32_t i;
  int ok = out_text(out, ",\"gates\":[");
  for (i = 0u; ok && i < len; i++) {
    ok = out_comma(out, i) &&
         out_text(out, "[\"") && out_text(out, tfhe_op_name(gates[i].op)) &&
         out_text(out, "\",") && out_u32(out, gates[i].a) &&
         out_text(out, ",") && out_u32(out, gates[i].b) &&
         out_text(out, "]");
  }
  return ok && out_text(out, "]");
}

static int out_program_line(Machine *m, uint32_t bids, uint32_t bid_bits,
                            uint32_t circuits, FILE *file) {
  JsonOut out = {m->arena, m->diag, "tfhe", NULL, 0u, 0u};
  return out_text(&out, "{\"gavel\":1,\"kind\":\"program\"") &&
         out_key_u32(&out, "bids", bids) &&
         out_key_u32(&out, "bid_bits", bid_bits) &&
         out_key_u32(&out, "circuits", circuits) &&
         out_key_u32(&out, "gate_max", TFHE_GATE_MAX) &&
         out_text(&out, ",\"tfhe_params\":{\"set\":") &&
         out_string(&out, TFHE_PARAM_SET) &&
         out_text(&out, ",\"keygen\":") &&
         out_string(&out, TFHE_PARAM_KEYGEN) &&
         out_key_u32(&out, "lwe_n", TFHE_PARAM_LWE_N) &&
         out_key_u32(&out, "glwe_k", TFHE_PARAM_GLWE_K) &&
         out_key_u32(&out, "poly_n", TFHE_PARAM_POLY_N) &&
         out_text(&out, ",\"q\":") &&
         out_string(&out, TFHE_PARAM_Q_TEXT) &&
         out_key_u32(&out, "q_bits", TFHE_PARAM_Q_BITS) &&
         out_key_u32(&out, "ks_base_log", TFHE_PARAM_KS_BASE_LOG) &&
         out_key_u32(&out, "ks_level", TFHE_PARAM_KS_LEVEL) &&
         out_key_u32(&out, "pbs_base_log", TFHE_PARAM_PBS_BASE_LOG) &&
         out_key_u32(&out, "pbs_level", TFHE_PARAM_PBS_LEVEL) &&
         out_key_u32(&out, "security_bits", TFHE_PARAM_SECURITY_BITS) &&
         out_key_int(&out, "share_noise_bound", TFHE_PARAM_NOISE_BOUND) &&
         out_key_u32(&out, "share_noise_bound_bits", TFHE_PARAM_NOISE_BOUND_BITS) &&
         out_text(&out, "}}") &&
         out_line(&out, file);
}

static int out_circuit_line(Machine *m, const TfheCircuit *c, FILE *file) {
  JsonOut out = {m->arena, m->diag, c->name, NULL, 0u, 0u};
  return out_text(&out, "{\"gavel\":1,\"kind\":\"circuit\",\"name\":") &&
         out_string(&out, c->name) &&
         out_text(&out, ",\"rule\":") &&
         out_string(&out, c->rule_name) &&
         out_key_int(&out, "reserve", c->reserve) &&
         out_key_u32(&out, "bids", c->bids) &&
         out_key_u32(&out, "bid_bits", c->bid_bits) &&
         out_key_u32(&out, "inputs", c->inputs) &&
         out_key_u32(&out, "gate_count", c->gate_count) &&
         out_key_u32(&out, "nots", c->not_count) &&
         out_key_u32(&out, "depth", c->depth) &&
         out_key_u32(&out, "bound", c->bound) &&
         out_key_u32(&out, "sale", c->sale) &&
         out_wire_array(&out, "winner", c->winner, c->idx_bits) &&
         out_wire_array(&out, "price", c->price, c->bid_bits) &&
         out_gates_array(&out, c->gates, c->gate_count) &&
         out_text(&out, "}") &&
         out_line(&out, file);
}

int report_tfhe(Machine *m, uint32_t bids, uint32_t bid_bits, FILE *file) {
  ParamsRec *params = NULL;
  uint32_t count = 0u;
  TfheCircuit *circuits;
  uint32_t i;
  int ok;
  if (!report_params(m, &params, &count))
    return 0;
  circuits = arena_alloc(m->arena, ((size_t)count + 1u) * sizeof *circuits);
  if (circuits == NULL)
    return diag_fail(m->diag, "OOM", "tfhe", "out of memory");
  for (i = 0u; i < count; i++) {
    TfheStatus st = build_circuit(m->arena, &params[i], bids, bid_bits, &circuits[i]);
    if (st != TFHE_OK)
      return report_status(m, st, &circuits[i]);
  }
  ok = out_program_line(m, bids, bid_bits, count, file);
  for (i = 0u; ok && i < count; i++)
    ok = out_circuit_line(m, &circuits[i], file);
  return ok;
}
