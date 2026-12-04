/* The T4 Bristol Fashion export of `langc bristol` (S14). See bristol.h. */
#include "front/bristol.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "front/report.h"

/* Column store of the tally popcount: n wires plus at most n / 2 sums. */
#define BRISTOL_COL_MAX (BRISTOL_MEMBERS_MAX + BRISTOL_MEMBERS_MAX / 2u)
#define BRISTOL_NEXT_MAX (BRISTOL_COL_MAX / 2u)
#define BRISTOL_OUT_MAX (1u + BRISTOL_IDX_BITS_MAX + BRISTOL_BITS_MAX)

typedef enum {
  BRISTOL_OK = 0,
  BRISTOL_REFUSE_RESERVE,
  BRISTOL_REFUSE_MEMBERS,
  BRISTOL_REFUSE_THRESHOLD,
  BRISTOL_REFUSE_GATES,
  BRISTOL_FAULT_SHAPE,
  BRISTOL_OOM
} BristolStatus;

typedef struct {
  uint32_t inputs;
  uint32_t count;
  uint32_t ands;
  uint32_t xors;
  uint32_t invs;
  uint32_t zero_wire;
  int over;
  BristolGate *gates;
} BristolBuild;

typedef struct {
  uint32_t has;
  uint32_t top[BRISTOL_BITS_MAX];
  uint32_t win[BRISTOL_IDX_BITS_MAX];
  uint32_t sec[BRISTOL_BITS_MAX];
} BristolNode;

typedef struct {
  uint32_t col[BRISTOL_COL_MAX];
  uint32_t next[BRISTOL_NEXT_MAX];
} BristolTallyTmp;

typedef struct {
  const char *name;
  BristolKind kind;
  int second;
  int64_t reserve;
  int64_t members;
  int64_t threshold;
  uint32_t bids;
  uint32_t bid_bits;
  uint32_t idx_bits;
  uint32_t inputs;
  uint32_t in_values;
  uint32_t in_width;
  uint32_t out_values;
  uint32_t out_sizes[3];
  uint32_t out_count;
  uint32_t gate_count;
  uint32_t ands;
  uint32_t xors;
  uint32_t invs;
  BristolGate *gates;
} BristolCircuit;

static uint32_t bristol_clog2(uint32_t x) {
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

/* Smallest k >= 1 with 2^k > n: the width of a count 0..n. */
static uint32_t tally_bits(uint32_t n) {
  uint32_t k = 1u;
  while ((1u << k) <= n)
    k++;
  return k;
}

/* ---- Free-XOR gate primitives with constant folding ---- */

static void count_op(BristolBuild *b, BristolOp op) {
  switch (op) {
    case BRISTOL_AND: b->ands++; return;
    case BRISTOL_XOR: b->xors++; return;
    case BRISTOL_INV: b->invs++; return;
  }
}

static uint32_t emit_gate(BristolBuild *b, BristolOp op, uint32_t a, uint32_t bv) {
  uint32_t g;
  if (b->over)
    return BRISTOL_K0;
  if (b->count >= BRISTOL_GATE_MAX) {
    b->over = 1;
    return BRISTOL_K0;
  }
  g = b->count++;
  count_op(b, op);
  if (b->gates != NULL) {
    b->gates[g].op = op;
    b->gates[g].a = a;
    b->gates[g].b = bv;
  }
  return b->inputs + g;
}

/* XOR(0, 0) once: a real constant-0 wire (inputs >= 1 always). */
static uint32_t emit_zero(BristolBuild *b) {
  if (b->zero_wire == BRISTOL_NONE)
    b->zero_wire = emit_gate(b, BRISTOL_XOR, 0u, 0u);
  return b->zero_wire;
}

static uint32_t emit_inv(BristolBuild *b, uint32_t a) {
  if (a == BRISTOL_K0)
    return BRISTOL_K1;
  if (a == BRISTOL_K1)
    return BRISTOL_K0;
  return emit_gate(b, BRISTOL_INV, a, a);
}

static uint32_t emit_xor(BristolBuild *b, uint32_t a, uint32_t bv) {
  if (a == bv)
    return BRISTOL_K0;
  if (a == BRISTOL_K0)
    return bv;
  if (bv == BRISTOL_K0)
    return a;
  if (a == BRISTOL_K1)
    return emit_inv(b, bv);
  if (bv == BRISTOL_K1)
    return emit_inv(b, a);
  return emit_gate(b, BRISTOL_XOR, a, bv);
}

static uint32_t emit_and(BristolBuild *b, uint32_t a, uint32_t bv) {
  if (a == BRISTOL_K0 || bv == BRISTOL_K0)
    return BRISTOL_K0;
  if (a == BRISTOL_K1)
    return bv;
  if (bv == BRISTOL_K1)
    return a;
  if (a == bv)
    return a;
  return emit_gate(b, BRISTOL_AND, a, bv);
}

/* a | b = a ^ (b ^ (a & b)): 1 AND, 2 XORs. */
static uint32_t emit_or(BristolBuild *b, uint32_t a, uint32_t bv) {
  uint32_t ab;
  if (a == BRISTOL_K1 || bv == BRISTOL_K1)
    return BRISTOL_K1;
  if (a == BRISTOL_K0)
    return bv;
  if (bv == BRISTOL_K0)
    return a;
  if (a == bv)
    return a;
  ab = emit_and(b, a, bv);
  return emit_xor(b, a, emit_xor(b, bv, ab));
}

/* s ? x : y = y ^ (s & (x ^ y)): at most 1 AND. */
static uint32_t emit_mux1(BristolBuild *b, uint32_t s, uint32_t x, uint32_t y) {
  if (s == BRISTOL_K0)
    return y;
  if (s == BRISTOL_K1)
    return x;
  if (x == y)
    return x;
  if (y == BRISTOL_K0)
    return emit_and(b, s, x);
  if (x == BRISTOL_K0 && y == BRISTOL_K1)
    return emit_inv(b, s);
  return emit_xor(b, y, emit_and(b, s, emit_xor(b, x, y)));
}

static void emit_mux_vec(BristolBuild *b, uint32_t s, const uint32_t *x,
                         const uint32_t *y, uint32_t len, uint32_t *out) {
  uint32_t k;
  for (k = 0u; k < len; k++)
    out[k] = emit_mux1(b, s, x[k], y[k]);
}

/* Kolesnikov-Schneider a > b on W bits LSB-first, at most W ANDs:
   c_{k+1} = a_k ^ ((a_k ^ c_k) & (b_k ^ c_k)), c_0 = 0. */
static uint32_t emit_gt(BristolBuild *b, const uint32_t *a, const uint32_t *bv, uint32_t w) {
  uint32_t c = BRISTOL_K0;
  uint32_t k;
  for (k = 0u; k < w; k++) {
    uint32_t x = emit_xor(b, a[k], c);
    uint32_t y = emit_xor(b, bv[k], c);
    c = emit_xor(b, a[k], emit_and(b, x, y));
  }
  return c;
}

/* a >= k = NOT (k > a); trailing zero bits of k fold away. */
static uint32_t emit_ge_const(BristolBuild *b, const uint32_t *a, uint32_t w, uint64_t k) {
  uint32_t kv[BRISTOL_BITS_MAX];
  uint32_t i;
  if (k == 0u)
    return BRISTOL_K1;
  for (i = 0u; i < w; i++)
    kv[i] = ((k >> i) & 1u) != 0u ? BRISTOL_K1 : BRISTOL_K0;
  return emit_inv(b, emit_gt(b, kv, a, w));
}

/* ---- Tail output alignment (0 extra ANDs) ---- */

static int tail_aligned(const BristolBuild *b, const uint32_t *raw, uint32_t n) {
  uint32_t i;
  if (b->count < n)
    return 0;
  for (i = 0u; i < n; i++) {
    if (raw[i] != b->inputs + b->count - n + i)
      return 0;
  }
  return 1;
}

static int needs_zero(const uint32_t *raw, uint32_t n) {
  uint32_t i;
  for (i = 0u; i < n; i++) {
    if (raw[i] != BRISTOL_K0)
      return 1;
  }
  return 0;
}

static void tail_gate(BristolBuild *b, uint32_t w, uint32_t z) {
  if (w == BRISTOL_K0) {
    emit_gate(b, BRISTOL_XOR, 0u, 0u);
    return;
  }
  if (w == BRISTOL_K1) {
    emit_gate(b, BRISTOL_INV, z, z);
    return;
  }
  emit_gate(b, BRISTOL_XOR, w, z);
}

/* Puts RAW[0 .. n-1] on the last n wires, in order. */
static void emit_tail_outputs(BristolBuild *b, const uint32_t *raw, uint32_t n) {
  uint32_t z = BRISTOL_NONE;
  uint32_t i;
  if (tail_aligned(b, raw, n))
    return;
  if (needs_zero(raw, n))
    z = emit_zero(b);
  for (i = 0u; i < n; i++)
    tail_gate(b, raw[i], z);
}

/* ---- Auction circuit (T3 semantics and wire order) ---- */

static void emit_leaf(BristolBuild *b, const BristolCircuit *c, uint32_t slot, BristolNode *out) {
  uint32_t w = c->bid_bits;
  uint32_t base = slot * (w + 1u);
  uint32_t k;
  out->has = base;
  for (k = 0u; k < w; k++) {
    out->top[k] = emit_and(b, base, base + 1u + k);
    out->sec[k] = BRISTOL_K0;
  }
  for (k = 0u; k < c->idx_bits; k++)
    out->win[k] = ((slot >> k) & 1u) != 0u ? BRISTOL_K1 : BRISTOL_K0;
}

static void emit_merge_second(BristolBuild *b, uint32_t r_wins, const BristolNode *left,
                              const BristolNode *right, uint32_t w, BristolNode *out) {
  uint32_t cand1[BRISTOL_BITS_MAX];
  uint32_t cand2[BRISTOL_BITS_MAX];
  uint32_t c1_gt;
  emit_mux_vec(b, r_wins, left->top, left->sec, w, cand1);
  emit_mux_vec(b, r_wins, right->sec, right->top, w, cand2);
  c1_gt = emit_gt(b, cand1, cand2, w);
  emit_mux_vec(b, c1_gt, cand1, cand2, w, out->sec);
}

static void emit_tree(BristolBuild *b, const BristolCircuit *c, uint32_t lo,
                      uint32_t count, BristolNode *out) {
  uint32_t w = c->bid_bits;
  uint32_t left_n;
  BristolNode left;
  BristolNode right;
  uint32_t gt;
  uint32_t l_holds;
  uint32_t r_wins;
  if (count == 1u) {
    emit_leaf(b, c, lo, out);
    return;
  }
  left_n = count / 2u;
  emit_tree(b, c, lo, left_n, &left);
  emit_tree(b, c, lo + left_n, count - left_n, &right);
  /* Strict right > left: the lower index keeps ties (law A4). */
  gt = emit_gt(b, right.top, left.top, w);
  l_holds = emit_and(b, left.has, emit_inv(b, gt));
  r_wins = emit_and(b, right.has, emit_inv(b, l_holds));
  out->has = emit_or(b, left.has, right.has);
  emit_mux_vec(b, r_wins, right.top, left.top, w, out->top);
  emit_mux_vec(b, r_wins, right.win, left.win, c->idx_bits, out->win);
  if (c->second)
    emit_merge_second(b, r_wins, &left, &right, w, out);
}

static void emit_price_second(BristolBuild *b, uint32_t sale, const BristolNode *root,
                              uint32_t w, uint64_t res, uint32_t *price) {
  uint32_t ge_sr = emit_ge_const(b, root->sec, w, res);
  uint32_t k;
  for (k = 0u; k < w; k++) {
    uint32_t rbit = ((res >> k) & 1u) != 0u ? BRISTOL_K1 : BRISTOL_K0;
    uint32_t p_raw = emit_mux1(b, ge_sr, root->sec[k], rbit);
    price[k] = emit_and(b, sale, p_raw);
  }
}

static void emit_price_first(BristolBuild *b, uint32_t sale, const BristolNode *root,
                             uint32_t w, uint32_t *price) {
  uint32_t k;
  for (k = 0u; k < w; k++)
    price[k] = emit_and(b, sale, root->top[k]);
}

static void emit_auction_body(BristolBuild *b, const BristolCircuit *c) {
  BristolNode root;
  uint32_t raw[BRISTOL_OUT_MAX];
  uint64_t res = (uint64_t)c->reserve;
  uint32_t w = c->bid_bits;
  uint32_t sale;
  uint32_t k;
  emit_tree(b, c, 0u, c->bids, &root);
  sale = emit_and(b, root.has, emit_ge_const(b, root.top, w, res));
  raw[0] = sale;
  for (k = 0u; k < c->idx_bits; k++)
    raw[1u + k] = emit_and(b, sale, root.win[k]);
  if (c->second)
    emit_price_second(b, sale, &root, w, res, raw + 1u + c->idx_bits);
  else
    emit_price_first(b, sale, &root, w, raw + 1u + c->idx_bits);
  emit_tail_outputs(b, raw, 1u + c->idx_bits + w);
}

/* ---- Amendment tally circuit (guest `authorize`) ---- */

/* Free-XOR full adder: 1 AND, 3 XORs. */
static void emit_fa(BristolBuild *b, uint32_t x, uint32_t y, uint32_t cin,
                    uint32_t *s, uint32_t *c) {
  uint32_t t1 = emit_xor(b, x, cin);
  uint32_t t2 = emit_xor(b, y, cin);
  *s = emit_xor(b, x, t2);
  *c = emit_xor(b, cin, emit_and(b, t1, t2));
}

static void emit_ha(BristolBuild *b, uint32_t x, uint32_t y, uint32_t *s, uint32_t *c) {
  *s = emit_xor(b, x, y);
  *c = emit_and(b, x, y);
}

/* Reduces col[0 .. len-1] (weight 2^bit) to one sum bit; the carries go to
   next[0 .. *next_len - 1]. floor(len / 2) adders, 1 AND each. */
static uint32_t compress_column(BristolBuild *b, BristolTallyTmp *t, uint32_t len,
                                uint32_t *next_len) {
  uint32_t head = 0u;
  uint32_t tail = len;
  uint32_t s;
  uint32_t c;
  *next_len = 0u;
  while (tail - head >= 3u) {
    emit_fa(b, t->col[head], t->col[head + 1u], t->col[head + 2u], &s, &c);
    head += 3u;
    t->col[tail++] = s;
    t->next[(*next_len)++] = c;
  }
  if (tail - head == 2u) {
    emit_ha(b, t->col[head], t->col[head + 1u], &s, &c);
    head += 2u;
    t->col[tail++] = s;
    t->next[(*next_len)++] = c;
  }
  return tail - head == 1u ? t->col[head] : BRISTOL_K0;
}

static void emit_tally_body(BristolBuild *b, const BristolCircuit *c, BristolTallyTmp *t) {
  uint32_t n = c->inputs;
  uint32_t cnt_bits = tally_bits(n);
  uint32_t sum[BRISTOL_TALLY_BITS_MAX];
  uint32_t len = n;
  uint32_t raw;
  uint32_t i;
  if (c->threshold == 0) {
    raw = BRISTOL_K1;
    emit_tail_outputs(b, &raw, 1u);
    return;
  }
  if (c->threshold > (int64_t)n) {
    raw = BRISTOL_K0;
    emit_tail_outputs(b, &raw, 1u);
    return;
  }
  for (i = 0u; i < n; i++)
    t->col[i] = i;
  for (i = 0u; i < cnt_bits; i++) {
    uint32_t next_len;
    sum[i] = compress_column(b, t, len, &next_len);
    memcpy(t->col, t->next, (size_t)next_len * sizeof *t->col);
    len = next_len;
  }
  raw = emit_ge_const(b, sum, cnt_bits, (uint64_t)c->threshold);
  emit_tail_outputs(b, &raw, 1u);
}

/* ---- Build, validate, refuse ---- */

static void emit_body(BristolBuild *b, const BristolCircuit *c, BristolTallyTmp *t) {
  switch (c->kind) {
    case BRISTOL_AUCTION:
      emit_auction_body(b, c);
      return;
    case BRISTOL_TALLY:
      emit_tally_body(b, c, t);
      return;
  }
}

static void build_init(BristolBuild *b, uint32_t inputs, BristolGate *gates) {
  memset(b, 0, sizeof *b);
  b->inputs = inputs;
  b->zero_wire = BRISTOL_NONE;
  b->gates = gates;
}

static int gate_ok(const BristolGate *g, uint32_t limit) {
  switch (g->op) {
    case BRISTOL_AND:
    case BRISTOL_XOR:
      return g->a < limit && g->b < limit;
    case BRISTOL_INV:
      return g->a < limit && g->b == g->a;
  }
  return 0;
}

static BristolStatus check_circuit(const BristolCircuit *c) {
  uint32_t g;
  if (c->gate_count < 1u || c->gate_count > BRISTOL_GATE_MAX ||
      c->gate_count < c->out_count)
    return BRISTOL_FAULT_SHAPE;
  for (g = 0u; g < c->gate_count; g++) {
    if (!gate_ok(&c->gates[g], c->inputs + g))
      return BRISTOL_FAULT_SHAPE;
  }
  return BRISTOL_OK;
}

static BristolStatus build_circuit(Arena *arena, BristolCircuit *c) {
  BristolBuild b1;
  BristolBuild b2;
  BristolTallyTmp *t = NULL;
  if (c->kind == BRISTOL_TALLY)
    t = arena_alloc(arena, sizeof *t);
  if (c->kind == BRISTOL_TALLY && t == NULL)
    return BRISTOL_OOM;
  build_init(&b1, c->inputs, NULL);
  emit_body(&b1, c, t);
  if (b1.over)
    return BRISTOL_REFUSE_GATES;
  c->gates = arena_alloc(arena, ((size_t)b1.count + 1u) * sizeof *c->gates);
  if (c->gates == NULL)
    return BRISTOL_OOM;
  build_init(&b2, c->inputs, c->gates);
  emit_body(&b2, c, t);
  if (b2.over || b2.count != b1.count || b2.ands != b1.ands ||
      b2.xors != b1.xors || b2.invs != b1.invs)
    return BRISTOL_FAULT_SHAPE;
  c->gate_count = b2.count;
  c->ands = b2.ands;
  c->xors = b2.xors;
  c->invs = b2.invs;
  return check_circuit(c);
}

static BristolStatus init_auction(const ParamsRec *p, uint32_t bids, uint32_t bid_bits,
                                  BristolCircuit *c) {
  c->second = strcmp(p->rule, "secondPrice") == 0;
  c->reserve = p->reserve;
  c->bids = bids;
  c->bid_bits = bid_bits;
  c->idx_bits = bristol_clog2(bids);
  c->inputs = bids * (bid_bits + 1u);
  c->in_values = bids;
  c->in_width = bid_bits + 1u;
  c->out_values = 3u;
  c->out_sizes[0] = 1u;
  c->out_sizes[1] = c->idx_bits;
  c->out_sizes[2] = bid_bits;
  c->out_count = 1u + c->idx_bits + bid_bits;
  if (p->reserve < 0)
    return BRISTOL_REFUSE_RESERVE;
  if (bid_bits < 64u && (uint64_t)p->reserve >= (1ULL << bid_bits))
    return BRISTOL_REFUSE_RESERVE;
  return BRISTOL_OK;
}

static BristolStatus init_tally(const ParamsRec *p, BristolCircuit *c) {
  c->members = p->n;
  c->threshold = p->ta;
  if (p->n < (int64_t)BRISTOL_MEMBERS_MIN || p->n > (int64_t)BRISTOL_MEMBERS_MAX)
    return BRISTOL_REFUSE_MEMBERS;
  if (p->ta < 0)
    return BRISTOL_REFUSE_THRESHOLD;
  c->inputs = (uint32_t)p->n;
  c->in_values = c->inputs;
  c->in_width = 1u;
  c->out_values = 1u;
  c->out_sizes[0] = 1u;
  c->out_count = 1u;
  return BRISTOL_OK;
}

static BristolStatus init_circuit(const ParamsRec *p, BristolKind kind, uint32_t bids,
                                  uint32_t bid_bits, BristolCircuit *c) {
  memset(c, 0, sizeof *c);
  c->name = p->name;
  c->kind = kind;
  switch (kind) {
    case BRISTOL_AUCTION:
      return init_auction(p, bids, bid_bits, c);
    case BRISTOL_TALLY:
      return init_tally(p, c);
  }
  return BRISTOL_FAULT_SHAPE;
}

static int report_status(Machine *m, BristolStatus st, const BristolCircuit *c) {
  switch (st) {
    case BRISTOL_OK:
      return 1;
    case BRISTOL_REFUSE_RESERVE:
      return diag_fail(m->diag, "REFUSE_BRISTOL", c->name,
                       "reserve %lld does not fit in %u bid bits",
                       (long long)c->reserve, c->bid_bits);
    case BRISTOL_REFUSE_MEMBERS:
      return diag_fail(m->diag, "REFUSE_BRISTOL", c->name,
                       "committee size %lld out of range 1..1024", (long long)c->members);
    case BRISTOL_REFUSE_THRESHOLD:
      return diag_fail(m->diag, "REFUSE_BRISTOL", c->name,
                       "amend threshold %lld is negative", (long long)c->threshold);
    case BRISTOL_REFUSE_GATES:
      return diag_fail(m->diag, "REFUSE_BRISTOL", c->name,
                       "circuit exceeds %u gates", BRISTOL_GATE_MAX);
    case BRISTOL_FAULT_SHAPE:
      return diag_fail(m->diag, "INTERNAL", c->name, "invalid Bristol circuit wire shape");
    case BRISTOL_OOM:
      return diag_fail(m->diag, "OOM", c->name, "out of memory");
  }
  return 0;
}

static const ParamsRec *find_params(const ParamsRec *params, uint32_t count, const char *name) {
  uint32_t i;
  for (i = 0u; i < count; i++) {
    if (strcmp(params[i].name, name) == 0)
      return &params[i];
  }
  return NULL;
}

static int select_named(Machine *m, const ParamsRec *params, uint32_t count,
                        const char *name, const ParamsRec **out) {
  *out = find_params(params, count, name);
  if (*out == NULL)
    return diag_fail(m->diag, "REFUSE_BRISTOL", "bristol", "unknown closed Params '%s'", name);
  return 1;
}

static int select_params(Machine *m, const char *params_name, const ParamsRec **out) {
  ParamsRec *params = NULL;
  uint32_t count = 0u;
  if (!report_params(m, &params, &count))
    return 0;
  if (params_name != NULL)
    return select_named(m, params, count, params_name, out);
  if (count == 0u)
    return diag_fail(m->diag, "REFUSE_BRISTOL", "bristol",
                     "no closed Params definition in program");
  if (count > 1u)
    return diag_fail(m->diag, "REFUSE_BRISTOL", "bristol",
                     "program defines %u Params; pass --params NAME", count);
  *out = &params[0];
  return 1;
}

/* ---- Bristol Fashion text writer ---- */

static int write_header(const BristolCircuit *c, FILE *file) {
  uint32_t i;
  int ok = fprintf(file, "%u %u\n%u", c->gate_count, c->inputs + c->gate_count,
                   c->in_values) >= 0;
  for (i = 0u; ok && i < c->in_values; i++)
    ok = fprintf(file, " %u", c->in_width) >= 0;
  ok = ok && fprintf(file, "\n%u", c->out_values) >= 0;
  for (i = 0u; ok && i < c->out_values; i++)
    ok = fprintf(file, " %u", c->out_sizes[i]) >= 0;
  return ok && fputs("\n\n", file) != EOF;
}

static int write_gate(const BristolGate *g, uint32_t out, FILE *file) {
  switch (g->op) {
    case BRISTOL_AND:
      return fprintf(file, "2 1 %u %u %u AND\n", g->a, g->b, out) >= 0;
    case BRISTOL_XOR:
      return fprintf(file, "2 1 %u %u %u XOR\n", g->a, g->b, out) >= 0;
    case BRISTOL_INV:
      return fprintf(file, "1 1 %u %u INV\n", g->a, out) >= 0;
  }
  return 0;
}

static int write_circuit(Machine *m, const BristolCircuit *c, FILE *file) {
  uint32_t g;
  int ok = write_header(c, file);
  for (g = 0u; ok && g < c->gate_count; g++)
    ok = write_gate(&c->gates[g], c->inputs + g, file);
  ok = ok && fflush(file) == 0 && !ferror(file);
  if (!ok)
    return diag_fail(m->diag, "IO", "bristol", "cannot write the circuit");
  return 1;
}

int report_bristol(Machine *m, BristolKind kind, const char *params_name,
                   uint32_t bids, uint32_t bid_bits, FILE *file) {
  const ParamsRec *p = NULL;
  BristolCircuit c;
  BristolStatus st;
  if (!select_params(m, params_name, &p))
    return 0;
  st = init_circuit(p, kind, bids, bid_bits, &c);
  st = st == BRISTOL_OK ? build_circuit(m->arena, &c) : st;
  if (st != BRISTOL_OK)
    return report_status(m, st, &c);
  return write_circuit(m, &c, file);
}
