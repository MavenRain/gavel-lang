/* Strict Bristol Fashion verifier and 64-way bit-parallel exhaustive clear
   Boolean simulator for T4 `langc bristol` output (S14, Q-S14-4 (b)). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "front/base.h"

#define BF_GATE_MAX 65536u
#define BF_BIDS_MIN 2u
#define BF_BIDS_MAX 1024u
#define BF_BITS_MIN 1u
#define BF_BITS_MAX 64u
#define BF_IDX_BITS_MAX 10u
#define BF_MEMBERS_MIN 1u
#define BF_MEMBERS_MAX 1024u
#define BF_EXHAUST_MAX_IN 12u
#define BF_FILE_MAX (64u << 20)
#define BF_ARENA_MAX (256u << 20)

typedef enum {
  BF_MODE_AUCTION = 0,
  BF_MODE_TALLY = 1
} BfMode;

typedef enum {
  BF_AND = 0,
  BF_XOR = 1,
  BF_INV = 2
} BfOp;

typedef struct {
  BfOp op;
  uint32_t a;
  uint32_t b;
} BfGate;

typedef struct {
  BfMode mode;
  int second_price;
  uint64_t reserve;
  uint32_t bids;
  uint32_t bid_bits;
  uint32_t idx_bits;
  uint32_t members;
  uint64_t ta;
  const char *path;
} BfSpec;

typedef struct {
  uint32_t num_gates;
  uint32_t num_wires;
  uint32_t inputs;
  uint32_t outputs;
  uint32_t ands;
  uint32_t xors;
  uint32_t invs;
  uint32_t and_depth;
  BfGate *gates;
} BfCircuit;

static int fail_msg(const char *path, const char *what) {
  fprintf(stderr, "bristoltool: %s: %s\n", path, what);
  return 0;
}

static uint32_t bf_clog2(uint32_t x) {
  uint32_t b = 1u;
  while ((1u << b) < x)
    b++;
  return b;
}

static uint64_t bit_mask(uint32_t w) {
  if (w >= 64u)
    return UINT64_MAX;
  return (1ULL << w) - 1ULL;
}

static int parse_canon_u64(const char *s, size_t len, uint64_t *out) {
  uint64_t v = 0u;
  size_t i;
  if (len == 0u)
    return 0;
  if (len > 1u && s[0] == '0')
    return 0;
  for (i = 0u; i < len; i++) {
    uint64_t d;
    if (s[i] < '0' || s[i] > '9')
      return 0;
    d = (uint64_t)(s[i] - '0');
    if (v > (UINT64_MAX - d) / 10u)
      return 0;
    v = v * 10u + d;
  }
  *out = v;
  return 1;
}

static int parse_canon_u32(const char *s, size_t len, uint32_t *out) {
  uint64_t v = 0u;
  if (!parse_canon_u64(s, len, &v) || v > UINT32_MAX)
    return 0;
  *out = (uint32_t)v;
  return 1;
}

static int next_line(const char **cur, const char *end,
                     const char **line, size_t *len) {
  const char *p = *cur;
  const char *nl;
  if (p >= end)
    return 0;
  nl = memchr(p, '\n', (size_t)(end - p));
  if (nl == NULL)
    return 0;
  *line = p;
  *len = (size_t)(nl - p);
  *cur = nl + 1;
  return 1;
}

static int take_tok(const char **p, const char *end,
                    const char **tok, size_t *tlen) {
  const char *s = *p;
  const char *q = s;
  if (s >= end || *s == ' ')
    return 0;
  while (q < end && *q != ' ')
    q++;
  *tok = s;
  *tlen = (size_t)(q - s);
  if (q == end) {
    *p = end;
    return 1;
  }
  if (q + 1 == end)
    return 0;
  *p = q + 1;
  return 1;
}

static int take_u32(const char **p, const char *end, uint32_t *out) {
  const char *tok = NULL;
  size_t tlen = 0u;
  if (!take_tok(p, end, &tok, &tlen))
    return 0;
  return parse_canon_u32(tok, tlen, out);
}

static int tok_eq(const char *tok, size_t tlen, const char *lit) {
  size_t n = strlen(lit);
  return tlen == n && memcmp(tok, lit, n) == 0;
}

static int read_whole_file(Arena *arena, const char *path,
                           char **out, size_t *len) {
  FILE *f = fopen(path, "rb");
  char *buf;
  size_t n;
  int err;
  if (f == NULL)
    return fail_msg(path, "cannot open file");
  buf = arena_alloc(arena, BF_FILE_MAX + 1u);
  if (buf == NULL) {
    fclose(f);
    return fail_msg(path, "out of memory");
  }
  n = fread(buf, 1u, BF_FILE_MAX + 1u, f);
  err = ferror(f);
  fclose(f);
  if (err || n == 0u || n > BF_FILE_MAX || buf[n - 1u] != '\n')
    return fail_msg(path, "invalid or oversized bristol file");
  if (memchr(buf, '\0', n) != NULL)
    return fail_msg(path, "NUL byte in bristol file");
  buf[n] = '\0';
  *out = buf;
  *len = n;
  return 1;
}

static int parse_header_line1(const char *path, const char *line, size_t len,
                              BfCircuit *c) {
  const char *p = line;
  const char *end = line + len;
  uint32_t ng = 0u;
  uint32_t nw = 0u;
  if (!take_u32(&p, end, &ng) || !take_u32(&p, end, &nw) || p != end)
    return fail_msg(path, "malformed line 1");
  if (ng < 1u || ng > BF_GATE_MAX)
    return fail_msg(path, "num_gates out of range 1..65536");
  c->num_gates = ng;
  c->num_wires = nw;
  return 1;
}

static int parse_header_inputs(const BfSpec *spec, const char *line, size_t len,
                               BfCircuit *c) {
  const char *p = line;
  const char *end = line + len;
  uint32_t want_niv = spec->mode == BF_MODE_AUCTION ? spec->bids : spec->members;
  uint32_t want_w = spec->mode == BF_MODE_AUCTION ? (spec->bid_bits + 1u) : 1u;
  uint32_t niv = 0u;
  uint32_t i;
  uint64_t total_in;
  if (!take_u32(&p, end, &niv) || niv != want_niv)
    return fail_msg(spec->path, "unexpected input value count on line 2");
  for (i = 0u; i < want_niv; i++) {
    uint32_t w = 0u;
    if (!take_u32(&p, end, &w) || w != want_w)
      return fail_msg(spec->path, "unexpected input bit width on line 2");
  }
  if (p != end)
    return fail_msg(spec->path, "trailing tokens on line 2");
  total_in = (uint64_t)want_niv * (uint64_t)want_w;
  if ((uint64_t)c->num_wires != total_in + (uint64_t)c->num_gates)
    return fail_msg(spec->path, "num_wires != inputs + num_gates");
  c->inputs = (uint32_t)total_in;
  return 1;
}

static int parse_auction_outputs(const BfSpec *spec, const char *line,
                                 size_t len, BfCircuit *c) {
  const char *p = line;
  const char *end = line + len;
  uint32_t nov = 0u;
  uint32_t o0 = 0u;
  uint32_t o1 = 0u;
  uint32_t o2 = 0u;
  uint32_t total_out = 1u + spec->idx_bits + spec->bid_bits;
  if (!take_u32(&p, end, &nov) || nov != 3u)
    return fail_msg(spec->path, "expected 3 outputs on line 3");
  if (!take_u32(&p, end, &o0) || !take_u32(&p, end, &o1) ||
      !take_u32(&p, end, &o2) || p != end)
    return fail_msg(spec->path, "malformed auction output header on line 3");
  if (o0 != 1u || o1 != spec->idx_bits || o2 != spec->bid_bits)
    return fail_msg(spec->path, "unexpected auction output widths on line 3");
  if (c->num_gates < total_out)
    return fail_msg(spec->path, "num_gates < total_outputs");
  c->outputs = total_out;
  return 1;
}

static int parse_tally_outputs(const BfSpec *spec, const char *line,
                               size_t len, BfCircuit *c) {
  const char *p = line;
  const char *end = line + len;
  uint32_t nov = 0u;
  uint32_t o0 = 0u;
  if (!take_u32(&p, end, &nov) || !take_u32(&p, end, &o0) || p != end)
    return fail_msg(spec->path, "malformed tally output header on line 3");
  if (nov != 1u || o0 != 1u)
    return fail_msg(spec->path, "unexpected tally output header on line 3");
  if (c->num_gates < 1u)
    return fail_msg(spec->path, "num_gates < 1");
  c->outputs = 1u;
  return 1;
}

static int parse_gate_2in(const char *path, const char *p, const char *end,
                          uint32_t want_out, BfGate *g) {
  uint32_t a = 0u;
  uint32_t b = 0u;
  uint32_t out = 0u;
  const char *op_tok = NULL;
  size_t op_len = 0u;
  if (!take_u32(&p, end, &a) || !take_u32(&p, end, &b) ||
      !take_u32(&p, end, &out) || !take_tok(&p, end, &op_tok, &op_len) ||
      p != end)
    return fail_msg(path, "malformed 2-input gate line");
  if (out != want_out || a >= out || b >= out)
    return fail_msg(path, "invalid wire index in 2-input gate");
  if (tok_eq(op_tok, op_len, "AND")) {
    g->op = BF_AND;
    g->a = a;
    g->b = b;
    return 1;
  }
  if (tok_eq(op_tok, op_len, "XOR")) {
    g->op = BF_XOR;
    g->a = a;
    g->b = b;
    return 1;
  }
  return fail_msg(path, "unsupported 2-input gate op");
}

static int parse_gate_1in(const char *path, const char *p, const char *end,
                          uint32_t want_out, BfGate *g) {
  uint32_t a = 0u;
  uint32_t out = 0u;
  const char *op_tok = NULL;
  size_t op_len = 0u;
  if (!take_u32(&p, end, &a) || !take_u32(&p, end, &out) ||
      !take_tok(&p, end, &op_tok, &op_len) || p != end)
    return fail_msg(path, "malformed 1-input gate line");
  if (out != want_out || a >= out)
    return fail_msg(path, "invalid wire index in 1-input gate");
  if (!tok_eq(op_tok, op_len, "INV"))
    return fail_msg(path, "unsupported 1-input gate op");
  g->op = BF_INV;
  g->a = a;
  g->b = a;
  return 1;
}

static int parse_gate_line(const char *path, const char *line, size_t len,
                           uint32_t want_out, BfGate *g) {
  const char *p = line;
  const char *end = line + len;
  uint32_t nin = 0u;
  uint32_t nout = 0u;
  if (!take_u32(&p, end, &nin) || !take_u32(&p, end, &nout) || nout != 1u)
    return fail_msg(path, "malformed gate arity");
  if (nin == 2u)
    return parse_gate_2in(path, p, end, want_out, g);
  if (nin == 1u)
    return parse_gate_1in(path, p, end, want_out, g);
  return fail_msg(path, "unsupported gate input arity");
}

static uint32_t u32_max(uint32_t a, uint32_t b) {
  return a > b ? a : b;
}

static int parse_circuit(Arena *arena, const BfSpec *spec,
                         const char *buf, size_t len, BfCircuit *c) {
  const char *cur = buf;
  const char *end = buf + len;
  const char *line = NULL;
  size_t llen = 0u;
  uint32_t *depth;
  uint32_t g;
  int ok_out;
  memset(c, 0, sizeof(*c));
  if (!next_line(&cur, end, &line, &llen) ||
      !parse_header_line1(spec->path, line, llen, c))
    return 0;
  if (!next_line(&cur, end, &line, &llen) ||
      !parse_header_inputs(spec, line, llen, c))
    return 0;
  if (!next_line(&cur, end, &line, &llen))
    return fail_msg(spec->path, "missing line 3");
  ok_out = spec->mode == BF_MODE_AUCTION
      ? parse_auction_outputs(spec, line, llen, c)
      : parse_tally_outputs(spec, line, llen, c);
  if (!ok_out)
    return 0;
  if (!next_line(&cur, end, &line, &llen) || llen != 0u)
    return fail_msg(spec->path, "line 4 must be empty");
  c->gates = arena_alloc(arena, (size_t)c->num_gates * sizeof(BfGate));
  depth = arena_alloc(arena, (size_t)c->num_wires * sizeof(uint32_t));
  if (c->gates == NULL || depth == NULL)
    return fail_msg(spec->path, "out of memory");
  for (g = 0u; g < c->num_gates; g++) {
    uint32_t out = c->inputs + g;
    uint32_t d = 0u;
    if (!next_line(&cur, end, &line, &llen))
      return fail_msg(spec->path, "truncated gate list");
    if (!parse_gate_line(spec->path, line, llen, out, &c->gates[g]))
      return 0;
    switch (c->gates[g].op) {
      case BF_AND:
        c->ands++;
        d = u32_max(depth[c->gates[g].a], depth[c->gates[g].b]) + 1u;
        break;
      case BF_XOR:
        c->xors++;
        d = u32_max(depth[c->gates[g].a], depth[c->gates[g].b]);
        break;
      case BF_INV:
        c->invs++;
        d = depth[c->gates[g].a];
        break;
    }
    depth[out] = d;
    if (d > c->and_depth)
      c->and_depth = d;
  }
  if (cur != end)
    return fail_msg(spec->path, "extra trailing data after gates");
  return 1;
}

static void clear_outcome(int second_price, uint64_t reserve, uint32_t bids,
                          const uint8_t *live, const uint64_t *bid,
                          uint8_t *sale_out, uint32_t *win_out,
                          uint64_t *price_out) {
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

static uint64_t eval_gate(BfOp op, uint64_t a, uint64_t b) {
  switch (op) {
    case BF_AND: return a & b;
    case BF_XOR: return a ^ b;
    case BF_INV: return ~a;
  }
  return 0u;
}

static void eval_chunk(const BfCircuit *c, uint64_t base_vec, uint32_t lanes,
                       uint64_t *vals) {
  uint32_t w;
  uint32_t g;
  for (w = 0u; w < c->inputs; w++) {
    uint64_t word = 0u;
    uint32_t lane;
    for (lane = 0u; lane < lanes; lane++) {
      uint64_t bit = ((base_vec + (uint64_t)lane) >> w) & 1ULL;
      word |= bit << lane;
    }
    vals[w] = word;
  }
  for (g = 0u; g < c->num_gates; g++) {
    const BfGate *gt = &c->gates[g];
    vals[c->inputs + g] = eval_gate(gt->op, vals[gt->a], vals[gt->b]);
  }
}

static int check_auction_lane(const BfSpec *spec, const BfCircuit *c,
                              const uint64_t *vals, uint64_t vec,
                              uint32_t lane) {
  uint8_t live[BF_EXHAUST_MAX_IN];
  uint64_t bid[BF_EXHAUST_MAX_IN];
  uint64_t mask = bit_mask(spec->bid_bits);
  uint32_t out_base = c->num_wires - c->outputs;
  uint8_t want_sale = 0u;
  uint32_t want_win = 0u;
  uint64_t want_price = 0u;
  uint8_t got_sale;
  uint32_t got_win = 0u;
  uint64_t got_price = 0u;
  uint32_t s;
  uint32_t k;
  for (s = 0u; s < spec->bids; s++) {
    uint32_t base = s * (spec->bid_bits + 1u);
    live[s] = (uint8_t)((vec >> base) & 1ULL);
    bid[s] = (vec >> (base + 1u)) & mask;
  }
  clear_outcome(spec->second_price, spec->reserve, spec->bids, live, bid,
                &want_sale, &want_win, &want_price);
  got_sale = (uint8_t)((vals[out_base] >> lane) & 1ULL);
  for (k = 0u; k < spec->idx_bits; k++) {
    uint64_t b = (vals[out_base + 1u + k] >> lane) & 1ULL;
    got_win |= (uint32_t)(b << k);
  }
  for (k = 0u; k < spec->bid_bits; k++) {
    uint64_t b = (vals[out_base + 1u + spec->idx_bits + k] >> lane) & 1ULL;
    got_price |= b << k;
  }
  if (got_sale == want_sale && got_win == want_win && got_price == want_price)
    return 1;
  fprintf(stderr,
          "bristoltool: %s: auction mismatch at vec=%llu: "
          "want (sale=%u win=%u price=%llu) got (sale=%u win=%u price=%llu)\n",
          spec->path, (unsigned long long)vec,
          (unsigned)want_sale, want_win, (unsigned long long)want_price,
          (unsigned)got_sale, got_win, (unsigned long long)got_price);
  return 0;
}

static int check_tally_lane(const BfSpec *spec, const BfCircuit *c,
                            const uint64_t *vals, uint64_t vec,
                            uint32_t lane) {
  uint64_t votes = 0u;
  uint8_t want_acc;
  uint8_t got_acc;
  uint32_t i;
  for (i = 0u; i < spec->members; i++)
    votes += (vec >> i) & 1ULL;
  want_acc = votes >= spec->ta ? 1u : 0u;
  got_acc = (uint8_t)((vals[c->num_wires - 1u] >> lane) & 1ULL);
  if (got_acc == want_acc)
    return 1;
  fprintf(stderr,
          "bristoltool: %s: tally mismatch at vec=%llu (votes=%llu ta=%llu): "
          "want %u got %u\n",
          spec->path, (unsigned long long)vec, (unsigned long long)votes,
          (unsigned long long)spec->ta, (unsigned)want_acc, (unsigned)got_acc);
  return 0;
}

static int run_exhaustive(Arena *arena, const BfSpec *spec, const BfCircuit *c,
                          uint64_t *vectors_out) {
  uint64_t total;
  uint64_t *vals;
  uint64_t base_vec;
  if (c->inputs > BF_EXHAUST_MAX_IN) {
    *vectors_out = 0u;
    return 1;
  }
  total = 1ULL << c->inputs;
  vals = arena_alloc(arena, (size_t)c->num_wires * sizeof(uint64_t));
  if (vals == NULL)
    return fail_msg(spec->path, "out of memory");
  for (base_vec = 0u; base_vec < total; base_vec += 64u) {
    uint64_t rem = total - base_vec;
    uint32_t lanes = rem < 64u ? (uint32_t)rem : 64u;
    uint32_t lane;
    eval_chunk(c, base_vec, lanes, vals);
    for (lane = 0u; lane < lanes; lane++) {
      uint64_t vec = base_vec + (uint64_t)lane;
      int ok = spec->mode == BF_MODE_AUCTION
          ? check_auction_lane(spec, c, vals, vec, lane)
          : check_tally_lane(spec, c, vals, vec, lane);
      if (!ok)
        return 0;
    }
  }
  *vectors_out = total;
  return 1;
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

static int parse_auction_args(int argc, char **argv, BfSpec *spec) {
  if (argc != 7)
    return 0;
  spec->mode = BF_MODE_AUCTION;
  if (!parse_rule(argv[2], &spec->second_price))
    return 0;
  if (!parse_canon_u64(argv[3], strlen(argv[3]), &spec->reserve))
    return 0;
  if (!parse_canon_u32(argv[4], strlen(argv[4]), &spec->bids))
    return 0;
  if (!parse_canon_u32(argv[5], strlen(argv[5]), &spec->bid_bits))
    return 0;
  if (spec->bids < BF_BIDS_MIN || spec->bids > BF_BIDS_MAX)
    return 0;
  if (spec->bid_bits < BF_BITS_MIN || spec->bid_bits > BF_BITS_MAX)
    return 0;
  if (spec->bid_bits < 64u && spec->reserve >= (1ULL << spec->bid_bits))
    return 0;
  spec->idx_bits = bf_clog2(spec->bids);
  if (spec->idx_bits > BF_IDX_BITS_MAX)
    return 0;
  spec->path = argv[6];
  return 1;
}

static int parse_tally_args(int argc, char **argv, BfSpec *spec) {
  if (argc != 5)
    return 0;
  spec->mode = BF_MODE_TALLY;
  if (!parse_canon_u32(argv[2], strlen(argv[2]), &spec->members))
    return 0;
  if (spec->members < BF_MEMBERS_MIN || spec->members > BF_MEMBERS_MAX)
    return 0;
  if (!parse_canon_u64(argv[3], strlen(argv[3]), &spec->ta))
    return 0;
  spec->path = argv[4];
  return 1;
}

static int parse_cli_args(int argc, char **argv, BfSpec *spec) {
  if (argc < 2)
    return 0;
  if (strcmp(argv[1], "auction") == 0)
    return parse_auction_args(argc, argv, spec);
  if (strcmp(argv[1], "tally") == 0)
    return parse_tally_args(argc, argv, spec);
  return 0;
}

static int usage_err(void) {
  fprintf(stderr,
          "usage: bristoltool auction RULE RESERVE BIDS BITS FILE\n"
          "       bristoltool tally N TA FILE\n");
  return 2;
}

int main(int argc, char **argv) {
  BfSpec spec;
  Arena arena;
  char *buf = NULL;
  size_t len = 0u;
  BfCircuit c;
  uint64_t vectors = 0u;
  const char *mode_name;
  memset(&spec, 0, sizeof(spec));
  if (!parse_cli_args(argc, argv, &spec))
    return usage_err();
  arena_init(&arena, BF_ARENA_MAX);
  if (!read_whole_file(&arena, spec.path, &buf, &len) ||
      !parse_circuit(&arena, &spec, buf, len, &c) ||
      !run_exhaustive(&arena, &spec, &c, &vectors)) {
    arena_release(&arena);
    return 1;
  }
  mode_name = spec.mode == BF_MODE_AUCTION ? "auction" : "tally";
  printf("bristol ok: %s gates=%u wires=%u ands=%u xors=%u invs=%u "
         "and_depth=%u vectors=%llu mismatches=0\n",
         mode_name, c.num_gates, c.num_wires, c.ands, c.xors, c.invs,
         c.and_depth, (unsigned long long)vectors);
  arena_release(&arena);
  return 0;
}
