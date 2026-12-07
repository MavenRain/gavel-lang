/* The evaluator, the conversion test, quote and the printer (see
   front/core.h). SHARED by the tcc kits. */
#include "front/core.h"

#include <string.h>

#define PRINT_DEPTH_MAX 200u
#define PRINT_NAMES_MAX PRINT_DEPTH_MAX
#define VARIES 0xffu

static const char *const OP_NAMES[] = {
  [OP_NAT] = "Nat", [OP_FLAG] = "Flag", [OP_UNIT] = "Unit", [OP_PROD] = "Prod",
  [OP_SUM] = "Sum", [OP_OPTION] = "Option", [OP_LIST] = "List",
  [OP_FAMILY] = "?", [OP_UNIT_VAL] = "unit", [OP_FLAG_YES] = "flagYes",
  [OP_FLAG_NO] = "flagNo", [OP_PAIR] = "pair", [OP_INL] = "inl", [OP_INR] = "inr",
  [OP_NONE] = "none", [OP_SOME] = "some", [OP_NIL] = "nil", [OP_CONS] = "cons",
  [OP_PACK] = "pack", [OP_CTOR] = "?", [OP_FIRST] = "first",
  [OP_SECOND] = "second", [OP_EITHER] = "either", [OP_OPTION_ELIM] = "option", [OP_ELIM] = "elim",
  [OP_PURE] = "pure", [OP_MAP] = "map", [OP_BIND] = "bind", [OP_FOLD_NAT] = "fold",
  [OP_FOLD_LIST] = "fold", [OP_FOLD_FAMILY] = "fold", [OP_UNFOLD] = "unfold",
  [OP_FILTER] = "filter", [OP_WITNESS] = "witness", [OP_PAYLOAD] = "payload",
  [OP_NAT_ADD] = "natAdd", [OP_NAT_SUB] = "natSub",
  [OP_NAT_EQ] = "natEq", [OP_NAT_LE] = "natLe",
  [OP_FLAG_IF] = "flagIf",
  [OP_NAT_DIV] = "natDiv", [OP_NAT_MOD] = "natMod", [OP_FM_LEN] = "len",
  [OP_PROJ] = "?", [OP_KMAP] = "Map", [OP_KMAP_OF] = "mapOf",
  [OP_KMAP_GET] = "mapGet", [OP_KMAP_SET] = "mapSet",
  [OP_INTERVAL] = "I", [OP_TRANSP] = "transp",
  [OP_SYSTEM] = "system", [OP_HCOMP] = "hcomp", [OP_FIN] = "Fin",
  [OP_FIN_ADD] = "finAdd", [OP_FIN_NEG] = "finNeg", [OP_FIN_CASE] = "finCase",
  [OP_GLUE] = "Glue", [OP_GLUE_ELEM] = "glue", [OP_UNGLUE] = "unglue",
  [OP_NONZERO] = "NonZero", [OP_NONZERO_OF] = "nonZero", [OP_NONZERO_VALUE] = "nonZeroValue",
  [OP_WORD] = "Word",
  [OP_W_ADD] = "wAdd", [OP_W_SUB] = "wSub", [OP_W_MUL] = "wMul", [OP_W_MULHI] = "wMulHi", [OP_W_AND] = "wAnd", [OP_W_OR] = "wOr", [OP_W_XOR] = "wXor",
  [OP_W_NOT] = "wNot", [OP_W_SHL] = "wShl", [OP_W_SHR] = "wShr", [OP_W_ROTL] = "wRotl", [OP_W_ROTR] = "wRotr", [OP_W_LT] = "wLt", [OP_W_EQ] = "wEq",
  [OP_FE_MUL] = "feMulC",
  [OP_PT_MUL] = "ptMulC", [OP_PAIR_CHECK] = "pairCheckC",
  [OP_KECCAK_F] = "keccakFC", [OP_POSEIDON_PERM] = "poseidonPermC"
};

/* The number of arguments of each operation. VARIES: it comes from the
   family tables. */
static const unsigned char OP_ARITY[] = {
  [OP_NAT] = 0, [OP_FLAG] = 0, [OP_UNIT] = 0, [OP_PROD] = 2, [OP_SUM] = 2,
  [OP_OPTION] = 1, [OP_LIST] = 1, [OP_FAMILY] = VARIES,
  [OP_UNIT_VAL] = 0, [OP_FLAG_YES] = 0, [OP_FLAG_NO] = 0, [OP_PAIR] = 2,
  [OP_INL] = 1, [OP_INR] = 1, [OP_NONE] = 0, [OP_SOME] = 1, [OP_NIL] = 0,
  [OP_CONS] = 2, [OP_PACK] = 2, [OP_CTOR] = VARIES, [OP_FIRST] = 1,
  [OP_SECOND] = 1, [OP_EITHER] = 3, [OP_OPTION_ELIM] = 3, [OP_ELIM] = VARIES, [OP_PURE] = 1,
  [OP_MAP] = 2, [OP_BIND] = 2, [OP_FOLD_NAT] = 3, [OP_FOLD_LIST] = 3,
  [OP_FOLD_FAMILY] = VARIES, [OP_UNFOLD] = 3, [OP_FILTER] = 2, [OP_WITNESS] = 1,
  [OP_PAYLOAD] = 1, [OP_NAT_ADD] = 2, [OP_NAT_SUB] = 2,
  [OP_NAT_EQ] = 2, [OP_NAT_LE] = 2, [OP_FLAG_IF] = 3,
  [OP_NAT_DIV] = 2, [OP_NAT_MOD] = 2, [OP_FM_LEN] = 2,
  [OP_WORD] = 0, [OP_W_ADD] = 2, [OP_W_SUB] = 2, [OP_W_MUL] = 2, [OP_W_MULHI] = 2, [OP_W_AND] = 2, [OP_W_OR] = 2, [OP_W_XOR] = 2,
  [OP_W_NOT] = 1, [OP_W_SHL] = 2, [OP_W_SHR] = 2, [OP_W_ROTL] = 2, [OP_W_ROTR] = 2, [OP_W_LT] = 2, [OP_W_EQ] = 2,
  [OP_FE_MUL] = 3, [OP_PT_MUL] = 3, [OP_PAIR_CHECK] = 2, [OP_KECCAK_F] = 2, [OP_POSEIDON_PERM] = 4,
  [OP_PROJ] = 1, [OP_KMAP] = 2, [OP_KMAP_OF] = VARIES, [OP_KMAP_GET] = 3, [OP_KMAP_SET] = 4,
  [OP_INTERVAL] = 0, [OP_TRANSP] = 3,
  [OP_SYSTEM] = VARIES, [OP_HCOMP] = 4, [OP_FIN] = 1, [OP_FIN_ADD] = 3,
  [OP_FIN_NEG] = 2, [OP_FIN_CASE] = VARIES, [OP_GLUE] = 3, [OP_GLUE_ELEM] = 3,
  [OP_UNGLUE] = 4,
  [OP_NONZERO] = 1, [OP_NONZERO_OF] = 1, [OP_NONZERO_VALUE] = 1
};

typedef enum {
  SCRUT_VALUE,
  SCRUT_NEUTRAL
} Scrut;

typedef struct {
  const Value **items;
  uint32_t count;
  uint32_t cap;
} ValBuf;

/* A list value: its cons cells, then the end (nil or a neutral). */
typedef struct {
  const Value *const *cells;
  uint32_t count;
  const Value *tail;
} Spine;

static const Value *oom(Machine *m) {
  diag_fail_at(m->diag, m->def_span, "OOM", m->def, "the arena limit is reached");
  return NULL;
}

static const Value *internal(Machine *m, const char *what) {
  diag_fail_at(m->diag, m->def_span, "INTERNAL", m->def, "the evaluator found %s", what);
  return NULL;
}

static int spend(Machine *m, uint64_t steps) {
  if (m->fuel >= steps) {
    m->fuel -= steps;
    return 1;
  }
  m->fuel = 0;
  return diag_fail_at(m->diag, m->def_span, "EVAL_FUEL", m->def, "the evaluation takes more than %u steps", EVAL_FUEL_STEPS);
}

static int enter(Machine *m) {
  if (m->depth < EVAL_DEPTH_LIMIT) {
    m->depth++;
    return 1;
  }
  return diag_fail_at(m->diag, m->def_span, "EVAL_DEPTH", m->def, "the evaluation nests deeper than %u levels", EVAL_DEPTH_LIMIT);
}

static Value *new_value(Machine *m, ValKind kind) {
  Value *v = arena_alloc(m->arena, sizeof *v);
  if (v == NULL) {
    oom(m);
    return NULL;
  }
  v->kind = kind;
  v->tag = CLOS_CORE;
  return v;
}

const Value *val_nat(Machine *m, uint64_t n) {
  Value *v = new_value(m, VAL_NAT);
  if (v != NULL)
    v->nat = n;
  return v;
}

/* S8: a Word value (uint32). */
const Value *val_word(Machine *m, uint32_t w) {
  Value *v = new_value(m, VAL_WORD);
  if (v != NULL)
    v->nat = w;
  return v;
}

const Value *val_var(Machine *m, uint32_t level) {
  Value *v = new_value(m, VAL_VAR);
  if (v != NULL)
    v->nat = level;
  return v;
}

const Value *val_univ(Machine *m, uint64_t level) {
  Value *v = new_value(m, VAL_UNIV);
  if (v != NULL)
    v->nat = level;
  return v;
}

/* The interval is the free De Morgan algebra (R4 (a)). A value is a join
   of conjunctions of literals, in a canonical order (length, then the
   literals), with absorption. ~~i = i, and ~ swaps meet and join. There is
   no rule i /\ ~i = i0: the interval is not Boolean. */

/* 1 when each literal of A is in B. */
static int conj_subset(const IConj *a, const IConj *b) {
  uint32_t i = 0;
  uint32_t j = 0;
  while (i < a->count && j < b->count && a->lits[i] >= b->lits[j]) {
    i += a->lits[i] == b->lits[j];
    j++;
  }
  return i == a->count;
}

static int conj_cmp(const IConj *a, const IConj *b) {
  uint32_t i;
  if (a->count != b->count)
    return a->count < b->count ? -1 : 1;
  for (i = 0; i < a->count; i++)
    if (a->lits[i] != b->lits[i])
      return a->lits[i] < b->lits[i] ? -1 : 1;
  return 0;
}

static int conj_union(Machine *m, const IConj *a, const IConj *b, IConj *out) {
  uint32_t *lits = arena_alloc(m->arena, ((size_t)a->count + b->count + 1u) * sizeof *lits);
  uint32_t i = 0;
  uint32_t j = 0;
  uint32_t k = 0;
  if (lits == NULL) {
    oom(m);
    return 0;
  }
  while (i < a->count || j < b->count) {
    int take_a = j == b->count || (i < a->count && a->lits[i] <= b->lits[j]);
    int take_b = i == a->count || (j < b->count && b->lits[j] <= a->lits[i]);
    lits[k++] = take_a ? a->lits[i] : b->lits[j];
    i += take_a;
    j += take_b;
  }
  out->lits = lits;
  out->count = k;
  return 1;
}

/* The normal form of the join of the N conjunctions CS: absorption, then
   the canonical order. */
static const Value *ival_make(Machine *m, const IConj *cs, uint32_t n) {
  IConj *out = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *out);
  Value *v;
  uint32_t i;
  uint32_t j;
  uint32_t k = 0;
  int drop;
  if (out == NULL)
    return oom(m);
  for (i = 0; i < n; i++) {
    drop = 0;
    for (j = 0; j < n && !drop; j++)
      drop = j != i && conj_subset(&cs[j], &cs[i]) && (cs[j].count < cs[i].count || j < i);
    for (j = k; j > 0 && !drop && conj_cmp(&out[j - 1u], &cs[i]) > 0; j--)
      out[j] = out[j - 1u];
    out[j] = drop ? out[j] : cs[i];
    k += !drop;
  }
  v = new_value(m, VAL_IVAL);
  if (v == NULL)
    return NULL;
  v->conj = out;
  v->conj_count = k;
  return v;
}

static const Value *ival_lit(Machine *m, uint32_t lit) {
  uint32_t *lits = arena_alloc(m->arena, sizeof *lits);
  IConj c;
  if (lits == NULL)
    return oom(m);
  lits[0] = lit;
  c.lits = lits;
  c.count = 1;
  return ival_make(m, &c, 1);
}

const Value *val_ivar(Machine *m, uint32_t level) {
  return ival_lit(m, level * 2u);
}

const Value *val_iend(Machine *m, int side) {
  IConj c;
  c.lits = NULL;
  c.count = 0;
  return ival_make(m, &c, side != 0 ? 1u : 0u);
}

static const Value *ival_join(Machine *m, const Value *a, const Value *b) {
  IConj *cs;
  uint32_t i;
  if (a == NULL || b == NULL)
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)a->conj_count + b->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < a->conj_count; i++)
    cs[i] = a->conj[i];
  for (i = 0; i < b->conj_count; i++)
    cs[a->conj_count + i] = b->conj[i];
  return ival_make(m, cs, a->conj_count + b->conj_count);
}

static const Value *ival_meet(Machine *m, const Value *a, const Value *b) {
  IConj *cs;
  uint32_t i;
  uint32_t j;
  if (a == NULL || b == NULL)
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)a->conj_count * b->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < a->conj_count; i++)
    for (j = 0; j < b->conj_count; j++)
      if (!conj_union(m, &a->conj[i], &b->conj[j], &cs[i * b->conj_count + j]))
        return NULL;
  return ival_make(m, cs, a->conj_count * b->conj_count);
}

/* De Morgan: ~(c1 \/ c2) = ~c1 /\ ~c2 and ~(l1 /\ l2) = ~l1 \/ ~l2. */
static const Value *ival_neg(Machine *m, const Value *a) {
  const Value *out = val_iend(m, 1);
  const Value *flipped;
  uint32_t i;
  uint32_t j;
  if (a == NULL)
    return NULL;
  for (i = 0; i < a->conj_count && out != NULL; i++) {
    flipped = val_iend(m, 0);
    for (j = 0; j < a->conj[i].count; j++)
      flipped = ival_join(m, flipped, ival_lit(m, a->conj[i].lits[j] ^ 1u));
    out = ival_meet(m, out, flipped);
  }
  return out;
}

static int ival_equal(const Value *a, const Value *b) {
  uint32_t i;
  if (a->conj_count != b->conj_count)
    return 0;
  for (i = 0; i < a->conj_count; i++)
    if (conj_cmp(&a->conj[i], &b->conj[i]) != 0)
      return 0;
  return 1;
}

int ival_is_end(const Value *v, int side) {
  if (v == NULL || v->kind != VAL_IVAL)
    return 0;
  return side != 0 ? v->conj_count == 1 && v->conj[0].count == 0 : v->conj_count == 0;
}

/* A literal and its negation are adjacent in a sorted conjunction, and the
   literal is the even one. */
static int conj_empty_face(const IConj *c) {
  uint32_t j;
  for (j = 1; j < c->count; j++)
    if ((c->lits[j - 1u] ^ 1u) == c->lits[j])
      return 1;
  return 0;
}

const Value *face_norm(Machine *m, const Value *phi) {
  IConj *cs;
  uint32_t i;
  uint32_t k = 0;
  if (phi == NULL)
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)phi->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < phi->conj_count; i++)
    if (!conj_empty_face(&phi->conj[i]))
      cs[k++] = phi->conj[i];
  return ival_make(m, cs, k);
}

const Value *face_join(Machine *m, const Value *a, const Value *b) {
  return face_norm(m, ival_join(m, a, b));
}

const Value *face_meet(Machine *m, const Value *a, const Value *b) {
  return face_norm(m, ival_meet(m, a, b));
}

static int face_implies(Machine *m, const Value *a, const Value *b) {
  const Value *face = face_norm(m, a);
  const Value *meet = face == NULL ? NULL : face_meet(m, face, b);
  return face != NULL && meet != NULL && ival_equal(face, meet);
}

const Value *ival_face(Machine *m, const Value *r, uint32_t level, int side) {
  /* The literal that the map makes true, and the one it makes false. */
  uint32_t keep = level * 2u + (side != 0 ? 0u : 1u);
  uint32_t kill = keep ^ 1u;
  IConj *cs;
  uint32_t *lits;
  uint32_t i;
  uint32_t j;
  uint32_t n;
  uint32_t k = 0;
  int dead;
  if (r == NULL)
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)r->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < r->conj_count; i++) {
    lits = arena_alloc(m->arena, ((size_t)r->conj[i].count + 1u) * sizeof *lits);
    if (lits == NULL)
      return oom(m);
    dead = 0;
    n = 0;
    for (j = 0; j < r->conj[i].count; j++) {
      dead |= r->conj[i].lits[j] == kill;
      lits[n] = r->conj[i].lits[j];
      n += r->conj[i].lits[j] != keep && r->conj[i].lits[j] != kill;
    }
    cs[k].lits = lits;
    cs[k].count = n;
    k += !dead;
  }
  return ival_make(m, cs, k);
}

int env_face(Machine *m, const Env *env, const IConj *c, const Env **out) {
  const Value **vals;
  const Value *v;
  const Env *e;
  uint32_t n = 0;
  uint32_t i;
  uint32_t j;
  for (e = env; e != NULL; e = e->next)
    n++;
  vals = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *vals);
  if (vals == NULL) {
    oom(m);
    return 0;
  }
  for (e = env, i = 0; e != NULL; e = e->next, i++) {
    v = e->value;
    for (j = 0; j < c->count && v != NULL && v->kind == VAL_IVAL; j++)
      v = ival_face(m, v, c->lits[j] >> 1u, (c->lits[j] & 1u) == 0u);
    if (v == NULL)
      return 0;
    vals[i] = v;
  }
  *out = NULL;
  for (i = n; i > 0; i--) {
    *out = env_push(m, *out, vals[i - 1u]);
    if (*out == NULL)
      return 0;
  }
  return 1;
}

const Value *val_op(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t field, const Value *const *args, uint32_t argc) {
  const Value **copy;
  Value *v;
  uint32_t i;
  for (i = 0; i < argc; i++)
    if (args[i] == NULL)
      return NULL;
  copy = arena_alloc(m->arena, ((size_t)argc + 1u) * sizeof *copy);
  if (copy == NULL)
    return oom(m);
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  for (i = 0; i < argc; i++)
    copy[i] = args[i];
  v->op = op;
  v->inst = inst;
  v->field = field;
  v->args = copy;
  v->argc = argc;
  if (kind == VAL_OP && op == OP_CTOR && m->observe_ctor != NULL)
    m->observe_ctor(m->observe_context, v);
  return v;
}

static const Value *make(Machine *m, ValKind kind, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c) {
  const Value *args[3];
  args[0] = a;
  args[1] = b;
  args[2] = c;
  return val_op(m, kind, op, inst, 0, args, argc);
}

const Value *val_make(Machine *m, Op op, uint32_t inst, uint32_t argc, const Value *a, const Value *b, const Value *c) {
  return make(m, VAL_OP, op, inst, argc, a, b, c);
}

static const Value *constant(Machine *m, Op op) {
  return make(m, VAL_OP, op, 0, 0, NULL, NULL, NULL);
}

static const Value *flag(Machine *m, int yes) {
  return constant(m, yes ? OP_FLAG_YES : OP_FLAG_NO);
}

const Value *val_arrow(Machine *m, const Value *dom, const Value *cod) {
  Value *v;
  if (dom == NULL || cod == NULL)
    return NULL;
  v = new_value(m, VAL_PI);
  if (v == NULL)
    return NULL;
  v->dom = dom;
  v->arg = cod;
  return v;
}

const Value *val_closure(Machine *m, ValKind kind, const char *name, const Value *dom, const Env *env, const Core *body) {
  Value *v;
  if (body == NULL || (dom == NULL && kind != VAL_LAM && kind != VAL_PLAM))
    return NULL;
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  v->name = name;
  v->dom = dom;
  v->env = env;
  v->body = body;
  return v;
}

int val_is(const Value *v, Op op) {
  return v != NULL && v->kind == VAL_OP && v->op == op;
}

const Env *env_push(Machine *m, const Env *env, const Value *value) {
  Env *e;
  if (value == NULL)
    return NULL;
  e = arena_alloc(m->arena, sizeof *e);
  if (e == NULL) {
    oom(m);
    return NULL;
  }
  e->value = value;
  e->next = env;
  return e;
}

static const Value *env_lookup(Machine *m, const Env *env, uint32_t index) {
  uint32_t i;
  for (i = 0; i < index && env != NULL; i++)
    env = env->next;
  if (env == NULL)
    return internal(m, "a variable outside its scope");
  return env->value;
}

/* Q-S8a-9 (a): the sealed defs. Such a def unfolds only on closed
   arguments. On an argument that holds a neutral value, the application
   stays neutral (OP_DEF_APP), and conversion compares it by the def, then
   by the arguments. This is sound: one def on convertible arguments gives
   convertible values. The crypto defs on open arguments can take more
   steps than the fuel (S8a s12: hsMsg took more than 20M steps, the fuel
   at that time), thus a type that holds them must not unfold them. */
static const char *const SEALED_DEFS[] = {"hsMsg", "schnorrCheck", "g16Verify"};

#define CLOSED_NODES 65536u

/* 1 when V holds no neutral value. Above the node budget the test gives 1:
   the def then unfolds, as without the seal. */
static int val_closed(const Value *v, uint32_t *nodes) {
  const Env *e;
  uint32_t i;
  while (v != NULL) {
    if (*nodes >= CLOSED_NODES)
      return 1;
    (*nodes)++;
    switch (v->kind) {
    case VAL_NAT:
    case VAL_WORD:
    case VAL_UNIV:
      return 1;
    case VAL_IVAL:
      return v->conj_count == 0u || (v->conj_count == 1u && v->conj[0].count == 0u);
    case VAL_VAR:
    case VAL_APP:
    case VAL_STUCK:
    case VAL_PAPP:
      return 0;
    case VAL_LAM:
    case VAL_PI:
    case VAL_SIGMA:
    case VAL_PLAM:
    case VAL_PATHP:
      for (e = v->env; e != NULL; e = e->next)
        if (!val_closed(e->value, nodes))
          return 0;
      if ((v->dom != NULL && !val_closed(v->dom, nodes)) || (v->arg != NULL && !val_closed(v->arg, nodes)))
        return 0;
      break;
    case VAL_OP:
      break;
    }
    if (v->argc == 0u)
      return 1;
    for (i = 0u; i + 1u < v->argc; i++)
      if (!val_closed(v->args[i], nodes))
        return 0;
    v = v->args[v->argc - 1u];
  }
  return 1;
}

/* Record the def INDEX when it is a sealed def: its arity is the count of
   its outer binders, and apply_value finds its last closure by the body
   under them. */
static void seal_add(Machine *m, uint32_t index, const char *const *names, size_t count) {
  const DefInfo *d = &m->defs[index];
  const Core *body = d->body;
  uint32_t arity = 0u;
  size_t i;
  int sealed = 0;
  for (i = 0; i < count; i++)
    sealed = sealed || (d->name != NULL && strcmp(d->name, names[i]) == 0);
  if (!sealed || m->seal_count >= SEAL_MAX)
    return;
  while (body != NULL && body->kind == CORE_LAM) {
    body = body->b;
    arity++;
  }
  if (arity == 0u)
    return;
  m->seal_def[m->seal_count] = index;
  m->seal_arity[m->seal_count] = arity;
  m->seal_body[m->seal_count] = body;
  m->seal_count++;
}

static void seal_note(Machine *m, uint32_t index) {
  seal_add(m, index, SEALED_DEFS, sizeof SEALED_DEFS / sizeof SEALED_DEFS[0]);
}

/* S9a (Q-S9-2): the four Amount operations that the lowering keeps as
   neutral applications and makes word operations. The checker and `langc
   eval` unfold them: these seals start in lower_program. Each of the four
   has all its binders at the start of its body, so that seal_apply finds
   the last closure. S9b DEC-12b: szLe also; it has the amLe form and the
   lowering gives a word compare. S9b u4b (Q-S9b-u4-2): szToFe also; the
   lowering gives the Fe of a run-time Size (lower.c sz_to_fe). S9b u5a
   (Q-S9b-u5-1): szAdd also; the lowering gives the i64 word add (lower.c
   sz_add). With the three SEALED_DEFS, the count of seals is SEAL_MAX
   (10). */
static const char *const LOWER_SEALED_DEFS[] = {"amLe", "amSelect", "amMax", "amMin", "szLe", "szAdd", "szToFe"};

void seal_lowering(Machine *m) {
  uint32_t i;
  uint32_t k;
  int skip;
  for (i = 0; i < m->def_count; i++) {
    skip = m->defs[i].origin == ORIGIN_PROGRAM;
    for (k = 0; k < m->seal_count; k++)
      skip = skip || m->seal_def[k] == i;
    if (!skip)
      seal_add(m, i, LOWER_SEALED_DEFS, sizeof LOWER_SEALED_DEFS / sizeof LOWER_SEALED_DEFS[0]);
  }
}

/* S9a (Q-S9-2): a word family is a kit family with the name and the shape
   of a unary number: no parameter, a constructor with no field, then a
   constructor with one recursive field. */
static const char *const WORD_FAMILIES[2][3] = {{"Amount", "amZero", "amSucc"}, {"Size", "sz0", "szS"}};

WordFamily word_family(const Machine *m, uint32_t family) {
  const FamilyInfo *fam;
  const CtorInfo *zero;
  const CtorInfo *succ;
  size_t i;
  if (family >= m->family_count)
    return WORD_FAMILY_NONE;
  fam = &m->families[family];
  if (fam->origin == ORIGIN_PROGRAM || fam->name == NULL || fam->param_count != 0u || fam->ctor_count != 2u)
    return WORD_FAMILY_NONE;
  zero = &m->ctors[fam->first_ctor];
  succ = zero + 1;
  if (zero->name == NULL || succ->name == NULL || zero->field_count != 0u || succ->field_count != 1u || !succ->fields[0].recursive)
    return WORD_FAMILY_NONE;
  for (i = 0; i < 2u; i++)
    if (strcmp(fam->name, WORD_FAMILIES[i][0]) == 0 && strcmp(zero->name, WORD_FAMILIES[i][1]) == 0 &&
        strcmp(succ->name, WORD_FAMILIES[i][2]) == 0)
      return i == 0u ? WORD_FAMILY_AMOUNT : WORD_FAMILY_SIZE;
  return WORD_FAMILY_NONE;
}

/* The successor chain of V in the word family FAMILY: N is its length. REST
   is NULL when the chain ends in the zero constructor, else it is the value
   at the end. 0 when a constructor of the chain does not have its
   arguments. */
int word_chain(const Machine *m, uint32_t family, const Value *v, uint64_t *n, const Value **rest) {
  uint32_t zero = m->families[family].first_ctor;
  *n = 0;
  *rest = NULL;
  while (val_is(v, OP_CTOR) && v->inst == zero + 1u) {
    if (v->argc != 1u)
      return 0;
    v = v->args[0];
    (*n)++;
  }
  if (val_is(v, OP_CTOR) && v->inst == zero)
    return v->argc == 0u;
  *rest = v;
  return 1;
}

/* The unary value of N in the word family FAMILY. */
const Value *word_value(Machine *m, uint32_t family, uint64_t n) {
  uint32_t zero = m->families[family].first_ctor;
  const Value *v = val_make(m, OP_CTOR, zero, 0, NULL, NULL, NULL);
  uint64_t i;
  for (i = 0; i < n && v != NULL; i++)
    v = val_make(m, OP_CTOR, zero + 1u, 1, v, NULL, NULL);
  return v;
}

const Value *def_value(Machine *m, uint32_t index) {
  DefInfo *d;
  if (index >= m->def_count)
    return internal(m, "an unknown definition");
  d = &m->defs[index];
  if (d->value == NULL) {
    seal_note(m, index);
    d->value = eval_core(m, NULL, d->body);
  }
  return d->value;
}

static Scrut scrut_of(const Value *v) {
  switch (v->kind) {
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    return SCRUT_NEUTRAL;
  case VAL_NAT:
  case VAL_WORD:
  case VAL_UNIV:
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_OP:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_IVAL:
    return SCRUT_VALUE;
  }
  return SCRUT_VALUE;
}

/* 1 when the scrutinee S stops the operation: a neutral S gives the stuck
   operation. */
static int blocked(Machine *m, const Value *s, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n, const Value **out) {
  switch (scrut_of(s)) {
  case SCRUT_NEUTRAL:
    *out = val_op(m, VAL_STUCK, op, inst, field, a, n);
    return 1;
  case SCRUT_VALUE:
    return 0;
  }
  return 0;
}

static void buf_init(ValBuf *buf) {
  buf->items = NULL;
  buf->count = 0;
  buf->cap = 0;
}

static int buf_push(Machine *m, ValBuf *buf, const Value *v) {
  const Value **grown;
  uint32_t cap;
  uint32_t i;
  if (v == NULL)
    return 0;
  if (buf->count < buf->cap) {
    buf->items[buf->count++] = v;
    return 1;
  }
  cap = buf->cap == 0 ? 16u : buf->cap * 2u;
  grown = arena_alloc(m->arena, (size_t)cap * sizeof *grown);
  if (grown == NULL) {
    oom(m);
    return 0;
  }
  for (i = 0; i < buf->count; i++)
    grown[i] = buf->items[i];
  buf->items = grown;
  buf->cap = cap;
  buf->items[buf->count++] = v;
  return 1;
}

static int spine_of(Machine *m, const Value *xs, Spine *out) {
  ValBuf cells;
  buf_init(&cells);
  while (val_is(xs, OP_CONS)) {
    if (!buf_push(m, &cells, xs) || !spend(m, 1))
      return 0;
    xs = xs->args[1];
  }
  out->cells = cells.items;
  out->count = cells.count;
  out->tail = xs;
  return xs != NULL;
}

static const Value *build_list(Machine *m, const Value *const *items, uint32_t count, const Value *tail) {
  const Value *acc = tail;
  uint32_t i;
  for (i = count; i > 0 && acc != NULL; i--)
    acc = make(m, VAL_OP, OP_CONS, 0, 2, items[i - 1u], acc, NULL);
  return acc;
}

/* The end of a list result: nil stays nil, a neutral end gives OP FIRST
   END. */
static const Value *list_tail(Machine *m, const Value *tail, Op op, uint32_t inst, const Value *first) {
  switch (scrut_of(tail)) {
  case SCRUT_NEUTRAL:
    return make(m, VAL_STUCK, op, inst, 2, first, tail, NULL);
  case SCRUT_VALUE:
    break;
  }
  return val_is(tail, OP_NIL) ? tail : internal(m, "a list that does not end in nil");
}

static int word_same(const Value *a, const Value *b, uint32_t depth, uint32_t *nodes);

/* Q-S8a-10 (a): the memo of closed sealed applications. For the seal row K
   of a memo-ok def and the closed arguments ARGS, a memo row with the same
   arguments (word_same, no fuel) gives its value. Else FN applied to ARG
   gives the value and the memo keeps it. A full memo keeps nothing: the
   application then evaluates as without the memo. */
static const Value *seal_memo(Machine *m, uint32_t k, const Value *fn, const Value *arg, const Value *const *args) {
  const Value *v;
  uint32_t n = m->seal_arity[k];
  uint32_t r;
  uint32_t i;
  uint32_t nodes;
  int same;
  if (m->seal_memo[k] != 1u)
    return closure_apply(m, fn, arg);
  for (r = 0u; r < m->memo_count; r++) {
    same = m->memo_row[r] == k;
    nodes = 0u;
    for (i = 0u; same && i < n; i++)
      same = word_same(m->memo_args[r][i], args[i], 0u, &nodes);
    if (same)
      return m->memo_value[r];
  }
  v = closure_apply(m, fn, arg);
  if (v != NULL && m->diag->code == NULL && m->memo_count < SEAL_MEMO_MAX) {
    m->memo_row[m->memo_count] = k;
    m->memo_args[m->memo_count] = args;
    m->memo_value[m->memo_count] = v;
    m->memo_count++;
  }
  return v;
}

/* The hook of the sealed defs in apply_value: FN is a closure and ARG its
   argument. When FN is the last closure of a sealed def and an argument is
   not closed, the application is the neutral OP_DEF_APP. */
static const Value *seal_apply(Machine *m, const Value *fn, const Value *arg) {
  const Value **args;
  const Env *e = fn->env;
  uint32_t k = 0u;
  uint32_t i;
  uint32_t n;
  uint32_t nodes = 0u;
  int closed;
  while (k < m->seal_count && m->seal_body[k] != fn->body)
    k++;
  if (k == m->seal_count)
    return closure_apply(m, fn, arg);
  n = m->seal_arity[k];
  args = arena_alloc(m->arena, (size_t)n * sizeof *args);
  if (args == NULL) {
    oom(m);
    return NULL;
  }
  args[n - 1u] = arg;
  closed = val_closed(arg, &nodes);
  for (i = n - 1u; i > 0u; i--) {
    if (e == NULL)
      return internal(m, "a sealed def closure without its arguments");
    args[i - 1u] = e->value;
    closed = closed && val_closed(e->value, &nodes);
    e = e->next;
  }
  if (closed)
    return seal_memo(m, k, fn, arg, args);
  return val_op(m, VAL_STUCK, OP_DEF_APP, m->seal_def[k], 0, args, n);
}

/* The sealed def INST applied to the N arguments A. With FORCE the last
   application unfolds also on open arguments. */
static const Value *seal_spine(Machine *m, uint32_t inst, const Value *const *a, uint32_t n, int force) {
  const Value *f = def_value(m, inst);
  uint32_t i;
  for (i = 0u; f != NULL && i + 1u < n; i++)
    f = apply_value(m, f, a[i]);
  if (f == NULL || n == 0u)
    return f;
  return force && f->kind == VAL_LAM ? closure_apply(m, f, a[n - 1u]) : apply_value(m, f, a[n - 1u]);
}

const Value *seal_unfold(Machine *m, const Value *v) {
  return seal_spine(m, v->inst, v->args, v->argc, 1);
}

const Value *apply_value(Machine *m, const Value *fn, const Value *arg) {
  Value *v;
  if (fn == NULL || arg == NULL)
    return NULL;
  switch (fn->kind) {
  case VAL_LAM:
    return m->seal_count > 0u && fn->tag == CLOS_CORE ? seal_apply(m, fn, arg) : closure_apply(m, fn, arg);
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    v = new_value(m, VAL_APP);
    if (v == NULL)
      return NULL;
    v->dom = fn;
    v->arg = arg;
    return v;
  case VAL_NAT:
  case VAL_WORD:
  case VAL_UNIV:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_OP:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_IVAL:
    break;
  }
  return internal(m, "an application of a value that is not a function");
}

static const Value *kan_apply(Machine *m, const Value *k, const Value *r);

const Value *closure_apply(Machine *m, const Value *binder, const Value *arg) {
  const Env *env;
  if (binder == NULL || arg == NULL)
    return NULL;
  if (binder->tag != CLOS_CORE)
    return kan_apply(m, binder, arg);
  if (binder->body == NULL)
    return binder->arg;
  env = env_push(m, binder->env, arg);
  if (env == NULL)
    return NULL;
  return eval_core(m, env, binder->body);
}

const Value *path_apply(Machine *m, const Value *p, const Value *r, const Value *a, const Value *b) {
  Value *v;
  const Value **ends;
  if (p == NULL || r == NULL)
    return NULL;
  if (p->kind == VAL_PLAM)
    return closure_apply(m, p, r);
  if (scrut_of(p) != SCRUT_NEUTRAL)
    return internal(m, "a path application of a value that is not a path");
  /* The end point rule: a neutral path at i0 or i1 is its end. */
  if (ival_is_end(r, 0) && a != NULL)
    return a;
  if (ival_is_end(r, 1) && b != NULL)
    return b;
  ends = arena_alloc(m->arena, 2u * sizeof *ends);
  v = new_value(m, VAL_PAPP);
  if (ends == NULL || v == NULL)
    return oom(m);
  ends[0] = a;
  ends[1] = b;
  v->dom = p;
  v->arg = r;
  v->args = ends;
  v->argc = 2;
  return v;
}

static const Value *reduce_part(Machine *m, Op op, const Value *const *a, uint32_t n, Op ctor, uint32_t index) {
  const Value *out;
  if (blocked(m, a[0], op, 0, 0, a, n, &out))
    return out;
  if (!val_is(a[0], ctor))
    return internal(m, "a projection of a value of the wrong type");
  return a[0]->args[index];
}

static const Value *reduce_either(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[2], OP_EITHER, 0, 0, a, n, &out))
    return out;
  if (val_is(a[2], OP_INL))
    return apply_value(m, a[0], a[2]->args[0]);
  if (val_is(a[2], OP_INR))
    return apply_value(m, a[1], a[2]->args[0]);
  return internal(m, "an either of a value that is not a Sum");
}

/* elim P c1 .. cn x with n = INST + 2 (USER ruling S4). On a neutral or a
   formal hcomp at Sum or Unit, elim stays neutral (O22). FIELD is 0 at Sum
   and Unit, and the family + 1 at a domain family (S7 B1). */
static const Value *elim_family(Machine *m, uint32_t family, const Value *const *a, uint32_t n);

static const Value *reduce_elim(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Value *x = a[n - 1u];
  const Value *out;
  if (field != 0u)
    return elim_family(m, field - 1u, a, n);
  if (blocked(m, x, OP_ELIM, inst, 0, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP))
    return val_op(m, VAL_STUCK, OP_ELIM, inst, 0, a, n);
  if (inst == 2u && val_is(x, OP_INL))
    return apply_value(m, a[1], x->args[0]);
  if (inst == 2u && val_is(x, OP_INR))
    return apply_value(m, a[2], x->args[0]);
  if (inst == 1u && val_is(x, OP_UNIT_VAL))
    return a[1];
  return internal(m, "an elim of a value that is not a Sum or Unit");
}

static const Value *reduce_option(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[2], OP_OPTION_ELIM, 0, 0, a, n, &out))
    return out;
  if (val_is(a[2], OP_NONE))
    return a[0];
  if (val_is(a[2], OP_SOME))
    return apply_value(m, a[1], a[2]->args[0]);
  return internal(m, "an option of a value that is not an Option");
}

static const Value *reduce_pure(Machine *m, uint32_t inst, const Value *x) {
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return make(m, VAL_OP, OP_SOME, 0, 1, x, NULL, NULL);
  case CARRIER_LIST:
    return make(m, VAL_OP, OP_CONS, 0, 2, x, constant(m, OP_NIL), NULL);
  case CARRIER_SUM:
    return make(m, VAL_OP, OP_INR, 0, 1, x, NULL, NULL);
  }
  return internal(m, "an unknown carrier");
}

static const Value *map_list(Machine *m, const Value *f, const Value *xs) {
  Spine s;
  ValBuf out;
  uint32_t i;
  if (!spine_of(m, xs, &s))
    return NULL;
  buf_init(&out);
  for (i = 0; i < s.count; i++)
    if (!buf_push(m, &out, apply_value(m, f, s.cells[i]->args[0])))
      return NULL;
  return build_list(m, out.items, out.count, list_tail(m, s.tail, OP_MAP, CARRIER_LIST, f));
}

static const Value *reduce_map(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *x = a[1];
  const Value *out;
  if (blocked(m, x, OP_MAP, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return val_is(x, OP_SOME) ? make(m, VAL_OP, OP_SOME, 0, 1, apply_value(m, a[0], x->args[0]), NULL, NULL) : x;
  case CARRIER_SUM:
    return val_is(x, OP_INR) ? make(m, VAL_OP, OP_INR, 0, 1, apply_value(m, a[0], x->args[0]), NULL, NULL) : x;
  case CARRIER_LIST:
    return map_list(m, a[0], x);
  }
  return internal(m, "an unknown carrier");
}

static int buf_append(Machine *m, ValBuf *buf, const Spine *s) {
  uint32_t i;
  for (i = 0; i < s->count; i++)
    if (!buf_push(m, buf, s->cells[i]->args[0]))
      return 0;
  return 1;
}

/* A list bind concatenates the lists F X. A neutral end in any of them
   leaves the whole bind stuck. */
static const Value *bind_list(Machine *m, const Value *const *a, uint32_t n) {
  Spine s;
  Spine t;
  ValBuf out;
  uint32_t i;
  if (!spine_of(m, a[0], &s))
    return NULL;
  if (scrut_of(s.tail) == SCRUT_NEUTRAL)
    return val_op(m, VAL_STUCK, OP_BIND, CARRIER_LIST, 0, a, n);
  buf_init(&out);
  for (i = 0; i < s.count; i++) {
    if (!spine_of(m, apply_value(m, a[1], s.cells[i]->args[0]), &t) || !buf_append(m, &out, &t))
      return NULL;
    if (scrut_of(t.tail) == SCRUT_NEUTRAL)
      return val_op(m, VAL_STUCK, OP_BIND, CARRIER_LIST, 0, a, n);
  }
  return build_list(m, out.items, out.count, list_tail(m, s.tail, OP_BIND, CARRIER_LIST, a[1]));
}

static const Value *reduce_bind(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *x = a[0];
  const Value *out;
  if (blocked(m, x, OP_BIND, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return val_is(x, OP_SOME) ? apply_value(m, a[1], x->args[0]) : x;
  case CARRIER_SUM:
    return val_is(x, OP_INR) ? apply_value(m, a[1], x->args[0]) : x;
  case CARRIER_LIST:
    return bind_list(m, a, n);
  }
  return internal(m, "an unknown carrier");
}

/* fold step z n: step applied n times to z. */
static const Value *reduce_fold_nat(Machine *m, const Value *const *a, uint32_t n) {
  const Value *acc = a[1];
  const Value *out;
  uint64_t k;
  if (blocked(m, a[2], OP_FOLD_NAT, 0, 0, a, n, &out))
    return out;
  if (a[2]->kind != VAL_NAT)
    return internal(m, "a fold of a value that is not a Nat");
  for (k = 0; k < a[2]->nat && acc != NULL; k++)
    acc = spend(m, 1) ? apply_value(m, a[0], acc) : NULL;
  return acc;
}

/* fold f z xs: the right fold. The end of the list is folded first. */
static const Value *reduce_fold_list(Machine *m, const Value *const *a) {
  const Value *acc = NULL;
  Spine s;
  uint32_t i;
  if (!spine_of(m, a[2], &s))
    return NULL;
  switch (scrut_of(s.tail)) {
  case SCRUT_NEUTRAL:
    acc = make(m, VAL_STUCK, OP_FOLD_LIST, 0, 3, a[0], a[1], s.tail);
    break;
  case SCRUT_VALUE:
    acc = val_is(s.tail, OP_NIL) ? a[1] : internal(m, "a list that does not end in nil");
    break;
  }
  for (i = s.count; i > 0 && acc != NULL; i--)
    acc = apply_value(m, apply_value(m, a[0], s.cells[i - 1u]->args[0]), acc);
  return acc;
}

/* The number of constructors of the block of F (S6), or of F. */
static uint32_t block_ctors(const Machine *m, const FamilyInfo *f) {
  const FamilyInfo *last = &m->families[f->block_first + f->block_count - 1u];
  return f->block_count > 1u ? last->first_ctor + last->ctor_count - m->families[f->block_first].first_ctor : f->ctor_count;
}

/* The result type of a fold at FAMILY: CASES[NCASES], or for a block of n
   sorts (S6) the target of FAMILY in the n targets before it. */
static const Value *fold_res(const Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases) {
  const FamilyInfo *f = &m->families[family];
  return f->block_count > 1u ? cases[ncases - f->block_count + (family - f->block_first)] : cases[ncases];
}

/* The sort of the recursive field FIELD of a constructor of FAMILY: the
   head of its type, a sort of the block (S6). */
static uint32_t field_sort(const FieldInfo *field, uint32_t family) {
  const Core *t = field->path ? field->type->b : field->type;
  return t != NULL && t->kind == CORE_OP && t->op == OP_FAMILY ? t->inst : family;
}

/* CASES holds NCASES cases, then the result type RES at CASES[NCASES]. A
   block fold (S6) has the targets of its sorts at the end of the cases,
   and RES is the target of FAMILY. */
static const Value *stuck_fold(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const Value **args = arena_alloc(m->arena, ((size_t)ncases + 2u) * sizeof *args);
  uint32_t i;
  if (args == NULL)
    return oom(m);
  for (i = 0; i < ncases; i++)
    args[i] = cases[i];
  args[ncases] = fold_res(m, family, cases, ncases);
  args[ncases + 1u] = x;
  return val_op(m, VAL_STUCK, OP_FOLD_FAMILY, family, 0, args, ncases + 2u);
}

static const Value *fold_path(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *p);
static const Value *fold_hcomp(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x);
static const Value *fold_path_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, uint32_t field);
static const Value *fold_square(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *s);
static const Value *kan_closure4(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z, const Value *w);

/* S9b u1: 1 when the de Bruijn variable K occurs free in T. LAM, PI,
   SIGMA, PLAM and PATHP bind one variable in B (as cell_closed in
   check.c). A and ARGS are at the outer depth. */
static int core_uses(const Core *t, uint32_t k) {
  uint32_t i;
  int binder;
  if (t == NULL)
    return 0;
  if (t->kind == CORE_VAR)
    return t->index == k;
  binder = t->kind == CORE_PI || t->kind == CORE_SIGMA || t->kind == CORE_LAM || t->kind == CORE_PLAM || t->kind == CORE_PATHP;
  if (core_uses(t->a, k) || core_uses(t->b, k + (uint32_t)binder))
    return 1;
  for (i = 0; i < t->argc; i++)
    if (core_uses(t->args[i], k))
      return 1;
  return 0;
}

/* S9b u1: 1 when the step closure ACC does not use its binder, the ih of
   a recursive field. Then elim_family and fold_family give the step the
   field value in place of the ih, and do not compute the ih. The field is
   closed when the scrutinee is closed, thus val_closed and seal_apply
   still unfold the sealed defs. */
static int ih_unused(const Value *acc) {
  return acc->kind == VAL_LAM && acc->tag == CLOS_CORE && acc->body != NULL && !core_uses(acc->body, 0);
}

/* fold case... x over a domain family: the case of the constructor of X,
   applied to its fields. A recursive field and a path field (S4 item 14)
   arrive folded. CASES holds
   NCASES cases, then the result type RES. A formal hcomp goes to
   fold_hcomp. */
static const Value *fold_family(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const FamilyInfo *fam;
  const CtorInfo *ctor;
  const Value *acc;
  const Value *field;
  uint32_t base;
  uint32_t i;
  if (x == NULL)
    return NULL;
  switch (scrut_of(x)) {
  case SCRUT_NEUTRAL:
    return stuck_fold(m, family, cases, ncases, x);
  case SCRUT_VALUE:
    break;
  }
  if (val_is(x, OP_HCOMP) && x->argc == 4u)
    return fold_hcomp(m, family, cases, ncases, x);
  if (!val_is(x, OP_CTOR) || x->inst >= m->ctor_count || family >= m->family_count)
    return internal(m, "a fold of a value that is not in the family");
  fam = &m->families[family];
  ctor = &m->ctors[x->inst];
  /* The constructor slots of a block are contiguous (S6). */
  base = m->families[fam->block_first].first_ctor;
  if (ctor->family != family || x->inst < base || x->inst - base >= ncases || x->argc != fam->param_count + ctor->field_count + ctor->interval_count)
    return internal(m, "a fold of a constructor of another family");
  if (ctor->interval_count > 2u)
    return internal(m, "a fold of a constructor with more than 2 interval fields");
  if (!enter(m))
    return NULL;
  acc = cases[x->inst - base];
  for (i = 0; i < ctor->field_count && acc != NULL; i++) {
    field = x->args[fam->param_count + i];
    acc = apply_value(m, acc, ctor->fields[i].recursive ? (ih_unused(acc) ? field : fold_family(m, field_sort(&ctor->fields[i], family), cases, ncases, field)) : ctor->fields[i].path ? fold_path_field(m, family, cases, ncases, x, i) : field);
  }
  if (ctor->interval_count == 1u && acc != NULL)
    acc = fold_path(m, family, cases, ncases, x, acc);
  if (ctor->interval_count == 2u && acc != NULL)
    acc = fold_square(m, family, cases, ncases, x, acc);
  m->depth--;
  return acc;
}

/* (case args') @ r for the path constructor value X at the interval R (S4
   R4 (a)). P is the case at the folded fields. The ends are the folds of
   X at i0 and i1, for a neutral P. */
static const Value *fold_path(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *p) {
  const Value *ends[2];
  const Value **a;
  uint32_t i;
  int side;
  for (side = 0; side < 2; side++) {
    a = arena_alloc(m->arena, (size_t)x->argc * sizeof *a);
    if (a == NULL)
      return oom(m);
    for (i = 0; i + 1u < x->argc; i++)
      a[i] = x->args[i];
    a[x->argc - 1u] = val_iend(m, side);
    ends[side] = fold_family(m, family, cases, ncases, val_ctor(m, x->inst, a, x->argc));
  }
  return path_apply(m, p, x->args[x->argc - 1u], ends[0], ends[1]);
}

/* The constructor value X with its 2 interval fields set to R1 and R2. At
   an end it reduces to its boundary. */
static const Value *ctor_at2(Machine *m, const Value *x, const Value *r1, const Value *r2) {
  const Value **a = arena_alloc(m->arena, (size_t)x->argc * sizeof *a);
  uint32_t i;
  if (a == NULL || r1 == NULL || r2 == NULL)
    return a == NULL ? oom(m) : NULL;
  for (i = 0; i + 2u < x->argc; i++)
    a[i] = x->args[i];
  a[x->argc - 2u] = r1;
  a[x->argc - 1u] = r2;
  return val_ctor(m, x->inst, a, x->argc);
}

/* (case args') @ r1 @ r2 for the constructor value X with 2 interval
   fields (S4 item 15). S is the case at the folded fields, a square. For
   a neutral S, the outer ends are the folds of X at i0 and i1 in the
   first interval field, as paths in the second (CLOS_FOLD_FACE); the
   inner ends are the folds of X at r1 and i0, i1. */
static const Value *fold_square(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, const Value *s) {
  const Value *stuck = stuck_fold(m, family, cases, ncases, x);
  const Value *r1 = x->args[x->argc - 2u];
  const Value *outer[2];
  const Value *inner[2];
  int side;
  for (side = 0; side < 2; side++) {
    outer[side] = kan_closure4(m, VAL_PLAM, CLOS_FOLD_FACE, family, 3u, x, val_iend(m, side), stuck, NULL);
    inner[side] = fold_family(m, family, cases, ncases, ctor_at2(m, x, r1, val_iend(m, side)));
    if (outer[side] == NULL || inner[side] == NULL)
      return NULL;
  }
  return path_apply(m, path_apply(m, s, r1, outer[0], outer[1]), x->args[x->argc - 1u], inner[0], inner[1]);
}

/* A neutral elim over the domain family FAMILY (S7 B1, O22). A holds the
   motive, the N - 2 cases and the scrutinee at A[N - 1]. */
static const Value *stuck_elim(Machine *m, uint32_t family, const Value *const *a, uint32_t n) {
  return val_op(m, VAL_STUCK, OP_ELIM, n - 2u, family + 1u, a, n);
}

/* The elim A[0 .. N - 1] at X in place of the scrutinee A[N - 1]. */
static const Value *elim_at(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *x) {
  const Value **b = arena_alloc(m->arena, (size_t)n * sizeof *b);
  uint32_t i;
  if (b == NULL)
    return oom(m);
  for (i = 0; i + 1u < n; i++)
    b[i] = a[i];
  b[n - 1u] = x;
  return elim_family(m, family, b, n);
}

/* (case fields) @ r for the path constructor value x = A[N - 1] at r. P is
   the case at the fields. The ends are the elims of x at i0 and i1, for a
   neutral P (as fold_path). */
static const Value *elim_path(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *p) {
  const Value *x = a[n - 1u];
  const Value *ends[2];
  const Value **b;
  uint32_t i;
  int side;
  for (side = 0; side < 2; side++) {
    b = arena_alloc(m->arena, (size_t)x->argc * sizeof *b);
    if (b == NULL)
      return oom(m);
    for (i = 0; i + 1u < x->argc; i++)
      b[i] = x->args[i];
    b[x->argc - 1u] = val_iend(m, side);
    ends[side] = elim_at(m, family, a, n, val_ctor(m, x->inst, b, x->argc));
  }
  return path_apply(m, p, x->args[x->argc - 1u], ends[0], ends[1]);
}

/* (case fields) @ r1 @ r2 for the constructor value x = A[N - 1] with 2
   interval fields. S is the case at the fields, a square. The faces are
   as in fold_square, over a stuck elim of x (CLOS_FOLD_FACE). */
static const Value *elim_square(Machine *m, uint32_t family, const Value *const *a, uint32_t n, const Value *s) {
  const Value *x = a[n - 1u];
  const Value *stuck = stuck_elim(m, family, a, n);
  const Value *r1 = x->args[x->argc - 2u];
  const Value *outer[2];
  const Value *inner[2];
  int side;
  for (side = 0; side < 2; side++) {
    outer[side] = kan_closure4(m, VAL_PLAM, CLOS_FOLD_FACE, family, 3u, x, val_iend(m, side), stuck, NULL);
    inner[side] = elim_at(m, family, a, n, ctor_at2(m, x, r1, val_iend(m, side)));
    if (outer[side] == NULL || inner[side] == NULL)
      return NULL;
  }
  return path_apply(m, path_apply(m, s, r1, outer[0], outer[1]), x->args[x->argc - 1u], inner[0], inner[1]);
}

/* elim P c1 .. cn x over the domain family FAMILY (S7 B1, O21). The case
   of the constructor of x takes each field, then for a recursive field its
   elim, and for a path field the elim along it (CLOS_FOLD_PATH). A path
   constructor and a squash go to elim_path and elim_square. A neutral x
   and a formal hcomp stay neutral (O22). */
static const Value *elim_family(Machine *m, uint32_t family, const Value *const *a, uint32_t n) {
  const Value *x = a[n - 1u];
  const FamilyInfo *fam;
  const CtorInfo *ctor;
  const FieldInfo *f;
  const Value *acc;
  const Value *out;
  uint32_t p;
  uint32_t i;
  if (x == NULL)
    return NULL;
  if (blocked(m, x, OP_ELIM, n - 2u, family + 1u, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP))
    return stuck_elim(m, family, a, n);
  if (family >= m->family_count || !val_is(x, OP_CTOR) || x->inst >= m->ctor_count)
    return internal(m, "an elim of a value that is not in the family");
  fam = &m->families[family];
  ctor = &m->ctors[x->inst];
  p = fam->param_count;
  if (ctor->family != family || x->inst < fam->first_ctor || x->inst - fam->first_ctor >= n - 2u || x->argc != p + ctor->field_count + ctor->interval_count)
    return internal(m, "an elim of a constructor of another family");
  if (ctor->interval_count > 2u)
    return internal(m, "an elim of a constructor with more than 2 interval fields");
  if (!enter(m))
    return NULL;
  acc = a[1u + (x->inst - fam->first_ctor)];
  for (i = 0; i < ctor->field_count && acc != NULL; i++) {
    f = &ctor->fields[i];
    acc = apply_value(m, acc, x->args[p + i]);
    if (f->recursive && acc != NULL)
      acc = apply_value(m, acc, ih_unused(acc) ? x->args[p + i] : elim_at(m, family, a, n, x->args[p + i]));
    if (f->path && acc != NULL)
      acc = apply_value(m, acc, kan_closure4(m, VAL_PLAM, CLOS_FOLD_PATH, family, 4u, x->args[p + i], x->args[p + f->ends[0]], x->args[p + f->ends[1]], stuck_elim(m, family, a, n)));
  }
  if (ctor->interval_count == 1u && acc != NULL)
    acc = elim_path(m, family, a, n, acc);
  if (ctor->interval_count == 2u && acc != NULL)
    acc = elim_square(m, family, a, n, acc);
  m->depth--;
  return acc;
}

/* 1 when the step result R ends the list. *TAIL is then the end. */
static int unfold_end(Machine *m, const Value *g, uint64_t left, const Value *seed, const Value *r, const Value **tail) {
  const Value *p = val_is(r, OP_SOME) ? r->args[0] : r;
  if (val_is(r, OP_NONE)) {
    *tail = constant(m, OP_NIL);
    return 1;
  }
  switch (scrut_of(p)) {
  case SCRUT_NEUTRAL:
    *tail = make(m, VAL_STUCK, OP_UNFOLD, 0, 3, g, val_nat(m, left), seed);
    return 1;
  case SCRUT_VALUE:
    break;
  }
  if (val_is(p, OP_PAIR))
    return 0;
  *tail = internal(m, "an unfold step that is not an Option of a pair");
  return 1;
}

/* unfold g limit seed: at most LIMIT elements. */
static const Value *reduce_unfold(Machine *m, const Value *const *a, uint32_t n) {
  const Value *seed = a[2];
  const Value *out;
  const Value *r;
  const Value *tail = NULL;
  ValBuf items;
  uint64_t i;
  if (blocked(m, a[1], OP_UNFOLD, 0, 0, a, n, &out))
    return out;
  if (a[1]->kind != VAL_NAT)
    return internal(m, "an unfold limit that is not a Nat");
  buf_init(&items);
  for (i = 0; i < a[1]->nat; i++) {
    r = spend(m, 1) ? apply_value(m, a[0], seed) : NULL;
    if (r == NULL)
      return NULL;
    if (unfold_end(m, a[0], a[1]->nat - i, seed, r, &tail))
      return build_list(m, items.items, items.count, tail);
    if (!buf_push(m, &items, r->args[0]->args[0]))
      return NULL;
    seed = r->args[0]->args[1];
  }
  return build_list(m, items.items, items.count, constant(m, OP_NIL));
}

static const Value *filter_option(Machine *m, const Value *const *a, uint32_t n) {
  const Value *test;
  const Value *out;
  if (!val_is(a[1], OP_SOME))
    return a[1];
  test = apply_value(m, a[0], a[1]->args[0]);
  if (test == NULL)
    return NULL;
  if (blocked(m, test, OP_FILTER, CARRIER_OPTION, 0, a, n, &out))
    return out;
  return val_is(test, OP_FLAG_YES) ? a[1] : constant(m, OP_NONE);
}

static const Value *filter_list(Machine *m, const Value *const *a) {
  const Value *test;
  Spine s;
  ValBuf kept;
  uint32_t i;
  if (!spine_of(m, a[1], &s))
    return NULL;
  buf_init(&kept);
  for (i = 0; i < s.count; i++) {
    test = apply_value(m, a[0], s.cells[i]->args[0]);
    if (test == NULL)
      return NULL;
    switch (scrut_of(test)) {
    case SCRUT_NEUTRAL:
      return build_list(m, kept.items, kept.count, make(m, VAL_STUCK, OP_FILTER, CARRIER_LIST, 2, a[0], s.cells[i], NULL));
    case SCRUT_VALUE:
      break;
    }
    if (val_is(test, OP_FLAG_YES) && !buf_push(m, &kept, s.cells[i]->args[0]))
      return NULL;
  }
  return build_list(m, kept.items, kept.count, list_tail(m, s.tail, OP_FILTER, CARRIER_LIST, a[0]));
}

static const Value *reduce_filter(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[1], OP_FILTER, inst, 0, a, n, &out))
    return out;
  switch ((Carrier)inst) {
  case CARRIER_OPTION:
    return filter_option(m, a, n);
  case CARRIER_LIST:
    return filter_list(m, a);
  case CARRIER_SUM:
    break;
  }
  return internal(m, "a filter with no instance");
}

/* 1 when both arguments are numbers. Else *OUT is the stuck operation. */
static int nat_args(Machine *m, Op op, const Value *const *a, uint32_t n, uint64_t *x, uint64_t *y, const Value **out) {
  if (blocked(m, a[0], op, 0, 0, a, n, out) || blocked(m, a[1], op, 0, 0, a, n, out))
    return 0;
  if (a[0]->kind != VAL_NAT || a[1]->kind != VAL_NAT) {
    *out = internal(m, "a Nat operation on a value that is not a Nat");
    return 0;
  }
  *x = a[0]->nat;
  *y = a[1]->nat;
  return 1;
}

/* natAdd (S3): an Option Nat, none at overflow. */
static const Value *nat_add(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, OP_NAT_ADD, a, n, &x, &y, &out))
    return out;
  return x + y < x ? constant(m, OP_NONE) : make(m, VAL_OP, OP_SOME, 0, 1, val_nat(m, x + y), NULL, NULL);
}

/* len A X (S3, survey section 7): the op count of the FreeMon value
   X = A[1]. fmEta counts 1, fmUnit 0, fmMul the sum of its sides. A path
   constructor counts one end (the laws keep the count): fmAssoc the sum of
   its 3 fields; fmUnitL and fmUnitR the count of their first field.
   An open fmSquash or hcomp with active faces stays stuck: its boundary
   can be a neutral path application whose count is not yet known. An
   hcomp with a false face counts its base. */
static const Value *fm_len(Machine *m, const Value *const *a, uint32_t n);

/* The sum of the counts of the fields FIRST .. FIRST + COUNT - 1 of
   X = A[1]. A neutral count makes the len of X stuck. A sum above 2^64 - 1
   is an internal error: the value needs 2^64 fmEta nodes (S3). */
static const Value *fm_len_sum(Machine *m, const Value *const *a, uint32_t n, uint32_t first, uint32_t count) {
  const Value *x = a[1];
  const Value *part;
  const Value *sub[2];
  uint64_t sum = 0;
  uint32_t i;
  if (first + count > x->argc)
    return internal(m, "a len of a constructor with too few fields");
  if (!enter(m))
    return NULL;
  sub[0] = a[0];
  for (i = 0; i < count; i++) {
    sub[1] = x->args[first + i];
    part = fm_len(m, sub, 2u);
    if (part == NULL || part->kind != VAL_NAT) {
      m->depth--;
      return part == NULL ? part : val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
    }
    if (sum + part->nat < sum) {
      m->depth--;
      return internal(m, "a len above 2^64 - 1");
    }
    sum += part->nat;
  }
  m->depth--;
  return val_nat(m, sum);
}

static const Value *fm_len(Machine *m, const Value *const *a, uint32_t n) {
  const Value *x = a[1];
  const Value *out;
  const char *name;
  uint32_t p;
  if (x == NULL)
    return NULL;
  if (blocked(m, x, OP_FM_LEN, 0, 0, a, n, &out))
    return out;
  if (val_is(x, OP_HCOMP) && x->argc == 4u)
    return ival_is_end(x->args[1], 0) ? fm_len_sum(m, a, n, 3u, 1u) : val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
  if (!val_is(x, OP_CTOR) || x->inst >= m->ctor_count || m->ctors[x->inst].family >= m->family_count)
    return internal(m, "a len of a value that is not a FreeMon constructor");
  name = m->ctors[x->inst].name;
  p = m->families[m->ctors[x->inst].family].param_count;
  if (strcmp(name, "fmEta") == 0)
    return val_nat(m, 1);
  if (strcmp(name, "fmUnit") == 0)
    return val_nat(m, 0);
  if (strcmp(name, "fmMul") == 0)
    return fm_len_sum(m, a, n, p, 2u);
  if (strcmp(name, "fmAssoc") == 0)
    return fm_len_sum(m, a, n, p, 3u);
  if (strcmp(name, "fmUnitL") == 0 || strcmp(name, "fmUnitR") == 0)
    return fm_len_sum(m, a, n, p, 1u);
  if (strcmp(name, "fmSquash") == 0)
    return val_op(m, VAL_STUCK, OP_FM_LEN, 0, 0, a, n);
  return internal(m, "a len of a constructor of another family");
}

static const Value *nat_sub(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, OP_NAT_SUB, a, n, &x, &y, &out))
    return out;
  return val_nat(m, x < y ? 0 : x - y);
}

/* natDiv and natMod (S2, R14): the floor and the rest. The divisor is a
   NonZero Nat (S3), so it is not 0. */
static const Value *nat_divmod(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out))
    return out;
  if (y == 0)
    return internal(m, "a natDiv or natMod with a 0 divisor");
  return val_nat(m, op == OP_NAT_DIV ? x / y : x % y);
}

/* nonZero x (S3): some x when x is not 0, else none.
   The NonZero value is the base value. */
static const Value *nonzero_of(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_NONZERO_OF, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind == VAL_NAT)
    return a[0]->nat == 0 ? constant(m, OP_NONE) : make(m, VAL_OP, OP_SOME, 0, 1, a[0], NULL, NULL);
  return internal(m, "nonZero on a value that is not a Nat");
}

/* nonZeroValue x (S3): the base value. An open x stays stuck. */
static const Value *nonzero_value(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_NONZERO_VALUE, 0, 0, a, n, &out))
    return out;
  return a[0];
}

/* finAdd n a b: (a + b) mod n, with no overflow. A[0] is n. */
static const Value *fin_add(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t k = 0;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, OP_FIN_ADD, a, n, &k, &x, &out))
    return out;
  if (blocked(m, a[2], OP_FIN_ADD, 0, 0, a, n, &out))
    return out;
  if (a[2]->kind != VAL_NAT)
    return internal(m, "a Fin operation on a value that is not a number");
  y = a[2]->nat;
  if (k == 0)
    return internal(m, "a Fin 0 operation");
  x %= k;
  y %= k;
  return val_nat(m, x >= k - y ? x - (k - y) : x + y);
}

/* finNeg n a: (n - a) mod n. A[0] is n. */
static const Value *fin_neg(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t k = 0;
  uint64_t x = 0;
  if (!nat_args(m, OP_FIN_NEG, a, n, &k, &x, &out))
    return out;
  if (k == 0)
    return internal(m, "a Fin 0 operation");
  x %= k;
  return val_nat(m, x == 0 ? 0 : k - x);
}

/* The finAll case term: k, body0, ..., body(n-1). Body j at the literal j;
   a neutral k keeps the full argument list. At a literal, eval_op evals
   only the body of that literal, so a literal seldom gets here. */
static const Value *fin_case(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_FIN_CASE, 0, 0, a, n, &out))
    return out;
  if (a[0]->kind != VAL_NAT || a[0]->nat >= n - 1u)
    return internal(m, "a Fin case on a value out of range");
  return a[a[0]->nat + 1u];
}

static const Value *nat_test(Machine *m, Op op, const Value *const *a, uint32_t n) {
  const Value *out;
  uint64_t x = 0;
  uint64_t y = 0;
  if (!nat_args(m, op, a, n, &x, &y, &out))
    return out;
  return flag(m, op == OP_NAT_EQ ? x == y : x <= y);
}

/* S8 (USER ruling Q-S8-3 (a)): the Word ops, uint32 and wrapping. 1 when
   each argument is a Word. Else *OUT is the stuck operation. wNot has one
   argument (*Y = 0). */
static int word_args(Machine *m, Op op, const Value *const *a, uint32_t n, uint32_t *x, uint32_t *y, const Value **out) {
  if (blocked(m, a[0], op, 0, 0, a, n, out) || (n > 1u && blocked(m, a[1], op, 0, 0, a, n, out)))
    return 0;
  if (a[0]->kind != VAL_WORD || (n > 1u && a[1]->kind != VAL_WORD)) {
    *out = internal(m, "a Word operation on a value that is not a Word");
    return 0;
  }
  *x = (uint32_t)a[0]->nat;
  *y = n > 1u ? (uint32_t)a[1]->nat : 0u;
  return 1;
}

static uint32_t w_add(uint32_t x, uint32_t y) {
  return x + y;
}

static uint32_t w_sub(uint32_t x, uint32_t y) {
  return x - y;
}

static uint32_t w_mul(uint32_t x, uint32_t y) {
  return x * y;
}

/* The high word of the 64-bit product. */
static uint32_t w_mulhi(uint32_t x, uint32_t y) {
  return (uint32_t)(((uint64_t)x * (uint64_t)y) >> 32);
}

static uint32_t w_and(uint32_t x, uint32_t y) {
  return x & y;
}

static uint32_t w_or(uint32_t x, uint32_t y) {
  return x | y;
}

static uint32_t w_xor(uint32_t x, uint32_t y) {
  return x ^ y;
}

static uint32_t w_not(uint32_t x, uint32_t y) {
  (void)y;
  return ~x;
}

/* Each shift count is total: the count mod 32. */
static uint32_t w_shl(uint32_t x, uint32_t y) {
  return x << (y % 32u);
}

static uint32_t w_shr(uint32_t x, uint32_t y) {
  return x >> (y % 32u);
}

static uint32_t w_rotl(uint32_t x, uint32_t y) {
  uint32_t s = y % 32u;
  return s == 0u ? x : (x << s) | (x >> (32u - s));
}

static uint32_t w_rotr(uint32_t x, uint32_t y) {
  return w_rotl(x, (32u - y % 32u) % 32u);
}

static uint32_t w_lt(uint32_t x, uint32_t y) {
  return x < y;
}

static uint32_t w_eq(uint32_t x, uint32_t y) {
  return x == y;
}

static const Value *word_op(Machine *m, Op op, const Value *const *a, uint32_t n, uint32_t (*f)(uint32_t, uint32_t)) {
  const Value *out;
  uint32_t x = 0;
  uint32_t y = 0;
  if (!word_args(m, op, a, n, &x, &y, &out))
    return out;
  return val_word(m, f(x, y));
}

/* Q-S8a-8 (a): 1 when A and B have the same form: the same variable or
   literal, or the same head on arguments of the same form. A closure has
   the same form only as itself, thus the test never joins two different
   values. The test visits at most WORD_SAME_NODES values to a depth of
   WORD_SAME_DEPTH, else it gives 0 and wEq stays stuck: two different open
   hashes have a deep common form (the Poseidon2 rounds) above their
   leaves. */
#define WORD_SAME_DEPTH 64u
#define WORD_SAME_NODES 4096u

static int word_same(const Value *a, const Value *b, uint32_t depth, uint32_t *nodes) {
  uint32_t i;
  int same = 1;
  if (a == b)
    return a != NULL;
  if (a == NULL || b == NULL || a->kind != b->kind || depth >= WORD_SAME_DEPTH || *nodes >= WORD_SAME_NODES)
    return 0;
  (*nodes)++;
  switch (a->kind) {
  case VAL_NAT:
  case VAL_WORD:
  case VAL_UNIV:
  case VAL_VAR:
    same = a->nat == b->nat;
    break;
  case VAL_IVAL:
    same = ival_equal(a, b);
    break;
  case VAL_APP:
  case VAL_PAPP:
    same = word_same(a->dom, b->dom, depth + 1u, nodes) && word_same(a->arg, b->arg, depth + 1u, nodes);
    break;
  case VAL_OP:
  case VAL_STUCK:
    same = a->op == b->op && a->inst == b->inst && a->field == b->field && a->argc == b->argc;
    for (i = 0u; same && i < a->argc; i++)
      same = word_same(a->args[i], b->args[i], depth + 1u, nodes);
    break;
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PLAM:
  case VAL_PATHP:
    same = 0;
    break;
  }
  return same;
}

/* wLt and wEq: a Sum Unit Unit, inr tt when the test holds (the domain
   reads inr unit as yes, as szLe does). wEq of two open Words of the same
   form is inr tt too (Q-S8a-8 (a)), so feEq a a reduces for an open a. */
static const Value *word_test(Machine *m, Op op, const Value *const *a, uint32_t n, uint32_t (*f)(uint32_t, uint32_t)) {
  const Value *out;
  uint32_t x = 0;
  uint32_t y = 0;
  uint32_t nodes = 0u;
  if (op == OP_W_EQ && n == 2u && a[0] != NULL && a[1] != NULL && (a[0]->kind != VAL_WORD || a[1]->kind != VAL_WORD)
      && word_same(a[0], a[1], 0u, &nodes))
    return make(m, VAL_OP, OP_INR, 0, 1, constant(m, OP_UNIT_VAL), NULL, NULL);
  if (!word_args(m, op, a, n, &x, &y, &out))
    return out;
  return make(m, VAL_OP, f(x, y) != 0u ? OP_INR : OP_INL, 0, 1, constant(m, OP_UNIT_VAL), NULL, NULL);
}

/* The 8 limbs of the Fe value X (an argument of the OP call A) into W.
   0 when *OUT is the stuck operation (a neutral value or limb) or an error. */
static int fe_limbs(Machine *m, Op op, const Value *x, const Value *const *a, uint32_t n, uint32_t *w, const Value **out) {
  uint32_t i;
  if (blocked(m, x, op, 0, 0, a, n, out))
    return 0;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, op, 0, 0, a, n);
    return 0;
  }
  if (!val_is(x, OP_CTOR) || x->argc != 8u) {
    *out = internal(m, "a feMulC or ptMulC argument that is not an Fe of 8 Words");
    return 0;
  }
  for (i = 0u; i < 8u; i++) {
    if (blocked(m, x->args[i], op, 0, 0, a, n, out))
      return 0;
    if (x->args[i]->kind != VAL_WORD) {
      *out = internal(m, "a feMulC or ptMulC limb that is not a Word");
      return 0;
    }
    w[i] = (uint32_t)x->args[i]->nat;
  }
  return 1;
}

/* modM (field 0, an Fe) and modN0 (field 1, a Word) of the FeMod value a[0]. */
static int fe_mod(Machine *m, Op op, const Value *const *a, uint32_t n, uint32_t *mw, uint32_t *n0, const Value **out) {
  const Value *x = a[0];
  if (blocked(m, x, op, 0, 0, a, n, out))
    return 0;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, op, 0, 0, a, n);
    return 0;
  }
  if (!val_is(x, OP_CTOR) || x->argc < 2u) {
    *out = internal(m, "a feMulC or ptMulC modulus that is not a FeMod");
    return 0;
  }
  if (!fe_limbs(m, op, x->args[0], a, n, mw, out) || blocked(m, x->args[1], op, 0, 0, a, n, out))
    return 0;
  if (x->args[1]->kind != VAL_WORD) {
    *out = internal(m, "a feMulC or ptMulC modN0 that is not a Word");
    return 0;
  }
  *n0 = (uint32_t)x->args[1]->nat;
  return 1;
}

/* 1 when X < Y as 256-bit numbers, limb 7 first (feLt). */
static int fe_below(const uint32_t *x, const uint32_t *y) {
  uint32_t i = 8u;
  while (i > 0u && x[i - 1u] == y[i - 1u])
    i--;
  return i > 0u && x[i - 1u] < y[i - 1u];
}

/* The CIOS Montgomery product A B R^-1 of the domain def feMul for the
   modulus MW (n0' N0) into T. 8 rounds over the limbs of B (feRound,
   feReduce), then one conditional subtract of MW (feCondSub). Limb 7 of a
   round is a Word add, mod 2^32, as in feReduce. T can be A or B. */
static void fe_mont(const uint32_t *mw, uint32_t n0, const uint32_t *aw, const uint32_t *bw, uint32_t *t) {
  uint32_t u[8];
  uint32_t r[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
  uint32_t hi;
  uint32_t q;
  uint64_t s;
  uint32_t i;
  uint32_t j;
  for (i = 0u; i < 8u; i++) {
    s = 0u;
    for (j = 0u; j < 8u; j++) {
      s = (uint64_t)r[j] + (uint64_t)aw[j] * bw[i] + (s >> 32);
      u[j] = (uint32_t)s;
    }
    hi = (uint32_t)(s >> 32);
    q = u[0] * n0;
    s = 0u;
    for (j = 0u; j < 8u; j++) {
      s = (uint64_t)u[j] + (uint64_t)q * mw[j] + (s >> 32);
      if (j > 0u)
        r[j - 1u] = (uint32_t)s;
    }
    r[7] = hi + (uint32_t)(s >> 32);
  }
  if (!fe_below(r, mw)) {
    s = 0u;
    for (j = 0u; j < 8u; j++) {
      s = (uint64_t)r[j] - mw[j] - (s >> 63);
      r[j] = (uint32_t)s;
    }
  }
  for (j = 0u; j < 8u; j++)
    t[j] = r[j];
}

/* feMulC md a b (S8a, USER ruling Q-S8a-6 (a)): the Montgomery product of
   the domain def feMul (fe_mont). One call charges 64 steps. */
static const Value *fe_mul_c(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out = NULL;
  const Value *limb[8];
  uint32_t mw[8];
  uint32_t aw[8];
  uint32_t bw[8];
  uint32_t t[8];
  uint32_t n0 = 0u;
  uint32_t i;
  if (!fe_mod(m, OP_FE_MUL, a, n, mw, &n0, &out) || !fe_limbs(m, OP_FE_MUL, a[1], a, n, aw, &out) ||
      !fe_limbs(m, OP_FE_MUL, a[2], a, n, bw, &out))
    return out;
  if (!spend(m, 64u))
    return NULL;
  fe_mont(mw, n0, aw, bw, t);
  for (i = 0u; i < 8u; i++)
    limb[i] = val_word(m, t[i]);
  return val_op(m, VAL_OP, OP_CTOR, a[1]->inst, 0, limb, 8u);
}

/* The modulus of a ptMulC call: modM, modN0, modR1 and modE (fields 0, 1, 3
   and 4 of the FeMod value). */
typedef struct {
  uint32_t m[8];
  uint32_t n0;
  uint32_t r1[8];
  const Value *e;
} PtMod;

/* A point (X, Y, Z) of the domain family Jac, in Montgomery form. */
typedef struct {
  uint32_t x[8];
  uint32_t y[8];
  uint32_t z[8];
} PtJac;

static int fe_zero(const uint32_t *x) {
  uint32_t i;
  uint32_t o = 0u;
  for (i = 0u; i < 8u; i++)
    o |= x[i];
  return o == 0u;
}

static void fe_copy(uint32_t *t, const uint32_t *x) {
  uint32_t i;
  for (i = 0u; i < 8u; i++)
    t[i] = x[i];
}

/* feAddRaw and feSubRaw: the sum and the difference mod 2^256. T can be X
   or Y. */
static void fe_add_raw(const uint32_t *x, const uint32_t *y, uint32_t *t) {
  uint64_t s = 0u;
  uint32_t j;
  for (j = 0u; j < 8u; j++) {
    s = (uint64_t)x[j] + y[j] + (s >> 32);
    t[j] = (uint32_t)s;
  }
}

static void fe_sub_raw(const uint32_t *x, const uint32_t *y, uint32_t *t) {
  uint64_t s = 0u;
  uint32_t j;
  for (j = 0u; j < 8u; j++) {
    s = (uint64_t)x[j] - y[j] - (s >> 63);
    t[j] = (uint32_t)s;
  }
}

/* feMulC, feAdd and feSub of the domain for the modulus D. T can be X or Y. */
static void pt_fm(const PtMod *d, const uint32_t *x, const uint32_t *y, uint32_t *t) {
  fe_mont(d->m, d->n0, x, y, t);
}

/* feAdd md x y is feCondSub (modM md) (feAddRaw x y). */
static void pt_add(const PtMod *d, const uint32_t *x, const uint32_t *y, uint32_t *t) {
  uint32_t r[8];
  fe_add_raw(x, y, r);
  if (fe_below(r, d->m)) {
    fe_copy(t, r);
    return;
  }
  fe_sub_raw(r, d->m, t);
}

/* feSub md x y is feSubRaw x y, plus modM md when x < y. */
static void pt_sub(const PtMod *d, const uint32_t *x, const uint32_t *y, uint32_t *t) {
  int lt = fe_below(x, y);
  fe_sub_raw(x, y, t);
  if (lt)
    fe_add_raw(t, d->m, t);
}

/* jacZero: (0, 0, 0). */
static void pt_jac_zero(PtJac *o) {
  uint32_t i;
  for (i = 0u; i < 8u; i++) {
    o->x[i] = 0u;
    o->y[i] = 0u;
    o->z[i] = 0u;
  }
}

/* ptDbl md a (ptDblRaw when Z and Y are not 0, else jacZero), with the same
   field ops in the same order. O can be A. */
static void pt_dbl(const PtMod *d, const PtJac *a, PtJac *o) {
  uint32_t yy[8];
  uint32_t s[8];
  uint32_t xx[8];
  uint32_t mm[8];
  uint32_t x3[8];
  uint32_t y8[8];
  uint32_t yz[8];
  uint32_t t[8];
  if (fe_zero(a->z) || fe_zero(a->y)) {
    pt_jac_zero(o);
    return;
  }
  pt_fm(d, a->y, a->y, yy);
  pt_fm(d, a->x, yy, s);
  pt_add(d, s, s, s);
  pt_add(d, s, s, s);
  pt_fm(d, a->x, a->x, xx);
  pt_add(d, xx, xx, mm);
  pt_add(d, mm, xx, mm);
  pt_fm(d, mm, mm, t);
  pt_sub(d, t, s, t);
  pt_sub(d, t, s, x3);
  pt_fm(d, yy, yy, y8);
  pt_add(d, y8, y8, y8);
  pt_add(d, y8, y8, y8);
  pt_add(d, y8, y8, y8);
  pt_fm(d, a->y, a->z, yz);
  pt_sub(d, s, x3, t);
  pt_fm(d, mm, t, t);
  pt_sub(d, t, y8, o->y);
  pt_add(d, yz, yz, o->z);
  fe_copy(o->x, x3);
}

/* ptMaddH md a h r. O can be A. */
static void pt_madd_h(const PtMod *d, const PtJac *a, const uint32_t *h, const uint32_t *r, PtJac *o) {
  uint32_t hh[8];
  uint32_t hhh[8];
  uint32_t v[8];
  uint32_t x3[8];
  uint32_t t[8];
  uint32_t u[8];
  pt_fm(d, h, h, hh);
  pt_fm(d, h, hh, hhh);
  pt_fm(d, a->x, hh, v);
  pt_fm(d, r, r, t);
  pt_sub(d, t, hhh, t);
  pt_sub(d, t, v, t);
  pt_sub(d, t, v, x3);
  pt_sub(d, v, x3, t);
  pt_fm(d, r, t, t);
  pt_fm(d, a->y, hhh, u);
  pt_sub(d, t, u, o->y);
  pt_fm(d, a->z, h, o->z);
  fe_copy(o->x, x3);
}

/* ptMadd md a (bx, by): a when b is (0, 0), (bx, by, modR1) when Z is 0,
   else ptMaddRaw (H = 0 gives ptDbl when R = 0, else jacZero). O can be A. */
static void pt_madd(const PtMod *d, const PtJac *a, const uint32_t *bx, const uint32_t *by, PtJac *o) {
  uint32_t zz[8];
  uint32_t h[8];
  uint32_t r[8];
  uint32_t t[8];
  if (fe_zero(bx) && fe_zero(by)) {
    fe_copy(o->x, a->x);
    fe_copy(o->y, a->y);
    fe_copy(o->z, a->z);
    return;
  }
  if (fe_zero(a->z)) {
    fe_copy(o->x, bx);
    fe_copy(o->y, by);
    fe_copy(o->z, d->r1);
    return;
  }
  pt_fm(d, a->z, a->z, zz);
  pt_fm(d, bx, zz, t);
  pt_sub(d, t, a->x, h);
  pt_fm(d, by, zz, t);
  pt_fm(d, t, a->z, t);
  pt_sub(d, t, a->y, r);
  if (!fe_zero(h)) {
    pt_madd_h(d, a, h, r, o);
    return;
  }
  if (fe_zero(r)) {
    pt_dbl(d, a, o);
    return;
  }
  pt_jac_zero(o);
}

/* The ctor of the FeBits value X: 0 fbEnd, 1 fbZero, 2 fbOne (the order of
   the domain family), or -1 when X is not such a ctor with its field. */
static int fe_bit_tag(const Machine *m, const Value *x) {
  uint32_t tag;
  if (!val_is(x, OP_CTOR) || x->inst >= m->ctor_count || m->ctors[x->inst].family >= m->family_count)
    return -1;
  tag = x->inst - m->families[m->ctors[x->inst].family].first_ctor;
  return tag > 2u || (tag > 0u && x->argc < 1u) ? -1 : (int)tag;
}

/* The bit count of the FeBits value X (modE of a ptMulC modulus) into
   *COUNT. 0 when *OUT is the stuck operation or an error. */
static int pt_bits(Machine *m, const Value *x, const Value *const *a, uint32_t n, uint64_t *count, const Value **out) {
  uint64_t c = 0u;
  int tag = 1;
  while (tag != 0) {
    if (blocked(m, x, OP_PT_MUL, 0, 0, a, n, out))
      return 0;
    if (val_is(x, OP_HCOMP)) {
      *out = val_op(m, VAL_STUCK, OP_PT_MUL, 0, 0, a, n);
      return 0;
    }
    tag = fe_bit_tag(m, x);
    if (tag < 0) {
      *out = internal(m, "a ptMulC modE that is not a FeBits");
      return 0;
    }
    c += tag != 0 ? 1u : 0u;
    x = tag != 0 ? x->args[0] : x;
  }
  *count = c;
  return 1;
}

/* feInv md x: fePow md x (modE md) from modR1 md, the top bit first. Each
   bit squares the value, and a 1 bit then multiplies it by x. */
static void pt_inv(const Machine *m, const PtMod *d, const uint32_t *x, uint32_t *t) {
  uint32_t v[8];
  const Value *e = d->e;
  int tag = fe_bit_tag(m, e);
  fe_copy(v, d->r1);
  while (tag > 0) {
    pt_fm(d, v, v, v);
    if (tag == 2)
      pt_fm(d, v, x, v);
    e = e->args[0];
    tag = fe_bit_tag(m, e);
  }
  fe_copy(t, v);
}

/* ptToAffine md a: (X / Z^2, Y / Z^3), and (0, 0) when Z is 0. */
static void pt_affine(const Machine *m, const PtMod *d, const PtJac *a, uint32_t *x, uint32_t *y) {
  uint32_t zi[8];
  uint32_t zi2[8];
  uint32_t t[8];
  uint32_t i;
  if (fe_zero(a->z)) {
    for (i = 0u; i < 8u; i++) {
      x[i] = 0u;
      y[i] = 0u;
    }
    return;
  }
  pt_inv(m, d, a->z, zi);
  pt_fm(d, zi, zi, zi2);
  pt_fm(d, a->x, zi2, x);
  pt_fm(d, zi2, zi, t);
  pt_fm(d, a->y, t, y);
}

/* The modulus D of the ptMulC call A (a[0]) and the bit count of its modE. */
static int pt_mod(Machine *m, const Value *const *a, uint32_t n, PtMod *d, uint64_t *bits, const Value **out) {
  const Value *x = a[0];
  if (!fe_mod(m, OP_PT_MUL, a, n, d->m, &d->n0, out))
    return 0;
  if (x->argc < 5u) {
    *out = internal(m, "a ptMulC modulus that is not a FeMod");
    return 0;
  }
  d->e = x->args[4];
  return fe_limbs(m, OP_PT_MUL, x->args[3], a, n, d->r1, out) && pt_bits(m, d->e, a, n, bits, out);
}

/* The coordinates of the Pt1 value P (argument 2 of the ptMulC call A). */
static int pt_point(Machine *m, const Value *p, const Value *const *a, uint32_t n, uint32_t *x, uint32_t *y, const Value **out) {
  if (blocked(m, p, OP_PT_MUL, 0, 0, a, n, out))
    return 0;
  if (val_is(p, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, OP_PT_MUL, 0, 0, a, n);
    return 0;
  }
  if (!val_is(p, OP_CTOR) || p->argc != 2u) {
    *out = internal(m, "a ptMulC point that is not a Pt1");
    return 0;
  }
  return fe_limbs(m, OP_PT_MUL, p->args[0], a, n, x, out) && fe_limbs(m, OP_PT_MUL, p->args[1], a, n, y, out);
}

/* ptMulC md k p (S8a, USER ruling Q-S8a-7 (a)): the scalar product of the
   domain def ptMul, with the same steps and field ops: the double-and-add
   over the 256 bits of k (the top bit first) from jacZero (ptMulFrom, ptDbl,
   ptMadd), then ptToAffine (feInv over the bits of modE). One call charges
   64 steps for each Montgomery product of the worst case: 18 for each bit of
   k, 2 for each bit of modE, and 4. */
static const Value *pt_mul_c(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out = NULL;
  const Value *f[2];
  const Value *limb[8];
  PtMod d;
  PtJac acc;
  uint32_t kw[8];
  uint32_t px[8];
  uint32_t py[8];
  uint32_t rx[8];
  uint32_t ry[8];
  uint64_t bits = 0u;
  uint32_t i;
  if (!pt_mod(m, a, n, &d, &bits, &out) || !fe_limbs(m, OP_PT_MUL, a[1], a, n, kw, &out) ||
      !pt_point(m, a[2], a, n, px, py, &out))
    return out;
  if (!spend(m, 64u * (18u * 256u + 4u + 2u * bits)))
    return NULL;
  pt_jac_zero(&acc);
  for (i = 256u; i > 0u; i--) {
    pt_dbl(&d, &acc, &acc);
    if (((kw[(i - 1u) / 32u] >> ((i - 1u) % 32u)) & 1u) != 0u)
      pt_madd(&d, &acc, px, py, &acc);
  }
  pt_affine(m, &d, &acc, rx, ry);
  for (i = 0u; i < 8u; i++)
    limb[i] = val_word(m, rx[i]);
  f[0] = val_op(m, VAL_OP, OP_CTOR, a[1]->inst, 0, limb, 8u);
  for (i = 0u; i < 8u; i++)
    limb[i] = val_word(m, ry[i]);
  f[1] = val_op(m, VAL_OP, OP_CTOR, a[1]->inst, 0, limb, 8u);
  return val_op(m, VAL_OP, OP_CTOR, a[2]->inst, 0, f, 2u);
}

/* The BN254 constants of pairCheckC (S8b s4 generation tool). The values are
   in Montgomery form, except the RAW values. */
static const uint32_t BN_P[8] = {0xd87cfd47u, 0x3c208c16u, 0x6871ca8du, 0x97816a91u, 0x8181585du, 0xb85045b6u,
    0xe131a029u, 0x30644e72u};
static const uint32_t BN_N0 = 0xe4866389u;
static const uint32_t BN_ONE[8] = {0xc58f0d9du, 0xd35d438du, 0xf5c70b3du, 0x0a78eb28u, 0x7879462cu, 0x666ea36fu,
    0x9a07df2fu, 0x0e0a77c1u};
static const uint32_t BN_THREE[8] = {0x50ad28d7u, 0x7a17caa9u, 0xe15521b9u, 0x1f6ac17au, 0x696bd284u,
    0x334bea4eu, 0xce179d8eu, 0x2a1f6744u};
static const uint32_t BN_HALF[8] = {0x4f060572u, 0x87bee7d2u, 0x2f1c6ae5u, 0xd0fd2addu, 0xfcfd4f44u, 0x8f5f7492u,
    0x3d9cbfacu, 0x1f37631au};
static const uint32_t BN_PM2_RAW[8] = {0xd87cfd45u, 0x3c208c16u, 0x6871ca8du, 0x97816a91u, 0x8181585du,
    0xb85045b6u, 0xe131a029u, 0x30644e72u};
static const uint32_t BN_R_RAW[8] = {0xf0000001u, 0x43e1f593u, 0x79b97091u, 0x2833e848u, 0x8181585du,
    0xb85045b6u, 0xe131a029u, 0x30644e72u};
static const uint32_t BN_ATE_RAW[8] = {0xbe763ba8u, 0x9d797039u, 0x00000001u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00000000u, 0x00000000u};
#define BN_ATE_BITS 65u
static const uint32_t BN_X_RAW[8] = {0x4a6909f1u, 0x44e992b4u, 0x00000000u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00000000u, 0x00000000u};
#define BN_X_BITS 63u
static const uint32_t BN_BT[2][8] = {{0x77b802a8u, 0x3bf938e3u, 0x3633535du, 0x020b1b27u, 0x49755260u,
    0x26b7edf0u, 0x4384a86du, 0x2514c632u}, {0xd1dcff67u, 0x38e7ecccu, 0x93ce0d3eu, 0x65f0b37du, 0x22ac00aau,
    0xd749d0ddu, 0x4a688d4du, 0x0141b9ceu}};
static const uint32_t BN_G1F[6][2][8] = {{{0xc58f0d9du, 0xd35d438du, 0xf5c70b3du, 0x0a78eb28u, 0x7879462cu,
    0x666ea36fu, 0x9a07df2fu, 0x0e0a77c1u}, {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00000000u, 0x00000000u}}, {{0x33144907u, 0xaf9ba696u, 0x87afb78au, 0xca6b1d73u, 0xf08a2087u,
    0x11bded5eu, 0x1a1f3a7cu, 0x02f34d75u}, {0x4c492d72u, 0xa222ae23u, 0x565de15bu, 0xd00f02a4u, 0x53dfc926u,
    0xdc2ff3a2u, 0xb3899551u, 0x10a75716u}}, {{0x4563ab30u, 0xb5773b10u, 0xa9aa6454u, 0x347f91c8u, 0x242e0991u,
    0x7a007127u, 0x118214ecu, 0x1956bcd8u}, {0xa0aa4757u, 0x6e849f1eu, 0x89f89141u, 0xaa1c7b6du, 0xfae0ca3au,
    0xb6e713cdu, 0x4e82ebc3u, 0x26694fbbu}}, {{0x2936b629u, 0xe4bbdd0cu, 0xe133bacbu, 0xbb30f162u, 0xf9645366u,
    0x31a9d1b6u, 0xa500f8ddu, 0x253570beu}, {0x5ffe77c7u, 0xa1d77ce4u, 0x7826d1dbu, 0x07affd11u, 0xbb7edc6bu,
    0x6d16bd27u, 0x85defeccu, 0x2c872002u}}, {{0x843abe92u, 0x7361d77fu, 0x273411fbu, 0xa5bb2bd3u, 0x4b3e2399u,
    0x9c941f31u, 0xbb9fd3ecu, 0x15df9cddu}, {0x4bd8c949u, 0x5dddfd15u, 0xa4445b60u, 0x62cb29a5u, 0x0c7dd2b9u,
    0x37bc870au, 0x3171f0fdu, 0x24830a9du}}, {{0x41690fe7u, 0xc970692fu, 0x27694b0bu, 0xe2403421u, 0x83c459e8u,
    0x32bee66bu, 0x0ab08841u, 0x12aabcedu}, {0x40aebfa9u, 0x0d485d23u, 0xab2fcc57u, 0x05193418u, 0x8a4910f5u,
    0xd3b0a40bu, 0x35d2925au, 0x2f21ebb5u}}};
static const uint32_t BN_G2F[6][8] = {{0xc58f0d9du, 0xd35d438du, 0xf5c70b3du, 0x0a78eb28u, 0x7879462cu,
    0x666ea36fu, 0x9a07df2fu, 0x0e0a77c1u}, {0x00fa1bf2u, 0xca8d8005u, 0x68b39769u, 0xf0c5d614u, 0xad0d4418u,
    0x0e201271u, 0xbad856e6u, 0x04290f65u}, {0x13e80b9cu, 0x3350c88eu, 0xdb5e56b9u, 0x7dce557cu, 0xb615564au,
    0x6001b4b8u, 0x020217e0u, 0x2682e617u}, {0x12edefaau, 0x68c34889u, 0x72aabf4fu, 0x8d087f68u, 0x09081231u,
    0x51e1a247u, 0x4729c0fau, 0x2259d6b1u}, {0xd782e155u, 0x71930c11u, 0xffbe3323u, 0xa6bb947cu, 0xd4741444u,
    0xaa303344u, 0x26594943u, 0x2c3b3f0du}, {0xc494f1abu, 0x08cfc388u, 0x8d1373d4u, 0x19b31514u, 0xcb6c0213u,
    0x584e90fdu, 0xdf2f8849u, 0x09e1685bu}};


/* Fp2 = Fp[u] / (u^2 + 1): a + b u. */
typedef struct {
  uint32_t a[8];
  uint32_t b[8];
} F2;

/* Fp6 = Fp2[v] / (v^3 - xi), xi = 9 + u: a + b v + c v^2. */
typedef struct {
  F2 a;
  F2 b;
  F2 c;
} F6;

/* Fp12 = Fp6[w] / (w^2 - v): a + b w. */
typedef struct {
  F6 a;
  F6 b;
} F12;

/* A point (X, Y, Z) of the twist y^2 = x^3 + b' over Fp2. G2H: homogeneous
   form (X / Z, Y / Z), the Miller loop. G2J: Jacobian form (X / Z^2,
   Y / Z^3), the subgroup check. */
typedef struct {
  F2 x;
  F2 y;
  F2 z;
} G2P3;

/* An affine G2 point. (0, 0) is the point at infinity. */
typedef struct {
  F2 x;
  F2 y;
} G2A;

static const uint32_t FE_NIL[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};

static int bit_at(const uint32_t *e, uint32_t i) {
  return ((e[i / 32u] >> (i % 32u)) & 1u) != 0u;
}

static void fp_neg(const PtMod *d, const uint32_t *x, uint32_t *t) {
  pt_sub(d, FE_NIL, x, t);
}

/* x^e over the BITS low bits of E, the top bit first, from 1. T can be X. */
static void fp_pow(const PtMod *d, const uint32_t *x, const uint32_t *e, uint32_t bits, uint32_t *t) {
  uint32_t r[8];
  uint32_t b[8];
  uint32_t i;
  fe_copy(b, x);
  fe_copy(r, BN_ONE);
  for (i = bits; i > 0u; i--) {
    pt_fm(d, r, r, r);
    if (bit_at(e, i - 1u))
      pt_fm(d, r, b, r);
  }
  fe_copy(t, r);
}

static int fe_same(const uint32_t *x, const uint32_t *y) {
  uint32_t i;
  uint32_t o = 0u;
  for (i = 0u; i < 8u; i++)
    o |= x[i] ^ y[i];
  return o == 0u;
}

static void f2_set(F2 *t, const uint32_t (*g)[8]) {
  fe_copy(t->a, g[0]);
  fe_copy(t->b, g[1]);
}

static void f2_zero(F2 *t) {
  fe_copy(t->a, FE_NIL);
  fe_copy(t->b, FE_NIL);
}

static void f2_one(F2 *t) {
  fe_copy(t->a, BN_ONE);
  fe_copy(t->b, FE_NIL);
}

static int f2_is_zero(const F2 *x) {
  return fe_zero(x->a) && fe_zero(x->b);
}

static int f2_same(const F2 *x, const F2 *y) {
  return fe_same(x->a, y->a) && fe_same(x->b, y->b);
}

/* f2Add, f2Sub and the other F2 ops: T can be X or Y. */
static void f2_add(const PtMod *d, const F2 *x, const F2 *y, F2 *t) {
  pt_add(d, x->a, y->a, t->a);
  pt_add(d, x->b, y->b, t->b);
}

static void f2_sub(const PtMod *d, const F2 *x, const F2 *y, F2 *t) {
  pt_sub(d, x->a, y->a, t->a);
  pt_sub(d, x->b, y->b, t->b);
}

static void f2_neg(const PtMod *d, const F2 *x, F2 *t) {
  fp_neg(d, x->a, t->a);
  fp_neg(d, x->b, t->b);
}

static void f2_conj(const PtMod *d, const F2 *x, F2 *t) {
  fe_copy(t->a, x->a);
  fp_neg(d, x->b, t->b);
}

/* f2Mul (Karatsuba, 3 Montgomery products): v0 = a0 b0, v1 = a1 b1,
   (v0 - v1) + ((a0 + a1) (b0 + b1) - v0 - v1) u. */
static void f2_mul(const PtMod *d, const F2 *x, const F2 *y, F2 *t) {
  uint32_t v0[8];
  uint32_t v1[8];
  uint32_t s[8];
  uint32_t u[8];
  pt_fm(d, x->a, y->a, v0);
  pt_fm(d, x->b, y->b, v1);
  pt_add(d, x->a, x->b, s);
  pt_add(d, y->a, y->b, u);
  pt_fm(d, s, u, s);
  pt_sub(d, v0, v1, t->a);
  pt_sub(d, s, v0, s);
  pt_sub(d, s, v1, t->b);
}

/* f2Scale: x s for an Fp value S. */
static void f2_scale(const PtMod *d, const F2 *x, const uint32_t *s, F2 *t) {
  pt_fm(d, x->a, s, t->a);
  pt_fm(d, x->b, s, t->b);
}

/* fe9: 9 x as x2 = x + x, x4 = x2 + x2, x4 + x4 + x. */
static void fp_nine(const PtMod *d, const uint32_t *x, uint32_t *t) {
  uint32_t x2[8];
  uint32_t x4[8];
  pt_add(d, x, x, x2);
  pt_add(d, x2, x2, x4);
  pt_add(d, x4, x4, x2);
  pt_add(d, x2, x, t);
}

/* f2Xi: (9 + u) (a + b u) = (9 a - b) + (9 b + a) u. */
static void f2_xi(const PtMod *d, const F2 *x, F2 *t) {
  uint32_t a[8];
  uint32_t b[8];
  fp_nine(d, x->a, a);
  fp_nine(d, x->b, b);
  pt_sub(d, a, x->b, a);
  pt_add(d, b, x->a, t->b);
  fe_copy(t->a, a);
}

/* f2Inv: (a - b u) / (a^2 + b^2). 0 gives 0. */
static void f2_inv(const PtMod *d, const F2 *x, F2 *t) {
  uint32_t n[8];
  uint32_t s[8];
  pt_fm(d, x->a, x->a, n);
  pt_fm(d, x->b, x->b, s);
  pt_add(d, n, s, n);
  fp_pow(d, n, BN_PM2_RAW, 256u, n);
  pt_fm(d, x->a, n, t->a);
  pt_fm(d, x->b, n, s);
  fp_neg(d, s, t->b);
}

static void f6_zero(F6 *t) {
  f2_zero(&t->a);
  f2_zero(&t->b);
  f2_zero(&t->c);
}

static void f6_add(const PtMod *d, const F6 *x, const F6 *y, F6 *t) {
  f2_add(d, &x->a, &y->a, &t->a);
  f2_add(d, &x->b, &y->b, &t->b);
  f2_add(d, &x->c, &y->c, &t->c);
}

static void f6_sub(const PtMod *d, const F6 *x, const F6 *y, F6 *t) {
  f2_sub(d, &x->a, &y->a, &t->a);
  f2_sub(d, &x->b, &y->b, &t->b);
  f2_sub(d, &x->c, &y->c, &t->c);
}

static void f6_neg(const PtMod *d, const F6 *x, F6 *t) {
  f2_neg(d, &x->a, &t->a);
  f2_neg(d, &x->b, &t->b);
  f2_neg(d, &x->c, &t->c);
}

/* f6MulV: (a + b v + c v^2) v = xi c + a v + b v^2. */
static void f6_mul_v(const PtMod *d, const F6 *x, F6 *t) {
  F2 c;
  f2_xi(d, &x->c, &c);
  t->c = x->b;
  t->b = x->a;
  t->a = c;
}

/* f6Mul (Karatsuba, 6 f2Mul): v0 = a0 b0, v1 = a1 b1, v2 = a2 b2,
   c0 = v0 + xi ((a1 + a2) (b1 + b2) - v1 - v2),
   c1 = (a0 + a1) (b0 + b1) - v0 - v1 + xi v2,
   c2 = (a0 + a2) (b0 + b2) - v0 - v2 + v1. */
static void f6_mul(const PtMod *d, const F6 *x, const F6 *y, F6 *t) {
  F2 v0;
  F2 v1;
  F2 v2;
  F2 s;
  F2 u;
  F2 c0;
  F2 c1;
  f2_mul(d, &x->a, &y->a, &v0);
  f2_mul(d, &x->b, &y->b, &v1);
  f2_mul(d, &x->c, &y->c, &v2);
  f2_add(d, &x->b, &x->c, &s);
  f2_add(d, &y->b, &y->c, &u);
  f2_mul(d, &s, &u, &s);
  f2_sub(d, &s, &v1, &s);
  f2_sub(d, &s, &v2, &s);
  f2_xi(d, &s, &s);
  f2_add(d, &v0, &s, &c0);
  f2_add(d, &x->a, &x->b, &s);
  f2_add(d, &y->a, &y->b, &u);
  f2_mul(d, &s, &u, &s);
  f2_sub(d, &s, &v0, &s);
  f2_sub(d, &s, &v1, &s);
  f2_xi(d, &v2, &u);
  f2_add(d, &s, &u, &c1);
  f2_add(d, &x->a, &x->c, &s);
  f2_add(d, &y->a, &y->c, &u);
  f2_mul(d, &s, &u, &s);
  f2_sub(d, &s, &v0, &s);
  f2_sub(d, &s, &v2, &s);
  f2_add(d, &s, &v1, &t->c);
  t->a = c0;
  t->b = c1;
}

/* f6Inv: t0 = a^2 - xi b c, t1 = xi c^2 - a b, t2 = b^2 - a c,
   n = a t0 + xi (c t1 + b t2), then (t0, t1, t2) / n. */
static void f6_inv(const PtMod *d, const F6 *x, F6 *t) {
  F2 t0;
  F2 t1;
  F2 t2;
  F2 s;
  F2 n;
  f2_mul(d, &x->a, &x->a, &t0);
  f2_mul(d, &x->b, &x->c, &s);
  f2_xi(d, &s, &s);
  f2_sub(d, &t0, &s, &t0);
  f2_mul(d, &x->c, &x->c, &t1);
  f2_xi(d, &t1, &t1);
  f2_mul(d, &x->a, &x->b, &s);
  f2_sub(d, &t1, &s, &t1);
  f2_mul(d, &x->b, &x->b, &t2);
  f2_mul(d, &x->a, &x->c, &s);
  f2_sub(d, &t2, &s, &t2);
  f2_mul(d, &x->c, &t1, &n);
  f2_mul(d, &x->b, &t2, &s);
  f2_add(d, &n, &s, &n);
  f2_xi(d, &n, &n);
  f2_mul(d, &x->a, &t0, &s);
  f2_add(d, &s, &n, &n);
  f2_inv(d, &n, &n);
  f2_mul(d, &t0, &n, &t->a);
  f2_mul(d, &t1, &n, &t->b);
  f2_mul(d, &t2, &n, &t->c);
}

static void f12_one(F12 *t) {
  f6_zero(&t->a);
  f6_zero(&t->b);
  f2_one(&t->a.a);
}

static int f12_is_one(const F12 *x) {
  F12 one;
  f12_one(&one);
  return f2_same(&x->a.a, &one.a.a) && f2_is_zero(&x->a.b) && f2_is_zero(&x->a.c) && f2_is_zero(&x->b.a) &&
         f2_is_zero(&x->b.b) && f2_is_zero(&x->b.c);
}

/* f12Mul (Karatsuba, 3 f6Mul): v0 = a0 b0, v1 = a1 b1,
   (v0 + v v1) + ((a0 + a1) (b0 + b1) - v0 - v1) w. T can be X or Y. */
static void f12_mul(const PtMod *d, const F12 *x, const F12 *y, F12 *t) {
  F6 v0;
  F6 v1;
  F6 s;
  F6 u;
  f6_mul(d, &x->a, &y->a, &v0);
  f6_mul(d, &x->b, &y->b, &v1);
  f6_add(d, &x->a, &x->b, &s);
  f6_add(d, &y->a, &y->b, &u);
  f6_mul(d, &s, &u, &s);
  f6_sub(d, &s, &v0, &s);
  f6_sub(d, &s, &v1, &t->b);
  f6_mul_v(d, &v1, &v1);
  f6_add(d, &v0, &v1, &t->a);
}

/* f12Conj: a - b w, the p^6 power. */
static void f12_conj(const PtMod *d, const F12 *x, F12 *t) {
  t->a = x->a;
  f6_neg(d, &x->b, &t->b);
}

/* f12Inv: (a - b w) / (a^2 - v b^2). */
static void f12_inv(const PtMod *d, const F12 *x, F12 *t) {
  F6 s;
  F6 u;
  f6_mul(d, &x->a, &x->a, &s);
  f6_mul(d, &x->b, &x->b, &u);
  f6_mul_v(d, &u, &u);
  f6_sub(d, &s, &u, &s);
  f6_inv(d, &s, &s);
  f6_mul(d, &x->a, &s, &t->a);
  f6_mul(d, &x->b, &s, &u);
  f6_neg(d, &u, &t->b);
}

/* The coefficient of w^k of x = sum c_k w^k: k 0, 2, 4 are a.a, a.b, a.c and
   k 1, 3, 5 are b.a, b.b, b.c. */
static F2 *f12_at(F12 *x, uint32_t k) {
  F6 *h = k % 2u == 0u ? &x->a : &x->b;
  return k / 2u == 0u ? &h->a : k / 2u == 1u ? &h->b : &h->c;
}

/* f12Frob: the p power, c_k -> conj(c_k) xi^(k (p - 1) / 6). */
static void f12_frob(const PtMod *d, const F12 *x, F12 *t) {
  F12 r = *x;
  F2 g;
  uint32_t k;
  for (k = 0u; k < 6u; k++) {
    f2_conj(d, f12_at(&r, k), f12_at(&r, k));
    if (k > 0u) {
      f2_set(&g, BN_G1F[k]);
      f2_mul(d, f12_at(&r, k), &g, f12_at(&r, k));
    }
  }
  *t = r;
}

/* f12Frob2: the p^2 power, c_k -> c_k xi^(k (p^2 - 1) / 6) (an Fp value). */
static void f12_frob2(const PtMod *d, const F12 *x, F12 *t) {
  F12 r = *x;
  uint32_t k;
  for (k = 1u; k < 6u; k++)
    f2_scale(d, f12_at(&r, k), BN_G2F[k], f12_at(&r, k));
  *t = r;
}

/* x^e over the BITS low bits of E, the top bit first, from 1. */
static void f12_pow(const PtMod *d, const F12 *x, const uint32_t *e, uint32_t bits, F12 *t) {
  F12 r;
  F12 b = *x;
  uint32_t i;
  f12_one(&r);
  for (i = bits; i > 0u; i--) {
    f12_mul(d, &r, &r, &r);
    if (bit_at(e, i - 1u))
      f12_mul(d, &r, &b, &r);
  }
  *t = r;
}

/* The final exponentiation f^((p^12 - 1) / r): the easy part f^((p^6 - 1)
   (p^2 + 1)), then the hard part (p^4 - p^2 + 1) / r with three powers of
   x (Beuchat et al. 2010, Algorithm 1 steps 13 to 15). */
static void final_exp(const PtMod *d, const F12 *in, F12 *out) {
  F12 t0;
  F12 t1;
  F12 t2;
  F12 fp;
  F12 fp2;
  F12 fp3;
  F12 fu;
  F12 fu2;
  F12 fu3;
  F12 fu2p;
  F12 fu3p;
  F12 y0;
  F12 y1;
  F12 y2;
  F12 y3;
  F12 y4;
  F12 y5;
  F12 y6;
  f12_conj(d, in, &t1);
  f12_inv(d, in, &t2);
  f12_mul(d, &t1, &t2, &t1);
  f12_frob2(d, &t1, &t2);
  f12_mul(d, &t1, &t2, &t1);
  f12_frob(d, &t1, &fp);
  f12_frob2(d, &t1, &fp2);
  f12_frob(d, &fp2, &fp3);
  f12_pow(d, &t1, BN_X_RAW, BN_X_BITS, &fu);
  f12_pow(d, &fu, BN_X_RAW, BN_X_BITS, &fu2);
  f12_pow(d, &fu2, BN_X_RAW, BN_X_BITS, &fu3);
  f12_frob(d, &fu, &y3);
  f12_frob(d, &fu2, &fu2p);
  f12_frob(d, &fu3, &fu3p);
  f12_frob2(d, &fu2, &y2);
  f12_mul(d, &fp, &fp2, &y0);
  f12_mul(d, &y0, &fp3, &y0);
  f12_conj(d, &t1, &y1);
  f12_conj(d, &fu2, &y5);
  f12_conj(d, &y3, &y3);
  f12_mul(d, &fu, &fu2p, &y4);
  f12_conj(d, &y4, &y4);
  f12_mul(d, &fu3, &fu3p, &y6);
  f12_conj(d, &y6, &y6);
  f12_mul(d, &y6, &y6, &t0);
  f12_mul(d, &t0, &y4, &t0);
  f12_mul(d, &t0, &y5, &t0);
  f12_mul(d, &y3, &y5, &t1);
  f12_mul(d, &t1, &t0, &t1);
  f12_mul(d, &t0, &y2, &t0);
  f12_mul(d, &t1, &t1, &t1);
  f12_mul(d, &t1, &t0, &t1);
  f12_mul(d, &t1, &t1, &t1);
  f12_mul(d, &t1, &y1, &t0);
  f12_mul(d, &t1, &y0, &t1);
  f12_mul(d, &t0, &t0, &t0);
  f12_mul(d, &t0, &t1, out);
}

/* mDbl: T = 2 T and f = f^2 l, l the tangent line at T at the point
   (px, py) of G1 (Aranha et al. 2011, homogeneous form, D-type twist):
   A = X Y / 2, B = Y^2, C = Z^2, E = 3 b' C, F = 3 E, G = (B + F) / 2,
   H = (Y + Z)^2 - (B + C), J = X^2; T = (A (B - F), G^2 - 3 E^2, B H);
   l = -H py + 3 J px w + (E - B) v w. */
static void miller_dbl(const PtMod *d, G2P3 *t, const uint32_t *px, const uint32_t *py, F12 *f) {
  F2 a;
  F2 b;
  F2 c;
  F2 e;
  F2 ff;
  F2 g;
  F2 h;
  F2 j;
  F2 s;
  F2 bt;
  F12 l;
  f2_set(&bt, BN_BT);
  f2_mul(d, &t->x, &t->y, &a);
  f2_scale(d, &a, BN_HALF, &a);
  f2_mul(d, &t->y, &t->y, &b);
  f2_mul(d, &t->z, &t->z, &c);
  f2_add(d, &c, &c, &s);
  f2_add(d, &s, &c, &s);
  f2_mul(d, &bt, &s, &e);
  f2_add(d, &e, &e, &ff);
  f2_add(d, &ff, &e, &ff);
  f2_add(d, &b, &ff, &g);
  f2_scale(d, &g, BN_HALF, &g);
  f2_add(d, &t->y, &t->z, &h);
  f2_mul(d, &h, &h, &h);
  f2_add(d, &b, &c, &s);
  f2_sub(d, &h, &s, &h);
  f2_mul(d, &t->x, &t->x, &j);
  f6_zero(&l.a);
  f6_zero(&l.b);
  f2_neg(d, &h, &s);
  f2_scale(d, &s, py, &l.a.a);
  f2_add(d, &j, &j, &s);
  f2_add(d, &s, &j, &s);
  f2_scale(d, &s, px, &l.b.a);
  f2_sub(d, &e, &b, &l.b.b);
  f2_sub(d, &b, &ff, &s);
  f2_mul(d, &a, &s, &t->x);
  f2_mul(d, &e, &e, &s);
  f2_add(d, &s, &s, &c);
  f2_add(d, &c, &s, &s);
  f2_mul(d, &g, &g, &t->y);
  f2_sub(d, &t->y, &s, &t->y);
  f2_mul(d, &b, &h, &t->z);
  f12_mul(d, f, f, f);
  f12_mul(d, f, &l, f);
}

/* mAdd: T = T + Q and f = f l, l the line through T and Q (affine) at the
   point (px, py): theta = Y - qy Z, lambda = X - qx Z, C = theta^2,
   D = lambda^2, E = lambda D, F = Z C, G = X D, H = E + F - 2 G;
   T = (lambda H, theta (G - H) - Y E, Z E);
   l = lambda py - theta px w + (theta qx - lambda qy) v w. */
static void miller_add(const PtMod *d, G2P3 *t, const G2A *q, const uint32_t *px, const uint32_t *py, F12 *f) {
  F2 th;
  F2 la;
  F2 c;
  F2 dd;
  F2 e;
  F2 ff;
  F2 g;
  F2 h;
  F2 s;
  F12 l;
  f2_mul(d, &q->y, &t->z, &s);
  f2_sub(d, &t->y, &s, &th);
  f2_mul(d, &q->x, &t->z, &s);
  f2_sub(d, &t->x, &s, &la);
  f2_mul(d, &th, &th, &c);
  f2_mul(d, &la, &la, &dd);
  f2_mul(d, &la, &dd, &e);
  f2_mul(d, &t->z, &c, &ff);
  f2_mul(d, &t->x, &dd, &g);
  f2_add(d, &e, &ff, &h);
  f2_sub(d, &h, &g, &h);
  f2_sub(d, &h, &g, &h);
  f6_zero(&l.a);
  f6_zero(&l.b);
  f2_scale(d, &la, py, &l.a.a);
  f2_neg(d, &th, &s);
  f2_scale(d, &s, px, &l.b.a);
  f2_mul(d, &th, &q->x, &l.b.b);
  f2_mul(d, &la, &q->y, &s);
  f2_sub(d, &l.b.b, &s, &l.b.b);
  f2_mul(d, &la, &h, &t->x);
  f2_sub(d, &g, &h, &s);
  f2_mul(d, &th, &s, &s);
  f2_mul(d, &t->y, &e, &c);
  f2_sub(d, &s, &c, &t->y);
  f2_mul(d, &t->z, &e, &t->z);
  f12_mul(d, f, &l, f);
}

/* The Miller loop of the optimal ate pairing over the bits of 6 x + 2 (the
   top bit first), then the lines to pi(Q) and -pi^2(Q):
   pi(Q) = (conj(qx) xi^((p - 1) / 3), conj(qy) xi^((p - 1) / 2)),
   -pi^2(Q) = (qx xi^((p^2 - 1) / 3), qy). */
static void miller(const PtMod *d, const uint32_t *px, const uint32_t *py, const G2A *q, F12 *f) {
  G2P3 t;
  G2A q1;
  F2 g;
  uint32_t i;
  t.x = q->x;
  t.y = q->y;
  f2_one(&t.z);
  f12_one(f);
  for (i = BN_ATE_BITS - 1u; i > 0u; i--) {
    miller_dbl(d, &t, px, py, f);
    if (bit_at(BN_ATE_RAW, i - 1u))
      miller_add(d, &t, q, px, py, f);
  }
  f2_conj(d, &q->x, &q1.x);
  f2_set(&g, BN_G1F[2]);
  f2_mul(d, &q1.x, &g, &q1.x);
  f2_conj(d, &q->y, &q1.y);
  f2_set(&g, BN_G1F[3]);
  f2_mul(d, &q1.y, &g, &q1.y);
  miller_add(d, &t, &q1, px, py, f);
  f2_scale(d, &q->x, BN_G2F[2], &q1.x);
  q1.y = q->y;
  miller_add(d, &t, &q1, px, py, f);
}

/* g2Dbl: ptDbl over Fp2, the same field ops in the same order. O can be A. */
static void g2_dbl(const PtMod *d, const G2P3 *a, G2P3 *o) {
  F2 yy;
  F2 s;
  F2 xx;
  F2 mm;
  F2 x3;
  F2 y8;
  F2 yz;
  F2 t;
  if (f2_is_zero(&a->z) || f2_is_zero(&a->y)) {
    f2_zero(&o->x);
    f2_zero(&o->y);
    f2_zero(&o->z);
    return;
  }
  f2_mul(d, &a->y, &a->y, &yy);
  f2_mul(d, &a->x, &yy, &s);
  f2_add(d, &s, &s, &s);
  f2_add(d, &s, &s, &s);
  f2_mul(d, &a->x, &a->x, &xx);
  f2_add(d, &xx, &xx, &mm);
  f2_add(d, &mm, &xx, &mm);
  f2_mul(d, &mm, &mm, &t);
  f2_sub(d, &t, &s, &t);
  f2_sub(d, &t, &s, &x3);
  f2_mul(d, &yy, &yy, &y8);
  f2_add(d, &y8, &y8, &y8);
  f2_add(d, &y8, &y8, &y8);
  f2_add(d, &y8, &y8, &y8);
  f2_mul(d, &a->y, &a->z, &yz);
  f2_sub(d, &s, &x3, &t);
  f2_mul(d, &mm, &t, &t);
  f2_sub(d, &t, &y8, &o->y);
  f2_add(d, &yz, &yz, &o->z);
  o->x = x3;
}

/* g2Madd: ptMadd over Fp2 (Jacobian a plus affine b). O can be A. */
static void g2_madd(const PtMod *d, const G2P3 *a, const G2A *b, G2P3 *o) {
  F2 zz;
  F2 h;
  F2 r;
  F2 hh;
  F2 hhh;
  F2 v;
  F2 x3;
  F2 t;
  F2 u;
  if (f2_is_zero(&b->x) && f2_is_zero(&b->y)) {
    *o = *a;
    return;
  }
  if (f2_is_zero(&a->z)) {
    o->x = b->x;
    o->y = b->y;
    f2_one(&o->z);
    return;
  }
  f2_mul(d, &a->z, &a->z, &zz);
  f2_mul(d, &b->x, &zz, &h);
  f2_sub(d, &h, &a->x, &h);
  f2_mul(d, &b->y, &zz, &r);
  f2_mul(d, &r, &a->z, &r);
  f2_sub(d, &r, &a->y, &r);
  if (f2_is_zero(&h)) {
    if (f2_is_zero(&r)) {
      g2_dbl(d, a, o);
      return;
    }
    f2_zero(&o->x);
    f2_zero(&o->y);
    f2_zero(&o->z);
    return;
  }
  f2_mul(d, &h, &h, &hh);
  f2_mul(d, &h, &hh, &hhh);
  f2_mul(d, &a->x, &hh, &v);
  f2_mul(d, &r, &r, &t);
  f2_sub(d, &t, &hhh, &t);
  f2_sub(d, &t, &v, &t);
  f2_sub(d, &t, &v, &x3);
  f2_sub(d, &v, &x3, &t);
  f2_mul(d, &r, &t, &t);
  f2_mul(d, &a->y, &hhh, &u);
  f2_sub(d, &t, &u, &o->y);
  f2_mul(d, &a->z, &h, &o->z);
  o->x = x3;
}

/* 1 when the G1 point (x, y) is (0, 0), or its coordinates are below p and
   y^2 = x^3 + 3. */
static int g1_valid(const PtMod *d, const uint32_t *x, const uint32_t *y) {
  uint32_t l[8];
  uint32_t r[8];
  if (fe_zero(x) && fe_zero(y))
    return 1;
  if (!fe_below(x, d->m) || !fe_below(y, d->m))
    return 0;
  pt_fm(d, y, y, l);
  pt_fm(d, x, x, r);
  pt_fm(d, r, x, r);
  pt_add(d, r, BN_THREE, r);
  return fe_same(l, r);
}

/* 1 when the G2 point q is (0, 0), or its coordinates are below p,
   y^2 = x^3 + b' and r q is the point at infinity (USER ruling Q-S8b-8 (a)). */
static int g2_valid(const PtMod *d, const G2A *q) {
  F2 l;
  F2 r;
  G2P3 acc;
  uint32_t i;
  if (f2_is_zero(&q->x) && f2_is_zero(&q->y))
    return 1;
  if (!fe_below(q->x.a, d->m) || !fe_below(q->x.b, d->m) || !fe_below(q->y.a, d->m) || !fe_below(q->y.b, d->m))
    return 0;
  f2_mul(d, &q->y, &q->y, &l);
  f2_mul(d, &q->x, &q->x, &r);
  f2_mul(d, &r, &q->x, &r);
  f2_set(&acc.x, BN_BT);
  f2_add(d, &r, &acc.x, &r);
  if (!f2_same(&l, &r))
    return 0;
  f2_zero(&acc.x);
  f2_zero(&acc.y);
  f2_zero(&acc.z);
  for (i = 256u; i > 0u; i--) {
    g2_dbl(d, &acc, &acc);
    if (bit_at(BN_R_RAW, i - 1u))
      g2_madd(d, &acc, q, &acc);
  }
  return f2_is_zero(&acc.z);
}

/* pairCheck: 1 when each point is valid and the product of the pairings
   e(P_i, Q_i) is 1. A pair with a point at infinity gives 1. */

/* The value X of the pairCheckC call A when it is a constructor of ARGC
   fields. 0 when *OUT is the stuck operation or an error. */
static int pair_ctor(Machine *m, const Value *x, uint32_t argc, const Value *const *a, uint32_t n, const Value **out) {
  if (blocked(m, x, OP_PAIR_CHECK, 0, 0, a, n, out))
    return 0;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, OP_PAIR_CHECK, 0, 0, a, n);
    return 0;
  }
  if (!val_is(x, OP_CTOR) || x->argc != argc) {
    *out = internal(m, "a pairCheckC argument that is not a PairList of Pt1 and Pt2");
    return 0;
  }
  return 1;
}

/* The PairList value X of the pairCheckC call A: 0 for plEnd, 1 for plPair,
   -1 when *OUT is the stuck operation or an error. */
static int pair_node(Machine *m, const Value *x, const Value *const *a, uint32_t n, const Value **out) {
  if (blocked(m, x, OP_PAIR_CHECK, 0, 0, a, n, out))
    return -1;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, OP_PAIR_CHECK, 0, 0, a, n);
    return -1;
  }
  if (!val_is(x, OP_CTOR) || (x->argc != 0u && x->argc != 3u)) {
    *out = internal(m, "a pairCheckC list that is not a PairList");
    return -1;
  }
  return x->argc == 0u ? 0 : 1;
}

/* The coordinates of the node X (plPair p q next) of the pairCheckC call A:
   the Pt1 p into PX and PY, the Pt2 q into Q. */
static int pair_read(Machine *m, const Value *x, const Value *const *a, uint32_t n, uint32_t *px, uint32_t *py, G2A *q,
                     const Value **out) {
  const Value *p = x->args[0];
  const Value *t = x->args[1];
  if (!pair_ctor(m, p, 2u, a, n, out) || !fe_limbs(m, OP_PAIR_CHECK, p->args[0], a, n, px, out) ||
      !fe_limbs(m, OP_PAIR_CHECK, p->args[1], a, n, py, out) || !pair_ctor(m, t, 2u, a, n, out) ||
      !pair_ctor(m, t->args[0], 2u, a, n, out) || !pair_ctor(m, t->args[1], 2u, a, n, out))
    return 0;
  return fe_limbs(m, OP_PAIR_CHECK, t->args[0]->args[0], a, n, q->x.a, out) &&
         fe_limbs(m, OP_PAIR_CHECK, t->args[0]->args[1], a, n, q->x.b, out) &&
         fe_limbs(m, OP_PAIR_CHECK, t->args[1]->args[0], a, n, q->y.a, out) &&
         fe_limbs(m, OP_PAIR_CHECK, t->args[1]->args[1], a, n, q->y.b, out);
}

/* pairCheckC md ps (S8b, USER rulings Q-S8b-1 (a) and Q-S8b-8 (a)): the
   pairing check of the domain def pairCheck. md must be the BN254 base field
   modulus (fpMod). The points are in Montgomery form. The result is inr tt
   when each pair (P, Q) of ps is valid and the product of the e(P, Q) is 1,
   else inl tt. A pair is not valid when a coordinate is not below p, a point
   is not on its curve, or r Q is not the point at infinity. A pair with a
   point at infinity gives 1. Each pair has its Miller loop; the product has
   one final exponentiation. One call charges 64 steps for each Montgomery
   product of the worst case (S8b s4 COST lines): 22000 for each pair and
   16500 for the final exponentiation. */
static const Value *pair_check_c(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out = NULL;
  const Value *x = a[1];
  PtMod d;
  G2A q;
  F12 acc;
  F12 f;
  uint32_t px[8];
  uint32_t py[8];
  uint64_t pairs = 0u;
  int tag = 1;
  int ok = 1;
  if (!fe_mod(m, OP_PAIR_CHECK, a, n, d.m, &d.n0, &out))
    return out;
  if (!fe_same(d.m, BN_P) || d.n0 != BN_N0)
    return internal(m, "a pairCheckC modulus that is not the BN254 base field");
  fe_copy(d.r1, BN_ONE);
  d.e = NULL;
  while (tag != 0) {
    tag = pair_node(m, x, a, n, &out);
    if (tag < 0 || (tag == 1 && !pair_read(m, x, a, n, px, py, &q, &out)))
      return out;
    pairs += tag == 1 ? 1u : 0u;
    x = tag == 1 ? x->args[2] : x;
  }
  if (!spend(m, 64u * (22000u * pairs + 16500u)))
    return NULL;
  f12_one(&acc);
  for (x = a[1]; ok && x->argc == 3u; x = x->args[2]) {
    ok = pair_read(m, x, a, n, px, py, &q, &out) && g1_valid(&d, px, py) && g2_valid(&d, &q);
    if (ok && !(fe_zero(px) && fe_zero(py)) && !(f2_is_zero(&q.x) && f2_is_zero(&q.y))) {
      miller(&d, px, py, &q, &f);
      f12_mul(&d, &acc, &f, &acc);
    }
  }
  if (ok)
    final_exp(&d, &acc, &f);
  return make(m, VAL_OP, ok && f12_is_one(&f) ? OP_INR : OP_INL, 0, 1, constant(m, OP_UNIT_VAL), NULL, NULL);
}

/* keccakFC and poseidonPermC (S9b, USER ruling Q-S9b-u2-1 (a)): the rounds
   of the domain defs keccakF and poseidonPerm in C, for any list of round
   constants. src/crypto is not linked: the Keccak round is a copy of the
   text of src/crypto/keccak.c 37-58. */

/* The value X of the OP call A when it is a constructor of ARGC fields. 0
   when *OUT is the stuck operation or an error. */
static int hash_ctor(Machine *m, Op op, const Value *x, uint32_t argc, const Value *const *a, uint32_t n,
                     const Value **out) {
  if (blocked(m, x, op, 0, 0, a, n, out))
    return 0;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, op, 0, 0, a, n);
    return 0;
  }
  if (!val_is(x, OP_CTOR) || x->argc != argc) {
    *out = internal(m, op == OP_KECCAK_F ? "a keccakFC argument that is not a Lane or a KState"
                                         : "a poseidonPermC argument that is not a PsMds or a PsState");
    return 0;
  }
  return 1;
}

/* The list node X of the OP call A: the number of its constructor in its
   family (kcEnd 0, kcNext 1; psEnd 0, psFull 1, psPart 2). A node other
   than the end has LEN fields. -1 when *OUT is the stuck operation or an
   error. */
static int hash_node(Machine *m, Op op, const Value *x, uint32_t len, const Value *const *a, uint32_t n,
                     const Value **out) {
  uint32_t tag;
  if (blocked(m, x, op, 0, 0, a, n, out))
    return -1;
  if (val_is(x, OP_HCOMP)) {
    *out = val_op(m, VAL_STUCK, op, 0, 0, a, n);
    return -1;
  }
  tag = val_is(x, OP_CTOR) && x->inst < m->ctor_count && m->ctors[x->inst].family < m->family_count
            ? x->inst - m->families[m->ctors[x->inst].family].first_ctor
            : 3u;
  if (tag > (op == OP_KECCAK_F ? 1u : 2u) || x->argc != (tag == 0u ? 0u : len)) {
    *out = internal(m, op == OP_KECCAK_F ? "a keccakFC list that is not a KRcs" : "a poseidonPermC list that is not a PsRcs");
    return -1;
  }
  return (int)tag;
}

/* The Lane X (lane lnLo lnHi) of the keccakFC call A into *V as
   lnLo | lnHi << 32. 0 when *OUT is the stuck operation or an error. */
static int lane_read(Machine *m, const Value *x, const Value *const *a, uint32_t n, uint64_t *v, const Value **out) {
  if (!hash_ctor(m, OP_KECCAK_F, x, 2u, a, n, out) || blocked(m, x->args[0], OP_KECCAK_F, 0, 0, a, n, out) ||
      blocked(m, x->args[1], OP_KECCAK_F, 0, 0, a, n, out))
    return 0;
  if (x->args[0]->kind != VAL_WORD || x->args[1]->kind != VAL_WORD) {
    *out = internal(m, "a keccakFC lane field that is not a Word");
    return 0;
  }
  *v = (uint64_t)(uint32_t)x->args[0]->nat | (uint64_t)(uint32_t)x->args[1]->nat << 32;
  return 1;
}

/* V turned left by B bits, 0 < B < 64. */
static uint64_t kc_rot(uint64_t v, unsigned b) {
  return (v << b) | (v >> (64u - b));
}

/* One Keccak-f[1600] round with the round constant RC on the 25 lanes ST
   (lane x + 5 y): theta, rho-pi, chi, iota (src/crypto/keccak.c 37-58). */
static void kc_round(uint64_t *st, uint64_t rc) {
  static const unsigned kc_rotation[24] = {1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14,
                                           27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44};
  static const unsigned kc_lane[24] = {10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4,
                                       15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1};
  uint64_t column[5];
  uint64_t row[5];
  uint64_t carried;
  uint64_t held;
  uint64_t theta;
  unsigned x;
  unsigned y;
  unsigned step;
  for (x = 0u; x < 5u; x++)
    column[x] = st[x] ^ st[x + 5u] ^ st[x + 10u] ^ st[x + 15u] ^ st[x + 20u];
  for (x = 0u; x < 5u; x++) {
    theta = column[(x + 4u) % 5u] ^ kc_rot(column[(x + 1u) % 5u], 1u);
    for (y = 0u; y < 25u; y += 5u)
      st[y + x] ^= theta;
  }
  carried = st[1];
  for (step = 0u; step < 24u; step++) {
    held = st[kc_lane[step]];
    st[kc_lane[step]] = kc_rot(carried, kc_rotation[step]);
    carried = held;
  }
  for (y = 0u; y < 25u; y += 5u) {
    for (x = 0u; x < 5u; x++)
      row[x] = st[y + x];
    for (x = 0u; x < 5u; x++)
      st[y + x] = row[x] ^ (~row[(x + 1u) % 5u] & row[(x + 2u) % 5u]);
  }
  st[0] ^= rc;
}

/* keccakFC rcs s (S9b, USER ruling Q-S9b-u2-1 (a)): the domain def keccakF
   in C. One Keccak-f[1600] round for each Lane of rcs, the first one first.
   A neutral argument gives the stuck operation. One call charges 155 steps
   for each round, one step for each 64-bit lane operation: theta 55 (20
   column xors, 5 turns, 5 xors, 25 lane xors), rho-pi 24 turns, chi 75 (25
   each of not, and, xor), iota 1. */
static const Value *keccak_f_c(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out = NULL;
  const Value *x = a[0];
  const Value *s = a[1];
  const Value *lanes[25];
  const Value *w[2];
  uint64_t st[25];
  uint64_t rc = 0u;
  uint64_t rounds = 0u;
  uint32_t i;
  int tag = 1;
  if (!hash_ctor(m, OP_KECCAK_F, s, 25u, a, n, &out))
    return out;
  for (i = 0u; i < 25u; i++)
    if (!lane_read(m, s->args[i], a, n, &st[i], &out))
      return out;
  while (tag != 0) {
    tag = hash_node(m, OP_KECCAK_F, x, 2u, a, n, &out);
    if (tag < 0 || (tag == 1 && !lane_read(m, x->args[0], a, n, &rc, &out)))
      return out;
    rounds += tag == 1 ? 1u : 0u;
    x = tag == 1 ? x->args[1] : x;
  }
  if (!spend(m, 155u * rounds))
    return NULL;
  for (x = a[0]; x->argc == 2u; x = x->args[1]) {
    if (!lane_read(m, x->args[0], a, n, &rc, &out))
      return out;
    kc_round(st, rc);
  }
  for (i = 0u; i < 25u; i++) {
    w[0] = val_word(m, (uint32_t)st[i]);
    w[1] = val_word(m, (uint32_t)(st[i] >> 32));
    lanes[i] = val_op(m, VAL_OP, OP_CTOR, s->args[i]->inst, 0, w, 2u);
  }
  return val_op(m, VAL_OP, OP_CTOR, s->inst, 0, lanes, 25u);
}

/* psSbox: X to X^5 in place (3 Montgomery products, as the domain def). */
static void ps_sbox(const PtMod *d, uint32_t *x) {
  uint32_t s[8];
  pt_fm(d, x, x, s);
  pt_fm(d, s, s, s);
  pt_fm(d, s, x, x);
}

/* psRow: MA X0 + MB X1 + MC X2 into T (3 Montgomery products, 2 adds). */
static void ps_row(const PtMod *d, const uint32_t *ma, const uint32_t *mb, const uint32_t *mc, uint32_t x[3][8],
                   uint32_t *t) {
  uint32_t p[8];
  uint32_t q[8];
  pt_fm(d, ma, x[0], p);
  pt_fm(d, mb, x[1], q);
  pt_add(d, p, q, p);
  pt_fm(d, mc, x[2], q);
  pt_add(d, p, q, t);
}

/* One Poseidon round on ST with the constants C and the MDS matrix MX (row
   by row): add C, the S-box on the 3 elements (FULL) or on element 0 only,
   then the MDS product (psFullRound, psPartRound). */
static void ps_round(const PtMod *d, uint32_t mx[9][8], uint32_t c[3][8], int full, uint32_t st[3][8]) {
  uint32_t x[3][8];
  uint32_t i;
  for (i = 0u; i < 3u; i++) {
    pt_add(d, st[i], c[i], x[i]);
    if (full || i == 0u)
      ps_sbox(d, x[i]);
  }
  for (i = 0u; i < 3u; i++)
    ps_row(d, mx[3u * i], mx[3u * i + 1u], mx[3u * i + 2u], x, st[i]);
}

/* The 3 constants of the PsRcs node X (tag > 0) of the poseidonPermC call A
   into C. 0 when *OUT is the stuck operation or an error. */
static int ps_consts(Machine *m, const Value *x, const Value *const *a, uint32_t n, uint32_t c[3][8], const Value **out) {
  return fe_limbs(m, OP_POSEIDON_PERM, x->args[0], a, n, c[0], out) &&
         fe_limbs(m, OP_POSEIDON_PERM, x->args[1], a, n, c[1], out) &&
         fe_limbs(m, OP_POSEIDON_PERM, x->args[2], a, n, c[2], out);
}

/* poseidonPermC md mx rcs s (S9b, USER ruling Q-S9b-u2-1 (a)): the domain
   def poseidonPerm in C. One round for each item of rcs, the first one
   first: psFull a b c is a full round, psPart a b c a partial round. The
   values are in Montgomery form for the modulus md. A neutral argument gives
   the stuck operation. One call charges 64 steps for each Montgomery
   product (as pairCheckC): 18 for a full round (9 S-box, 9 MDS) and 12 for a
   partial round (3 S-box, 9 MDS). */
static const Value *poseidon_perm_c(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out = NULL;
  const Value *x = a[2];
  const Value *s = a[3];
  const Value *el[3];
  const Value *limb[8];
  PtMod d;
  uint32_t mx[9][8];
  uint32_t st[3][8];
  uint32_t c[3][8];
  uint64_t full = 0u;
  uint64_t part = 0u;
  uint32_t i;
  uint32_t j;
  int tag = 1;
  if (!fe_mod(m, OP_POSEIDON_PERM, a, n, d.m, &d.n0, &out) || !hash_ctor(m, OP_POSEIDON_PERM, a[1], 9u, a, n, &out) ||
      !hash_ctor(m, OP_POSEIDON_PERM, s, 3u, a, n, &out))
    return out;
  for (i = 0u; i < 9u; i++)
    if (!fe_limbs(m, OP_POSEIDON_PERM, a[1]->args[i], a, n, mx[i], &out))
      return out;
  for (i = 0u; i < 3u; i++)
    if (!fe_limbs(m, OP_POSEIDON_PERM, s->args[i], a, n, st[i], &out))
      return out;
  while (tag != 0) {
    tag = hash_node(m, OP_POSEIDON_PERM, x, 4u, a, n, &out);
    if (tag < 0 || (tag > 0 && !ps_consts(m, x, a, n, c, &out)))
      return out;
    full += tag == 1 ? 1u : 0u;
    part += tag == 2 ? 1u : 0u;
    x = tag == 0 ? x : x->args[3];
  }
  if (!spend(m, 64u * (18u * full + 12u * part)))
    return NULL;
  for (x = a[2]; x->argc == 4u; x = x->args[3]) {
    tag = hash_node(m, OP_POSEIDON_PERM, x, 4u, a, n, &out);
    if (tag < 0 || !ps_consts(m, x, a, n, c, &out))
      return out;
    ps_round(&d, mx, c, tag == 1, st);
  }
  for (i = 0u; i < 3u; i++) {
    for (j = 0u; j < 8u; j++)
      limb[j] = val_word(m, st[i][j]);
    el[i] = val_op(m, VAL_OP, OP_CTOR, s->args[i]->inst, 0, limb, 8u);
  }
  return val_op(m, VAL_OP, OP_CTOR, s->inst, 0, el, 3u);
}

static const Value *reduce_flag_if(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  if (blocked(m, a[0], OP_FLAG_IF, 0, 0, a, n, &out))
    return out;
  if (val_is(a[0], OP_FLAG_YES))
    return a[1];
  if (val_is(a[0], OP_FLAG_NO))
    return a[2];
  return internal(m, "a flagIf of a value that is not a Flag");
}

static const Value *reduce_proj(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Value *x = a[0];
  const Value *out;
  uint32_t at;
  if (blocked(m, x, OP_PROJ, inst, field, a, n, &out))
    return out;
  /* A formal hcomp has no fields: the projection is stuck (S4 R3 (a)). */
  if (val_is(x, OP_HCOMP))
    return val_op(m, VAL_STUCK, OP_PROJ, inst, field, a, n);
  if (!val_is(x, OP_CTOR) || x->inst != inst || inst >= m->ctor_count || m->ctors[inst].family >= m->family_count)
    return internal(m, "a projection of a value of the wrong family");
  at = m->families[m->ctors[inst].family].param_count + field;
  return at < x->argc ? x->args[at] : internal(m, "a projection of a missing field");
}

/* Slice K4a0. The zero value of the word type V: a key with no value gives it. */
static const Value *kmap_zero(Machine *m, const Value *v) {
  if (val_is(v, OP_FLAG))
    return flag(m, 0);
  return val_is(v, OP_NAT) ? val_nat(m, 0) : internal(m, "a map value type that is not Nat or Flag");
}

static int kmap_is_zero(const Value *v) {
  return (v->kind == VAL_NAT && v->nat == 0u) || val_is(v, OP_FLAG_NO);
}

/* -1, 0 or 1. A key is a Nat. */
static int kmap_cmp(const Value *a, const Value *b) {
  return a->nat < b->nat ? -1 : a->nat > b->nat ? 1 : 0;
}

/* mapGet V m k: the value at K, or the zero value of V. */
static const Value *reduce_kmap_get(Machine *m, const Value *const *a, uint32_t n) {
  const Value *out;
  uint32_t i;
  if (blocked(m, a[1], OP_KMAP_GET, 0, 0, a, n, &out) || blocked(m, a[2], OP_KMAP_GET, 0, 0, a, n, &out))
    return out;
  if (!val_is(a[1], OP_KMAP_OF))
    return internal(m, "a mapGet of a value that is not a map");
  for (i = 0; i + 1u < a[1]->argc; i += 2u) {
    if (kmap_cmp(a[1]->args[i], a[2]) == 0)
      return a[1]->args[i + 1u];
  }
  return kmap_zero(m, a[0]);
}

/* mapSet V m k v: the map with V at K. The keys stay in order and a zero
   value removes the key, so the form is canonical and conversion is
   structural. */
static const Value *reduce_kmap_set(Machine *m, const Value *const *a, uint32_t n) {
  const Value *map = a[1];
  const Value **items;
  const Value *out;
  uint32_t count = 0;
  uint32_t i;
  int placed;
  if (blocked(m, map, OP_KMAP_SET, 0, 0, a, n, &out) || blocked(m, a[2], OP_KMAP_SET, 0, 0, a, n, &out) || blocked(m, a[3], OP_KMAP_SET, 0, 0, a, n, &out))
    return out;
  if (!val_is(map, OP_KMAP_OF))
    return internal(m, "a mapSet of a value that is not a map");
  items = arena_alloc(m->arena, ((size_t)map->argc + 2u) * sizeof *items);
  if (items == NULL)
    return oom(m);
  placed = kmap_is_zero(a[3]);
  for (i = 0; i + 1u < map->argc; i += 2u) {
    int order = kmap_cmp(map->args[i], a[2]);
    if (order > 0 && !placed) {
      items[count++] = a[2];
      items[count++] = a[3];
      placed = 1;
    }
    if (order != 0) {
      items[count++] = map->args[i];
      items[count++] = map->args[i + 1u];
    }
  }
  if (!placed) {
    items[count++] = a[2];
    items[count++] = a[3];
  }
  return val_op(m, VAL_OP, OP_KMAP_OF, 0, 0, items, count);
}

static uint32_t varied_arity(const Machine *m, Op op, uint32_t inst) {
  const CtorInfo *c = inst < m->ctor_count ? &m->ctors[inst] : NULL;
  const FamilyInfo *f = inst < m->family_count ? &m->families[inst] : NULL;
  if (op == OP_CTOR && c != NULL && c->family < m->family_count)
    return m->families[c->family].param_count + c->field_count + c->interval_count;
  if (op == OP_FAMILY && f != NULL)
    return f->param_count + f->index_count;
  if (op == OP_FOLD_FAMILY && f != NULL)
    return block_ctors(m, f) + (f->block_count > 1u ? f->block_count : 0u) + 2u;
  if (op == OP_ELIM)
    return inst + 2u;
  return UINT32_MAX;
}

static int arity_ok(const Machine *m, Op op, uint32_t inst, uint32_t n) {
  if (op == OP_DEF_APP)
    return inst < m->def_count && n >= 1u;
  if ((size_t)op >= sizeof OP_ARITY)
    return 0;
  if (op == OP_KMAP_OF)
    return n % 2u == 0u;
  if (op == OP_SYSTEM)
    return n % 2u == 0u;
  if (op == OP_FIN_CASE)
    return n >= 2u;
  if (OP_ARITY[op] != VARIES)
    return n == (uint32_t)OP_ARITY[op];
  return n == varied_arity(m, op, inst);
}

/* The Kan operations (S2, R11 (a)). A line L is a path value in U, and
   L(r) is L at the interval value r. A Kan rule gives a value at once; a
   rule that needs a function of an interval value gives a closure tag. */

#define KAN_FRESH_BASE 0x20000000u
#define KAN_FRESH_MASK 0x0fffffffu

static const Value *line_at(Machine *m, const Value *line, const Value *r) {
  return path_apply(m, line, r, NULL, NULL);
}

/* L at a fresh interval variable, never at i0: a neutral line can be a
   type former at i0. Eval has no level, so the Machine gives a level above
   each context level. A Kan rule reads only the head kind. */
static const Value *fresh_ivar(Machine *m) {
  uint32_t level = KAN_FRESH_BASE + (m->fresh & KAN_FRESH_MASK);
  m->fresh++;
  return val_ivar(m, level);
}

static const Value *line_head(Machine *m, const Value *line) {
  return line_at(m, line, fresh_ivar(m));
}

/* T when it is a KIND value (the former of a line at each point), else an
   internal error. */
static const Value *line_former(Machine *m, const Value *t, ValKind kind) {
  if (t == NULL || t->kind == kind)
    return t;
  return internal(m, "a line that changes its type former");
}

static const Value *kan_closure4(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z, const Value *w) {
  const Value **args;
  Value *v;
  if (x == NULL || (argc > 1u && y == NULL) || (argc > 2u && z == NULL) || (argc > 3u && w == NULL))
    return NULL;
  args = arena_alloc(m->arena, 4u * sizeof *args);
  if (args == NULL)
    return oom(m);
  v = new_value(m, kind);
  if (v == NULL)
    return NULL;
  args[0] = x;
  args[1] = y;
  args[2] = z;
  args[3] = w;
  v->name = kind == VAL_PLAM ? "i" : "x";
  v->tag = tag;
  v->field = field;
  v->args = args;
  v->argc = argc;
  return v;
}

static const Value *kan_closure(Machine *m, ValKind kind, ClosTag tag, uint32_t field, uint32_t argc, const Value *x, const Value *y, const Value *z) {
  return kan_closure4(m, kind, tag, field, argc, x, y, z, NULL);
}

static const Value *transp(Machine *m, const Value *line, const Value *phi, const Value *base);
static const Value *hcomp(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *hcomp_stuck(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *comp(Machine *m, const Value *line, const Value *phi, const Value *sys, const Value *base);
static const Value *hfill(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *r);
static const Value *sys_map(Machine *m, const Value *sys, ClosTag tag, uint32_t field, uint32_t extra, const Value *x, const Value *y, const Value *z);
static const Value *hcomp_pathp_at(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *j);
static const Value *transp_pathp_at(Machine *m, const Value *line, const Value *phi, const Value *base, const Value *r);
static const Value *glue_at(Machine *m, const Value *line, const Value *r);
static const Value *glue_branch_at(Machine *m, const Value *line, const Value *keyf, uint32_t level, const Value *s);
static const Value *transp_glue(Machine *m, const Value *line, const Value *psi, const Value *u0);
static const Value *unglue_value(Machine *m, const Value *ty, const Value *g);
static const Value *glue_restrict(Machine *m, const Value *x, const Value *key);
static const Value *hcomp_glue(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base);
static const Value *hcomp_univ(Machine *m, const Value *phi, const Value *sys, const Value *base);
static const Value *domain_def(Machine *m, const char *name);

/* The part FIELD (0: witness, 1: payload) of the Sigma value U. */
static const Value *sigma_part(Machine *m, const Value *u, uint32_t field) {
  const Value *one[1];
  one[0] = u;
  return u == NULL ? NULL : reduce_part(m, field == 0u ? OP_WITNESS : OP_PAYLOAD, one, 1, OP_PACK, field);
}

static const Value *transp_stuck(Machine *m, const Value *line, const Value *phi, const Value *base) {
  return make(m, VAL_STUCK, OP_TRANSP, 0, 3, line, phi, base);
}

static const Value *not_typed(Machine *m) {
  return internal(m, "a transport of a value of the wrong type");
}

/* transp along the type argument FIELD of the data line L. */
static const Value *transp_part(Machine *m, const Value *line, uint32_t field, const Value *phi, const Value *x) {
  return transp(m, kan_closure(m, VAL_PLAM, CLOS_LINE_PART, field, 1, line, NULL, NULL), phi, x);
}

/* x'(r) = transp (fun j => A (r \/ ~j)) (phi \/ r) x: X in A(i1), moved
   back to A(r). */
static const Value *pi_back(Machine *m, const Value *line, const Value *phi, const Value *x, const Value *r) {
  return transp(m, kan_closure(m, VAL_PLAM, CLOS_PI_DOM, 0, 2, line, r, NULL), ival_join(m, phi, r), x);
}

/* a'(r) = transp (fun j => A (r /\ j)) (phi \/ ~r) u: U in A(i0), moved
   up to A(r). */
static const Value *sigma_up(Machine *m, const Value *line, const Value *phi, const Value *u, const Value *r) {
  return transp(m, kan_closure(m, VAL_PLAM, CLOS_SIGMA_DOM, 0, 2, line, r, NULL), ival_join(m, phi, ival_neg(m, r)), u);
}

/* The type of the point field FIELD of the constructor INST at the
   parameters of the family value T and the values EARLIER of the fields
   before it (S4 items 11 and 13). The field type is over the parameters
   and the earlier fields: the field before it is index 0. */
static const Value *field_type_at(Machine *m, uint32_t inst, uint32_t field, const Value *t, const Value *const *earlier) {
  const Env *env = NULL;
  uint32_t i;
  if (t == NULL)
    return NULL;
  if (!val_is(t, OP_FAMILY) || inst >= m->ctor_count || t->inst != m->ctors[inst].family || field >= m->ctors[inst].field_count)
    return internal(m, "a line that changes its type former");
  for (i = 0; i < t->argc + field; i++) {
    env = env_push(m, env, i < t->argc ? t->args[i] : earlier[i - t->argc]);
    if (env == NULL)
      return NULL;
  }
  return eval_core(m, env, m->ctors[inst].fields[field].type);
}

/* The line of the point field FIELD of the constructor value V under
   transp L phi: L itself for a recursive field. */
static const Value *field_line(Machine *m, const Value *line, const Value *phi, const Value *v, uint32_t field) {
  return m->ctors[v->inst].fields[field].recursive ? line : kan_closure(m, VAL_PLAM, CLOS_FAMILY_FIELD, field, 3, line, v, phi);
}

/* The type at R of the point field FIELD of the constructor value V under
   transp L phi (S4 item 13): the field type at the parameters of L(r) and
   at the fills at R of the earlier fields. The fill of field k is
   transp (fun j => line_k (r /\ j)) (phi \/ ~r) (field k of V), as
   transp_sigma moves the first part. A field type that uses no earlier
   field gets the fields of V, which it does not read. */
static const Value *family_field_at(Machine *m, const Value *line, const Value *phi, const Value *v, uint32_t field, const Value *r) {
  const Value *t = line_former(m, line_at(m, line, r), VAL_OP);
  const Value **fills;
  uint32_t p;
  uint32_t k;
  if (t == NULL)
    return NULL;
  if (!val_is(t, OP_FAMILY) || v->inst >= m->ctor_count || field >= m->ctors[v->inst].field_count || v->argc < t->argc + field)
    return internal(m, "a line that changes its type former");
  p = t->argc;
  if (!m->ctors[v->inst].fields[field].dependent)
    return field_type_at(m, v->inst, field, t, v->args + p);
  fills = arena_alloc(m->arena, ((size_t)field + 1u) * sizeof *fills);
  if (fills == NULL)
    return oom(m);
  for (k = 0; k < field; k++) {
    fills[k] = transp(m, kan_closure(m, VAL_PLAM, CLOS_LINE_MEET, 0, 2, field_line(m, line, phi, v, k), r, NULL), ival_join(m, phi, ival_neg(m, r)), v->args[p + k]);
    if (fills[k] == NULL)
      return NULL;
  }
  return field_type_at(m, v->inst, field, t, fills);
}

static const Value *kan_apply(Machine *m, const Value *k, const Value *r) {
  const Value *const *a = k->args;
  const Value *t;
  switch (k->tag) {
  case CLOS_LINE_PART:
    t = line_former(m, line_at(m, a[0], r), VAL_OP);
    if (t != NULL && k->field >= t->argc)
      return internal(m, "a line that changes its type former");
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_PI_DOM:
    t = line_former(m, line_at(m, a[0], ival_join(m, a[1], ival_neg(m, r))), VAL_PI);
    return t == NULL ? NULL : t->dom;
  case CLOS_SIGMA_DOM:
    t = line_former(m, line_at(m, a[0], ival_meet(m, a[1], r)), VAL_SIGMA);
    return t == NULL ? NULL : t->dom;
  case CLOS_PI_COD:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_PI), pi_back(m, a[0], a[1], a[2], r));
  case CLOS_SIGMA_COD:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_SIGMA), sigma_up(m, a[0], a[1], a[2], r));
  case CLOS_TRANSP_PI:
    return transp(m, kan_closure(m, VAL_PLAM, CLOS_PI_COD, 0, 3, a[0], a[1], r), a[1], apply_value(m, a[2], pi_back(m, a[0], a[1], r, val_iend(m, 0))));
  case CLOS_CONST:
    return a[0];
  case CLOS_SYS_APP:
    return apply_value(m, closure_apply(m, a[0], r), a[1]);
  case CLOS_SYS_PAPP:
    return path_apply(m, closure_apply(m, a[0], r), a[1], a[2], a[3]);
  case CLOS_SYS_SIGMA:
    return sigma_part(m, closure_apply(m, a[0], r), k->field);
  case CLOS_SYS_ARG:
    t = closure_apply(m, a[0], r);
    if (t != NULL && (t->kind != VAL_OP || k->field >= t->argc))
      return internal(m, "a system branch that changes its constructor");
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_SYS_MEET:
    return closure_apply(m, a[0], ival_meet(m, a[1], r));
  case CLOS_COMP_BRANCH:
    return transp(m, kan_closure(m, VAL_PLAM, CLOS_LINE_JOIN, 0, 2, a[1], r, NULL), r, closure_apply(m, a[0], r));
  case CLOS_LINE_JOIN:
    return line_at(m, a[0], ival_join(m, a[1], r));
  case CLOS_HCOMP_PI:
    t = closure_apply(m, a[0], r);
    if (t == NULL)
      return NULL;
    if (t->kind == VAL_UNIV)
      return apply_value(m, hcomp_stuck(m, a[0], a[1], a[2], a[3]), r);
    return hcomp(m, t, a[1], sys_map(m, a[2], CLOS_SYS_APP, 0, 1, r, NULL, NULL), apply_value(m, a[3], r));
  case CLOS_HCOMP_PATHP:
    return hcomp_pathp_at(m, a[0], a[1], a[2], a[3], r);
  case CLOS_SIGMA_FILL_COD:
    return closure_apply(m, a[0], hfill(m, a[0]->dom, a[1], a[2], a[3], r));
  case CLOS_TRANSP_PATHP:
    return transp_pathp_at(m, a[0], a[1], a[2], r);
  case CLOS_PATHP_LINE:
    return closure_apply(m, line_former(m, line_at(m, a[0], r), VAL_PATHP), a[1]);
  case CLOS_PATHP_END:
    t = line_former(m, line_at(m, a[0], r), VAL_PATHP);
    return t == NULL ? NULL : t->args[k->field];
  case CLOS_SYS_FOLD:
    if (a[1]->argc < 2u)
      return internal(m, "a fold branch without its cases");
    return fold_family(m, k->field, a[1]->args, a[1]->argc - 2u, closure_apply(m, a[0], r));
  case CLOS_FAMILY_FIELD:
    return family_field_at(m, a[0], a[2], a[1], k->field, r);
  case CLOS_SYS_TRANSP:
    return transp(m, a[1], a[2], closure_apply(m, a[0], r));
  case CLOS_LINE_MEET:
    return line_at(m, a[0], ival_meet(m, a[1], r));
  case CLOS_FOLD_PATH:
    if (a[3]->argc < 2u)
      return internal(m, "a folded path field without its cases");
    /* A stuck elim (S7 B1) holds the motive, the cases and x. */
    if (a[3]->op == OP_ELIM)
      return elim_at(m, k->field, a[3]->args, a[3]->argc, path_apply(m, a[0], r, a[1], a[2]));
    return fold_family(m, k->field, a[3]->args, a[3]->argc - 2u, path_apply(m, a[0], r, a[1], a[2]));
  case CLOS_FOLD_FACE:
    if (a[2]->argc < 2u)
      return internal(m, "a folded face without its cases");
    if (a[2]->op == OP_ELIM)
      return elim_at(m, k->field, a[2]->args, a[2]->argc, ctor_at2(m, a[0], a[1], r));
    return fold_family(m, k->field, a[2]->args, a[2]->argc - 2u, ctor_at2(m, a[0], a[1], r));
  case CLOS_GLUE_BASE:
    t = glue_at(m, a[0], r);
    return t == NULL ? NULL : t->args[0];
  case CLOS_GLUE_T:
    return sigma_part(m, glue_branch_at(m, a[0], a[1], k->field, ival_meet(m, a[2], r)), 0);
  case CLOS_GLUE_FILL:
    t = sigma_part(m, sigma_part(m, glue_branch_at(m, a[0], a[1], k->field, r), 1), 0);
    return apply_value(m, t, transp(m, kan_closure(m, VAL_PLAM, CLOS_GLUE_T, k->field, 3, a[0], a[1], r), ival_join(m, a[2], ival_neg(m, r)), a[3]));
  case CLOS_CONTR_AT:
    return path_apply(m, apply_value(m, a[0], a[1]), r, a[2], a[1]);
  case CLOS_PATH_REV:
    return path_apply(m, a[0], ival_neg(m, r), a[1], a[2]);
  case CLOS_SYS_UNGLUE:
    return unglue_value(m, a[1], closure_apply(m, a[0], r));
  case CLOS_GLUE_HFILL:
    return apply_value(m, sigma_part(m, sigma_part(m, a[0], 1), 0), hfill(m, sigma_part(m, a[0], 0), a[1], a[2], a[3], r));
  case CLOS_SYS_RESTRICT:
    return glue_restrict(m, closure_apply(m, a[0], r), a[1]);
  case CLOS_EQUIV_LINE:
    return apply_value(m, apply_value(m, domain_def(m, "Equiv"), a[1]), closure_apply(m, a[0], ival_neg(m, r)));
  case CLOS_CORE:
    break;
  }
  return internal(m, "a closure with an unknown tag");
}

static const Value *transp_list(Machine *m, const Value *line, const Value *phi, const Value *base) {
  Spine sp;
  const Value **items;
  const Value *tail;
  uint32_t i;
  if (!spine_of(m, base, &sp))
    return NULL;
  items = arena_alloc(m->arena, ((size_t)sp.count + 1u) * sizeof *items);
  if (items == NULL)
    return oom(m);
  for (i = 0; i < sp.count; i++) {
    items[i] = transp_part(m, line, 0, phi, sp.cells[i]->args[0]);
    if (items[i] == NULL)
      return NULL;
  }
  tail = scrut_of(sp.tail) == SCRUT_NEUTRAL ? transp_stuck(m, line, phi, sp.tail) : sp.tail;
  return build_list(m, items, sp.count, tail);
}

/* A boundary face may use the constructor's interval fields, but not a
   family parameter that can change along transport. */
static int ctor_interval_face(const Core *t, uint32_t dimensions) {
  if (t->kind == CORE_VAR)
    return t->index < dimensions;
  if (t->kind == CORE_IZERO || t->kind == CORE_IONE)
    return 1;
  if (t->kind == CORE_INEG)
    return ctor_interval_face(t->a, dimensions);
  if (t->kind == CORE_IMEET || t->kind == CORE_IJOIN)
    return ctor_interval_face(t->a, dimensions) && ctor_interval_face(t->b, dimensions);
  return 0;
}

/* Rebuilding a path constructor commutes with its boundary when each
   branch is a recursive field: both sides transport that field along L.
   General boundary terms need a boundary correction. Until that rule is
   implemented, retain the transport rather than change its endpoints. */
static int field_transport_boundary(const CtorInfo *ctor) {
  const Core *sys = ctor->boundary;
  uint32_t k;
  if (sys == NULL)
    return 1;
  if (sys->kind != CORE_OP || sys->op != OP_SYSTEM)
    return 0;
  for (k = 0; k + 1u < sys->argc; k += 2u) {
    const Core *branch = sys->args[k + 1u];
    uint32_t index;
    if (!ctor_interval_face(sys->args[k], ctor->interval_count)
        || branch->kind != CORE_PLAM || branch->b->kind != CORE_VAR
        || branch->b->index <= ctor->interval_count)
      return 0;
    /* A branch is under one extra, unused path binder. */
    index = branch->b->index - ctor->interval_count - 1u;
    if (index >= ctor->field_count || !ctor->fields[ctor->field_count - 1u - index].recursive)
      return 0;
  }
  return 1;
}

/* S4 item 11 (R7 (a)): L(i) = F (p i), a family with parameters. A
   constructor goes into its point fields, each along its field type at the
   parameters of L (a recursive field along L itself); the interval fields
   do not change, and the parameters are those of L(i1). A formal hcomp
   goes into its tubes and its base (CCHM):
   transp L phi (hcomp F(p i0) psi u u0)
     = hcomp F(p i1) psi (fun j => [ k -> transp L phi (u j) ]) (transp L phi u0). */
static const Value *transp_family(Machine *m, const Value *line, const Value *phi, const Value *base) {
  const Value *end = line_former(m, line_at(m, line, val_iend(m, 1)), VAL_OP);
  const CtorInfo *ctor;
  const Value **args;
  const Value *sys;
  uint32_t q;
  uint32_t i;
  if (end == NULL)
    return NULL;
  if (val_is(base, OP_HCOMP) && base->argc == 4u) {
    sys = sys_map(m, base->args[2], CLOS_SYS_TRANSP, 0, 2, line, phi, NULL);
    return sys == NULL ? NULL : hcomp(m, end, base->args[1], sys, transp(m, line, phi, base->args[3]));
  }
  if (!val_is(base, OP_CTOR) || base->inst >= m->ctor_count || !val_is(end, OP_FAMILY))
    return not_typed(m);
  ctor = &m->ctors[base->inst];
  q = end->argc + ctor->field_count;
  if (end->inst != ctor->family || base->argc != q + ctor->interval_count)
    return not_typed(m);
  if (!field_transport_boundary(ctor))
    return transp_stuck(m, line, phi, base);
  args = arena_alloc(m->arena, ((size_t)base->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (i = 0; i < end->argc; i++)
    args[i] = end->args[i];
  for (i = end->argc; i < q; i++) {
    args[i] = transp(m, field_line(m, line, phi, base, i - end->argc), phi, base->args[i]);
    if (args[i] == NULL)
      return NULL;
  }
  for (i = q; i < base->argc; i++)
    args[i] = base->args[i];
  return val_ctor(m, base->inst, args, base->argc);
}

/* Rules 3, 4 and 8 (R4 (a)): L(i) is the data type FORMER at a fresh i. A
   closed type gives the base; a constructor base goes into its arguments;
   a neutral base and a domain family are stuck. */
static const Value *transp_data(Machine *m, const Value *head, const Value *line, const Value *phi, const Value *base) {
  int neutral = scrut_of(base) == SCRUT_NEUTRAL;
  switch (head->op) {
  case OP_NAT: /* R27: a base former has no path structure */
  case OP_WORD:
  case OP_FIN:
  case OP_FLAG:
  case OP_UNIT:
  case OP_KMAP:
  case OP_NONZERO:
    return base;
  case OP_PROD:
    if (neutral)
      break;
    if (!val_is(base, OP_PAIR))
      return not_typed(m);
    return make(m, VAL_OP, OP_PAIR, 0, 2, transp_part(m, line, 0, phi, base->args[0]), transp_part(m, line, 1, phi, base->args[1]), NULL);
  case OP_SUM:
    if (neutral)
      break;
    if (!val_is(base, OP_INL) && !val_is(base, OP_INR))
      return not_typed(m);
    return make(m, VAL_OP, base->op, 0, 1, transp_part(m, line, val_is(base, OP_INL) ? 0u : 1u, phi, base->args[0]), NULL, NULL);
  case OP_OPTION:
    if (neutral)
      break;
    if (val_is(base, OP_NONE))
      return base;
    if (!val_is(base, OP_SOME))
      return not_typed(m);
    return make(m, VAL_OP, OP_SOME, 0, 1, transp_part(m, line, 0, phi, base->args[0]), NULL, NULL);
  case OP_LIST:
    if (neutral)
      break;
    return transp_list(m, line, phi, base);
  case OP_FAMILY:
    /* Indexed fibres and sibling sorts need their own field lines. Keep
       the transport neutral until those reductions are implemented. */
    if (head->inst < m->family_count && (m->families[head->inst].index_count > 0u || m->families[head->inst].block_count > 1u))
      break;
    /* S4 item 6 (R7 (a)): a family with no parameters is the same type at
       each point of the line by its form (not by regularity), so the base
       stays, also a neutral base or a formal hcomp. */
    if (head->inst < m->family_count && m->families[head->inst].param_count == 0u)
      return base;
    if (neutral)
      break;
    return transp_family(m, line, phi, base);
  case OP_GLUE:
    return transp_glue(m, line, phi, base);
  case OP_INTERVAL:
  case OP_UNIT_VAL:
  case OP_FLAG_YES:
  case OP_FLAG_NO:
  case OP_PAIR:
  case OP_INL:
  case OP_INR:
  case OP_NONE:
  case OP_SOME:
  case OP_NIL:
  case OP_CONS:
  case OP_PACK:
  case OP_CTOR:
  case OP_FIRST:
  case OP_SECOND:
  case OP_EITHER:
  case OP_OPTION_ELIM:
  case OP_ELIM:
  case OP_PURE:
  case OP_MAP:
  case OP_BIND:
  case OP_FOLD_NAT:
  case OP_FOLD_LIST:
  case OP_FOLD_FAMILY:
  case OP_UNFOLD:
  case OP_FILTER:
  case OP_WITNESS:
  case OP_PAYLOAD:
  case OP_NAT_ADD:
  case OP_W_ADD:
  case OP_W_SUB:
  case OP_W_MUL:
  case OP_W_MULHI:
  case OP_W_AND:
  case OP_W_OR:
  case OP_W_XOR:
  case OP_W_NOT:
  case OP_W_SHL:
  case OP_W_SHR:
  case OP_W_ROTL:
  case OP_W_ROTR:
  case OP_W_LT:
  case OP_W_EQ:
  case OP_FE_MUL:
  case OP_PT_MUL:
  case OP_PAIR_CHECK:
  case OP_KECCAK_F:
  case OP_POSEIDON_PERM:
  case OP_DEF_APP:
  case OP_NAT_SUB:
  case OP_NAT_EQ:
  case OP_NAT_LE:
  case OP_FLAG_IF:
  case OP_NAT_DIV:
  case OP_NAT_MOD:
  case OP_FM_LEN:
  case OP_PROJ:
  case OP_KMAP_OF:
  case OP_KMAP_GET:
  case OP_KMAP_SET:
  case OP_TRANSP:
  case OP_SYSTEM:
  case OP_HCOMP:
  case OP_FIN_ADD:
  case OP_FIN_NEG:
  case OP_FIN_CASE:
  case OP_GLUE_ELEM:
  case OP_UNGLUE:
  case OP_NONZERO_OF:
  case OP_NONZERO_VALUE:
    return internal(m, "a transport along a line that is not a type");
  }
  return transp_stuck(m, line, phi, base);
}

/* Rule 6: L(i) = Sigma (x : A i) (B i x). The base goes through its
   projections, so a neutral base moves too. */
static const Value *transp_sigma(Machine *m, const Value *line, const Value *phi, const Value *base) {
  const Value *one[1];
  const Value *u;
  const Value *v;
  one[0] = base;
  u = reduce_part(m, OP_WITNESS, one, 1, OP_PACK, 0);
  v = reduce_part(m, OP_PAYLOAD, one, 1, OP_PACK, 1);
  return make(m, VAL_OP, OP_PACK, 0, 2, sigma_up(m, line, phi, u, val_iend(m, 1)), transp(m, kan_closure(m, VAL_PLAM, CLOS_SIGMA_COD, 0, 3, line, phi, u), phi, v), NULL);
}

/* transp L phi a, the rules of the S2 kickoff section 1.2 in order. */
static const Value *transp(Machine *m, const Value *line, const Value *phi, const Value *base) {
  const Value *face;
  const Value *head;
  if (line == NULL || phi == NULL || base == NULL || !spend(m, 1))
    return NULL;
  face = face_norm(m, phi);
  if (face == NULL)
    return NULL;
  /* Rule 1: phi is true. */
  if (ival_is_end(face, 1))
    return base;
  head = line_head(m, line);
  if (head == NULL)
    return NULL;
  switch (head->kind) {
  case VAL_UNIV: /* rule 2 */
    return base;
  case VAL_OP: /* rules 3, 4, 8 */
    return transp_data(m, head, line, face, base);
  case VAL_PI: /* rule 5 */
    return kan_closure(m, VAL_LAM, CLOS_TRANSP_PI, 0, 3, line, face, base);
  case VAL_SIGMA: /* rule 6 */
    return transp_sigma(m, line, face, base);
  case VAL_NAT:
  case VAL_WORD:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_IVAL:
    return internal(m, "a transport along a line that is not a type");
  case VAL_PATHP: /* rule 7 */
    return kan_closure(m, VAL_PLAM, CLOS_TRANSP_PATHP, 0, 3, line, face, base);
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    break;
  }
  /* Rule 9: a neutral line. */
  return transp_stuck(m, line, face, base);
}

const Value *val_transp(Machine *m, const Value *line, const Value *phi, const Value *base) {
  return transp(m, line, phi, base);
}

/* hcomp, comp and hfill (S2b, S2 kickoff section 1.3). A system is a
   VAL_OP OP_SYSTEM with the arguments key0, branch0, key1, branch1, ...;
   each branch is a PLAM over the tube variable. */

/* Normalize face keys and discard unreachable branches before applying
   constructor projections or comparing generated systems. */
static const Value *system_value(Machine *m, const Value *const *args, uint32_t argc) {
  const Value **live;
  const Value *key;
  uint32_t k;
  uint32_t n = 0;
  live = arena_alloc(m->arena, ((size_t)argc + 1u) * sizeof *live);
  if (live == NULL)
    return oom(m);
  for (k = 0; k + 1u < argc; k += 2u) {
    key = face_norm(m, args[k]);
    if (key == NULL)
      return NULL;
    if (!ival_is_end(key, 0)) {
      live[n++] = key;
      live[n++] = args[k + 1u];
    }
  }
  return val_op(m, VAL_OP, OP_SYSTEM, 0, 0, live, n);
}

/* SYS with each branch b replaced by the closure TAG of b and the EXTRA
   values X, Y, Z. The keys do not change. */
static const Value *sys_map(Machine *m, const Value *sys, ClosTag tag, uint32_t field, uint32_t extra, const Value *x, const Value *y, const Value *z) {
  const Value **args;
  uint32_t k;
  if (sys == NULL)
    return NULL;
  args = arena_alloc(m->arena, ((size_t)sys->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (k = 0; k + 1u < sys->argc; k += 2u) {
    args[k] = sys->args[k];
    args[k + 1u] = kan_closure4(m, VAL_PLAM, tag, field, extra + 1u, sys->args[k + 1u], x, y, z);
  }
  return system_value(m, args, sys->argc);
}

/* SYS with one more branch KEY -> BRANCH. */
static const Value *sys_add(Machine *m, const Value *sys, const Value *key, const Value *branch) {
  const Value **args;
  uint32_t k;
  if (sys == NULL)
    return NULL;
  args = arena_alloc(m->arena, ((size_t)sys->argc + 2u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (k = 0; k < sys->argc; k++)
    args[k] = sys->args[k];
  args[sys->argc] = key;
  args[sys->argc + 1u] = branch;
  return system_value(m, args, sys->argc + 2u);
}

static const Value *constant_line(Machine *m, const Value *v) {
  return kan_closure(m, VAL_PLAM, CLOS_CONST, 0, 1, v, NULL, NULL);
}

static const Value *hcomp_stuck(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *args[4];
  args[0] = ty;
  args[1] = phi;
  args[2] = sys;
  args[3] = base;
  return val_op(m, VAL_STUCK, OP_HCOMP, 0, 0, args, 4);
}

/* 1 when TY is a domain family with a path constructor (a HIT). */
static int hit_type(const Machine *m, const Value *ty) {
  const FamilyInfo *f;
  uint32_t k;
  if (!val_is(ty, OP_FAMILY) || ty->inst >= m->family_count)
    return 0;
  f = &m->families[ty->inst];
  for (k = 0; k < f->ctor_count; k++)
    if (f->first_ctor + k < m->ctor_count && m->ctors[f->first_ctor + k].interval_count > 0u)
      return 1;
  return 0;
}

/* hcomp at a HIT with no true key (S4 R3 (a)): a canonical value, never
   VAL_STUCK (conv_loop rejects VAL_OP against VAL_STUCK). There is no
   regularity, so this holds also at i0 and with a neutral base. */
static const Value *hcomp_formal(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *args[4];
  args[0] = ty;
  args[1] = phi;
  args[2] = sys;
  args[3] = base;
  return val_op(m, VAL_OP, OP_HCOMP, 0, 0, args, 4);
}

/* fun (k : I) => fold (p @ k) for the path field FIELD of the constructor
   value X (S4 item 14). The ends of p are the fields ENDS of X. The
   closure reads the cases from a stuck fold of X. */
static const Value *fold_path_field(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x, uint32_t field) {
  const FieldInfo *f = &m->ctors[x->inst].fields[field];
  uint32_t p = m->families[family].param_count;
  return kan_closure4(m, VAL_PLAM, CLOS_FOLD_PATH, field_sort(f, family), 4u, x->args[p + field], x->args[p + f->ends[0]], x->args[p + f->ends[1]], stuck_fold(m, family, cases, ncases, x));
}

/* fold (hcomp F phi u u0) = hcomp RES phi (fun i => [ k -> fold (u i) ])
   (fold u0). CASES holds NCASES cases, then RES. The branches read the
   cases from a stuck fold of X (CLOS_SYS_FOLD). */
static const Value *fold_hcomp(Machine *m, uint32_t family, const Value *const *cases, uint32_t ncases, const Value *x) {
  const Value *pack = stuck_fold(m, family, cases, ncases, x);
  const Value *sys = pack == NULL ? NULL : sys_map(m, x->args[2], CLOS_SYS_FOLD, family, 1, pack, NULL, NULL);
  const Value *base = sys == NULL ? NULL : fold_family(m, family, cases, ncases, x->args[3]);
  return base == NULL ? NULL : hcomp(m, fold_res(m, family, cases, ncases), x->args[1], sys, base);
}

/* The index of the branch of SYS under the first true (i1) key, or
   sys->argc when no key is true. hcomp and Glue use this search. */
static uint32_t true_branch(Machine *m, const Value *sys) {
  uint32_t k;
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (ival_is_end(face_norm(m, sys->args[k]), 1))
      return k + 1u;
  return sys->argc;
}

/* phi is true, so the join of the keys is true and one key is i1: the
   result is its branch at i1. */
static const Value *hcomp_true(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  uint32_t k = true_branch(m, sys);
  if (k < sys->argc)
    return closure_apply(m, sys->args[k], val_iend(m, 1));
  return hit_type(m, ty) ? hcomp_formal(m, ty, phi, sys, base) : hcomp_stuck(m, ty, phi, sys, base);
}

/* The type of the argument FIELD of the constructor value V in the data
   type TY, or NULL. */
static const Value *data_field_type(const Value *ty, const Value *v, uint32_t field) {
  if (val_is(v, OP_PAIR) && val_is(ty, OP_PROD) && field < 2u)
    return ty->args[field];
  if ((val_is(v, OP_INL) && val_is(ty, OP_SUM)) || (val_is(v, OP_SOME) && val_is(ty, OP_OPTION)) || (val_is(v, OP_CONS) && val_is(ty, OP_LIST) && field == 0u))
    return ty->args[0];
  if (val_is(v, OP_INR) && val_is(ty, OP_SUM))
    return ty->args[1];
  return val_is(v, OP_CONS) && val_is(ty, OP_LIST) ? ty : NULL;
}

/* 1 when the branch B at a fresh i has the head of V: the same literal or
   the same constructor (the K10 head test). */
static int same_head_at(Machine *m, const Value *b, const Value *v) {
  const Value *x = closure_apply(m, b, fresh_ivar(m));
  if (x == NULL)
    return 0;
  if (v->kind == VAL_NAT || v->kind == VAL_WORD)
    return x->kind == v->kind && x->nat == v->nat;
  return x->kind == VAL_OP && x->op == v->op && x->inst == v->inst && x->argc == v->argc;
}

/* A data type (R4 (a)): each live branch at a fresh i has the head of u0.
   A literal or a nullary constructor gives u0; a constructor with
   arguments goes into them. A neutral u0, a domain family and a head
   mismatch are stuck. */
static const Value *hcomp_data(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value **args;
  const Value *field;
  uint32_t k;
  if (hit_type(m, ty))
    return hcomp_formal(m, ty, phi, sys, base);
  if (val_is(ty, OP_FAMILY) || scrut_of(base) == SCRUT_NEUTRAL || (base->kind != VAL_NAT && base->kind != VAL_WORD && base->kind != VAL_OP))
    return hcomp_stuck(m, ty, phi, sys, base);
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (!ival_is_end(face_norm(m, sys->args[k]), 0) && !same_head_at(m, sys->args[k + 1u], base))
      return hcomp_stuck(m, ty, phi, sys, base);
  if (base->kind != VAL_OP || base->argc == 0u) /* R27: a literal is the base */
    return base;
  args = arena_alloc(m->arena, ((size_t)base->argc + 1u) * sizeof *args);
  if (args == NULL)
    return oom(m);
  for (k = 0; k < base->argc; k++) {
    field = data_field_type(ty, base, k);
    if (field == NULL || field->kind == VAL_UNIV)
      return hcomp_stuck(m, ty, phi, sys, base);
    args[k] = hcomp(m, field, phi, sys_map(m, sys, CLOS_SYS_ARG, k, 0, NULL, NULL, NULL), base->args[k]);
    if (args[k] == NULL)
      return NULL;
  }
  return val_op(m, VAL_OP, base->op, base->inst, base->field, args, base->argc);
}

/* Sigma: the first part is an hcomp in A; the second part is a comp along
   i |-> B (the hfill of the first part at i). */
static const Value *hcomp_sigma(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *w;
  const Value *cod;
  const Value *u = sigma_part(m, base, 0);
  const Value *v = sigma_part(m, base, 1);
  const Value *first = sys_map(m, sys, CLOS_SYS_SIGMA, 0, 0, NULL, NULL, NULL);
  const Value *second = sys_map(m, sys, CLOS_SYS_SIGMA, 1, 0, NULL, NULL, NULL);
  if (ty->dom->kind == VAL_UNIV)
    return hcomp_stuck(m, ty, phi, sys, base);
  w = hcomp(m, ty->dom, phi, first, u);
  cod = w == NULL ? NULL : closure_apply(m, ty, w);
  if (cod == NULL)
    return NULL;
  if (cod->kind == VAL_UNIV)
    return hcomp_stuck(m, ty, phi, sys, base);
  return make(m, VAL_OP, OP_PACK, 0, 2, w, comp(m, kan_closure4(m, VAL_PLAM, CLOS_SIGMA_FILL_COD, 0, 4, ty, phi, first, u), phi, second, v), NULL);
}

/* PathP at j: hcomp (A j) (phi \/ ~j \/ j) [sys @ j, ~j -> a, j -> b]
   (u0 @ j), with a and b the ends of the path type. */
static const Value *hcomp_pathp_at(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *j) {
  const Value *a = ty->args[0];
  const Value *b = ty->args[1];
  const Value *at = closure_apply(m, ty, j);
  const Value *nj = ival_neg(m, j);
  const Value *s;
  if (at == NULL)
    return NULL;
  if (at->kind == VAL_UNIV)
    return path_apply(m, hcomp_stuck(m, ty, phi, sys, base), j, a, b);
  s = sys_add(m, sys_add(m, sys_map(m, sys, CLOS_SYS_PAPP, 0, 3, j, a, b), nj, constant_line(m, a)), j, constant_line(m, b));
  return hcomp(m, at, ival_join(m, phi, ival_join(m, nj, j)), s, path_apply(m, base, j, a, b));
}

/* Rule 7 of transp at r: comp (fun i => L(i) at r) (phi \/ ~r \/ r)
   [phi -> p0 @ r, ~r -> the i0 end of L(i), r -> the i1 end of L(i)]
   (p0 @ r). */
static const Value *transp_pathp_at(Machine *m, const Value *line, const Value *phi, const Value *base, const Value *r) {
  const Value *t = line_former(m, line_at(m, line, val_iend(m, 0)), VAL_PATHP);
  const Value *end = line_former(m, line_at(m, line, val_iend(m, 1)), VAL_PATHP);
  const Value *at = end == NULL ? NULL : closure_apply(m, end, r);
  const Value *nr = ival_neg(m, r);
  const Value *p = t == NULL ? NULL : path_apply(m, base, r, t->args[0], t->args[1]);
  const Value *empty = val_op(m, VAL_OP, OP_SYSTEM, 0, 0, NULL, 0);
  const Value *s;
  if (at == NULL)
    return NULL;
  if (at->kind == VAL_UNIV)
    return path_apply(m, transp_stuck(m, line, phi, base), r, end->args[0], end->args[1]);
  s = sys_add(m, sys_add(m, sys_add(m, empty, phi, constant_line(m, p)), nr, kan_closure(m, VAL_PLAM, CLOS_PATHP_END, 0, 1, line, NULL, NULL)), r, kan_closure(m, VAL_PLAM, CLOS_PATHP_END, 1, 1, line, NULL, NULL));
  return comp(m, kan_closure(m, VAL_PLAM, CLOS_PATHP_LINE, 0, 2, line, r, NULL), ival_join(m, phi, ival_join(m, nr, r)), s, p);
}

/* hfill A phi sys u0 r = hcomp A (phi \/ ~r) [j |-> sys (r /\ j),
   ~r -> u0] u0. */
static const Value *hfill(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base, const Value *r) {
  const Value *nr = ival_neg(m, r);
  return hcomp(m, ty, ival_join(m, phi, nr), sys_add(m, sys_map(m, sys, CLOS_SYS_MEET, 0, 1, r, NULL, NULL), nr, constant_line(m, base)), base);
}

/* comp L phi sys u0 = hcomp L(i1) phi [i |-> transp (fun j => L (i \/ j))
   i (sys i)] (transp L i0 u0). */
static const Value *comp(Machine *m, const Value *line, const Value *phi, const Value *sys, const Value *base) {
  return hcomp(m, line_at(m, line, val_iend(m, 1)), phi, sys_map(m, sys, CLOS_COMP_BRANCH, 0, 1, line, NULL, NULL), transp(m, line, val_iend(m, 0), base));
}

/* hcomp A phi sys u0, the rules of the S2 kickoff section 1.3 in order. */
static const Value *hcomp(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *face;
  if (ty == NULL || phi == NULL || sys == NULL || base == NULL || !spend(m, 1))
    return NULL;
  face = face_norm(m, phi);
  if (face == NULL)
    return NULL;
  /* In U a true key goes to hcomp_univ, so that its Glue makes the record
     that transp at Glue reads at an end. */
  if (ival_is_end(face, 1) && ty->kind != VAL_UNIV)
    return hcomp_true(m, ty, face, sys, base);
  switch (ty->kind) {
  case VAL_PI:
    return kan_closure4(m, VAL_LAM, CLOS_HCOMP_PI, 0, 4, ty, face, sys, base);
  case VAL_SIGMA:
    return hcomp_sigma(m, ty, face, sys, base);
  case VAL_PATHP:
    return kan_closure4(m, VAL_PLAM, CLOS_HCOMP_PATHP, 0, 4, ty, face, sys, base);
  case VAL_OP:
    if (val_is(ty, OP_GLUE) && ty->argc == 3u)
      return hcomp_glue(m, ty, face, sys, base);
    return hcomp_data(m, ty, face, sys, base);
  case VAL_UNIV:
    return hcomp_univ(m, face, sys, base);
  case VAL_NAT:
  case VAL_WORD:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_IVAL:
    return internal(m, "an hcomp in a value that is not a type");
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_PAPP:
    break;
  }
  return hcomp_stuck(m, ty, face, sys, base);
}

/* A constructor value (S4 R2 (a)). The boundary of a path constructor is
   over the parameters, the point fields and the interval fields, in that
   order: at a true face the value is the branch, else it is the OP_CTOR
   value. `loop i0` is `base`. A point constructor has no boundary. */
static const Value *reduce_ctor(Machine *m, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  const Env *env = NULL;
  const Value *sys;
  uint32_t i;
  uint32_t k;
  if (inst >= m->ctor_count || m->ctors[inst].boundary == NULL)
    return val_op(m, VAL_OP, OP_CTOR, inst, field, a, n);
  for (i = 0; i < n; i++) {
    env = env_push(m, env, a[i]);
    if (env == NULL)
      return NULL;
  }
  sys = eval_core(m, env, m->ctors[inst].boundary);
  if (sys == NULL)
    return NULL;
  k = true_branch(m, sys);
  return k < sys->argc ? closure_apply(m, sys->args[k], val_iend(m, 1)) : val_op(m, VAL_OP, OP_CTOR, inst, field, a, n);
}

const Value *val_ctor(Machine *m, uint32_t inst, const Value *const *a, uint32_t n) {
  return reduce_ctor(m, inst, 0, a, n);
}

/* Glue (S3b, S3 kickoff section 1.3). SYS is an OP_SYSTEM value as hcomp
   stores it. A Glue branch does not use its tube variable, so the branch
   at i1 is the branch at any point. */

/* The Glue operation OP over the N arguments A, with the face at index PHI
   normalized, as hcomp stores its face. */
static const Value *glue_op(Machine *m, ValKind kind, Op op, const Value *const *a, uint32_t n, uint32_t phi) {
  const Value *args[4];
  uint32_t i;
  for (i = 0; i < n && i < 4u; i++)
    args[i] = i == phi ? face_norm(m, a[i]) : a[i];
  return val_op(m, kind, op, 0, 0, args, i);
}

/* The branch of SYS under its first true key, at i1, in *OUT. 0 when no
   key is true. */
static int glue_true(Machine *m, const Value *sys, const Value **out) {
  uint32_t k = true_branch(m, sys);
  if (k >= sys->argc)
    return 0;
  *out = line_at(m, sys->args[k], val_iend(m, 1));
  return 1;
}

/* Glue A phi sys: a true key gives T, the witness of its branch pack T e.
   Else Glue is a type. */
static const Value *reduce_glue(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  const Value *t;
  const Value *raw;
  Value *out;
  GlueRec *rec;
  if (!glue_true(m, a[2], &branch))
    return glue_op(m, VAL_OP, OP_GLUE, a, n, 1);
  /* Record after the branch eval, so a nested Glue does not win. The
     result is a fresh copy of T: glue_at finds a record by pointer, and a
     cached T can be the result of two Glue values. */
  t = sigma_part(m, branch, 0);
  raw = glue_op(m, VAL_OP, OP_GLUE, a, n, 1);
  if (t == NULL)
    return NULL;
  out = arena_alloc(m->arena, sizeof *out);
  rec = arena_alloc(m->arena, sizeof *rec);
  if (out == NULL || rec == NULL)
    return oom(m);
  *out = *t;
  rec->out = out;
  rec->raw = raw;
  rec->next = m->glue_recs;
  m->glue_recs = rec;
  return out;
}

/* glue sys a (args phi, sys, a): a true key gives t, its branch. Else glue
   is canonical. */
static const Value *reduce_glue_elem(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  return glue_true(m, a[1], &branch) ? branch : glue_op(m, VAL_OP, OP_GLUE_ELEM, a, n, 0);
}

/* unglue A phi sys g. A true key gives witness e
   g, with e the payload of its branch pack T e. Test this first: its
   branch type may itself be Glue, with a glue constructor for g. Else
   unglue (glue sys a) is a, and a neutral g leaves unglue stuck. */
static const Value *reduce_unglue(Machine *m, const Value *const *a, uint32_t n) {
  const Value *branch = NULL;
  if (glue_true(m, a[2], &branch))
    return apply_value(m, sigma_part(m, sigma_part(m, branch, 1), 0), a[3]);
  if (val_is(a[3], OP_GLUE_ELEM) && a[3]->argc == 3u)
    return a[3]->args[2];
  return glue_op(m, VAL_STUCK, OP_UNGLUE, a, n, 1);
}

/* unglue G at the Glue type TY (args A, phi, sys), or NULL for a NULL G. */
static const Value *unglue_value(Machine *m, const Value *ty, const Value *g) {
  const Value *ua[4];
  if (g == NULL)
    return NULL;
  ua[0] = ty->args[0];
  ua[1] = ty->args[1];
  ua[2] = ty->args[2];
  ua[3] = g;
  return reduce_unglue(m, ua, 4);
}

/* X restricted to the Glue key KEY. For a glue element X (args phi, sys,
   a), this is the branch at i1 of a system key implied by KEY.
   Else X. There is no value-level face substitution: under KEY, u0 and
   the tubes of hcomp at Glue are glue elements, not T elements. */
static const Value *glue_restrict(Machine *m, const Value *x, const Value *key) {
  const Value *sys;
  uint32_t k;
  if (x == NULL || !val_is(x, OP_GLUE_ELEM) || x->argc != 3u)
    return x;
  sys = x->args[1];
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (face_implies(m, key, sys->args[k]))
      return line_at(m, sys->args[k + 1u], val_iend(m, 1));
  return x;
}

/* hcomp at Glue A phi sys (S3c item 11, CCHM): glue [phi_k -> hcomp T_k
   psi u u0] a1, with a1 = hcomp A (psi \/ phi) [psi -> unglue (u j), phi_k
   -> witness e_k (hfill T_k psi u u0 j)] (unglue u0). One branch for each
   key phi_k of the Glue system, as transp_glue. u and u0 are restricted
   to phi_k (glue_restrict) in the T_k parts. */
static const Value *hcomp_glue(Machine *m, const Value *ty, const Value *phi, const Value *sys, const Value *base) {
  const Value *gs = ty->args[2];
  const Value *sys_a = sys_map(m, sys, CLOS_SYS_UNGLUE, 0, 1, ty, NULL, NULL);
  const Value **sg;
  const Value *pack;
  const Value *sys_k;
  const Value *base_k;
  const Value *ga[3];
  uint32_t k;
  sg = arena_alloc(m->arena, ((size_t)gs->argc + 1u) * sizeof *sg);
  if (sg == NULL)
    return oom(m);
  for (k = 0; k + 1u < gs->argc; k += 2u) {
    pack = line_at(m, gs->args[k + 1u], val_iend(m, 1));
    sys_k = sys_map(m, sys, CLOS_SYS_RESTRICT, 0, 1, gs->args[k], NULL, NULL);
    base_k = glue_restrict(m, base, gs->args[k]);
    if (sys_k == NULL)
      return NULL;
    sys_a = sys_add(m, sys_a, gs->args[k], kan_closure4(m, VAL_PLAM, CLOS_GLUE_HFILL, 0, 4, pack, phi, sys_k, base_k));
    sg[k] = gs->args[k];
    sg[k + 1u] = constant_line(m, hcomp(m, sigma_part(m, pack, 0), phi, sys_k, base_k));
    if (sg[k + 1u] == NULL || sys_a == NULL)
      return NULL;
  }
  ga[0] = ty->args[1];
  ga[1] = system_value(m, sg, gs->argc);
  ga[2] = hcomp(m, ty->args[0], face_join(m, phi, ty->args[1]), sys_a, unglue_value(m, ty, base));
  if (ga[1] == NULL || ga[2] == NULL)
    return NULL;
  return reduce_glue_elem(m, ga, 3);
}

/* transp at Glue (S3b item 8, CCHM as cubicaltt compGlue). */

/* forall i. PHI, with i the variable at LEVEL: the conjunctions of the
   face PHI that have no literal of LEVEL. */
static const Value *ival_forall(Machine *m, const Value *phi, uint32_t level) {
  IConj *cs;
  uint32_t i;
  uint32_t j;
  uint32_t k = 0;
  int has;
  if (phi == NULL)
    return NULL;
  cs = arena_alloc(m->arena, ((size_t)phi->conj_count + 1u) * sizeof *cs);
  if (cs == NULL)
    return oom(m);
  for (i = 0; i < phi->conj_count; i++) {
    has = 0;
    for (j = 0; j < phi->conj[i].count; j++)
      has = has || (phi->conj[i].lits[j] >> 1u) == level;
    if (!has)
      cs[k++] = phi->conj[i];
  }
  return face_norm(m, ival_make(m, cs, k));
}

/* The interval term PHI with S in place of the variable at LEVEL. */
static const Value *ival_replace(Machine *m, const Value *phi, uint32_t level, const Value *s) {
  const Value *out = val_iend(m, 0);
  const Value *ns = ival_neg(m, s);
  const Value *t;
  uint32_t i;
  uint32_t j;
  uint32_t x;
  if (phi == NULL || ns == NULL)
    return NULL;
  for (i = 0; i < phi->conj_count && out != NULL; i++) {
    t = val_iend(m, 1);
    for (j = 0; j < phi->conj[i].count; j++) {
      x = phi->conj[i].lits[j];
      t = ival_meet(m, t, (x >> 1u) != level ? ival_lit(m, x) : (x & 1u) != 0 ? ns : s);
    }
    out = ival_join(m, out, t);
  }
  return out;
}

/* Substitution in a face also removes inconsistent conjunctions. */
static const Value *ival_subst(Machine *m, const Value *phi, uint32_t level, const Value *s) {
  return face_norm(m, ival_replace(m, phi, level, s));
}

static const Value *val_isubst(Machine *m, const Value *v, uint32_t level, const Value *s);

/* ENV with val_isubst on each value, in *OUT. Returns 0 on an error. */
static int env_isubst(Machine *m, const Env *env, uint32_t level, const Value *s, const Env **out) {
  const Value **vals;
  const Env *e;
  uint32_t n = 0;
  uint32_t i;
  for (e = env; e != NULL; e = e->next)
    n++;
  vals = arena_alloc(m->arena, ((size_t)n + 1u) * sizeof *vals);
  if (vals == NULL) {
    oom(m);
    return 0;
  }
  for (e = env, i = 0; e != NULL; e = e->next, i++) {
    vals[i] = val_isubst(m, e->value, level, s);
    if (vals[i] == NULL)
      return 0;
  }
  *out = NULL;
  for (i = n; i > 0; i--) {
    *out = env_push(m, *out, vals[i - 1u]);
    if (*out == NULL)
      return 0;
  }
  return 1;
}

/* V with S for the interval variable at LEVEL in each interval value,
   argument and closure env (glue_at, S4a). Nothing reduces: a system only
   drops its false keys. A NULL part (a PAPP end) stays NULL. */
static const Value *val_isubst(Machine *m, const Value *v, uint32_t level, const Value *s) {
  const Value **args;
  const Value *r = v;
  Value *out;
  uint32_t i;
  if (v == NULL || !spend(m, 1) || !enter(m))
    return NULL;
  switch (v->kind) {
  case VAL_IVAL:
    r = ival_replace(m, v, level, s);
    break;
  case VAL_UNIV:
  case VAL_NAT:
  case VAL_WORD:
  case VAL_VAR:
    break;
  case VAL_OP:
  case VAL_STUCK:
  case VAL_LAM:
  case VAL_PLAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PATHP:
  case VAL_APP:
  case VAL_PAPP:
    args = arena_alloc(m->arena, ((size_t)v->argc + 1u) * sizeof *args);
    out = arena_alloc(m->arena, sizeof *out);
    if (args == NULL || out == NULL) {
      m->depth--;
      return oom(m);
    }
    *out = *v;
    out->args = args;
    r = out;
    for (i = 0; i < v->argc && r != NULL; i++) {
      args[i] = v->args[i] == NULL ? NULL : val_isubst(m, v->args[i], level, s);
      r = v->args[i] != NULL && args[i] == NULL ? NULL : r;
    }
    out->dom = r == NULL || v->dom == NULL ? v->dom : val_isubst(m, v->dom, level, s);
    out->arg = r == NULL || v->arg == NULL ? v->arg : val_isubst(m, v->arg, level, s);
    r = (v->dom != NULL && out->dom == NULL) || (v->arg != NULL && out->arg == NULL) ? NULL : r;
    if (r != NULL && v->env != NULL && !env_isubst(m, v->env, level, s, &out->env))
      r = NULL;
    if (r != NULL && v->kind == VAL_OP && v->op == OP_SYSTEM)
      r = system_value(m, args, v->argc);
    break;
  }
  m->depth--;
  return r;
}


/* The OP_GLUE value of the Glue line L at R. A true key reduces Glue to T,
   so then the record that reduce_glue makes gives A, phi and sys. */
static const Value *glue_at(Machine *m, const Value *line, const Value *r) {
  const GlueRec *h0 = m->glue_recs;
  const GlueRec *rec;
  const Value *t;
  const Value *fv;
  t = line_at(m, line, r);
  if (t == NULL)
    return NULL;
  /* Only the records of this evaluation, newest first. A reduced branch
     type can itself be Glue: the newest record for T is the outermost
     Glue that reduced to T, and it takes priority over the Glue metadata
     of T. A nested glue_at adds records but does not remove them. */
  for (rec = m->glue_recs; rec != NULL && rec != h0; rec = rec->next)
    if (rec->out == t && rec->raw != NULL)
      return rec->raw;
  if (val_is(t, OP_GLUE) && t->argc == 3u)
    return t;
  fv = fresh_ivar(m);
  t = fv == NULL ? NULL : line_at(m, line, fv);
  if (t == NULL)
    return NULL;
  if (!val_is(t, OP_GLUE) || t->argc != 3u)
    return internal(m, "a line that changes its type former");
  return val_isubst(m, t, fv->conj[0].lits[0] >> 1u, r);
}

/* The branch pack T e of the Glue line L at S whose key is KEYF at S. KEYF
   is a key at the fresh LEVEL. The system drops a false key, so a branch
   is found by its key, not by its index. */
static const Value *glue_branch_at(Machine *m, const Value *line, const Value *keyf, uint32_t level, const Value *s) {
  const Value *g = glue_at(m, line, s);
  const Value *want = ival_subst(m, keyf, level, s);
  const Value *sys;
  uint32_t k;
  if (g == NULL || want == NULL)
    return NULL;
  sys = g->args[2];
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (ival_equal(sys->args[k], want))
      return line_at(m, sys->args[k + 1u], val_iend(m, 1));
  return internal(m, "a Glue branch that changes its face");
}

/* The value of the domain library def NAME (the global lookup of R3 (a)). */
static const Value *domain_def(Machine *m, const char *name) {
  uint32_t i;
  for (i = 0; i < m->def_count; i++)
    if (m->defs[i].name != NULL && strcmp(m->defs[i].name, name) == 0)
      return def_value(m, i);
  return internal(m, "a Kan rule that needs a domain library def that is not there");
}

/* fiber T A f y of the domain library. */
static const Value *fiber_type(Machine *m, const Value *t, const Value *a, const Value *f, const Value *y) {
  return apply_value(m, apply_value(m, apply_value(m, apply_value(m, domain_def(m, "fiber"), t), a), f), y);
}

/* hcomp in the universe (S3c item 12, CCHM): hcomp (Type 0) psi [k -> A j]
   A0 = Glue A0 psi [k -> pack (A i1) e], with e = lineToEquiv (fun j => A
   (~j)) = transp (fun j => Equiv (A i1) (A (~j))) i0 (idEquiv (A i1)). A
   key that is i0 has no branch. */
static const Value *hcomp_univ(Machine *m, const Value *phi, const Value *sys, const Value *base) {
  const Value **sg;
  const Value *t1;
  const Value *e;
  const Value *ga[3];
  uint32_t k;
  uint32_t n = 0;
  sg = arena_alloc(m->arena, ((size_t)sys->argc + 1u) * sizeof *sg);
  if (sg == NULL)
    return oom(m);
  for (k = 0; k + 1u < sys->argc; k += 2u)
    if (!ival_is_end(face_norm(m, sys->args[k]), 0)) {
      t1 = closure_apply(m, sys->args[k + 1u], val_iend(m, 1));
      e = t1 == NULL ? NULL : transp(m, kan_closure(m, VAL_PLAM, CLOS_EQUIV_LINE, 0, 2, sys->args[k + 1u], t1, NULL), val_iend(m, 0), apply_value(m, domain_def(m, "idEquiv"), t1));
      sg[n] = sys->args[k];
      sg[n + 1u] = e == NULL ? NULL : constant_line(m, make(m, VAL_OP, OP_PACK, 0, 2, t1, e, NULL));
      if (sg[n + 1u] == NULL)
        return NULL;
      n += 2u;
    }
  ga[0] = base;
  ga[1] = phi;
  ga[2] = system_value(m, sg, n);
  if (ga[2] == NULL)
    return NULL;
  return reduce_glue(m, ga, 3);
}

/* transp L psi u0 with L(i) = Glue (A i) (phi i) sys(i). Branch k has the
   key key_k and delta_k = forall i. key_k. The result is glue [key_l(i1)
   -> t1_l] a1, with t1_l and w_l from the fiber extension of branch l at
   i1, and a1 = hcomp (A i1) (phi i1 \/ psi) [key_l(i1) -> w_l @ ~j, psi ->
   a1'] a1'. */
static const Value *transp_glue(Machine *m, const Value *line, const Value *psi, const Value *u0) {
  const Value *fv = fresh_ivar(m);
  const Value *gf;
  const Value *g0;
  const Value *g1;
  const Value *gs;
  const Value *s1;
  const Value **dks;
  const Value **sg;
  const Value *ua[4];
  const Value *ga[3];
  const Value *empty = val_op(m, VAL_OP, OP_SYSTEM, 0, 0, NULL, 0);
  const Value *delta = val_iend(m, 0);
  const Value *a0;
  const Value *a1p;
  const Value *a1;
  const Value *sys_a;
  const Value *sys_r;
  const Value *sys_f;
  const Value *b;
  const Value *e;
  const Value *f;
  const Value *cl;
  const Value *center;
  const Value *contr;
  const Value *refl;
  const Value *ext;
  const Value *t1;
  const Value *fill;
  const Value *cover;
  uint32_t level;
  uint32_t k;
  uint32_t l;
  if (fv == NULL || empty == NULL)
    return NULL;
  level = fv->conj[0].lits[0] >> 1u;
  gf = glue_at(m, line, fv);
  g0 = gf == NULL ? NULL : glue_at(m, line, val_iend(m, 0));
  g1 = g0 == NULL ? NULL : glue_at(m, line, val_iend(m, 1));
  if (g1 == NULL)
    return NULL;
  gs = gf->args[2];
  s1 = g1->args[2];
  dks = arena_alloc(m->arena, ((size_t)gs->argc + 1u) * sizeof *dks);
  sg = arena_alloc(m->arena, ((size_t)s1->argc + 1u) * sizeof *sg);
  if (dks == NULL || sg == NULL)
    return oom(m);
  /* a0 = unglue u0 at i0. */
  ua[0] = g0->args[0];
  ua[1] = g0->args[1];
  ua[2] = g0->args[2];
  ua[3] = u0;
  a0 = reduce_unglue(m, ua, 4);
  /* a1' = comp A (psi \/ delta) [psi -> a0, delta_k -> witness (e_k i)
     (fill_k i)] a0. No regularity, so the psi branch stays. Each T fill
     needs the branch of u0 on delta_k, rather than its glue constructor. */
  sys_a = sys_add(m, empty, psi, constant_line(m, a0));
  for (k = 0; k + 1u < gs->argc; k += 2u) {
    dks[k] = ival_forall(m, gs->args[k], level);
    if (dks[k] == NULL)
      return NULL;
    delta = face_join(m, delta, dks[k]);
    if (!ival_is_end(dks[k], 0))
      sys_a = sys_add(m, sys_a, dks[k], kan_closure4(m, VAL_PLAM, CLOS_GLUE_FILL, level, 4, line, gs->args[k], psi, glue_restrict(m, u0, dks[k])));
  }
  cover = face_join(m, psi, delta);
  a1p = comp(m, kan_closure(m, VAL_PLAM, CLOS_GLUE_BASE, 0, 1, line, NULL, NULL), cover, sys_a, a0);
  if (a1p == NULL || cover == NULL)
    return NULL;
  refl = constant_line(m, a1p);
  /* One fiber extension for each branch l at i1. */
  sys_r = sys_add(m, empty, psi, refl);
  for (l = 0; l + 1u < s1->argc; l += 2u) {
    b = line_at(m, s1->args[l + 1u], val_iend(m, 1));
    e = sigma_part(m, b, 1);
    f = sigma_part(m, e, 0);
    cl = apply_value(m, sigma_part(m, e, 1), a1p);
    center = sigma_part(m, cl, 0);
    contr = sigma_part(m, cl, 1);
    sys_f = sys_add(m, empty, psi, kan_closure(m, VAL_PLAM, CLOS_CONTR_AT, 0, 3, contr, make(m, VAL_OP, OP_PACK, 0, 2, glue_restrict(m, u0, face_meet(m, psi, s1->args[l])), refl, NULL), center));
    for (k = 0; k + 1u < gs->argc; k += 2u)
      if (!ival_is_end(dks[k], 0)) {
        fill = transp(m, kan_closure(m, VAL_PLAM, CLOS_GLUE_T, level, 3, line, gs->args[k], val_iend(m, 1)), psi, glue_restrict(m, u0, dks[k]));
        sys_f = sys_add(m, sys_f, dks[k], kan_closure(m, VAL_PLAM, CLOS_CONTR_AT, 0, 3, contr, make(m, VAL_OP, OP_PACK, 0, 2, fill, refl, NULL), center));
      }
    ext = hcomp(m, fiber_type(m, sigma_part(m, b, 0), g1->args[0], f, a1p), cover, sys_f, center);
    t1 = sigma_part(m, ext, 0);
    sys_r = sys_add(m, sys_r, s1->args[l], kan_closure(m, VAL_PLAM, CLOS_PATH_REV, 0, 3, sigma_part(m, ext, 1), apply_value(m, f, t1), a1p));
    sg[l] = s1->args[l];
    sg[l + 1u] = constant_line(m, t1);
    if (sg[l + 1u] == NULL || sys_r == NULL)
      return NULL;
  }
  a1 = hcomp(m, g1->args[0], face_join(m, g1->args[1], psi), sys_r, a1p);
  ga[0] = g1->args[1];
  ga[1] = system_value(m, sg, s1->argc);
  ga[2] = a1;
  if (a1 == NULL || ga[1] == NULL)
    return NULL;
  return reduce_glue_elem(m, ga, 3);
}

static const Value *reduce_op(Machine *m, Op op, uint32_t inst, uint32_t field, const Value *const *a, uint32_t n) {
  if (!arity_ok(m, op, inst, n))
    return internal(m, "an operation with the wrong number of arguments");
  switch (op) {
  case OP_NAT:
  case OP_WORD:
  case OP_FIN:
  case OP_FLAG:
  case OP_UNIT:
  case OP_PROD:
  case OP_SUM:
  case OP_OPTION:
  case OP_LIST:
  case OP_INTERVAL:
  case OP_FAMILY:
  case OP_UNIT_VAL:
  case OP_FLAG_YES:
  case OP_FLAG_NO:
  case OP_PAIR:
  case OP_INL:
  case OP_INR:
  case OP_NONE:
  case OP_SOME:
  case OP_NIL:
  case OP_CONS:
  case OP_PACK:
  case OP_KMAP:
  case OP_KMAP_OF:
  case OP_NONZERO:
    return val_op(m, VAL_OP, op, inst, field, a, n);
  case OP_CTOR:
    return reduce_ctor(m, inst, field, a, n);
  case OP_SYSTEM:
    return system_value(m, a, n);
  case OP_KMAP_GET:
    return reduce_kmap_get(m, a, n);
  case OP_KMAP_SET:
    return reduce_kmap_set(m, a, n);
  case OP_FIRST:
    return reduce_part(m, op, a, n, OP_PAIR, 0);
  case OP_SECOND:
    return reduce_part(m, op, a, n, OP_PAIR, 1);
  case OP_WITNESS:
    return reduce_part(m, op, a, n, OP_PACK, 0);
  case OP_PAYLOAD:
    return reduce_part(m, op, a, n, OP_PACK, 1);
  case OP_EITHER:
    return reduce_either(m, a, n);
  case OP_OPTION_ELIM:
    return reduce_option(m, a, n);
  case OP_ELIM:
    return reduce_elim(m, inst, field, a, n);
  case OP_PURE:
    return reduce_pure(m, inst, a[0]);
  case OP_MAP:
    return reduce_map(m, inst, a, n);
  case OP_BIND:
    return reduce_bind(m, inst, a, n);
  case OP_FOLD_NAT:
    return reduce_fold_nat(m, a, n);
  case OP_FOLD_LIST:
    return reduce_fold_list(m, a);
  case OP_FOLD_FAMILY:
    return fold_family(m, inst, a, n - 2u, a[n - 1u]);
  case OP_UNFOLD:
    return reduce_unfold(m, a, n);
  case OP_FILTER:
    return reduce_filter(m, inst, a, n);
  case OP_NAT_ADD:
    return nat_add(m, a, n);
  case OP_NAT_SUB:
    return nat_sub(m, a, n);
  case OP_FIN_ADD:
    return fin_add(m, a, n);
  case OP_FIN_NEG:
    return fin_neg(m, a, n);
  case OP_FIN_CASE:
    return fin_case(m, a, n);
  case OP_NAT_EQ:
  case OP_NAT_LE:
    return nat_test(m, op, a, n);
  case OP_NAT_DIV:
  case OP_NAT_MOD:
    return nat_divmod(m, op, a, n);
  case OP_W_ADD:
    return word_op(m, op, a, n, w_add);
  case OP_W_SUB:
    return word_op(m, op, a, n, w_sub);
  case OP_W_MUL:
    return word_op(m, op, a, n, w_mul);
  case OP_W_MULHI:
    return word_op(m, op, a, n, w_mulhi);
  case OP_W_AND:
    return word_op(m, op, a, n, w_and);
  case OP_W_OR:
    return word_op(m, op, a, n, w_or);
  case OP_W_XOR:
    return word_op(m, op, a, n, w_xor);
  case OP_W_NOT:
    return word_op(m, op, a, n, w_not);
  case OP_W_SHL:
    return word_op(m, op, a, n, w_shl);
  case OP_W_SHR:
    return word_op(m, op, a, n, w_shr);
  case OP_W_ROTL:
    return word_op(m, op, a, n, w_rotl);
  case OP_W_ROTR:
    return word_op(m, op, a, n, w_rotr);
  case OP_W_LT:
    return word_test(m, op, a, n, w_lt);
  case OP_W_EQ:
    return word_test(m, op, a, n, w_eq);
  case OP_FE_MUL:
    return fe_mul_c(m, a, n);
  case OP_PT_MUL:
    return pt_mul_c(m, a, n);
  case OP_PAIR_CHECK:
    return pair_check_c(m, a, n);
  case OP_KECCAK_F:
    return keccak_f_c(m, a, n);
  case OP_POSEIDON_PERM:
    return poseidon_perm_c(m, a, n);
  case OP_DEF_APP:
    return seal_spine(m, inst, a, n, 0);
  case OP_NONZERO_OF:
    return nonzero_of(m, a, n);
  case OP_NONZERO_VALUE:
    return nonzero_value(m, a, n);
  case OP_FM_LEN:
    return fm_len(m, a, n);
  case OP_FLAG_IF:
    return reduce_flag_if(m, a, n);
  case OP_PROJ:
    return reduce_proj(m, inst, field, a, n);
  case OP_TRANSP:
    return transp(m, a[0], a[1], a[2]);
  case OP_HCOMP:
    return hcomp(m, a[0], a[1], a[2], a[3]);
  case OP_GLUE:
    return reduce_glue(m, a, n);
  case OP_GLUE_ELEM:
    return reduce_glue_elem(m, a, n);
  case OP_UNGLUE:
    return reduce_unglue(m, a, n);
  }
  return internal(m, "an unknown operation");
}

static const Value *eval_op(Machine *m, const Env *env, const Core *c) {
  const Value **args = arena_alloc(m->arena, ((size_t)c->argc + 1u) * sizeof *args);
  uint32_t i;
  if (args == NULL)
    return oom(m);
  for (i = 0; i < c->argc; i++) {
    args[i] = eval_core(m, env, c->args[i]);
    if (args[i] == NULL)
      return NULL;
    /* A finAll case at a literal: eval only the body of that literal. */
    if (i == 0 && c->op == OP_FIN_CASE && args[0]->kind == VAL_NAT)
      return args[0]->nat < c->argc - 1u ? eval_core(m, env, c->args[args[0]->nat + 1u]) : internal(m, "a Fin case on a value out of range");
  }
  return reduce_op(m, c->op, c->inst, c->field, args, c->argc);
}

static const Value *eval_pathp(Machine *m, const Env *env, const Core *c) {
  const Value **ends = arena_alloc(m->arena, 2u * sizeof *ends);
  Value *v;
  if (ends == NULL)
    return oom(m);
  ends[0] = eval_core(m, env, c->args[0]);
  ends[1] = eval_core(m, env, c->args[1]);
  v = (Value *)val_closure(m, VAL_PLAM, c->name, NULL, env, c->b);
  if (ends[0] == NULL || ends[1] == NULL || v == NULL)
    return NULL;
  v->kind = VAL_PATHP;
  v->args = ends;
  v->argc = 2;
  return v;
}

static const Value *eval_inner(Machine *m, const Env *env, const Core *c) {
  switch (c->kind) {
  case CORE_VAR:
    return env_lookup(m, env, c->index);
  case CORE_GLOBAL:
    return def_value(m, c->index);
  case CORE_NAT:
    return val_nat(m, c->nat);
  case CORE_WORD:
    return val_word(m, (uint32_t)c->nat);
  case CORE_UNIV:
    return val_univ(m, c->nat);
  case CORE_LAM:
    return val_closure(m, VAL_LAM, c->name, NULL, env, c->b);
  case CORE_PI:
    return val_closure(m, VAL_PI, c->name, eval_core(m, env, c->a), env, c->b);
  case CORE_SIGMA:
    return val_closure(m, VAL_SIGMA, c->name, eval_core(m, env, c->a), env, c->b);
  case CORE_APP:
    return apply_value(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  case CORE_OP:
    return eval_op(m, env, c);
  case CORE_PLAM:
    return val_closure(m, VAL_PLAM, c->name, NULL, env, c->b);
  case CORE_PATHP:
    return eval_pathp(m, env, c);
  case CORE_PAPP:
    return path_apply(m, eval_core(m, env, c->a), eval_core(m, env, c->b), eval_core(m, env, c->args[0]), eval_core(m, env, c->args[1]));
  case CORE_IZERO:
    return val_iend(m, 0);
  case CORE_IONE:
    return val_iend(m, 1);
  case CORE_INEG:
    return ival_neg(m, eval_core(m, env, c->a));
  case CORE_IMEET:
    return ival_meet(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  case CORE_IJOIN:
    return ival_join(m, eval_core(m, env, c->a), eval_core(m, env, c->b));
  }
  return internal(m, "an unknown core term");
}

const Value *eval_core(Machine *m, const Env *env, const Core *c) {
  const Value *v;
  if (c == NULL || !spend(m, 1) || !enter(m))
    return NULL;
  v = eval_inner(m, env, c);
  m->depth--;
  return v;
}

/* Eta: a function is equal to G when the two agree on a fresh variable. */
static int conv_fun(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *x = val_var(m, level);
  return conv_values(m, level + 1u, apply_value(m, a, x), apply_value(m, b, x));
}

static int conv_binder(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *x = val_var(m, level);
  return conv_values(m, level, a->dom, b->dom) && conv_values(m, level + 1u, closure_apply(m, a, x), closure_apply(m, b, x));
}

/* Path eta (R11): a path is equal to Q when the two agree at a fresh
   interval variable. A neutral Q there is a VAL_PAPP with no ends. */
static int conv_path(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *i = val_ivar(m, level);
  const Value *at_a = a->kind == VAL_PLAM ? closure_apply(m, a, i) : path_apply(m, a, i, NULL, NULL);
  const Value *at_b = b->kind == VAL_PLAM ? closure_apply(m, b, i) : path_apply(m, b, i, NULL, NULL);
  return conv_values(m, level + 1u, at_a, at_b);
}

/* Two path types: the lines at a fresh interval variable and both ends. */
static int conv_pathp(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *i = val_ivar(m, level);
  return conv_values(m, level, a->args[0], b->args[0]) && conv_values(m, level, a->args[1], b->args[1])
      && conv_values(m, level + 1u, closure_apply(m, a, i), closure_apply(m, b, i));
}

static int same_head(const Value *a, const Value *b) {
  return a->op == b->op && a->inst == b->inst && a->field == b->field && a->argc == b->argc;
}

/* Product and Sigma eta compare a pair with the projections of a neutral. */
static int conv_pair(Machine *m, uint32_t level, const Value *pair, const Value *neutral) {
  Op first = pair->op == OP_PAIR ? OP_FIRST : OP_WITNESS;
  Op second = pair->op == OP_PAIR ? OP_SECOND : OP_PAYLOAD;
  return conv_values(m, level, pair->args[0], make(m, VAL_STUCK, first, 0, 1, neutral, NULL, NULL))
      && conv_values(m, level, pair->args[1], make(m, VAL_STUCK, second, 0, 1, neutral, NULL, NULL));
}

/* Equal branches may cover a face in a different order or subdivision. */
static int conv_system(Machine *m, uint32_t level, const Value *a, const Value *b) {
  const Value *cover;
  uint32_t i;
  uint32_t j;
  for (i = 0; i + 1u < a->argc; i += 2u) {
    cover = val_iend(m, 0);
    for (j = 0; j + 1u < b->argc; j += 2u)
      if (conv_values(m, level, a->args[i + 1u], b->args[j + 1u]))
        cover = face_join(m, cover, b->args[j]);
    if (!face_implies(m, a->args[i], cover))
      return 0;
  }
  return 1;
}

/* The last argument of an operation is compared in the loop, so a long
   list does not nest. */
static int conv_loop(Machine *m, uint32_t level, const Value *a, const Value *b) {
  uint32_t i;
  while (a != NULL && b != NULL && spend(m, 1)) {
    if (a->kind == VAL_LAM || b->kind == VAL_LAM)
      return conv_fun(m, level, a, b);
    if (a->kind == VAL_PLAM || b->kind == VAL_PLAM)
      return conv_path(m, level, a, b);
    if ((val_is(a, OP_PAIR) || val_is(a, OP_PACK)) && scrut_of(b) == SCRUT_NEUTRAL)
      return conv_pair(m, level, a, b);
    if ((val_is(b, OP_PAIR) || val_is(b, OP_PACK)) && scrut_of(a) == SCRUT_NEUTRAL)
      return conv_pair(m, level, b, a);
    if (a->kind != b->kind)
      return 0;
    switch (a->kind) {
    case VAL_NAT:
    case VAL_WORD:
    case VAL_UNIV:
    case VAL_VAR:
      return a->nat == b->nat;
    case VAL_LAM:
    case VAL_PLAM:
      return 0;
    case VAL_PI:
    case VAL_SIGMA:
      return conv_binder(m, level, a, b);
    case VAL_PATHP:
      return conv_pathp(m, level, a, b);
    case VAL_IVAL:
      return ival_equal(a, b);
    case VAL_PAPP:
    case VAL_APP:
      if (!conv_values(m, level, a->dom, b->dom))
        return 0;
      a = a->arg;
      b = b->arg;
      break;
    case VAL_OP:
    case VAL_STUCK:
      if (val_is(a, OP_SYSTEM) && val_is(b, OP_SYSTEM))
        return conv_system(m, level, a, b) && conv_system(m, level, b, a);
      if (!same_head(a, b))
        return 0;
      if (a->argc == 0)
        return 1;
      for (i = 0; i + 1u < a->argc; i++)
        if (!conv_values(m, level, a->args[i], b->args[i]))
          return 0;
      a = a->args[a->argc - 1u];
      b = b->args[b->argc - 1u];
      break;
    }
  }
  return 0;
}

int conv_values(Machine *m, uint32_t level, const Value *a, const Value *b) {
  int same;
  if (a == NULL || b == NULL || !enter(m))
    return 0;
  same = conv_loop(m, level, a, b);
  m->depth--;
  return same;
}

static Core *new_core(Machine *m, CoreKind kind) {
  Core *c = arena_alloc(m->arena, sizeof *c);
  if (c == NULL) {
    oom(m);
    return NULL;
  }
  c->kind = kind;
  return c;
}

static const Core *core_leaf(Machine *m, CoreKind kind, uint64_t nat) {
  Core *c = new_core(m, kind);
  if (c != NULL)
    c->nat = nat;
  return c;
}

static const Core *quote_var(Machine *m, uint32_t level, const Value *v) {
  Core *c;
  if (v->nat >= level) {
    internal(m, "a variable above its level");
    return NULL;
  }
  c = new_core(m, CORE_VAR);
  if (c != NULL)
    c->index = level - 1u - (uint32_t)v->nat;
  return c;
}

static const Core *quote_app(Machine *m, uint32_t level, const Value *v) {
  const Core *fn = quote_value(m, level, v->dom);
  const Core *arg = quote_value(m, level, v->arg);
  Core *c;
  if (fn == NULL || arg == NULL)
    return NULL;
  c = new_core(m, CORE_APP);
  if (c == NULL)
    return NULL;
  c->a = fn;
  c->b = arg;
  return c;
}

static const Core *core_pair(Machine *m, CoreKind kind, const Core *a, const Core *b) {
  Core *c;
  if (a == NULL || (b == NULL && kind != CORE_INEG))
    return NULL;
  c = new_core(m, kind);
  if (c == NULL)
    return NULL;
  c->a = a;
  c->b = b;
  return c;
}

/* The two ends of a PATHP or a PAPP value. */
static const Core *const *quote_ends(Machine *m, uint32_t level, const Value *v) {
  const Core **ends = arena_alloc(m->arena, 2u * sizeof *ends);
  if (ends == NULL) {
    oom(m);
    return NULL;
  }
  if (v->argc != 2 || v->args[0] == NULL || v->args[1] == NULL) {
    internal(m, "a path with no ends");
    return NULL;
  }
  ends[0] = quote_value(m, level, v->args[0]);
  ends[1] = quote_value(m, level, v->args[1]);
  return ends[0] != NULL && ends[1] != NULL ? ends : NULL;
}

static const Core *quote_binder(Machine *m, uint32_t level, const Value *v, CoreKind kind) {
  int has_dom = kind == CORE_PI || kind == CORE_SIGMA;
  int interval = kind == CORE_PLAM || kind == CORE_PATHP;
  const Core *dom = has_dom ? quote_value(m, level, v->dom) : NULL;
  const Core *body = quote_value(m, level + 1u, closure_apply(m, v, interval ? val_ivar(m, level) : val_var(m, level)));
  const Core *const *ends = kind == CORE_PATHP ? quote_ends(m, level, v) : NULL;
  Core *c;
  if (body == NULL || (dom == NULL && has_dom) || (ends == NULL && kind == CORE_PATHP))
    return NULL;
  c = new_core(m, kind);
  if (c == NULL)
    return NULL;
  c->name = v->name;
  c->a = dom;
  c->b = body;
  c->args = ends;
  c->argc = ends != NULL ? 2u : 0u;
  return c;
}

static const Core *quote_lit(Machine *m, uint32_t level, uint32_t lit) {
  Core *c;
  if ((lit >> 1u) >= level) {
    internal(m, "an interval variable above its level");
    return NULL;
  }
  c = new_core(m, CORE_VAR);
  if (c == NULL)
    return NULL;
  c->index = level - 1u - (lit >> 1u);
  return (lit & 1u) != 0u ? core_pair(m, CORE_INEG, c, NULL) : c;
}

static const Core *quote_ival(Machine *m, uint32_t level, const Value *v) {
  const Core *out = core_leaf(m, CORE_IZERO, 0);
  const Core *t;
  const IConj *k;
  uint32_t i;
  uint32_t j;
  for (i = 0; i < v->conj_count; i++) {
    k = &v->conj[i];
    t = k->count == 0 ? core_leaf(m, CORE_IONE, 0) : quote_lit(m, level, k->lits[0]);
    for (j = 1; j < k->count; j++)
      t = core_pair(m, CORE_IMEET, t, quote_lit(m, level, k->lits[j]));
    out = i == 0 ? t : core_pair(m, CORE_IJOIN, out, t);
  }
  return out;
}

static const Core *quote_papp(Machine *m, uint32_t level, const Value *v) {
  const Core *path = quote_value(m, level, v->dom);
  const Core *r = quote_value(m, level, v->arg);
  const Core *const *ends = quote_ends(m, level, v);
  Core *c;
  if (path == NULL || r == NULL || ends == NULL)
    return NULL;
  c = new_core(m, CORE_PAPP);
  if (c == NULL)
    return NULL;
  c->a = path;
  c->b = r;
  c->args = ends;
  c->argc = 2;
  return c;
}

static const Core *quote_op(Machine *m, uint32_t level, const Value *v) {
  const Core **args = arena_alloc(m->arena, ((size_t)v->argc + 1u) * sizeof *args);
  Core *c;
  uint32_t i;
  if (args == NULL) {
    oom(m);
    return NULL;
  }
  for (i = 0; i < v->argc; i++) {
    args[i] = quote_value(m, level, v->args[i]);
    if (args[i] == NULL)
      return NULL;
  }
  c = new_core(m, CORE_OP);
  if (c == NULL)
    return NULL;
  c->op = v->op;
  c->inst = v->inst;
  c->field = v->field;
  c->args = args;
  c->argc = v->argc;
  return c;
}

static const Core *quote_inner(Machine *m, uint32_t level, const Value *v) {
  switch (v->kind) {
  case VAL_NAT:
    return core_leaf(m, CORE_NAT, v->nat);
  case VAL_WORD:
    return core_leaf(m, CORE_WORD, v->nat);
  case VAL_UNIV:
    return core_leaf(m, CORE_UNIV, v->nat);
  case VAL_VAR:
    return quote_var(m, level, v);
  case VAL_APP:
    return quote_app(m, level, v);
  case VAL_LAM:
    return quote_binder(m, level, v, CORE_LAM);
  case VAL_PI:
    return quote_binder(m, level, v, CORE_PI);
  case VAL_SIGMA:
    return quote_binder(m, level, v, CORE_SIGMA);
  case VAL_OP:
  case VAL_STUCK:
    return quote_op(m, level, v);
  case VAL_PLAM:
    return quote_binder(m, level, v, CORE_PLAM);
  case VAL_PATHP:
    return quote_binder(m, level, v, CORE_PATHP);
  case VAL_IVAL:
    return quote_ival(m, level, v);
  case VAL_PAPP:
    return quote_papp(m, level, v);
  }
  internal(m, "an unknown value");
  return NULL;
}

const Core *quote_value(Machine *m, uint32_t level, const Value *v) {
  const Core *c;
  if (v == NULL || !enter(m))
    return NULL;
  c = quote_inner(m, level, v);
  m->depth--;
  return c;
}

const char *op_name(const Machine *m, Op op, uint32_t inst, uint32_t field) {
  if (op == OP_DEF_APP)
    return inst < m->def_count && m->defs[inst].name != NULL ? m->defs[inst].name : "?";
  if (op == OP_FAMILY)
    return inst < m->family_count ? m->families[inst].name : "?";
  if (op == OP_CTOR)
    return inst < m->ctor_count ? m->ctors[inst].name : "?";
  if (op == OP_PROJ)
    return inst < m->ctor_count && field < m->ctors[inst].field_count ? m->ctors[inst].fields[field].name : "?";
  return (size_t)op < sizeof OP_NAMES / sizeof OP_NAMES[0] ? OP_NAMES[op] : "?";
}

/* The printer keeps len + 4 <= cap, so "..." always fits. */
typedef struct {
  Machine *m;
  char *buf;
  size_t cap;
  size_t len;
  int full;
  const char *const *names;
  uint32_t name_count;
  const char *extra[PRINT_NAMES_MAX];
  uint32_t extra_count;
  unsigned depth;
} Printer;

static void put(Printer *p, const char *s) {
  size_t n = strlen(s);
  if (p->full)
    return;
  if (p->len + n + 4u <= p->cap) {
    memcpy(p->buf + p->len, s, n + 1u);
    p->len += n;
    return;
  }
  memcpy(p->buf + p->len, "...", 4u);
  p->len += 3u;
  p->full = 1;
}

static void print_op_name(Printer *p, const Value *v) {
  const char *name = op_name(p->m, v->op, v->inst, v->field);
  /* Generated cofamily names have no spelling in the surface lexer. */
  if (strchr(name, '.') != NULL || strcmp(name, "?") == 0) {
    put(p, "?");
    p->full = 1;
    return;
  }
  put(p, name);
}

static const char *var_name(const Printer *p, uint64_t level) {
  if (level < p->name_count && p->names[level] != NULL)
    return p->names[level];
  if (level >= p->name_count && level - p->name_count < p->extra_count && level - p->name_count < PRINT_NAMES_MAX)
    return p->extra[level - p->name_count];
  return "_";
}

static void print_value(Printer *p, const Value *v, int atom);

static int is_glue(const Value *v) {
  return v != NULL && (v->kind == VAL_OP || v->kind == VAL_STUCK) && (v->op == OP_GLUE || v->op == OP_GLUE_ELEM || v->op == OP_UNGLUE);
}

static int is_chain(const Value *v) {
  return v != NULL && (v->kind == VAL_OP || v->kind == VAL_STUCK) && v->argc > 0 && v->op != OP_SYSTEM && v->op != OP_FIN_CASE && !is_glue(v);
}

static int print_name_taken(const Printer *p, const char *name) {
  if (strcmp(name, "PathP") == 0 || strcmp(name, "i0") == 0 || strcmp(name, "i1") == 0)
    return 1; /* printed path types and interval ends are outside OP_NAMES */
  for (uint32_t i = 0; i < p->name_count; i++)
    if (p->names[i] != NULL && strcmp(p->names[i], name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->extra_count && i < PRINT_NAMES_MAX; i++)
    if (strcmp(p->extra[i], name) == 0)
      return 1;
  for (size_t i = 0; i < sizeof OP_NAMES / sizeof OP_NAMES[0]; i++)
    if (strcmp(OP_NAMES[i], name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->m->family_count; i++)
    if (strcmp(p->m->families[i].name, name) == 0)
      return 1;
  for (uint32_t i = 0; i < p->m->ctor_count; i++) {
    const CtorInfo *ctor = &p->m->ctors[i];
    if (ctor->name != NULL && strcmp(ctor->name, name) == 0)
      return 1;
    for (uint32_t j = 0; j < ctor->field_count; j++)
      if (strcmp(ctor->fields[j].name, name) == 0)
        return 1;
  }
  return 0;
}

static void print_binder(Printer *p, const Value *v) {
  uint32_t level = p->name_count + p->extra_count;
  const char *name = v->name != NULL ? v->name : "x";
  char fresh[32];
  uint32_t suffix = 0;
  /* These generated closures can depend on hidden position types. */
  if (name[0] == '.') {
    put(p, "?");
    p->full = 1;
    return;
  }
  while (print_name_taken(p, name) || name[0] == '%') {
    snprintf(fresh, sizeof fresh, "x%u", ++suffix);
    name = fresh;
  }
  int interval = v->kind == VAL_PLAM || v->kind == VAL_PATHP;
  const Value *body = closure_apply(p->m, v, interval ? val_ivar(p->m, level) : val_var(p->m, level));
  int binder_dom = v->dom != NULL && (v->dom->kind == VAL_PI || v->dom->kind == VAL_SIGMA || v->dom->kind == VAL_LAM || v->dom->kind == VAL_UNIV);
  switch (v->kind) {
  case VAL_LAM:
  case VAL_PLAM:
    put(p, "fun ");
    put(p, name);
    put(p, " => ");
    break;
  case VAL_PATHP:
    put(p, "PathP (fun ");
    put(p, name);
    put(p, " => ");
    break;
  case VAL_PI:
    if (v->name == NULL) {
      print_value(p, v->dom, binder_dom);
      put(p, " -> ");
      break;
    }
    put(p, "(");
    put(p, name);
    put(p, " : ");
    print_value(p, v->dom, 0);
    put(p, ") -> ");
    break;
  case VAL_SIGMA:
    put(p, "Sigma (");
    put(p, name);
    put(p, " : ");
    print_value(p, v->dom, 0);
    put(p, ") ");
    break;
  case VAL_NAT:
  case VAL_WORD:
  case VAL_UNIV:
  case VAL_OP:
  case VAL_VAR:
  case VAL_APP:
  case VAL_STUCK:
  case VAL_IVAL:
  case VAL_PAPP:
    break;
  }
  if (p->extra_count < PRINT_NAMES_MAX)
    p->extra[p->extra_count] = name;
  p->extra_count++;
  print_value(p, body, v->kind == VAL_SIGMA);
  p->extra_count--;
  if (v->kind == VAL_PATHP) {
    put(p, ") ");
    print_value(p, v->args[0], 1);
    put(p, " ");
    print_value(p, v->args[1], 1);
  }
}

/* A join of meets: a meet binds closer than a join, so only an atom
   position needs parentheses. */
static void print_ival(Printer *p, const Value *v, int atom) {
  int parens = atom && (v->conj_count > 1u || (v->conj_count == 1u && v->conj[0].count > 1u));
  uint32_t i;
  uint32_t j;
  uint32_t lit;
  put(p, v->conj_count == 0 ? "i0" : "");
  put(p, parens ? "(" : "");
  for (i = 0; i < v->conj_count; i++) {
    put(p, i == 0 ? "" : " \\/ ");
    put(p, v->conj[i].count == 0 ? "i1" : "");
    for (j = 0; j < v->conj[i].count; j++) {
      lit = v->conj[i].lits[j];
      put(p, j == 0 ? "" : " /\\ ");
      put(p, (lit & 1u) != 0 ? "~" : "");
      put(p, var_name(p, lit >> 1u));
    }
  }
  put(p, parens ? ")" : "");
}

/* A system prints as its tube, `fun i => [ k -> t, ... ]`: each branch is
   applied to ONE fresh interval name, so all bodies share that binder. A
   key is in the outer context. A GLUE tube prints `fun (_ : I) => [ ... ]`:
   the Glue rules refuse other binders, and a Glue branch does not use it. */
static void print_system(Printer *p, const Value *v, int atom, int glue) {
  uint32_t level = p->name_count + p->extra_count;
  const Value *first = v->argc >= 2u ? v->args[1] : NULL;
  const char *name = first != NULL && first->kind == VAL_PLAM && first->name != NULL ? first->name : "i";
  char fresh[32];
  uint32_t suffix = 0;
  uint32_t k;
  name = glue ? "_" : name;
  while (!glue && (print_name_taken(p, name) || name[0] == '%')) {
    snprintf(fresh, sizeof fresh, "_x%u", suffix++);
    name = fresh;
  }
  put(p, atom ? "(" : "");
  put(p, "fun ");
  put(p, glue ? "(_ : I)" : name);
  put(p, " => [");
  if (p->extra_count < PRINT_NAMES_MAX)
    p->extra[p->extra_count] = name;
  p->extra_count++;
  for (k = 0; k + 1u < v->argc; k += 2u) {
    put(p, k == 0 ? " " : ", ");
    print_value(p, v->args[k], 0);
    put(p, " -> ");
    print_value(p, line_at(p->m, v->args[k + 1u], val_ivar(p->m, level)), 0);
  }
  p->extra_count--;
  put(p, " ]");
  put(p, atom ? ")" : "");
}

/* Glue A phi sys, glue sys a and unglue g. glue does not print phi, and
   unglue does not print A, phi and sys: the checker reads them from the
   type. */
static void print_glue(Printer *p, const Value *v, int atom) {
  uint32_t first = v->op == OP_UNGLUE ? 3u : v->op == OP_GLUE_ELEM ? 1u : 0u;
  uint32_t i;
  put(p, atom ? "(" : "");
  print_op_name(p, v);
  for (i = first; i < v->argc; i++) {
    put(p, " ");
    if (val_is(v->args[i], OP_SYSTEM))
      print_system(p, v->args[i], 1, 1);
    else
      print_value(p, v->args[i], 1);
  }
  put(p, atom ? ")" : "");
}

static void print_other(Printer *p, const Value *v, int atom) {
  char num[96];
  if (v == NULL) {
    put(p, "?");
    return;
  }
  /* Internal finite cases have no surface form. Do not report printable
     source syntax when replay would resolve an unknown or unrelated name. */
  if ((v->kind == VAL_OP || v->kind == VAL_STUCK) && v->op == OP_FIN_CASE) {
    put(p, "?");
    p->full = 1;
    return;
  }
  if (v->kind == VAL_OP && v->op == OP_SYSTEM) {
    print_system(p, v, atom, 0);
    return;
  }
  if (is_glue(v)) {
    print_glue(p, v, atom);
    return;
  }
  switch (v->kind) {
  case VAL_NAT:
    snprintf(num, sizeof num, "%llu", (unsigned long long)v->nat);
    put(p, num);
    return;
  case VAL_WORD:
    snprintf(num, sizeof num, "0x%08xw", (unsigned)v->nat);
    put(p, num);
    return;
  case VAL_VAR:
    put(p, var_name(p, v->nat));
    return;
  case VAL_OP:
  case VAL_STUCK:
    print_op_name(p, v);
    return;
  case VAL_IVAL:
    print_ival(p, v, atom);
    return;
  case VAL_UNIV:
  case VAL_APP:
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PLAM:
  case VAL_PATHP:
  case VAL_PAPP:
    break;
  }
  if (atom)
    put(p, "(");
  switch (v->kind) {
  case VAL_UNIV:
    snprintf(num, sizeof num, "Type %llu", (unsigned long long)v->nat);
    put(p, num);
    break;
  case VAL_APP:
    print_value(p, v->dom, v->dom->kind != VAL_APP && v->dom->kind != VAL_VAR);
    put(p, " ");
    print_value(p, v->arg, 1);
    break;
  case VAL_LAM:
  case VAL_PI:
  case VAL_SIGMA:
  case VAL_PLAM:
  case VAL_PATHP:
    print_binder(p, v);
    break;
  case VAL_PAPP:
    print_value(p, v->dom, v->dom->kind != VAL_PAPP && v->dom->kind != VAL_APP && v->dom->kind != VAL_VAR);
    put(p, " @ ");
    print_value(p, v->arg, 1);
    break;
  case VAL_NAT:
  case VAL_WORD:
  case VAL_VAR:
  case VAL_OP:
  case VAL_STUCK:
  case VAL_IVAL:
    break;
  }
  if (atom)
    put(p, ")");
}

/* A map prints as mapOf [(K, V), (K, V)] (slice K4a0). */
static void print_kmap(Printer *p, const Value *v, int atom) {
  uint32_t i;
  if (atom)
    put(p, "(");
  put(p, "mapOf [");
  for (i = 0; i + 1u < v->argc && !p->full; i += 2u) {
    put(p, i == 0u ? "(" : ", (");
    print_value(p, v->args[i], 0);
    put(p, ", ");
    print_value(p, v->args[i + 1u], 0);
    put(p, ")");
  }
  put(p, "]");
  if (atom)
    put(p, ")");
}

/* An operation prints as its name and its arguments. The last argument is
   printed in the loop, so a long list does not nest. */
static void print_value(Printer *p, const Value *v, int atom) {
  uint32_t open = 0;
  uint32_t i;
  if (p->depth >= PRINT_DEPTH_MAX) {
    put(p, "...");
    p->full = 1;
    return;
  }
  p->depth++;
  while (is_chain(v) && !val_is(v, OP_KMAP_OF) && !p->full) {
    uint32_t count = v->argc - 1u;
    if (atom) {
      put(p, "(");
      open++;
    }
    print_op_name(p, v);
    /* A family fold omits RES. A block fold prints its targets first. */
    if (v->op == OP_FOLD_FAMILY) {
      const FamilyInfo *f = &p->m->families[v->inst];
      count--;
      if (f->block_count > 1u) {
        count -= f->block_count;
        for (i = 0; i < f->block_count; i++) {
          put(p, " ");
          print_value(p, v->args[count + i], 1);
        }
      }
    }
    /* The value type of mapGet and mapSet is inferred by the surface form. */
    for (i = v->op == OP_KMAP_GET || v->op == OP_KMAP_SET ? 1u : 0u; i < count; i++) {
      put(p, " ");
      print_value(p, v->args[i], 1);
    }
    put(p, " ");
    v = v->args[v->argc - 1u];
    atom = 1;
  }
  if (val_is(v, OP_KMAP_OF))
    print_kmap(p, v, atom);
  else
    print_other(p, v, atom);
  for (i = 0; i < open; i++)
    put(p, ")");
  p->depth--;
}

int value_print(Machine *m, const char *const *names, uint32_t name_count, const Value *v, char *buf, size_t cap) {
  Printer p;
  if (cap == 0)
    return 0;
  buf[0] = '\0';
  if (cap < 4u)
    return 0;
  memset(&p, 0, sizeof p);
  p.m = m;
  p.buf = buf;
  p.cap = cap;
  p.names = names;
  p.name_count = name_count;
  print_value(&p, v, 0);
  return !p.full && !m->diag->set;
}
