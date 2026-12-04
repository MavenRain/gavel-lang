/* Independent clear Boolean simulator and structural validator for T3
   `langc tfhe` RFC 8785 (JCS) JSON Lines output (S13, Q-S13-1 (a), Q-S13-2 (a)). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "front/base.h"
#include "jcs.h"
#include "jsonin.h"

#define SIM_GATE_MAX 65536u
#define SIM_BIDS_MIN 2u
#define SIM_BIDS_MAX 1024u
#define SIM_BITS_MIN 1u
#define SIM_BITS_MAX 64u
#define SIM_IDX_BITS_MAX 10u
#define SIM_FILE_MAX (64u << 20)
#define SIM_ARENA_MAX (256u << 20)
#define SIM_RAND_COUNT 512u

typedef enum {
  SIM_AND = 0,
  SIM_OR,
  SIM_XOR,
  SIM_NAND,
  SIM_NOR,
  SIM_XNOR,
  SIM_NOT
} SimOp;

typedef struct {
  SimOp op;
  uint32_t a;
  uint32_t b;
} SimGate;

typedef struct {
  uint32_t bids;
  uint32_t bid_bits;
  uint32_t circuits;
} ProgInfo;

typedef struct {
  const char *name;
  int second_price;
  uint64_t reserve;
  uint32_t bids;
  uint32_t bid_bits;
  uint32_t idx_bits;
  uint32_t inputs;
  uint32_t gate_count;
  uint32_t not_count;
  uint32_t depth;
  uint32_t bound;
  SimGate *gates;
  uint32_t sale;
  uint32_t winner[SIM_IDX_BITS_MAX];
  uint32_t price[SIM_BITS_MAX];
} SimCircuit;

typedef struct {
  const SimCircuit *c;
  uint64_t *wires;
  uint32_t count;
  uint8_t want_sale[64];
  uint32_t want_win[64];
  uint64_t want_price[64];
  uint64_t vectors;
  uint64_t mismatches;
} SimBatch;

static int fail_msg(const char *path, const char *what) {
  fprintf(stderr, "FAIL tfhetool %s: %s\n", path, what);
  return 0;
}

static uint32_t sim_clog2(uint32_t x) {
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

static uint32_t sim_depth_bound(int second_price, uint32_t bids, uint32_t bid_bits) {
  uint32_t c = 1u + 2u * sim_clog2(bid_bits);
  uint32_t h = sim_clog2(bids);
  uint32_t d_top = 1u + h * (c + 4u);
  return second_price ? d_top + 2u * c + 5u : d_top + c + 2u;
}

static uint64_t bit_mask(uint32_t w) {
  return w >= 64u ? ~0ULL : (1ULL << w) - 1ULL;
}

static int parse_u64_text(const char *s, size_t len, uint64_t *out) {
  uint64_t v = 0u;
  size_t i;
  if (len == 0u)
    return 0;
  if (len > 1u && s[0] == '0')
    return 0;
  for (i = 0u; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    uint64_t d;
    if (c < '0' || c > '9')
      return 0;
    d = (uint64_t)(c - '0');
    if (v > (UINT64_MAX - d) / 10u)
      return 0;
    v = v * 10u + d;
  }
  *out = v;
  return 1;
}

static int json_as_u64(const JsonValue *v, uint64_t *out) {
  if (v == NULL || v->kind != JSON_NUMBER)
    return 0;
  return parse_u64_text(v->text, v->len, out);
}

static int req_u64(const JsonValue *obj, const char *key, uint64_t *out) {
  return json_as_u64(json_member(obj, key), out);
}

static int req_u32(const JsonValue *obj, const char *key, uint32_t *out) {
  uint64_t v = 0u;
  if (!req_u64(obj, key, &v) || v > UINT32_MAX)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

static int req_u64_eq(const JsonValue *obj, const char *key, uint64_t want) {
  uint64_t got = 0u;
  return req_u64(obj, key, &got) && got == want;
}

static int req_str(const JsonValue *obj, const char *key, const char **out) {
  const char *s = json_get_string(json_member(obj, key));
  if (s == NULL)
    return 0;
  *out = s;
  return 1;
}

static int req_str_eq(const JsonValue *obj, const char *key, const char *want) {
  const char *got = NULL;
  return req_str(obj, key, &got) && strcmp(got, want) == 0;
}

static int req_array(const JsonValue *obj, const char *key, const JsonValue **out) {
  const JsonValue *v = json_member(obj, key);
  if (v == NULL || v->kind != JSON_ARRAY)
    return 0;
  *out = v;
  return 1;
}

static int check_jcs_line(Arena *arena, const JsonValue *v, const char *line, size_t len) {
  JcsBuf buf;
  buf.cap = len + 64u;
  buf.bytes = arena_alloc(arena, buf.cap);
  buf.len = 0u;
  if (buf.bytes == NULL)
    return 0;
  if (jcs_write(v, &buf) != JCS_OK)
    return 0;
  return buf.len == len && memcmp(buf.bytes, line, len) == 0;
}

static int check_tfhe_params(const JsonValue *tp) {
  if (tp == NULL || tp->kind != JSON_OBJECT || tp->count != 14u)
    return 0;
  return req_str_eq(tp, "set", "V1_4_PARAM_MESSAGE_2_CARRY_2_KS_PBS_TUNIFORM_2M128") &&
         req_str_eq(tp, "keygen", "EXTERNAL") &&
         req_u64_eq(tp, "lwe_n", 918u) &&
         req_u64_eq(tp, "glwe_k", 1u) &&
         req_u64_eq(tp, "poly_n", 2048u) &&
         req_str_eq(tp, "q", "18446744073709551616") &&
         req_u64_eq(tp, "q_bits", 64u) &&
         req_u64_eq(tp, "ks_base_log", 4u) &&
         req_u64_eq(tp, "ks_level", 4u) &&
         req_u64_eq(tp, "pbs_base_log", 23u) &&
         req_u64_eq(tp, "pbs_level", 1u) &&
         req_u64_eq(tp, "security_bits", 128u) &&
         req_u64_eq(tp, "share_noise_bound", 70368744177664ULL) &&
         req_u64_eq(tp, "share_noise_bound_bits", 46u);
}

static int check_program_line(const JsonValue *obj, uint32_t circuit_lines, ProgInfo *out) {
  if (obj->kind != JSON_OBJECT || obj->count != 7u)
    return 0;
  if (!req_u64_eq(obj, "gavel", 1u) || !req_str_eq(obj, "kind", "program"))
    return 0;
  if (!req_u64_eq(obj, "gate_max", SIM_GATE_MAX))
    return 0;
  if (!req_u32(obj, "bids", &out->bids) || !req_u32(obj, "bid_bits", &out->bid_bits))
    return 0;
  if (!req_u32(obj, "circuits", &out->circuits))
    return 0;
  if (out->bids < SIM_BIDS_MIN || out->bids > SIM_BIDS_MAX)
    return 0;
  if (out->bid_bits < SIM_BITS_MIN || out->bid_bits > SIM_BITS_MAX)
    return 0;
  if (out->circuits != circuit_lines)
    return 0;
  return check_tfhe_params(json_member(obj, "tfhe_params"));
}

static int parse_op(const char *s, SimOp *out) {
  if (strcmp(s, "AND") == 0)  { *out = SIM_AND;  return 1; }
  if (strcmp(s, "OR") == 0)   { *out = SIM_OR;   return 1; }
  if (strcmp(s, "XOR") == 0)  { *out = SIM_XOR;  return 1; }
  if (strcmp(s, "NAND") == 0) { *out = SIM_NAND; return 1; }
  if (strcmp(s, "NOR") == 0)  { *out = SIM_NOR;  return 1; }
  if (strcmp(s, "XNOR") == 0) { *out = SIM_XNOR; return 1; }
  if (strcmp(s, "NOT") == 0)  { *out = SIM_NOT;  return 1; }
  return 0;
}

static int parse_gate(const JsonValue *item, uint32_t limit, SimGate *out) {
  const JsonValue *v0;
  const JsonValue *v1;
  const JsonValue *v2;
  const char *op_s;
  uint64_t a = 0u;
  uint64_t bv = 0u;
  if (item->kind != JSON_ARRAY || item->count != 3u)
    return 0;
  v0 = item->first;
  v1 = v0->next;
  v2 = v1->next;
  op_s = json_get_string(v0);
  if (op_s == NULL || !parse_op(op_s, &out->op))
    return 0;
  if (!json_as_u64(v1, &a) || !json_as_u64(v2, &bv))
    return 0;
  if (a >= (uint64_t)limit || bv >= (uint64_t)limit)
    return 0;
  if (out->op == SIM_NOT && bv != a)
    return 0;
  out->a = (uint32_t)a;
  out->b = (uint32_t)bv;
  return 1;
}

static int parse_wire_vec(const JsonValue *arr, uint32_t want_len, uint32_t total, uint32_t *out) {
  const JsonValue *cur;
  uint32_t i = 0u;
  if (arr->count != (size_t)want_len)
    return 0;
  for (cur = arr->first; cur != NULL; cur = cur->next) {
    uint64_t w = 0u;
    if (!json_as_u64(cur, &w) || w >= (uint64_t)total)
      return 0;
    out[i++] = (uint32_t)w;
  }
  return i == want_len;
}

static int parse_rule(const char *s, int *second_price) {
  if (strcmp(s, "firstPrice") == 0) {
    *second_price = 0;
    return 1;
  }
  if (strcmp(s, "secondPrice") == 0) {
    *second_price = 1;
    return 1;
  }
  return 0;
}

static int check_circuit_header(const JsonValue *obj, const ProgInfo *prog, SimCircuit *c) {
  const char *rule_s = NULL;
  uint32_t bids = 0u;
  uint32_t bits = 0u;
  uint32_t inputs = 0u;
  if (obj->kind != JSON_OBJECT || obj->count != 16u)
    return 0;
  if (!req_u64_eq(obj, "gavel", 1u) || !req_str_eq(obj, "kind", "circuit"))
    return 0;
  if (!req_str(obj, "name", &c->name) || c->name[0] == '\0')
    return 0;
  if (!req_str(obj, "rule", &rule_s) || !parse_rule(rule_s, &c->second_price))
    return 0;
  if (!req_u32(obj, "bids", &bids) || !req_u32(obj, "bid_bits", &bits))
    return 0;
  if (bids != prog->bids || bits != prog->bid_bits)
    return 0;
  if (!req_u32(obj, "inputs", &inputs) || inputs != bids * (bits + 1u))
    return 0;
  if (!req_u64(obj, "reserve", &c->reserve))
    return 0;
  if (bits < 64u && c->reserve >= (1ULL << bits))
    return 0;
  if (!req_u32(obj, "gate_count", &c->gate_count) || c->gate_count > SIM_GATE_MAX)
    return 0;
  if (!req_u32(obj, "nots", &c->not_count))
    return 0;
  if (!req_u32(obj, "depth", &c->depth) || !req_u32(obj, "bound", &c->bound))
    return 0;
  c->bids = bids;
  c->bid_bits = bits;
  c->idx_bits = sim_clog2(bids);
  c->inputs = inputs;
  return 1;
}

static int parse_and_check_circuit(Arena *arena, const JsonValue *obj,
                                   const ProgInfo *prog, SimCircuit *c) {
  const JsonValue *gates_arr = NULL;
  const JsonValue *win_arr = NULL;
  const JsonValue *price_arr = NULL;
  const JsonValue *cur;
  uint32_t *d;
  uint32_t total;
  uint32_t g = 0u;
  uint32_t nots = 0u;
  uint32_t max_d;
  uint32_t k;
  uint32_t want_bound;
  memset(c, 0, sizeof *c);
  if (!check_circuit_header(obj, prog, c))
    return 0;
  if (!req_array(obj, "gates", &gates_arr) || gates_arr->count != (size_t)c->gate_count)
    return 0;
  if (!req_array(obj, "winner", &win_arr) || !req_array(obj, "price", &price_arr))
    return 0;
  total = c->inputs + c->gate_count;
  if (!req_u32(obj, "sale", &c->sale) || c->sale >= total)
    return 0;
  if (!parse_wire_vec(win_arr, c->idx_bits, total, c->winner))
    return 0;
  if (!parse_wire_vec(price_arr, c->bid_bits, total, c->price))
    return 0;
  c->gates = arena_alloc(arena, ((size_t)c->gate_count + 1u) * sizeof *c->gates);
  d = arena_alloc(arena, ((size_t)total + 1u) * sizeof *d);
  if (c->gates == NULL || d == NULL)
    return 0;
  memset(d, 0, (size_t)c->inputs * sizeof *d);
  for (cur = gates_arr->first; cur != NULL; cur = cur->next) {
    uint32_t w = c->inputs + g;
    uint32_t da;
    uint32_t db;
    uint32_t dm;
    if (!parse_gate(cur, w, &c->gates[g]))
      return 0;
    da = d[c->gates[g].a];
    db = d[c->gates[g].b];
    dm = da > db ? da : db;
    d[w] = c->gates[g].op == SIM_NOT ? da : dm + 1u;
    nots += c->gates[g].op == SIM_NOT ? 1u : 0u;
    g++;
  }
  max_d = d[c->sale];
  for (k = 0u; k < c->idx_bits; k++)
    max_d = d[c->winner[k]] > max_d ? d[c->winner[k]] : max_d;
  for (k = 0u; k < c->bid_bits; k++)
    max_d = d[c->price[k]] > max_d ? d[c->price[k]] : max_d;
  want_bound = sim_depth_bound(c->second_price, c->bids, c->bid_bits);
  if (nots != c->not_count || max_d != c->depth)
    return 0;
  if (c->bound != want_bound || max_d > want_bound)
    return 0;
  return 1;
}

static void clear_outcome(int second_price, uint64_t reserve, uint32_t bids,
                          const uint8_t *live, const uint64_t *bid,
                          uint8_t *sale_out, uint32_t *win_out, uint64_t *price_out) {
  int has = 0;
  uint64_t top = 0u;
  uint32_t win = 0u;
  uint64_t sec = 0u;
  uint32_t i;
  for (i = 0u; i < bids; i++) {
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
  for (i = 0u; i < bids; i++) {
    if (live[i] && i != win && bid[i] > sec)
      sec = bid[i];
  }
  *price_out = sec > reserve ? sec : reserve;
}

static uint64_t eval_gate(SimOp op, uint64_t a, uint64_t b) {
  switch (op) {
    case SIM_AND:  return a & b;
    case SIM_OR:   return a | b;
    case SIM_XOR:  return a ^ b;
    case SIM_NAND: return ~(a & b);
    case SIM_NOR:  return ~(a | b);
    case SIM_XNOR: return ~(a ^ b);
    case SIM_NOT:  return ~a;
  }
  return 0u;
}

static void batch_check_lane(SimBatch *b, uint32_t lane) {
  const SimCircuit *c = b->c;
  uint8_t got_sale = (uint8_t)((b->wires[c->sale] >> lane) & 1ULL);
  uint32_t got_win = 0u;
  uint64_t got_price = 0u;
  uint32_t k;
  for (k = 0u; k < c->idx_bits; k++)
    got_win |= (uint32_t)(((b->wires[c->winner[k]] >> lane) & 1ULL) << k);
  for (k = 0u; k < c->bid_bits; k++)
    got_price |= ((b->wires[c->price[k]] >> lane) & 1ULL) << k;
  if (got_sale == b->want_sale[lane] && got_win == b->want_win[lane] && got_price == b->want_price[lane])
    return;
  if (b->mismatches == 0u) {
    fprintf(stderr, "FAIL tfhe sim %s: got (%u,%u,%llu) want (%u,%u,%llu)\n",
            c->name, (unsigned)got_sale, (unsigned)got_win, (unsigned long long)got_price,
            (unsigned)b->want_sale[lane], (unsigned)b->want_win[lane],
            (unsigned long long)b->want_price[lane]);
  }
  b->mismatches++;
}

static void batch_flush(SimBatch *b) {
  const SimCircuit *c = b->c;
  uint32_t g;
  uint32_t lane;
  if (b->count == 0u)
    return;
  for (g = 0u; g < c->gate_count; g++) {
    uint64_t va = b->wires[c->gates[g].a];
    uint64_t vb = b->wires[c->gates[g].b];
    b->wires[c->inputs + g] = eval_gate(c->gates[g].op, va, vb);
  }
  for (lane = 0u; lane < b->count; lane++)
    batch_check_lane(b, lane);
  b->count = 0u;
  memset(b->wires, 0, (size_t)c->inputs * sizeof *b->wires);
}

static void batch_push(SimBatch *b, const uint8_t *live, const uint64_t *bid) {
  const SimCircuit *c = b->c;
  uint32_t lane = b->count;
  uint64_t bit = 1ULL << lane;
  uint32_t i;
  uint32_t k;
  for (i = 0u; i < c->bids; i++) {
    uint32_t base = i * (c->bid_bits + 1u);
    if (live[i])
      b->wires[base] |= bit;
    for (k = 0u; k < c->bid_bits; k++) {
      if (((bid[i] >> k) & 1ULL) != 0ULL)
        b->wires[base + 1u + k] |= bit;
    }
  }
  clear_outcome(c->second_price, c->reserve, c->bids, live, bid,
                &b->want_sale[lane], &b->want_win[lane], &b->want_price[lane]);
  b->count++;
  b->vectors++;
  if (b->count == 64u)
    batch_flush(b);
}

static void run_exhaustive(SimBatch *b) {
  const SimCircuit *c = b->c;
  uint32_t total = 1u << c->inputs;
  uint32_t a;
  uint8_t live[SIM_BIDS_MAX];
  uint64_t bid[SIM_BIDS_MAX];
  uint32_t i;
  uint32_t k;
  for (a = 0u; a < total; a++) {
    for (i = 0u; i < c->bids; i++) {
      uint32_t base = i * (c->bid_bits + 1u);
      uint64_t v = 0u;
      live[i] = (uint8_t)((a >> base) & 1u);
      for (k = 0u; k < c->bid_bits; k++)
        v |= (uint64_t)((a >> (base + 1u + k)) & 1u) << k;
      bid[i] = v;
    }
    batch_push(b, live, bid);
  }
  batch_flush(b);
}

static uint64_t xorshift64(uint64_t *state) {
  uint64_t x = *state;
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  *state = x;
  return x;
}

static void push_single_edges(SimBatch *b, uint64_t maxv) {
  const SimCircuit *c = b->c;
  uint8_t live[SIM_BIDS_MAX];
  uint64_t bid[SIM_BIDS_MAX];
  uint64_t vals[5];
  uint32_t i;
  uint32_t v;
  vals[0] = 0u;
  vals[1] = c->reserve > 0u ? c->reserve - 1u : 0u;
  vals[2] = c->reserve;
  vals[3] = c->reserve < maxv ? c->reserve + 1u : maxv;
  vals[4] = maxv;
  memset(live, 0, sizeof live);
  memset(bid, 0, sizeof bid);
  batch_push(b, live, bid);
  for (i = 0u; i < c->bids; i++)
    bid[i] = maxv;
  batch_push(b, live, bid);
  for (i = 0u; i < c->bids; i++) {
    for (v = 0u; v < 5u; v++) {
      memset(live, 0, sizeof live);
      memset(bid, 0, sizeof bid);
      live[i] = 1u;
      bid[i] = vals[v];
      batch_push(b, live, bid);
    }
  }
}

static void push_tie_and_second_edges(SimBatch *b, uint64_t maxv) {
  const SimCircuit *c = b->c;
  uint8_t live[SIM_BIDS_MAX];
  uint64_t bid[SIM_BIDS_MAX];
  uint64_t allv[3];
  uint64_t secv[4];
  uint32_t i;
  uint32_t v;
  allv[0] = 0u;
  allv[1] = c->reserve;
  allv[2] = maxv;
  for (v = 0u; v < 3u; v++) {
    for (i = 0u; i < c->bids; i++) {
      live[i] = 1u;
      bid[i] = allv[v];
    }
    batch_push(b, live, bid);
  }
  for (i = 0u; i + 1u < c->bids; i++) {
    memset(live, 0, sizeof live);
    memset(bid, 0, sizeof bid);
    live[i] = 1u;
    live[i + 1u] = 1u;
    bid[i] = c->reserve;
    bid[i + 1u] = c->reserve;
    batch_push(b, live, bid);
    bid[i] = maxv;
    bid[i + 1u] = maxv;
    batch_push(b, live, bid);
  }
  secv[0] = c->reserve > 0u ? c->reserve - 1u : 0u;
  secv[1] = c->reserve;
  secv[2] = c->reserve < maxv ? c->reserve + 1u : maxv;
  secv[3] = maxv;
  for (v = 0u; v < 4u; v++) {
    memset(live, 0, sizeof live);
    memset(bid, 0, sizeof bid);
    live[0] = 1u;
    live[c->bids - 1u] = 1u;
    bid[0] = maxv;
    bid[c->bids - 1u] = secv[v];
    batch_push(b, live, bid);
    bid[0] = secv[v];
    bid[c->bids - 1u] = maxv;
    batch_push(b, live, bid);
  }
  for (i = 0u; i < c->bids; i++) {
    live[i] = (uint8_t)(i & 1u);
    bid[i] = (i * 17u + c->reserve) & maxv;
  }
  batch_push(b, live, bid);
  for (i = 0u; i < c->bids; i++) {
    live[i] = (uint8_t)((i + 1u) & 1u);
    bid[i] = (i * 31u + c->reserve) & maxv;
  }
  batch_push(b, live, bid);
}

static void run_edges_and_random(SimBatch *b) {
  const SimCircuit *c = b->c;
  uint64_t maxv = bit_mask(c->bid_bits);
  uint64_t rng = 0x9E3779B97F4A7C15ULL ^ ((uint64_t)c->bids << 16) ^ c->reserve;
  uint8_t live[SIM_BIDS_MAX];
  uint64_t bid[SIM_BIDS_MAX];
  uint32_t r;
  uint32_t i;
  push_single_edges(b, maxv);
  push_tie_and_second_edges(b, maxv);
  for (r = 0u; r < SIM_RAND_COUNT; r++) {
    uint64_t density = (r & 3u) == 0u ? 1u : (r & 3u) == 1u ? 3u : 7u;
    for (i = 0u; i < c->bids; i++) {
      uint64_t x = xorshift64(&rng);
      live[i] = (uint8_t)((x & 7u) < density);
      bid[i] = (r & 4u) != 0u ? ((x >> 8) & 15u) & maxv : (x >> 3) & maxv;
    }
    batch_push(b, live, bid);
  }
  batch_flush(b);
}

static int sim_circuit(Arena *arena, const SimCircuit *c, uint64_t *vectors, uint64_t *mismatches) {
  SimBatch b;
  size_t total = (size_t)c->inputs + (size_t)c->gate_count;
  memset(&b, 0, sizeof b);
  b.c = c;
  b.wires = arena_alloc(arena, (total + 1u) * sizeof *b.wires);
  if (b.wires == NULL)
    return 0;
  memset(b.wires, 0, (size_t)c->inputs * sizeof *b.wires);
  if (c->inputs <= 12u)
    run_exhaustive(&b);
  else
    run_edges_and_random(&b);
  *vectors += b.vectors;
  *mismatches += b.mismatches;
  return b.mismatches == 0u;
}

static int read_whole_file(Arena *arena, const char *path, char **out, size_t *len) {
  FILE *f = fopen(path, "rb");
  char *buf;
  size_t n;
  int err;
  if (f == NULL)
    return fail_msg(path, "cannot open file");
  buf = arena_alloc(arena, SIM_FILE_MAX + 1u);
  if (buf == NULL) {
    fclose(f);
    return fail_msg(path, "out of memory");
  }
  n = fread(buf, 1u, SIM_FILE_MAX + 1u, f);
  err = ferror(f);
  fclose(f);
  if (err || n > SIM_FILE_MAX || n == 0u || buf[n - 1u] != '\n')
    return fail_msg(path, "invalid or oversized jsonl file");
  buf[n] = '\0';
  *out = buf;
  *len = n;
  return 1;
}

static uint32_t count_lines(const char *buf, size_t len) {
  uint32_t n = 0u;
  size_t i;
  for (i = 0u; i < len; i++)
    n += buf[i] == '\n' ? 1u : 0u;
  return n;
}

static int check_one_line(Arena *arena, const char *path, const char *line, size_t len,
                          uint32_t idx, uint32_t total_lines, ProgInfo *prog,
                          uint32_t *circuits, uint64_t *vectors, uint64_t *mismatches) {
  Diag diag;
  JsonValue val;
  SimCircuit c;
  diag_init(&diag);
  if (!json_parse(arena, line, len, &val, &diag))
    return fail_msg(path, "invalid JSON line");
  if (!check_jcs_line(arena, &val, line, len))
    return fail_msg(path, "line is not canonical RFC 8785 JCS");
  if (idx == 0u)
    return check_program_line(&val, total_lines - 1u, prog)
             ? 1
             : fail_msg(path, "invalid program line");
  if (!parse_and_check_circuit(arena, &val, prog, &c))
    return fail_msg(path, "invalid circuit line or depth bound");
  *circuits += 1u;
  return sim_circuit(arena, &c, vectors, mismatches);
}

static int check_file(const char *path, uint32_t *circuits, uint64_t *vectors, uint64_t *mismatches) {
  Arena arena;
  char *buf = NULL;
  size_t len = 0u;
  uint32_t total_lines;
  ProgInfo prog;
  size_t pos = 0u;
  uint32_t idx = 0u;
  int ok = 1;
  arena_init(&arena, SIM_ARENA_MAX);
  memset(&prog, 0, sizeof prog);
  if (!read_whole_file(&arena, path, &buf, &len)) {
    arena_release(&arena);
    return 0;
  }
  total_lines = count_lines(buf, len);
  while (ok && pos < len) {
    const char *nl = memchr(buf + pos, '\n', len - pos);
    size_t llen = (size_t)(nl - (buf + pos));
    ok = check_one_line(&arena, path, buf + pos, llen, idx, total_lines, &prog,
                        circuits, vectors, mismatches);
    pos += llen + 1u;
    idx++;
  }
  arena_release(&arena);
  return ok;
}

int main(int argc, char **argv) {
  uint32_t circuits = 0u;
  uint64_t vectors = 0u;
  uint64_t mismatches = 0u;
  int i;
  int ok = 1;
  if (argc < 2) {
    fputs("usage: tfhetool FILE.jsonl...\n", stderr);
    return 2;
  }
  for (i = 1; ok && i < argc; i++)
    ok = check_file(argv[i], &circuits, &vectors, &mismatches);
  if (!ok)
    return 1;
  printf("tfhe sim: %u circuits, %llu vectors, %llu mismatches\n",
         circuits, (unsigned long long)vectors, (unsigned long long)mismatches);
  return 0;
}
