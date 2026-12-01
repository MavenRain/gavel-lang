/* The Wasm back end. It writes a Wasm 1.0 (MVP) binary module directly.

   Module layout:
   - Function 0 is the internal allocator `alloc (bytes : i32) -> i64`. It
     bumps the mutable i64 global 0 (the heap pointer) over memory 0, with no
     check. Memory 0 has a fixed size (minimum = maximum): the pages of the
     largest heap bound of an entry (IrFunc heap_words), at least 1 page.
   - Function 1 + K is IR entry K, exported as its name. Each parameter and the
     result is an i64. Each entry first resets the heap pointer to its heap
     base (0 for an old-form entry), and it sets a Flag parameter to 1 when
     it is not 0.
   - A host-form entry (out_words or image_words is nonzero) returns a
     status and stores its result in memory before its heap base. A module
     with such an entry exports memory 0 as "memory".
   - S9b u3a: a module with an IR_STMT_KERNEL has the kernel functions after
     the entries. Kernel K (IR_KERNEL_*) is function 1 + the entry count +
     K; the internal helpers fe_mul, fe_add and fe_sub (S9b u3a2: and
     g1_dbl and g1_madd) come after the kernels with a body. Each takes
     i64 parameters (addresses or words) and has no result; a kernel
     writes each word of its result region.
     Such a module adds a scratch area of KERNEL_SCRATCH_BYTES at the
     largest heap top rounded up to 8 (Q-S9b-u3a-1 (a)). A module with no
     kernel keeps its bytes.
   - S9b u3b: a module with the pairing kernel (IR_KERNEL_PAIR_CHECK) has
     the functions above, then pairCheckC and its F2, F6, F12, Miller, G2,
     validity and final_exp helpers (KFN_PAIR_CHECK to KERNEL_FUNCS_PAIR -
     1), and a scratch area of 65536 bytes (Q-S9b-u3b-1). Each other module
     keeps its function indices and its bytes.
   - A word is 8 bytes. Word K of the block at address A is at A + 8K.

   Each entry has three i64 scratch locals after the IR locals (S9b u4b W1:
   after the params when the entry reuses Wasm locals): S and S + 1
   hold the operands of SUB and ADD_CARRY, and S + 2 holds the
   address of an ALLOC. An operator reads its operands into S and S + 1 only
   after both operand expressions are done, so a nested operator cannot
   overwrite them.

   Each sized part (a section, a function body) is written in two passes: the
   first pass counts the bytes, the second pass writes them after the size.
   So the back end needs no buffer. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "target.h"
#include "wasmop.h"

#define WASM_PAGE_BYTES 65536u
#define WASM_DEPTH_MAX 2000u
/* S9b u4a (DEC-13): wasm-validate and the Wasm JS API refuse a function
   with more than 50000 declared locals (the params do not count). */
#define WASM_LOCALS_MAX 50000u
/* DEC-13: the map value of an IR local that the code does not use. */
#define WASM_LOCAL_NONE 0xffffffffu
/* S9b u4b W1: the first position of an IR local that op2 did not see. */
#define LOCAL_POS_NONE UINT64_MAX
/* S9b u3a (Q-S9b-u3a-1 (a)): the kernel scratch area, room for the G1
   temporaries of u3a2. */
#define KERNEL_SCRATCH_BYTES 4096u

/* The opcodes: the list of src/wasmop.h. */
#define WASM_OP_ENUM(name, byte, imm) name = byte,
enum {
  WASM_OPS(WASM_OP_ENUM)
  TYPE_I32 = 0x7F,
  TYPE_I64 = 0x7E,
  TYPE_FUNC = 0x60,
  TYPE_EMPTY = 0x40,
  ALIGN_WORD = 3
};
#undef WASM_OP_ENUM

enum {
  SECTION_TYPE = 1,
  SECTION_FUNCTION = 3,
  SECTION_MEMORY = 5,
  SECTION_GLOBAL = 6,
  SECTION_EXPORT = 7,
  SECTION_CODE = 10
};

/* S9b u4b W1 (Q-S9b-u4b-1 (b)): the op2 positions of the IR locals of an
   entry, from its marking pass. The position of a local operation is the
   count of the local operations before it. A loop span is the position of
   the first local operation in the loop and of the last one (the counter
   set). Only the outermost loops are kept: an IR local that an inner loop
   uses is in its outermost loop too. */
typedef struct {
  uint64_t pos;        /* the count of the local operations so far */
  uint64_t *first;     /* the first position of each IR local, or LOCAL_POS_NONE */
  uint64_t *last;      /* the last position of each IR local */
  unsigned char *zero; /* 1 = the first operation of that IR local is local.get */
  uint64_t *loops;     /* the outermost loop spans in order, two words each */
  size_t loop_count;   /* the count of the loop spans */
  size_t loop_cap;     /* the room in loops, in spans */
  unsigned depth;      /* the loop depth now */
  uint64_t open;       /* the start of the outermost loop that is open */
} LocalPos;

/* A byte sink. With out == NULL it only counts. */
typedef struct {
  FILE *out;
  size_t count;
  FILE *err;
  uint32_t kernel; /* S9b u3a: the function index of kernel 0 */
  uint64_t scratch; /* S9b u3a W4: the scratch base (Q-S9b-u3a-1 (a)) */
  uint32_t *locals;   /* S9b u4a (DEC-13): NULL, or the local map of an entry */
  size_t local_range; /* DEC-13: the length of locals */
  int marking;        /* DEC-13: 1 = op2 marks each IR local it sees in locals;
                         0 = op2 writes the dense index from locals */
  LocalPos *span;     /* S9b u4b W1: NULL, or the position record of a marking pass */
} Sink;

typedef int (*Part)(Sink *s, const void *arg);

const char target_name[] = "wasm";

static int put_byte(Sink *s, unsigned v) {
  s->count++;
  return s->out == NULL || fputc((int)(v & 0xFFu), s->out) != EOF;
}

static int put_uleb(Sink *s, uint64_t v) {
  int ok = 1;
  for (; ok && v >= 0x80u; v >>= 7) ok = put_byte(s, (unsigned)(v & 0x7Fu) | 0x80u);
  return ok && put_byte(s, (unsigned)v);
}

/* Signed LEB128 of the two's complement value of V. */
static int put_sleb(Sink *s, uint64_t v) {
  uint64_t fill = (v >> 63) != 0 ? ~(~(uint64_t)0 >> 7) : 0;
  unsigned low = (unsigned)(v & 0x7Fu);
  uint64_t rest = (v >> 7) | fill;
  int last = (rest == 0 && (low & 0x40u) == 0) || (rest == ~(uint64_t)0 && (low & 0x40u) != 0);
  int ok = put_byte(s, last ? low : low | 0x80u);
  return ok && (last || put_sleb(s, rest));
}

static int put_name(Sink *s, const char *name) {
  size_t i;
  size_t len = strlen(name);
  int ok = put_uleb(s, len);
  for (i = 0; i < len && ok; i++) ok = put_byte(s, (unsigned char)name[i]);
  return ok;
}

/* Writes the byte size of PART, then PART. */
static int sized(Sink *s, Part part, const void *arg) {
  Sink count = {NULL, 0, s->err, s->kernel, s->scratch, s->locals, s->local_range, s->marking, s->span};
  return part(&count, arg) && put_uleb(s, count.count) && part(s, arg);
}

static int section(Sink *s, unsigned id, Part part, const void *arg) {
  return put_byte(s, id) && sized(s, part, arg);
}

/* S9b u4a (DEC-13): an IR local outside the map of the entry, or one that
   the marking pass did not see (an emitter fault, not a source fault). */
static int local_bad(Sink *s, uint64_t imm) {
  fprintf(s->err, "langc: WASM_LOCALS: -: IR local %llu has no Wasm index\n", (unsigned long long)imm);
  return 0;
}

/* S9b u4b W1: the position record of a local operation on IR local IMM (a
   marking pass). The first operation also gives the zero mark. */
static void local_seen(LocalPos *p, unsigned op, uint64_t imm) {
  uint64_t at = p->pos++;
  p->zero[imm] = p->first[imm] == LOCAL_POS_NONE ? (unsigned char)(op == OP_LOCAL_GET) : p->zero[imm];
  p->first[imm] = p->first[imm] == LOCAL_POS_NONE ? at : p->first[imm];
  p->last[imm] = at;
}

/* S9b u4a (DEC-13, USER ruling s64): with a local map (s->locals), a local
   operation of a marking sink marks the IR local and keeps its number; else
   it writes the dense Wasm index of the IR local. S9b u4b W1: a marking sink
   with a position record (s->span) also records the position. */
static int op2(Sink *s, unsigned op, uint64_t imm) {
  int local = op == OP_LOCAL_GET || op == OP_LOCAL_SET || op == OP_LOCAL_TEE;
  if (!local || s->locals == NULL) return put_byte(s, op) && put_uleb(s, imm);
  if (imm >= s->local_range || (!s->marking && s->locals[imm] == WASM_LOCAL_NONE)) return local_bad(s, imm);
  if (s->marking) s->locals[imm] = 1u;
  if (s->marking && s->span != NULL) local_seen(s->span, op, imm);
  return put_byte(s, op) && put_uleb(s, s->marking ? imm : (uint64_t)s->locals[imm]);
}

/* S9b u4b W1: no memory for the position record. */
static int local_pos_none(Sink *s) {
  fprintf(s->err, "langc: WASM_LOCALS: -: no memory for the local positions\n");
  return 0;
}

/* S9b u4b W1: the loop span hooks of emit_loop. Only a marking sink with a
   position record records; each other sink does nothing. */
static int loop_open(Sink *s) {
  LocalPos *p = s->span;
  if (p == NULL || !s->marking) return 1;
  p->open = p->depth == 0 ? p->pos : p->open;
  p->depth++;
  return 1;
}

/* The span ends at the last local operation of the loop (pos - 1). */
static int loop_close(Sink *s) {
  LocalPos *p = s->span;
  size_t cap;
  uint64_t *grown;
  if (p == NULL || !s->marking) return 1;
  p->depth--;
  if (p->depth != 0) return 1;
  cap = p->loop_count < p->loop_cap ? p->loop_cap : 2u * p->loop_cap + 16u;
  grown = cap == p->loop_cap ? p->loops : realloc(p->loops, cap * 2u * sizeof *grown);
  if (grown == NULL) return local_pos_none(s);
  p->loops = grown;
  p->loop_cap = cap;
  p->loops[2u * p->loop_count] = p->open;
  p->loops[2u * p->loop_count + 1u] = p->pos - 1u;
  p->loop_count++;
  return 1;
}

static int i64_const(Sink *s, uint64_t v) {
  return put_byte(s, OP_I64_CONST) && put_sleb(s, v);
}

static int i32_const(Sink *s, uint64_t v) {
  return put_byte(s, OP_I32_CONST) && put_sleb(s, v);
}

static int memarg(Sink *s, unsigned op, uint32_t word) {
  return put_byte(s, op) && put_uleb(s, ALIGN_WORD) && put_uleb(s, 8u * (uint64_t)word);
}

static int deep(Sink *s) {
  fprintf(s->err, "langc: WASM_DEPTH: -: the IR nests deeper than %u levels\n", WASM_DEPTH_MAX);
  return 0;
}

static int emit_expr(Sink *s, const IrExpr *e, uint32_t t, unsigned depth);

/* The operands are on the stack. Moves them to the scratch locals T, T + 1. */
static int operands(Sink *s, uint32_t t) {
  return op2(s, OP_LOCAL_SET, t + 1u) && op2(s, OP_LOCAL_SET, t);
}

/* The operands are on the stack. Leaves a, then b | (b = 0): the divisor is
   never 0, so div_u and rem_u can not trap. The lowering gives a NonZero b
   (S3); the guard stays for notraptool. */
static int divisor(Sink *s, uint32_t t) {
  return operands(s, t) && op2(s, OP_LOCAL_GET, t) && op2(s, OP_LOCAL_GET, t + 1u) && op2(s, OP_LOCAL_GET, t + 1u) &&
         put_byte(s, OP_I64_EQZ) && put_byte(s, OP_I64_EXTEND_I32_U) && put_byte(s, OP_I64_OR);
}

/* The value on the stack modulo 2^32: and 0xffffffff (S8). */
static int mask32(Sink *s) {
  return i64_const(s, 0xffffffffu) && put_byte(s, OP_I64_AND);
}

/* The count on the stack modulo 32 (S8). */
static int count32(Sink *s) {
  return i64_const(s, 31) && put_byte(s, OP_I64_AND);
}

/* The operands x and the count are on the stack. With n = the count
   modulo 32, leaves ((x DIR n) or (x OTHER (32 - n))) modulo 2^32: rotl
   when DIR is shl, rotr when DIR is shr_u. A shift by 32 of x below 2^32
   gives 0 or a value that the mask removes, so n = 0 gives x (S8). */
static int rotate(Sink *s, uint32_t t, unsigned dir, unsigned other) {
  return operands(s, t) && op2(s, OP_LOCAL_GET, t) && op2(s, OP_LOCAL_GET, t + 1u) && count32(s) &&
         op2(s, OP_LOCAL_TEE, t + 1u) && put_byte(s, dir) && op2(s, OP_LOCAL_GET, t) && i64_const(s, 32) &&
         op2(s, OP_LOCAL_GET, t + 1u) && put_byte(s, OP_I64_SUB) && put_byte(s, other) && put_byte(s, OP_I64_OR) &&
         mask32(s);
}

static int emit_op(Sink *s, IrOp op, uint32_t t) {
  switch (op) {
    case IR_OP_ADD:
      return put_byte(s, OP_I64_ADD);
    case IR_OP_SUB: /* select(a - b, 0, a >= b) */
      return operands(s, t) && op2(s, OP_LOCAL_GET, t) && op2(s, OP_LOCAL_GET, t + 1u) && put_byte(s, OP_I64_SUB) &&
             i64_const(s, 0) && op2(s, OP_LOCAL_GET, t) && op2(s, OP_LOCAL_GET, t + 1u) && put_byte(s, OP_I64_GE_U) &&
             put_byte(s, OP_SELECT);
    case IR_OP_MUL:
      return put_byte(s, OP_I64_MUL);
    case IR_OP_EQ:
      return put_byte(s, OP_I64_EQ) && put_byte(s, OP_I64_EXTEND_I32_U);
    case IR_OP_LE:
      return put_byte(s, OP_I64_LE_U) && put_byte(s, OP_I64_EXTEND_I32_U);
    case IR_OP_ADD_CARRY: /* a + b < a, modulo 2^64 */
      return operands(s, t) && op2(s, OP_LOCAL_GET, t) && op2(s, OP_LOCAL_GET, t + 1u) && put_byte(s, OP_I64_ADD) &&
             op2(s, OP_LOCAL_GET, t) && put_byte(s, OP_I64_LT_U) && put_byte(s, OP_I64_EXTEND_I32_U);
    case IR_OP_DIV:
      return divisor(s, t) && put_byte(s, OP_I64_DIV_U);
    case IR_OP_MOD:
      return divisor(s, t) && put_byte(s, OP_I64_REM_U);
    case IR_OP_LT:
      return put_byte(s, OP_I64_LT_U) && put_byte(s, OP_I64_EXTEND_I32_U);
    case IR_OP_W_ADD:
      return put_byte(s, OP_I64_ADD) && mask32(s);
    case IR_OP_W_SUB:
      return put_byte(s, OP_I64_SUB) && mask32(s);
    case IR_OP_W_MUL:
      return put_byte(s, OP_I64_MUL) && mask32(s);
    case IR_OP_W_MULHI: /* x, y < 2^32, so x * y < 2^64 */
      return put_byte(s, OP_I64_MUL) && i64_const(s, 32) && put_byte(s, OP_I64_SHR_U);
    case IR_OP_W_AND:
      return put_byte(s, OP_I64_AND);
    case IR_OP_W_OR:
      return put_byte(s, OP_I64_OR);
    case IR_OP_W_XOR:
      return put_byte(s, OP_I64_XOR);
    case IR_OP_W_SHL:
      return count32(s) && put_byte(s, OP_I64_SHL) && mask32(s);
    case IR_OP_W_SHR:
      return count32(s) && put_byte(s, OP_I64_SHR_U);
    case IR_OP_W_ROTL:
      return rotate(s, t, OP_I64_SHL, OP_I64_SHR_U);
    case IR_OP_W_ROTR:
      return rotate(s, t, OP_I64_SHR_U, OP_I64_SHL);
  }
  return 0;
}

static int emit_expr(Sink *s, const IrExpr *e, uint32_t t, unsigned depth) {
  if (depth > WASM_DEPTH_MAX) return deep(s);
  switch (e->kind) {
    case IR_EXPR_CONST:
      return i64_const(s, e->value);
    case IR_EXPR_LOCAL:
      return op2(s, OP_LOCAL_GET, e->local);
    case IR_EXPR_BINARY:
      return emit_expr(s, e->left, t, depth + 1u) && emit_expr(s, e->right, t, depth + 1u) && emit_op(s, e->op, t);
    case IR_EXPR_LOAD:
      return emit_expr(s, e->left, t, depth + 1u) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, e->field);
  }
  return 0;
}

static int emit_block(Sink *s, const IrBlock *b, uint32_t t, unsigned depth);

/* local := alloc(8 * n); word k := fields[k]. The address waits in T + 2. */
static int emit_alloc(Sink *s, const IrStmt *st, uint32_t t, unsigned depth) {
  size_t k;
  int ok = i32_const(s, 8u * (uint64_t)st->field_count) && op2(s, OP_CALL, 0) && op2(s, OP_LOCAL_SET, t + 2u);
  for (k = 0; k < st->field_count && ok; k++) {
    ok = op2(s, OP_LOCAL_GET, t + 2u) && put_byte(s, OP_I32_WRAP_I64) && emit_expr(s, st->fields[k], t, depth + 1u) &&
         memarg(s, OP_I64_STORE, (uint32_t)k);
  }
  return ok && op2(s, OP_LOCAL_GET, t + 2u) && op2(s, OP_LOCAL_SET, st->local);
}

/* Blocks: exit, then arm n - 1 down to arm 0 (the innermost). br_table
   label k ends the block of arm k, so the code of arm k follows. The last
   arm is the default label n - 1, so a value of n - 1 or more runs it. After
   arm k, label n - 1 - k is the exit block. With no arm, nothing runs: a
   value of a family with no constructor does not exist. */
static int emit_switch(Sink *s, const IrStmt *st, uint32_t t, unsigned depth) {
  size_t k;
  size_t n = st->arm_count;
  int ok = 1;
  if (n == 0)
    return 1;
  for (k = 0; k <= n && ok; k++) ok = put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY);
  ok = ok && emit_expr(s, st->expr, t, depth + 1u) && op2(s, OP_LOCAL_TEE, t) && put_byte(s, OP_I32_WRAP_I64) &&
       i32_const(s, n) && op2(s, OP_LOCAL_GET, t) && i64_const(s, n) && put_byte(s, OP_I64_LT_U) &&
       put_byte(s, OP_SELECT) && op2(s, OP_BR_TABLE, n - 1u);
  for (k = 0; k < n && ok; k++) ok = put_uleb(s, k);
  for (k = 0; k < n && ok; k++) {
    ok = put_byte(s, OP_END) && emit_block(s, &st->arms[k], t, depth + 1u) && op2(s, OP_BR, n - 1u - k);
  }
  return ok && put_byte(s, OP_END);
}

/* counter := expr; then, at the top of each run, leave when counter = 0 or
   (for WHILE) local = 0. counter decreases by 1 after each run. */
/* S9b DEC-11b: with st->reset, local st->top keeps the heap top (global 0)
   before the loop, and each step sets the heap top back to it. */
/* S9b u4b W1: loop_open and loop_close give the loop span to the position
   record of a marking pass (for local_extend). */
static int emit_loop(Sink *s, const IrStmt *st, int is_while, uint32_t t, unsigned depth) {
  return emit_expr(s, st->expr, t, depth + 1u) && op2(s, OP_LOCAL_SET, st->counter) &&
         (st->reset == 0 || (op2(s, OP_GLOBAL_GET, 0) && op2(s, OP_LOCAL_SET, st->top))) && put_byte(s, OP_BLOCK) &&
         put_byte(s, TYPE_EMPTY) && put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) && loop_open(s) &&
         op2(s, OP_LOCAL_GET, st->counter) && put_byte(s, OP_I64_EQZ) && op2(s, OP_BR_IF, 1) &&
         (!is_while || (op2(s, OP_LOCAL_GET, st->local) && put_byte(s, OP_I64_EQZ) && op2(s, OP_BR_IF, 1))) &&
         emit_block(s, &st->body, t, depth + 1u) &&
         (st->reset == 0 || (op2(s, OP_LOCAL_GET, st->top) && op2(s, OP_GLOBAL_SET, 0))) &&
         op2(s, OP_LOCAL_GET, st->counter) && i64_const(s, 1) && put_byte(s, OP_I64_SUB) &&
         op2(s, OP_LOCAL_SET, st->counter) && loop_close(s) && op2(s, OP_BR, 0) && put_byte(s, OP_END) &&
         put_byte(s, OP_END);
}

/* S9b u3a: the kernels after the entries. Kernel K (IR_KERNEL_*, the
   counter of an IR_STMT_KERNEL) is function s->kernel + K; the internal
   helpers come after the kernels with a body. Each takes i64 parameters
   (addresses or words), kernel_arity of its type, and has no result. */
enum {
  KFN_FE_MUL = IR_KERNEL_FE_MUL, /* feMulC (md, a, b, out) */
  KFN_KECCAK_F = IR_KERNEL_KECCAK_F, /* keccakFC (rcs, s, out) */
  KFN_POSEIDON_PERM = IR_KERNEL_POSEIDON_PERM, /* poseidonPermC (md, mx, rcs, s, out) */
  KFN_PT_MUL = IR_KERNEL_PT_MUL, /* S9b u3a2: ptMulC (md, k, p, out) */
  KERNEL_BODIES,                 /* the IR kernels with a body */
  KFN_MUL = KERNEL_BODIES,       /* fe_mul (md, a, b, out), flat 8-limb operands */
  KFN_ADD,                       /* fe_add (md, a, b, out) */
  KFN_SUB,                       /* fe_sub (md, a, b, out) */
  KFN_G1_DBL,                    /* S9b u3a2: g1_dbl (md, a, out), pt_dbl */
  KFN_G1_MADD,                   /* S9b u3a2: g1_madd (md, a, px, py, out), pt_madd */
  KERNEL_FUNCS,                  /* the functions of each module with a kernel */
  /* S9b u3b: the functions of a module with the pairing kernel only, after
     the functions above: each other kernel module keeps its function
     indices and its bytes (Q-S9b-u3b-1). */
  KFN_PAIR_CHECK = KERNEL_FUNCS, /* pairCheckC (md, ps, out) */
  KFN_F2_MUL,                    /* f2_mul (md, x, y, t) */
  KFN_F2_XI,                     /* f2_xi (md, x, t), fp_nine inline */
  KFN_F2_INV,                    /* f2_inv (md, x, t), fp_pow inline */
  KFN_F6_MUL,                    /* f6_mul (md, x, y, t) */
  KFN_F6_MUL_V,                  /* f6_mul_v (md, x, t) */
  KFN_F6_INV,                    /* f6_inv (md, x, t) */
  KFN_F12_MUL,                   /* f12_mul (md, x, y, t) */
  KFN_F12_CONJ,                  /* f12_conj (md, x, t) */
  KFN_F12_INV,                   /* f12_inv (md, x, t) */
  KFN_F12_FROB,                  /* f12_frob (md, x, t) */
  KFN_F12_FROB2,                 /* f12_frob2 (md, x, t) */
  KFN_F12_POW,                   /* f12_pow (md, x, t) over BN_X_RAW */
  KFN_MILLER_DBL,                /* miller_dbl (md, t, p, f), p = (px, py) */
  KFN_MILLER_ADD,                /* miller_add (md, t, q, p, f) */
  KFN_MILLER,                    /* miller (md, p, q, f) */
  KFN_G2_DBL,                    /* g2_dbl (md, a, o) */
  KFN_G2_MADD,                   /* g2_madd (md, a, b, o) */
  KFN_G1_VALID,                  /* g1_valid (md, p, out), word 0 of out := 1 or 0 */
  KFN_G2_VALID,                  /* g2_valid (md, q, out), word 0 of out := 1 or 0 */
  KFN_FINAL_EXP,                 /* final_exp (md, x, t) */
  KERNEL_FUNCS_PAIR
};
/* The kernel types after the entry types: type 0 (i64 x 4) -> () (feMulC,
   ptMulC, the Fe helpers), type 1 (i64 x 3) -> () (keccakFC, g1_dbl) and
   type 2 (i64 x 5) -> () (poseidonPermC, g1_madd). S9b u3a2: a function
   takes the type of its arity, so ptMulC and the G1 helpers add no type. */
enum { KERNEL_TYPES = 3 };
static const uint32_t kernel_arity[KERNEL_TYPES] = {4u, 3u, 5u};

/* The kernel type of kernel function K. */
static uint32_t kernel_type_of(uint32_t k) {
  /* S9b u3b: the pairing functions of arity 3 are type 1; f2_mul, f6_mul,
     f12_mul, miller_dbl, miller and g2_madd (arity 4) type 0; miller_add
     (arity 5) type 2. */
  return k == (uint32_t)KFN_KECCAK_F || k == (uint32_t)KFN_G1_DBL ||
                 (k >= (uint32_t)KFN_PAIR_CHECK && k != (uint32_t)KFN_F2_MUL && k != (uint32_t)KFN_F6_MUL &&
                  k != (uint32_t)KFN_F12_MUL && k != (uint32_t)KFN_MILLER_DBL && k != (uint32_t)KFN_MILLER_ADD &&
                  k != (uint32_t)KFN_MILLER && k != (uint32_t)KFN_G2_MADD)
             ? 1u
         : k == (uint32_t)KFN_POSEIDON_PERM || k == (uint32_t)KFN_G1_MADD || k == (uint32_t)KFN_MILLER_ADD ? 2u
                                                                           : 0u;
}

/* S9b u3b: the kernel function of IR kernel K. The pairing kernel comes
   after KERNEL_FUNCS; each other IR kernel K is the function K. */
static uint32_t kfn_of(uint32_t k) {
  return k == (uint32_t)IR_KERNEL_PAIR_CHECK ? (uint32_t)KFN_PAIR_CHECK : k;
}

/* local := alloc(8 * IR_KERNEL_WORDS (counter)); then kernel counter (expr,
   the fields, local). The kernel writes each word of the region. */
static int emit_kernel(Sink *s, const IrStmt *st, uint32_t t, unsigned depth) {
  size_t k;
  int ok = (st->counter < (uint32_t)KERNEL_BODIES || st->counter == (uint32_t)IR_KERNEL_PAIR_CHECK) &&
           st->field_count + 2u == (size_t)kernel_arity[kernel_type_of(kfn_of(st->counter))];
  if (!ok) {
    fprintf(s->err, "langc: WASM_KERNEL: -: no Wasm kernel %u with %u arguments\n", (unsigned)st->counter,
            (unsigned)st->field_count + 1u);
    return 0;
  }
  ok = i32_const(s, 8u * (uint64_t)IR_KERNEL_WORDS(st->counter)) && op2(s, OP_CALL, 0) &&
       op2(s, OP_LOCAL_SET, st->local) && emit_expr(s, st->expr, t, depth + 1u);
  for (k = 0; k < st->field_count && ok; k++) ok = emit_expr(s, st->fields[k], t, depth + 1u);
  return ok && op2(s, OP_LOCAL_GET, st->local) && op2(s, OP_CALL, (uint64_t)s->kernel + kfn_of(st->counter));
}

static int emit_stmt(Sink *s, const IrStmt *st, uint32_t t, unsigned depth) {
  if (depth > WASM_DEPTH_MAX) return deep(s);
  switch (st->kind) {
    case IR_STMT_SET:
      return emit_expr(s, st->expr, t, depth + 1u) && op2(s, OP_LOCAL_SET, st->local);
    case IR_STMT_ALLOC:
      return emit_alloc(s, st, t, depth);
    case IR_STMT_IF: /* expr = 0: otherwise, else: body */
      return emit_expr(s, st->expr, t, depth + 1u) && put_byte(s, OP_I64_EQZ) && put_byte(s, OP_IF) &&
             put_byte(s, TYPE_EMPTY) && emit_block(s, &st->otherwise, t, depth + 1u) && put_byte(s, OP_ELSE) &&
             emit_block(s, &st->body, t, depth + 1u) && put_byte(s, OP_END);
    case IR_STMT_SWITCH:
      return emit_switch(s, st, t, depth);
    case IR_STMT_REPEAT:
      return emit_loop(s, st, 0, t, depth);
    case IR_STMT_WHILE:
      return emit_loop(s, st, 1, t, depth);
    case IR_STMT_STORE: /* S9a: out word K is at the constant address 8K */
      return i32_const(s, 0) && emit_expr(s, st->expr, t, depth + 1u) && memarg(s, OP_I64_STORE, st->local);
    case IR_STMT_KERNEL: /* S9b u3a */
      return emit_kernel(s, st, t, depth);
    case IR_STMT_POKE: /* S9b u4a W2 (DEC-8): the word at the byte address expr */
      return st->field_count == 1u && emit_expr(s, st->expr, t, depth + 1u) && put_byte(s, OP_I32_WRAP_I64) &&
             emit_expr(s, st->fields[0], t, depth + 1u) && memarg(s, OP_I64_STORE, 0);
    case IR_STMT_RETURN:
      return emit_expr(s, st->expr, t, depth + 1u) && put_byte(s, OP_RETURN);
  }
  return 0;
}

static int emit_block(Sink *s, const IrBlock *b, uint32_t t, unsigned depth) {
  size_t i;
  int ok = depth <= WASM_DEPTH_MAX || deep(s);
  for (i = 0; i < b->count && ok; i++) ok = emit_stmt(s, b->items[i], t, depth + 1u);
  return ok;
}

/* alloc (bytes : i32) -> i64: old := heap; heap := old + bytes; return old.
   No check: memory 0 holds the heap bound of each entry. */
static int part_alloc(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && op2(s, OP_GLOBAL_GET, 0) && op2(s, OP_GLOBAL_GET, 0) && op2(s, OP_LOCAL_GET, 0) &&
         put_byte(s, OP_I64_EXTEND_I32_U) && put_byte(s, OP_I64_ADD) && op2(s, OP_GLOBAL_SET, 0) && put_byte(s, OP_END);
}

/* A Flag parameter K is true when it is not 0: K := K = 0 ? 0 : 1. A Word
   parameter K keeps its low 32 bits (S8): K := K and 0xffffffff. */
static int flag_norm(Sink *s, const IrFunc *fn, size_t k) {
  switch (fn->params[k]) {
    case IR_SCALAR_NAT:
    case IR_SCALAR_AMOUNT: /* S9a: an unsigned i64 word, all 64 bits */
    case IR_SCALAR_LIST:   /* S9a (D38): a plain local; the prologue sets it */
      return 1;
    case IR_SCALAR_FLAG:
      return i64_const(s, 0) && i64_const(s, 1) && op2(s, OP_LOCAL_GET, k) && put_byte(s, OP_I64_EQZ) &&
             put_byte(s, OP_SELECT) && op2(s, OP_LOCAL_SET, k);
    case IR_SCALAR_WORD:
      return op2(s, OP_LOCAL_GET, k) && mask32(s) && op2(s, OP_LOCAL_SET, k);
  }
  return 0;
}

/* S9a (D38): the count of the Wasm parameters of FN. A list parameter
   (IR_SCALAR_LIST) is a plain local, and the list parameters come last. */
static size_t wasm_params(const IrFunc *fn) {
  size_t k;
  size_t n = 0;
  for (k = 0; k < fn->param_count; k++)
    n += fn->params[k] != IR_SCALAR_LIST ? 1u : 0u;
  return n;
}

/* S9b u4a (DEC-13, USER ruling s64): the dense Wasm locals of FN. MAP has
   the marks of the marking pass (1 = op2 saw that IR local). The params,
   each marked IR local and the 3 scratch locals keep their order; each other
   IR local gets WASM_LOCAL_NONE. Thus an entry that uses each IR local keeps
   its old indices. Gives the count of the Wasm locals after the params.
   S9b u4b W1: part_entry calls local_reuse only when this count is more
   than WASM_LOCALS_MAX, thus each other entry keeps its bytes. */
static size_t local_dense(const IrFunc *fn, uint32_t *map, size_t range) {
  size_t i;
  uint32_t next = 0;
  for (i = 0; i < range; i++) {
    int keep = i < fn->param_count || i >= fn->local_count || map[i] != 0u;
    map[i] = keep ? next++ : WASM_LOCAL_NONE;
  }
  return (size_t)next - wasm_params(fn);
}

/* S9b u4b W1: the loop spans of P are in order and apart. The index of the
   first one with its end at A or after (P->loop_count if none). */
static size_t loop_end_from(const LocalPos *p, uint64_t a) {
  size_t lo = 0;
  size_t hi = p->loop_count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    int before = p->loops[2u * mid + 1u] < a;
    lo = before ? mid + 1u : lo;
    hi = before ? hi : mid;
  }
  return lo;
}

/* S9b u4b W1: the index of the first loop span of P with its start after B
   (P->loop_count if none). */
static size_t loop_start_after(const LocalPos *p, uint64_t b) {
  size_t lo = 0;
  size_t hi = p->loop_count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    int within = p->loops[2u * mid] <= b;
    lo = within ? mid + 1u : lo;
    hi = within ? hi : mid;
  }
  return lo;
}

/* S9b u4b W1: a loop runs its body again, thus an IR local that the code
   uses in a loop is live in all of that loop. Each seen IR local whose span
   [first, last] meets loop spans K .. J - 1 gets first = min(first, start
   of K) and last = max(last, end of J - 1). Loop spans are nested or apart,
   thus the outermost loops are sufficient. */
static void local_extend(LocalPos *p, size_t range) {
  size_t i;
  for (i = 0; i < range; i++) {
    int seen = p->first[i] != LOCAL_POS_NONE;
    size_t k = seen ? loop_end_from(p, p->first[i]) : 0;
    size_t j = seen ? loop_start_after(p, p->last[i]) : 0;
    uint64_t start = k < j ? p->loops[2u * k] : p->first[i];
    uint64_t end = k < j ? p->loops[2u * (j - 1u) + 1u] : p->last[i];
    p->first[i] = start < p->first[i] ? start : p->first[i];
    p->last[i] = end > p->last[i] ? end : p->last[i];
  }
}

/* S9b u4b W1: OUT = the N IR locals of IN in the order of KEY, low first; an
   equal key keeps the order of IN (a counting sort: each run gives the same
   order). Each key is less than KEYS; BUCKET has KEYS + 1 cells. */
static void local_sort(const uint64_t *key, const uint32_t *in, size_t n, uint64_t keys, uint32_t *bucket,
                       uint32_t *out) {
  size_t i;
  uint64_t v;
  for (v = 0; v <= keys; v++) bucket[v] = 0;
  for (i = 0; i < n; i++) bucket[key[in[i]] + 1u]++;
  for (v = 1; v <= keys; v++) bucket[v] += bucket[v - 1u];
  for (i = 0; i < n; i++) out[bucket[key[in[i]]]++] = in[i];
}

/* S9b u4b W1 (Q-S9b-u4b-1 (b)): Wasm local reuse, for an entry with more
   than WASM_LOCALS_MAX dense locals. P has the op2 positions of the marking
   pass. The params keep 0 .. param_count - 1 and the 3 scratch locals get
   the next 3 indices. Then each other seen IR local, in the order of its
   first position (an equal position: the lower IR local first), frees each
   local with its last position before that first position and takes the
   last freed index, or a new index. An IR local whose first operation is
   local.get reads the Wasm zero value: it takes a new index and does not
   free it. *LOCALS = the count of the Wasm locals after the params. */
static int local_reuse(Sink *s, const IrFunc *fn, uint32_t *map, size_t range, LocalPos *p, size_t *locals) {
  uint32_t *seen = malloc(range * sizeof *seen);
  uint32_t *by_first = malloc(range * sizeof *by_first);
  uint32_t *by_last = malloc(range * sizeof *by_last);
  uint32_t *freed = malloc(range * sizeof *freed);
  uint32_t *bucket = malloc(((size_t)p->pos + 1u) * sizeof *bucket);
  uint32_t next = (uint32_t)fn->param_count + 3u;
  size_t n = 0;
  size_t top = 0;
  size_t r = 0;
  size_t i;
  int ok = (seen != NULL && by_first != NULL && by_last != NULL && freed != NULL && bucket != NULL) ||
           local_pos_none(s);
  if (ok) local_extend(p, range);
  for (i = 0; i < range && ok; i++) {
    int pool = i >= fn->param_count && i < fn->local_count && p->first[i] != LOCAL_POS_NONE;
    map[i] = i < fn->param_count ? (uint32_t)i : WASM_LOCAL_NONE;
    map[i] = i >= fn->local_count ? (uint32_t)(fn->param_count + (i - fn->local_count)) : map[i];
    if (pool) seen[n++] = (uint32_t)i;
  }
  if (ok) local_sort(p->first, seen, n, p->pos, bucket, by_first);
  if (ok) local_sort(p->last, seen, n, p->pos, bucket, by_last);
  for (i = 0; i < n && ok; i++) {
    uint32_t v = by_first[i];
    for (; r < n && p->last[by_last[r]] < p->first[v]; r++) {
      if (p->zero[by_last[r]] == 0) freed[top++] = map[by_last[r]];
    }
    map[v] = (p->zero[v] != 0 || top == 0) ? next++ : freed[--top];
  }
  *locals = (size_t)next - wasm_params(fn);
  free(seen);
  free(by_first);
  free(by_last);
  free(freed);
  free(bucket);
  return ok;
}

/* S9b u4a (DEC-13): the guard. */
static int locals_over(Sink *s, const IrFunc *fn, size_t locals) {
  fprintf(s->err, "langc: WASM_LOCALS: %s: the entry needs %lu Wasm locals, more than %u\n", fn->name,
          (unsigned long)locals, WASM_LOCALS_MAX);
  return 0;
}

static int local_map_none(Sink *s) {
  fprintf(s->err, "langc: WASM_LOCALS: -: no memory for the local map\n");
  return 0;
}

/* S9b u4a (DEC-13): a marking pass (no output) finds the IR locals that the
   code uses; then the code has only those, with dense indices, and an entry
   with more than WASM_LOCALS_MAX is refused. The IR keeps its numbers.
   S9b u4b W1 (Q-S9b-u4b-1 (b)): the marking pass also records the op2
   positions. When the dense count is more than WASM_LOCALS_MAX, local_reuse
   gives the Wasm locals again, and the refusal looks at that count. */
static int part_entry(Sink *s, const void *arg) {
  const IrFunc *fn = arg;
  uint32_t t = fn->local_count;
  size_t range = (size_t)fn->local_count + 3u;
  uint32_t *map = calloc(range, sizeof *map);
  uint64_t *first = malloc(range * sizeof *first);
  uint64_t *last = calloc(range, sizeof *last);
  unsigned char *zero = calloc(range, sizeof *zero);
  LocalPos pos = {0, first, last, zero, NULL, 0, 0, 0, 0};
  Sink mark = {NULL, 0, s->err, s->kernel, s->scratch, map, range, 1, &pos};
  size_t locals = 0;
  size_t k;
  int ok = (map != NULL || local_map_none(s)) &&
           ((first != NULL && last != NULL && zero != NULL) || local_pos_none(s));
  for (k = 0; k < range && ok; k++) first[k] = LOCAL_POS_NONE;
  for (k = 0; k < fn->param_count && ok; k++) ok = flag_norm(&mark, fn, k);
  ok = ok && emit_block(&mark, &fn->body, t, 0);
  if (ok) locals = local_dense(fn, map, range);
  if (ok && locals > WASM_LOCALS_MAX) ok = local_reuse(s, fn, map, range, &pos, &locals);
  ok = ok && (locals <= WASM_LOCALS_MAX || locals_over(s, fn, locals));
  s->locals = map;
  s->local_range = range;
  s->marking = 0;
  ok = ok && put_uleb(s, 1) && put_uleb(s, (uint64_t)locals) && put_byte(s, TYPE_I64) &&
       i64_const(s, fn->heap_base) && op2(s, OP_GLOBAL_SET, 0);
  for (k = 0; k < fn->param_count && ok; k++) ok = flag_norm(s, fn, k);
  /* The body ends in RETURN (lower_entry), so no code follows it. */
  ok = ok && emit_block(s, &fn->body, t, 0) && put_byte(s, OP_END);
  s->locals = NULL;
  s->local_range = 0;
  free(map);
  free(first);
  free(last);
  free(zero);
  free(pos.loops);
  return ok;
}

/* S9b u3a: the kernel route. */
static int block_kernel(const IrBlock *b, uint32_t want, unsigned depth);

/* S9b u3b: the WANT of stmt_kernel for any kernel. */
#define KERNEL_ANY 0xffffffffu

/* 1 when ST is or holds an IR_STMT_KERNEL with the counter WANT, or with
   any counter when WANT is KERNEL_ANY (S9b u3b). */
static int stmt_kernel(const IrStmt *st, uint32_t want, unsigned depth) {
  size_t k;
  int found = 0;
  switch (st->kind) {
    case IR_STMT_KERNEL:
      return want == KERNEL_ANY || st->counter == want;
    case IR_STMT_IF:
      return block_kernel(&st->body, want, depth + 1u) || block_kernel(&st->otherwise, want, depth + 1u);
    case IR_STMT_SWITCH:
      for (k = 0; k < st->arm_count && !found; k++) found = block_kernel(&st->arms[k], want, depth + 1u);
      return found;
    case IR_STMT_REPEAT:
    case IR_STMT_WHILE:
      return block_kernel(&st->body, want, depth + 1u);
    case IR_STMT_SET:
    case IR_STMT_ALLOC:
    case IR_STMT_STORE:
    case IR_STMT_POKE:
    case IR_STMT_RETURN:
      return 0;
  }
  return 0;
}

/* Past WASM_DEPTH_MAX the scan stops: emit_stmt refuses that IR. */
static int block_kernel(const IrBlock *b, uint32_t want, unsigned depth) {
  size_t i;
  int found = 0;
  for (i = 0; i < b->count && !found && depth <= WASM_DEPTH_MAX; i++)
    found = stmt_kernel(b->items[i], want, depth + 1u);
  return found;
}

/* S9b u3b: 1 when an entry of PROG has an IR_STMT_KERNEL with the counter
   WANT (any counter for KERNEL_ANY). */
static int prog_has(const IrProgram *prog, uint32_t want) {
  size_t i;
  int found = 0;
  for (i = 0; i < prog->func_count && !found; i++) found = block_kernel(&prog->funcs[i].body, want, 0);
  return found;
}

/* 1 when an entry of PROG has an IR_STMT_KERNEL: only then does the module
   have the kernel types, functions, code and scratch pages. */
static int prog_kernel(const IrProgram *prog) {
  return prog_has(prog, KERNEL_ANY);
}

/* S9b u3b (Q-S9b-u3b-1): 1 when an entry of PROG has the pairing kernel:
   only then does the module have the pairing functions and a scratch area
   of 65536 bytes. */
static int prog_pair(const IrProgram *prog) {
  return prog_has(prog, (uint32_t)IR_KERNEL_PAIR_CHECK);
}

/* The kernel functions of a module of PROG with a kernel. */
static uint32_t kernel_funcs(const IrProgram *prog) {
  return prog_pair(prog) ? (uint32_t)KERNEL_FUNCS_PAIR : (uint32_t)KERNEL_FUNCS;
}

/* The scratch bytes of a module of PROG with a kernel. */
static uint64_t kernel_scratch_bytes(const IrProgram *prog) {
  return prog_pair(prog) ? (uint64_t)WASM_PAGE_BYTES : (uint64_t)KERNEL_SCRATCH_BYTES;
}

/* The scratch base of a module with a kernel: the largest heap top TOP
   rounded up to 8 (Q-S9b-u3a-1 (a)). */
static uint64_t scratch_base(uint64_t top) {
  return (top + 7u) & ~(uint64_t)7u;
}

/* The locals of the Fe helpers: the parameters md, a, b and out, then the
   flat modM address m, modN0, limb i of b, the sum s, hi, q, the borrow
   lt, r0 to r7 and u0 to u7 (fe_mont). */
enum { KP_MD, KP_A, KP_B, KP_OUT, KL_M, KL_N0, KL_BI, KL_S, KL_HI, KL_Q, KL_LT, KL_R, KL_U = KL_R + 8, KL_END = KL_U + 8 };

static int lget(Sink *s, uint32_t k) {
  return op2(s, OP_LOCAL_GET, k);
}

static int lset(Sink *s, uint32_t k) {
  return op2(s, OP_LOCAL_SET, k);
}

/* Word W of the block at the address in local A, modulo 2^32 (the
   (uint32_t) read of fe_limbs). */
static int limb(Sink *s, uint32_t a, uint32_t w) {
  return lget(s, a) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, w) && mask32(s);
}

/* The address in local A plus 8: the limbs of an Fe block, flat. */
static int flat(Sink *s, uint32_t a) {
  return lget(s, a) && i64_const(s, 8) && put_byte(s, OP_I64_ADD);
}

/* s := x + y + (s >> 32) modulo 2^64, with x and y on the stack. */
static int carry_in(Sink *s) {
  return put_byte(s, OP_I64_ADD) && lget(s, KL_S) && i64_const(s, 32) && put_byte(s, OP_I64_SHR_U) &&
         put_byte(s, OP_I64_ADD) && lset(s, KL_S);
}

/* s := x - y - (s >> 63) modulo 2^64, with x and y on the stack. */
static int borrow_in(Sink *s) {
  return put_byte(s, OP_I64_SUB) && lget(s, KL_S) && i64_const(s, 63) && put_byte(s, OP_I64_SHR_U) &&
         put_byte(s, OP_I64_SUB) && lset(s, KL_S);
}

/* local K := s modulo 2^32. */
static int low(Sink *s, uint32_t k) {
  return lget(s, KL_S) && mask32(s) && lset(s, k);
}

/* local K := s >> SH. */
static int high(Sink *s, uint32_t k, unsigned sh) {
  return lget(s, KL_S) && i64_const(s, sh) && put_byte(s, OP_I64_SHR_U) && lset(s, k);
}

/* Limb J of out := local X when lt != 0, else local Y. */
static int pick(Sink *s, uint32_t j, uint32_t x, uint32_t y) {
  return lget(s, KP_OUT) && put_byte(s, OP_I32_WRAP_I64) && lget(s, x) && lget(s, y) && lget(s, KL_LT) &&
         put_byte(s, OP_I32_WRAP_I64) && put_byte(s, OP_SELECT) && memarg(s, OP_I64_STORE, j);
}

/* The locals; m := (word 1 of md) + 8, n0 := word 2 of md (FeMod), s := 0. */
static int fe_prologue(Sink *s) {
  return put_uleb(s, 1) && put_uleb(s, KL_END - KL_M) && put_byte(s, TYPE_I64) && lget(s, KP_MD) &&
         put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1) && i64_const(s, 8) && put_byte(s, OP_I64_ADD) &&
         lset(s, KL_M) && limb(s, KP_MD, 2) && lset(s, KL_N0) && i64_const(s, 0) && lset(s, KL_S);
}

/* feCondSub: out := X - modM when X >= modM, else X, for X in the locals X
   to X + 7. fe_below (X, modM) is the borrow of X - modM. */
static int cond_sub(Sink *s, uint32_t x) {
  uint32_t j;
  int ok = i64_const(s, 0) && lset(s, KL_S);
  for (j = 0; j < 8u && ok; j++) ok = lget(s, x + j) && limb(s, KL_M, j) && borrow_in(s) && low(s, KL_U + j);
  ok = ok && high(s, KL_LT, 63);
  for (j = 0; j < 8u && ok; j++) ok = pick(s, j, x + j, KL_U + j);
  return ok;
}

/* fe_mul (md, a, b, out): fe_mont (eval.c) on the flat limbs at a and b.
   The C loops unroll here. Limb 7 of a round wraps modulo 2^32. out is
   written last, so it can be a or b. */
static int part_fe_mul(Sink *s, const void *arg) {
  uint32_t i;
  uint32_t j;
  int ok = fe_prologue(s);
  (void)arg;
  for (i = 0; i < 8u && ok; i++) {
    ok = limb(s, KP_B, i) && lset(s, KL_BI) && i64_const(s, 0) && lset(s, KL_S);
    for (j = 0; j < 8u && ok; j++)
      ok = lget(s, KL_R + j) && limb(s, KP_A, j) && lget(s, KL_BI) && put_byte(s, OP_I64_MUL) && carry_in(s) &&
           low(s, KL_U + j);
    ok = ok && high(s, KL_HI, 32) && lget(s, KL_U) && lget(s, KL_N0) && put_byte(s, OP_I64_MUL) && mask32(s) &&
         lset(s, KL_Q) && i64_const(s, 0) && lset(s, KL_S);
    for (j = 0; j < 8u && ok; j++)
      ok = lget(s, KL_U + j) && lget(s, KL_Q) && limb(s, KL_M, j) && put_byte(s, OP_I64_MUL) && carry_in(s) &&
           (j == 0u || low(s, KL_R + j - 1u));
    ok = ok && lget(s, KL_HI) && lget(s, KL_S) && i64_const(s, 32) && put_byte(s, OP_I64_SHR_U) &&
         put_byte(s, OP_I64_ADD) && mask32(s) && lset(s, KL_R + 7u);
  }
  return ok && cond_sub(s, KL_R) && put_byte(s, OP_END);
}

/* fe_add (md, a, b, out): pt_add, feCondSub (feAddRaw a b). */
static int part_fe_add(Sink *s, const void *arg) {
  uint32_t j;
  int ok = fe_prologue(s);
  (void)arg;
  for (j = 0; j < 8u && ok; j++) ok = limb(s, KP_A, j) && limb(s, KP_B, j) && carry_in(s) && low(s, KL_R + j);
  return ok && cond_sub(s, KL_R) && put_byte(s, OP_END);
}

/* fe_sub (md, a, b, out): pt_sub, feSubRaw a b, plus modM when a < b (the
   borrow of a - b). */
static int part_fe_sub(Sink *s, const void *arg) {
  uint32_t j;
  int ok = fe_prologue(s);
  (void)arg;
  for (j = 0; j < 8u && ok; j++) ok = limb(s, KP_A, j) && limb(s, KP_B, j) && borrow_in(s) && low(s, KL_R + j);
  ok = ok && high(s, KL_LT, 63) && i64_const(s, 0) && lset(s, KL_S);
  for (j = 0; j < 8u && ok; j++) ok = lget(s, KL_R + j) && limb(s, KL_M, j) && carry_in(s) && low(s, KL_U + j);
  for (j = 0; j < 8u && ok; j++) ok = pick(s, j, KL_U + j, KL_R + j);
  return ok && put_byte(s, OP_END);
}

/* Kernel feMulC (md, a, b, out): out := the Fe block [0, fe_mul (md, a + 8,
   b + 8, out + 8)] (fe_mul_c). */
static int part_k_fe_mul(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && lget(s, KP_OUT) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) &&
         memarg(s, OP_I64_STORE, 0) && lget(s, KP_MD) && flat(s, KP_A) && flat(s, KP_B) && flat(s, KP_OUT) &&
         op2(s, OP_CALL, (uint64_t)s->kernel + KFN_MUL) && put_byte(s, OP_END);
}

/* The locals of the keccakFC kernel: the parameters rcs (the walk over the
   KRcs nodes), s and out, then the 25 lanes (lane x + 5 y, as kc_round),
   the 5 columns (the row in chi), the temporaries t and u, and rc. */
enum { KK_RCS, KK_S, KK_OUT, KK_LANE, KK_C = KK_LANE + 25, KK_T = KK_C + 5, KK_U, KK_RC, KK_END };

/* local K := the Lane at the address in local u as lnLo | lnHi << 32
   (lane_read). */
static int kc_lane_value(Sink *s, uint32_t k) {
  return limb(s, KK_U, 1) && limb(s, KK_U, 2) && i64_const(s, 32) && put_byte(s, OP_I64_SHL) &&
         put_byte(s, OP_I64_OR) && lset(s, k);
}

/* Local V turned left by B bits, 0 < B < 64 (kc_rot). */
static int kc_rotl(Sink *s, uint32_t v, unsigned b) {
  return lget(s, v) && i64_const(s, b) && put_byte(s, OP_I64_SHL) && lget(s, v) && i64_const(s, 64u - b) &&
         put_byte(s, OP_I64_SHR_U) && put_byte(s, OP_I64_OR);
}

/* One kc_round (eval.c) on the lane locals with the round constant in local
   rc: theta, rho-pi, chi, iota. The C loops unroll here. */
static int kc_round_code(Sink *s) {
  static const unsigned rotation[24] = {1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14,
                                        27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44};
  static const unsigned lane[24] = {10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4,
                                    15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1};
  uint32_t x;
  uint32_t y;
  uint32_t step;
  int ok = 1;
  for (x = 0; x < 5u && ok; x++) {
    ok = lget(s, KK_LANE + x);
    for (y = 5u; y < 25u && ok; y += 5u) ok = lget(s, KK_LANE + y + x) && put_byte(s, OP_I64_XOR);
    ok = ok && lset(s, KK_C + x);
  }
  for (x = 0; x < 5u && ok; x++) {
    ok = lget(s, KK_C + (x + 4u) % 5u) && kc_rotl(s, KK_C + (x + 1u) % 5u, 1u) && put_byte(s, OP_I64_XOR) &&
         lset(s, KK_T);
    for (y = 0; y < 25u && ok; y += 5u)
      ok = lget(s, KK_LANE + y + x) && lget(s, KK_T) && put_byte(s, OP_I64_XOR) && lset(s, KK_LANE + y + x);
  }
  ok = ok && lget(s, KK_LANE + 1u) && lset(s, KK_T);
  for (step = 0; step < 24u && ok; step++)
    ok = lget(s, KK_LANE + lane[step]) && lset(s, KK_U) && kc_rotl(s, KK_T, rotation[step]) &&
         lset(s, KK_LANE + lane[step]) && lget(s, KK_U) && lset(s, KK_T);
  for (y = 0; y < 25u && ok; y += 5u) {
    for (x = 0; x < 5u && ok; x++) ok = lget(s, KK_LANE + y + x) && lset(s, KK_C + x);
    for (x = 0; x < 5u && ok; x++)
      ok = lget(s, KK_C + x) && lget(s, KK_C + (x + 1u) % 5u) && i64_const(s, ~(uint64_t)0) &&
           put_byte(s, OP_I64_XOR) && lget(s, KK_C + (x + 2u) % 5u) && put_byte(s, OP_I64_AND) &&
           put_byte(s, OP_I64_XOR) && lset(s, KK_LANE + y + x);
  }
  return ok && lget(s, KK_LANE) && lget(s, KK_RC) && put_byte(s, OP_I64_XOR) && lset(s, KK_LANE);
}

/* Kernel keccakFC (rcs, s, out): keccak_f_c. The lanes of the KState s go
   into the lane locals; one kc_round for each kcNext node of rcs, the first
   one first, until the kcEnd tag 0; then out := the KState region (word 0 =
   0, word 1 + i = the address of Lane i, Lane i = [0, lo, hi] at word 26 +
   3 i). */
static int part_k_keccak_f(Sink *s, const void *arg) {
  uint32_t i;
  int ok = put_uleb(s, 1) && put_uleb(s, KK_END - KK_LANE) && put_byte(s, TYPE_I64);
  (void)arg;
  for (i = 0; i < 25u && ok; i++)
    ok = lget(s, KK_S) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1u + i) && lset(s, KK_U) &&
         kc_lane_value(s, KK_LANE + i);
  ok = ok && put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY) && put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) &&
       lget(s, KK_RCS) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 0) && put_byte(s, OP_I64_EQZ) &&
       op2(s, OP_BR_IF, 1) && lget(s, KK_RCS) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1) &&
       lset(s, KK_U) && kc_lane_value(s, KK_RC) && kc_round_code(s) && lget(s, KK_RCS) &&
       put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 2) && lset(s, KK_RCS) && op2(s, OP_BR, 0) &&
       put_byte(s, OP_END) && put_byte(s, OP_END);
  ok = ok && lget(s, KK_OUT) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, 0);
  for (i = 0; i < 25u && ok; i++)
    ok = lget(s, KK_OUT) && put_byte(s, OP_I32_WRAP_I64) && lget(s, KK_OUT) && i64_const(s, 208u + 24u * i) &&
         put_byte(s, OP_I64_ADD) && memarg(s, OP_I64_STORE, 1u + i) && lget(s, KK_OUT) &&
         put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, 26u + 3u * i) &&
         lget(s, KK_OUT) && put_byte(s, OP_I32_WRAP_I64) && lget(s, KK_LANE + i) && mask32(s) &&
         memarg(s, OP_I64_STORE, 27u + 3u * i) && lget(s, KK_OUT) && put_byte(s, OP_I32_WRAP_I64) &&
         lget(s, KK_LANE + i) && i64_const(s, 32) && put_byte(s, OP_I64_SHR_U) &&
         memarg(s, OP_I64_STORE, 28u + 3u * i);
  return ok && put_byte(s, OP_END);
}

/* The locals of the poseidonPermC kernel: the parameters md, mx, rcs (the
   walk over the PsRcs nodes), s and out, then the tag of the node, the
   address of an Fe of s, and the flat limbs of the 9 entries of mx (row by
   row). */
enum { PK_MD, PK_MX, PK_RCS, PK_S, PK_OUT, PK_TAG, PK_A, PK_M, PK_END = PK_M + 9 };

/* The flat 8-limb blocks of the poseidonPermC kernel in the scratch area
   (Q-S9b-u3a-1 (a)): the 3 round elements x0 to x2 (ps_round), the square
   of ps_sbox, then p and q (ps_row). */
enum { PS_X, PS_SQ = PS_X + 3, PS_P, PS_Q };

/* The address of scratch block K. */
static int ps_tmp(Sink *s, uint32_t k) {
  return i64_const(s, s->scratch + 64u * k);
}

/* The flat limbs of state element I in the result region: out + 40 + 72 I. */
static int ps_state(Sink *s, uint32_t i) {
  return lget(s, PK_OUT) && i64_const(s, 40u + 72u * i) && put_byte(s, OP_I64_ADD);
}

/* Calls the Fe helper FN; md and the 3 operands are on the stack. */
static int ps_call(Sink *s, uint32_t fn) {
  return op2(s, OP_CALL, (uint64_t)s->kernel + fn);
}

/* The Fe helper FN (md, scratch block A, scratch block B, scratch block OUT). */
static int ps_tmp_op(Sink *s, uint32_t fn, uint32_t a, uint32_t b, uint32_t out) {
  return lget(s, PK_MD) && ps_tmp(s, a) && ps_tmp(s, b) && ps_tmp(s, out) && ps_call(s, fn);
}

/* ps_sbox on scratch block X: sq := x x, sq := sq sq, x := sq x (fe_mul). */
static int ps_sbox_code(Sink *s, uint32_t x) {
  return ps_tmp_op(s, KFN_MUL, x, x, PS_SQ) && ps_tmp_op(s, KFN_MUL, PS_SQ, PS_SQ, PS_SQ) &&
         ps_tmp_op(s, KFN_MUL, PS_SQ, x, x);
}

/* Scratch block OUT := entry J of mx times scratch block X (fe_mul). */
static int ps_mds_mul(Sink *s, uint32_t j, uint32_t x, uint32_t out) {
  return lget(s, PK_MD) && lget(s, PK_M + j) && ps_tmp(s, x) && ps_tmp(s, out) && ps_call(s, KFN_MUL);
}

/* ps_row for row I: p := mx[3 I] x0, q := mx[3 I + 1] x1, p := p + q,
   q := mx[3 I + 2] x2, state element I := p + q (the order of ps_row). */
static int ps_row_code(Sink *s, uint32_t i) {
  return ps_mds_mul(s, 3u * i, PS_X, PS_P) && ps_mds_mul(s, 3u * i + 1u, PS_X + 1u, PS_Q) &&
         ps_tmp_op(s, KFN_ADD, PS_P, PS_Q, PS_P) && ps_mds_mul(s, 3u * i + 2u, PS_X + 2u, PS_Q) &&
         lget(s, PK_MD) && ps_tmp(s, PS_P) && ps_tmp(s, PS_Q) && ps_state(s, i) && ps_call(s, KFN_ADD);
}

/* Scratch block x I := state element I + constant I of the node at rcs
   (fe_add; constant I is the Fe at word 1 + I of the node). */
static int ps_add_const(Sink *s, uint32_t i) {
  return lget(s, PK_MD) && ps_state(s, i) && lget(s, PK_RCS) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, 1u + i) && i64_const(s, 8) && put_byte(s, OP_I64_ADD) && ps_tmp(s, PS_X + i) &&
         ps_call(s, KFN_ADD);
}

/* One ps_round on the node at rcs, its tag in local tag: add the 3
   constants; the S-box on x0, and on x1 and x2 only for psFull (tag 1; the
   block exits when tag xor 1 != 0); then the 3 MDS rows. */
static int ps_round_code(Sink *s) {
  uint32_t i;
  int ok = 1;
  for (i = 0; i < 3u && ok; i++) ok = ps_add_const(s, i);
  ok = ok && ps_sbox_code(s, PS_X) && put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY) && lget(s, PK_TAG) &&
       i64_const(s, 1) && put_byte(s, OP_I64_XOR) && put_byte(s, OP_I32_WRAP_I64) && op2(s, OP_BR_IF, 0) &&
       ps_sbox_code(s, PS_X + 1u) && ps_sbox_code(s, PS_X + 2u) && put_byte(s, OP_END);
  for (i = 0; i < 3u && ok; i++) ok = ps_row_code(s, i);
  return ok;
}

/* Kernel poseidonPermC (md, mx, rcs, s, out): poseidon_perm_c. The Fe
   helpers read md in place, and mx through the flat limbs of its 9 entries.
   out := the PsState region (word 0 = 0, word 1 + i = the address of Fe i,
   Fe i = [0, the 8 limbs] at word 4 + 9 i) with the limbs of s; then one
   round for each psFull (tag 1) or psPart (tag 2) node of rcs, the first
   one first, until the psEnd tag 0, on the limbs of the region. */
static int part_k_poseidon_perm(Sink *s, const void *arg) {
  uint32_t i;
  uint32_t j;
  int ok = put_uleb(s, 1) && put_uleb(s, PK_END - PK_TAG) && put_byte(s, TYPE_I64);
  (void)arg;
  for (j = 0; j < 9u && ok; j++)
    ok = lget(s, PK_MX) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1u + j) && i64_const(s, 8) &&
         put_byte(s, OP_I64_ADD) && lset(s, PK_M + j);
  ok = ok && lget(s, PK_OUT) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, 0);
  for (i = 0; i < 3u && ok; i++) {
    ok = lget(s, PK_OUT) && put_byte(s, OP_I32_WRAP_I64) && lget(s, PK_OUT) && i64_const(s, 32u + 72u * i) &&
         put_byte(s, OP_I64_ADD) && memarg(s, OP_I64_STORE, 1u + i) && lget(s, PK_OUT) &&
         put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, 4u + 9u * i) &&
         lget(s, PK_S) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1u + i) && lset(s, PK_A);
    for (j = 0; j < 8u && ok; j++)
      ok = lget(s, PK_OUT) && put_byte(s, OP_I32_WRAP_I64) && limb(s, PK_A, 1u + j) &&
           memarg(s, OP_I64_STORE, 5u + 9u * i + j);
  }
  ok = ok && put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY) && put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) &&
       lget(s, PK_RCS) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 0) && lset(s, PK_TAG) &&
       lget(s, PK_TAG) && put_byte(s, OP_I64_EQZ) && op2(s, OP_BR_IF, 1) && ps_round_code(s) && lget(s, PK_RCS) &&
       put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 4) && lset(s, PK_RCS) && op2(s, OP_BR, 0) &&
       put_byte(s, OP_END) && put_byte(s, OP_END);
  return ok && put_byte(s, OP_END);
}

/* S9b u3a2: the G1 code of the ptMulC kernel, in the order of operations
   of pt_dbl, pt_madd, pt_inv, pt_affine and pt_mul_c (eval.c). An operand of
   a G1 step is a flat 8-limb block: scratch block K for K < G_PARAM, or
   G_AT (L, W) = the address in local L plus 8 W. The Fe helpers use no
   scratch, so the G1 blocks start at block 0: acc (X, Y, Z), then one block
   for each C temporary (24 blocks, 1536 bytes of KERNEL_SCRATCH_BYTES).
   S9b u3b: in a module with the pairing kernel, the constant blocks and the
   pairing regions come after them (P_CONST, 24, to P_PAIR_END, 530, of the
   1024 blocks of 65536 bytes). */
/* S9b u3b: G_PARAM 1024 (the 1024 blocks of a 65536-byte scratch area) and
   128 words for each local (an F12 operand is 96 words). The G1 operands
   give the same addresses as with 64 and 32. */
#define G_PARAM 1024u
#define G_AT(l, w) (G_PARAM + 128u * (uint32_t)(l) + (uint32_t)(w))
enum {
  GB_X, GB_Y, GB_Z,                                     /* acc, the Jacobian point of pt_mul_c */
  GB_YY, GB_S, GB_XX, GB_MM, GB_T, GB_X3, GB_Y8, GB_YZ, /* pt_dbl */
  GB_ZZ, GB_MT, GB_H, GB_R,                             /* pt_madd */
  GB_HH, GB_HHH, GB_V, GB_HT, GB_HX3, GB_U,             /* pt_madd_h */
  GB_ZI, GB_ZI2, GB_AT                                  /* pt_affine; pt_inv works in zi */
};

/* The locals of g1_dbl (md, a, out), g1_madd (md, a, px, py, out, then r1)
   and the ptMulC kernel (md, k, p, out, then px, py, r1, the bit count i,
   the modE node e and its tag). a and out address a Jacobian point: X, Y
   and Z are the flat blocks at a, a + 64 and a + 128. px, py and r1 are
   flat addresses. md is local 0 in each. */
enum { GD_MD, GD_A, GD_OUT };
enum { GA_MD, GA_A, GA_PX, GA_PY, GA_OUT, GA_R1 };
enum { GM_MD, GM_K, GM_P, GM_OUT, GM_PX, GM_PY, GM_R1, GM_I, GM_E, GM_TAG, GM_END };

/* The address of G1 operand O. */
static int g_addr(Sink *s, uint32_t o) {
  uint32_t w = o < G_PARAM ? 0u : (o - G_PARAM) % 128u;
  return o < G_PARAM ? i64_const(s, s->scratch + 64u * o)
                     : lget(s, (o - G_PARAM) / 128u) && (w == 0u || (i64_const(s, 8u * w) && put_byte(s, OP_I64_ADD)));
}

/* The Fe helper FN (md, A, B, OUT); md is local 0. */
static int g_op(Sink *s, uint32_t fn, uint32_t a, uint32_t b, uint32_t out) {
  return lget(s, 0) && g_addr(s, a) && g_addr(s, b) && g_addr(s, out) && ps_call(s, fn);
}

/* The OR of the 8 limbs of operand O, each modulo 2^32: fe_zero is its
   i64.eqz. */
static int g_or(Sink *s, uint32_t o) {
  uint32_t j;
  int ok = 1;
  for (j = 0; j < 8u && ok; j++)
    ok = g_addr(s, o) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, j) && mask32(s) &&
         (j == 0u || put_byte(s, OP_I64_OR));
  return ok;
}

/* Operand OUT := operand IN, limb by limb modulo 2^32. */
static int g_copy(Sink *s, uint32_t in, uint32_t out) {
  uint32_t j;
  int ok = 1;
  for (j = 0; j < 8u && ok; j++)
    ok = g_addr(s, out) && put_byte(s, OP_I32_WRAP_I64) && g_addr(s, in) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, j) && mask32(s) && memarg(s, OP_I64_STORE, j);
  return ok;
}

/* Operand OUT := 0. */
static int g_zero(Sink *s, uint32_t out) {
  uint32_t j;
  int ok = 1;
  for (j = 0; j < 8u && ok; j++)
    ok = g_addr(s, out) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, j);
  return ok;
}

/* The Jacobian point at local L := (0, 0, 0). */
static int g_jac_zero(Sink *s, uint32_t l) {
  return g_zero(s, G_AT(l, 0)) && g_zero(s, G_AT(l, 8)) && g_zero(s, G_AT(l, 16));
}

/* The start of an if with no result; the condition is the i32 on the stack. */
static int g_if(Sink *s) {
  return put_byte(s, OP_IF) && put_byte(s, TYPE_EMPTY);
}

/* Local L := (word W of the block at local A) + 8: the flat limbs of an Fe
   at that address. */
static int g_flat_of(Sink *s, uint32_t a, uint32_t w, uint32_t l) {
  return lget(s, a) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, w) && i64_const(s, 8) &&
         put_byte(s, OP_I64_ADD) && lset(s, l);
}

/* g1_dbl (md, a, out): pt_dbl; out can be a. Y = 0 or Z = 0 gives out :=
   (0, 0, 0): each OR is below 2^32, so the product of the 2 ORs is 0
   exactly when one of them is 0. Else yy = Y Y; s = X yy; s = s + s (2
   times); xx = X X; mm = xx + xx; mm = mm + xx; t = mm mm; t = t - s; x3 =
   t - s; y8 = yy yy; y8 = y8 + y8 (3 times); yz = Y Z; t = s - x3; t = mm
   t; out.y = t - y8; out.z = yz + yz; out.x := x3. */
static int part_g1_dbl(Sink *s, const void *arg) {
  const uint32_t x = G_AT(GD_A, 0);
  const uint32_t y = G_AT(GD_A, 8);
  const uint32_t z = G_AT(GD_A, 16);
  (void)arg;
  return put_uleb(s, 0) && g_or(s, y) && g_or(s, z) && put_byte(s, OP_I64_MUL) && put_byte(s, OP_I64_EQZ) &&
         g_if(s) && g_jac_zero(s, GD_OUT) && put_byte(s, OP_ELSE) && g_op(s, KFN_MUL, y, y, GB_YY) &&
         g_op(s, KFN_MUL, x, GB_YY, GB_S) && g_op(s, KFN_ADD, GB_S, GB_S, GB_S) && g_op(s, KFN_ADD, GB_S, GB_S, GB_S) &&
         g_op(s, KFN_MUL, x, x, GB_XX) && g_op(s, KFN_ADD, GB_XX, GB_XX, GB_MM) &&
         g_op(s, KFN_ADD, GB_MM, GB_XX, GB_MM) && g_op(s, KFN_MUL, GB_MM, GB_MM, GB_T) &&
         g_op(s, KFN_SUB, GB_T, GB_S, GB_T) && g_op(s, KFN_SUB, GB_T, GB_S, GB_X3) &&
         g_op(s, KFN_MUL, GB_YY, GB_YY, GB_Y8) && g_op(s, KFN_ADD, GB_Y8, GB_Y8, GB_Y8) &&
         g_op(s, KFN_ADD, GB_Y8, GB_Y8, GB_Y8) && g_op(s, KFN_ADD, GB_Y8, GB_Y8, GB_Y8) &&
         g_op(s, KFN_MUL, y, z, GB_YZ) && g_op(s, KFN_SUB, GB_S, GB_X3, GB_T) && g_op(s, KFN_MUL, GB_MM, GB_T, GB_T) &&
         g_op(s, KFN_SUB, GB_T, GB_Y8, G_AT(GD_OUT, 8)) && g_op(s, KFN_ADD, GB_YZ, GB_YZ, G_AT(GD_OUT, 16)) &&
         g_copy(s, GB_X3, G_AT(GD_OUT, 0)) && put_byte(s, OP_END) && put_byte(s, OP_END);
}

/* pt_madd_h: hh = h h; hhh = h hh; v = X hh; t = r r; t = t - hhh; t = t -
   v; x3 = t - v; t = v - x3; t = r t; u = Y hhh; out.y = t - u; out.z = Z
   h; out.x := x3. */
static int g_madd_h(Sink *s) {
  return g_op(s, KFN_MUL, GB_H, GB_H, GB_HH) && g_op(s, KFN_MUL, GB_H, GB_HH, GB_HHH) &&
         g_op(s, KFN_MUL, G_AT(GA_A, 0), GB_HH, GB_V) && g_op(s, KFN_MUL, GB_R, GB_R, GB_HT) &&
         g_op(s, KFN_SUB, GB_HT, GB_HHH, GB_HT) && g_op(s, KFN_SUB, GB_HT, GB_V, GB_HT) &&
         g_op(s, KFN_SUB, GB_HT, GB_V, GB_HX3) && g_op(s, KFN_SUB, GB_V, GB_HX3, GB_HT) &&
         g_op(s, KFN_MUL, GB_R, GB_HT, GB_HT) && g_op(s, KFN_MUL, G_AT(GA_A, 8), GB_HHH, GB_U) &&
         g_op(s, KFN_SUB, GB_HT, GB_U, G_AT(GA_OUT, 8)) && g_op(s, KFN_MUL, G_AT(GA_A, 16), GB_H, G_AT(GA_OUT, 16)) &&
         g_copy(s, GB_HX3, G_AT(GA_OUT, 0));
}

/* pt_madd after its 2 first cases: zz = Z Z; t = px zz; h = t - X; t = py
   zz; t = t Z; r = t - Y; then h != 0: pt_madd_h; h = 0 and r = 0: g1_dbl
   (md, a, out); else out := (0, 0, 0). */
static int g_madd_main(Sink *s) {
  const uint32_t z = G_AT(GA_A, 16);
  return g_op(s, KFN_MUL, z, z, GB_ZZ) && g_op(s, KFN_MUL, G_AT(GA_PX, 0), GB_ZZ, GB_MT) &&
         g_op(s, KFN_SUB, GB_MT, G_AT(GA_A, 0), GB_H) && g_op(s, KFN_MUL, G_AT(GA_PY, 0), GB_ZZ, GB_MT) &&
         g_op(s, KFN_MUL, GB_MT, z, GB_MT) && g_op(s, KFN_SUB, GB_MT, G_AT(GA_A, 8), GB_R) && g_or(s, GB_H) &&
         put_byte(s, OP_I64_EQZ) && g_if(s) && g_or(s, GB_R) && put_byte(s, OP_I64_EQZ) && g_if(s) &&
         lget(s, GA_MD) && lget(s, GA_A) && lget(s, GA_OUT) && ps_call(s, KFN_G1_DBL) && put_byte(s, OP_ELSE) &&
         g_jac_zero(s, GA_OUT) && put_byte(s, OP_END) && put_byte(s, OP_ELSE) && g_madd_h(s) && put_byte(s, OP_END);
}

/* g1_madd (md, a, px, py, out): pt_madd; out can be a. r1 := (word 4 of
   md) + 8. px = 0 and py = 0 gives out := a; else Z = 0 gives out := (px,
   py, r1); else g_madd_main. */
static int part_g1_madd(Sink *s, const void *arg) {
  uint32_t c;
  int ok = put_uleb(s, 1) && put_uleb(s, 1) && put_byte(s, TYPE_I64) && g_flat_of(s, GA_MD, 4, GA_R1) &&
           g_or(s, G_AT(GA_PX, 0)) && g_or(s, G_AT(GA_PY, 0)) && put_byte(s, OP_I64_OR) && put_byte(s, OP_I64_EQZ) &&
           g_if(s);
  (void)arg;
  for (c = 0; c < 3u && ok; c++) ok = g_copy(s, G_AT(GA_A, 8u * c), G_AT(GA_OUT, 8u * c));
  return ok && put_byte(s, OP_ELSE) && g_or(s, G_AT(GA_A, 16)) && put_byte(s, OP_I64_EQZ) && g_if(s) &&
         g_copy(s, G_AT(GA_PX, 0), G_AT(GA_OUT, 0)) && g_copy(s, G_AT(GA_PY, 0), G_AT(GA_OUT, 8)) &&
         g_copy(s, G_AT(GA_R1, 0), G_AT(GA_OUT, 16)) && put_byte(s, OP_ELSE) && g_madd_main(s) &&
         put_byte(s, OP_END) && put_byte(s, OP_END) && put_byte(s, OP_END);
}

/* The walk of pt_mul_c, the top bit first: while i != 0, i := i - 1; acc :=
   g1_dbl (acc); when bit i % 32 of limb i / 32 of k (word 1 + i / 32, read
   as a uint32_t) is 1, acc := g1_madd (acc, px, py). */
static int g_walk(Sink *s) {
  return put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY) && put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) &&
         lget(s, GM_I) && put_byte(s, OP_I64_EQZ) && op2(s, OP_BR_IF, 1) && lget(s, GM_I) && i64_const(s, 1) &&
         put_byte(s, OP_I64_SUB) && lset(s, GM_I) && lget(s, GM_MD) && g_addr(s, GB_X) && g_addr(s, GB_X) &&
         ps_call(s, KFN_G1_DBL) && lget(s, GM_K) && lget(s, GM_I) && i64_const(s, 5) && put_byte(s, OP_I64_SHR_U) &&
         i64_const(s, 3) && put_byte(s, OP_I64_SHL) && put_byte(s, OP_I64_ADD) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, 1) && lget(s, GM_I) && i64_const(s, 31) && put_byte(s, OP_I64_AND) &&
         put_byte(s, OP_I64_SHR_U) && i64_const(s, 1) && put_byte(s, OP_I64_AND) && put_byte(s, OP_I32_WRAP_I64) &&
         g_if(s) && lget(s, GM_MD) && g_addr(s, GB_X) && lget(s, GM_PX) && lget(s, GM_PY) && g_addr(s, GB_X) &&
         ps_call(s, KFN_G1_MADD) && put_byte(s, OP_END) && op2(s, OP_BR, 0) && put_byte(s, OP_END) &&
         put_byte(s, OP_END);
}

/* Word W of out := out + OFF, or 0 when OFF is 0. */
static int g_word(Sink *s, uint32_t w, uint32_t off) {
  return lget(s, GM_OUT) && put_byte(s, OP_I32_WRAP_I64) &&
         (off == 0u ? i64_const(s, 0) : lget(s, GM_OUT) && i64_const(s, off) && put_byte(s, OP_I64_ADD)) &&
         memarg(s, OP_I64_STORE, w);
}

/* pt_affine with pt_inv into out: Z = 0 gives x = y = 0; else zi := r1;
   for each node of the modE chain (word 5 of md), the top bit first, until
   the fbEnd tag 0: zi := zi zi, then zi := zi Z on fbOne (tag 2); zi2 = zi
   zi; x = X zi2; t = zi2 zi; y = Y t. x and y are the flat limbs at out +
   32 and out + 104. */
static int g_affine(Sink *s) {
  const uint32_t ox = G_AT(GM_OUT, 4);
  const uint32_t oy = G_AT(GM_OUT, 13);
  return g_or(s, GB_Z) && put_byte(s, OP_I64_EQZ) && g_if(s) && g_zero(s, ox) && g_zero(s, oy) &&
         put_byte(s, OP_ELSE) && g_copy(s, G_AT(GM_R1, 0), GB_ZI) && lget(s, GM_MD) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, 5) && lset(s, GM_E) && put_byte(s, OP_BLOCK) && put_byte(s, TYPE_EMPTY) &&
         put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) && lget(s, GM_E) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, 0) && lset(s, GM_TAG) && lget(s, GM_TAG) && put_byte(s, OP_I64_EQZ) &&
         op2(s, OP_BR_IF, 1) && g_op(s, KFN_MUL, GB_ZI, GB_ZI, GB_ZI) && lget(s, GM_TAG) && i64_const(s, 2) &&
         put_byte(s, OP_I64_XOR) && put_byte(s, OP_I64_EQZ) && g_if(s) && g_op(s, KFN_MUL, GB_ZI, GB_Z, GB_ZI) &&
         put_byte(s, OP_END) && lget(s, GM_E) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1) &&
         lset(s, GM_E) && op2(s, OP_BR, 0) && put_byte(s, OP_END) && put_byte(s, OP_END) &&
         g_op(s, KFN_MUL, GB_ZI, GB_ZI, GB_ZI2) && g_op(s, KFN_MUL, GB_X, GB_ZI2, ox) &&
         g_op(s, KFN_MUL, GB_ZI2, GB_ZI, GB_AT) && g_op(s, KFN_MUL, GB_Y, GB_AT, oy) && put_byte(s, OP_END);
}

/* Kernel ptMulC (md, k, p, out): pt_mul_c. px := (word 1 of p) + 8, py :=
   (word 2 of p) + 8, r1 := (word 4 of md) + 8; acc := (0, 0, 0); i := 256;
   the walk; then the Pt1 words of out (word 0 = 0, word 1 = out + 24, word
   2 = out + 96, word 3 = 0, word 12 = 0) and pt_affine. */
static int part_k_pt_mul(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 1) && put_uleb(s, GM_END - GM_PX) && put_byte(s, TYPE_I64) && g_flat_of(s, GM_P, 1, GM_PX) &&
         g_flat_of(s, GM_P, 2, GM_PY) && g_flat_of(s, GM_MD, 4, GM_R1) && g_zero(s, GB_X) && g_zero(s, GB_Y) &&
         g_zero(s, GB_Z) && i64_const(s, 256) && lset(s, GM_I) && g_walk(s) && g_word(s, 0, 0) && g_word(s, 1, 24) &&
         g_word(s, 2, 96) && g_word(s, 3, 0) && g_word(s, 12, 0) && g_affine(s) && put_byte(s, OP_END);
}

/* S9b u3b: the pairing kernel (pair_check_c, eval.c). Scratch block map
   (Q-S9b-u3b-1, 1024 blocks of 64 bytes): 0 to 23 the G1 blocks, P_CONST
   (24) to PC_END - 1 (44) the 21 constant blocks of the BN tables of
   eval.c 2267-2310 in Montgomery form: PC_THREE BN_THREE, PC_HALF BN_HALF,
   PC_BT + i BN_BT[i], PC_G1F + 2 (r - 1) + i BN_G1F[r][i] (rows 1 to 5),
   PC_G2F + r - 1 BN_G2F[r] (rows 1 to 5), PC_ONE BN_ONE, PC_NIL FE_NIL. Row
   0 of BN_G1F and BN_G2F is not used. The function regions come after
   PC_END. */
#define P_CONST 24u
enum {
  PC_THREE = P_CONST, PC_HALF, PC_BT, PC_G1F = PC_BT + 2, PC_G2F = PC_G1F + 10, PC_ONE = PC_G2F + 5, PC_NIL, PC_END
};
static const uint32_t pair_const[PC_END - P_CONST][8] = {
    {0x50ad28d7u, 0x7a17caa9u, 0xe15521b9u, 0x1f6ac17au, 0x696bd284u, 0x334bea4eu, 0xce179d8eu, 0x2a1f6744u},
    {0x4f060572u, 0x87bee7d2u, 0x2f1c6ae5u, 0xd0fd2addu, 0xfcfd4f44u, 0x8f5f7492u, 0x3d9cbfacu, 0x1f37631au},
    {0x77b802a8u, 0x3bf938e3u, 0x3633535du, 0x020b1b27u, 0x49755260u, 0x26b7edf0u, 0x4384a86du, 0x2514c632u},
    {0xd1dcff67u, 0x38e7ecccu, 0x93ce0d3eu, 0x65f0b37du, 0x22ac00aau, 0xd749d0ddu, 0x4a688d4du, 0x0141b9ceu},
    {0x33144907u, 0xaf9ba696u, 0x87afb78au, 0xca6b1d73u, 0xf08a2087u, 0x11bded5eu, 0x1a1f3a7cu, 0x02f34d75u},
    {0x4c492d72u, 0xa222ae23u, 0x565de15bu, 0xd00f02a4u, 0x53dfc926u, 0xdc2ff3a2u, 0xb3899551u, 0x10a75716u},
    {0x4563ab30u, 0xb5773b10u, 0xa9aa6454u, 0x347f91c8u, 0x242e0991u, 0x7a007127u, 0x118214ecu, 0x1956bcd8u},
    {0xa0aa4757u, 0x6e849f1eu, 0x89f89141u, 0xaa1c7b6du, 0xfae0ca3au, 0xb6e713cdu, 0x4e82ebc3u, 0x26694fbbu},
    {0x2936b629u, 0xe4bbdd0cu, 0xe133bacbu, 0xbb30f162u, 0xf9645366u, 0x31a9d1b6u, 0xa500f8ddu, 0x253570beu},
    {0x5ffe77c7u, 0xa1d77ce4u, 0x7826d1dbu, 0x07affd11u, 0xbb7edc6bu, 0x6d16bd27u, 0x85defeccu, 0x2c872002u},
    {0x843abe92u, 0x7361d77fu, 0x273411fbu, 0xa5bb2bd3u, 0x4b3e2399u, 0x9c941f31u, 0xbb9fd3ecu, 0x15df9cddu},
    {0x4bd8c949u, 0x5dddfd15u, 0xa4445b60u, 0x62cb29a5u, 0x0c7dd2b9u, 0x37bc870au, 0x3171f0fdu, 0x24830a9du},
    {0x41690fe7u, 0xc970692fu, 0x27694b0bu, 0xe2403421u, 0x83c459e8u, 0x32bee66bu, 0x0ab08841u, 0x12aabcedu},
    {0x40aebfa9u, 0x0d485d23u, 0xab2fcc57u, 0x05193418u, 0x8a4910f5u, 0xd3b0a40bu, 0x35d2925au, 0x2f21ebb5u},
    {0x00fa1bf2u, 0xca8d8005u, 0x68b39769u, 0xf0c5d614u, 0xad0d4418u, 0x0e201271u, 0xbad856e6u, 0x04290f65u},
    {0x13e80b9cu, 0x3350c88eu, 0xdb5e56b9u, 0x7dce557cu, 0xb615564au, 0x6001b4b8u, 0x020217e0u, 0x2682e617u},
    {0x12edefaau, 0x68c34889u, 0x72aabf4fu, 0x8d087f68u, 0x09081231u, 0x51e1a247u, 0x4729c0fau, 0x2259d6b1u},
    {0xd782e155u, 0x71930c11u, 0xffbe3323u, 0xa6bb947cu, 0xd4741444u, 0xaa303344u, 0x26594943u, 0x2c3b3f0du},
    {0xc494f1abu, 0x08cfc388u, 0x8d1373d4u, 0x19b31514u, 0xcb6c0213u, 0x584e90fdu, 0xdf2f8849u, 0x09e1685bu},
    {0xc58f0d9du, 0xd35d438du, 0xf5c70b3du, 0x0a78eb28u, 0x7879462cu, 0x666ea36fu, 0x9a07df2fu, 0x0e0a77c1u},
    {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},
};

/* The exponents of eval.c: row PE_PM2 BN_PM2_RAW (fp_pow in f2_inv, 256
   bits), row PE_X BN_X_RAW (f12_pow, BN_X_BITS = PE_X_BITS bits), row
   PE_ATE BN_ATE_RAW (miller, BN_ATE_BITS = PE_ATE_BITS bits), row PE_R
   BN_R_RAW (g2_valid, 256 bits). */
enum { PE_PM2, PE_X, PE_ATE, PE_R, PE_X_BITS = 63, PE_ATE_BITS = 65 };
static const uint32_t pair_exp[4][8] = {
    {0xd87cfd45u, 0x3c208c16u, 0x6871ca8du, 0x97816a91u, 0x8181585du, 0xb85045b6u, 0xe131a029u, 0x30644e72u},
    {0x4a6909f1u, 0x44e992b4u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},
    {0xbe763ba8u, 0x9d797039u, 0x00000001u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},
    {0xf0000001u, 0x43e1f593u, 0x79b97091u, 0x2833e848u, 0x8181585du, 0xb85045b6u, 0xe131a029u, 0x30644e72u},
};

/* Scratch blocks P_CONST to PC_END - 1 := pair_const, by i64.const stores
   (wasm.c has no data section). */
static int p_consts(Sink *s) {
  uint32_t k;
  uint32_t j;
  int ok = 1;
  for (k = 0; k < (uint32_t)(PC_END - P_CONST) && ok; k++)
    for (j = 0; j < 8u && ok; j++)
      ok = g_addr(s, P_CONST + k) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, pair_const[k][j]) &&
           memarg(s, OP_I64_STORE, j);
  return ok;
}

/* S9b u3b: the F2, F6 and F12 helpers of the pairing kernel (eval.c
   2353-2678): the same Fe ops on the same operands in the C order. An F2
   operand is 2 Fe (a, b), an F6 operand 6 (a, b, c) and an F12 operand 12
   (a, b): the C struct order. A helper with temporaries has its own region
   of blocks after PC_END. An inlined C function (f2_add, f2_sub, f2_neg,
   f2_conj, f2_scale, fp_neg, fp_nine, fp_pow, the F6 add, sub and neg,
   f12_one and the struct copies) has its temporaries in the region of its
   caller. No helper calls itself or its caller, so a region is free at
   each call. */
enum {
  F2M_V0 = PC_END, F2M_V1, F2M_S, F2M_U,                                /* f2_mul */
  F2X_A, F2X_B, F2X_X2, F2X_X4,                                         /* f2_xi, fp_nine */
  F2I_N, F2I_S, F2I_R, F2I_B,                                           /* f2_inv, fp_pow */
  F6M_V0, F6M_V1 = F6M_V0 + 2, F6M_V2 = F6M_V1 + 2, F6M_S = F6M_V2 + 2, /* f6_mul */
  F6M_U = F6M_S + 2, F6M_C0 = F6M_U + 2, F6M_C1 = F6M_C0 + 2,
  F6V_C = F6M_C1 + 2,                                                   /* f6_mul_v */
  F6I_T0 = F6V_C + 2, F6I_T1 = F6I_T0 + 2, F6I_T2 = F6I_T1 + 2,         /* f6_inv */
  F6I_S = F6I_T2 + 2, F6I_N = F6I_S + 2,
  F12M_V0 = F6I_N + 2, F12M_V1 = F12M_V0 + 6, F12M_S = F12M_V1 + 6,     /* f12_mul */
  F12M_U = F12M_S + 6,
  F12I_S = F12M_U + 6, F12I_U = F12I_S + 6,                             /* f12_inv */
  F12F_R = F12I_U + 6,                                                  /* f12_frob */
  F12G_R = F12F_R + 12,                                                 /* f12_frob2 */
  F12P_R = F12G_R + 12, F12P_B = F12P_R + 12,                           /* f12_pow */
  P_TOWER_END = F12P_B + 12                                             /* 167 */
};

/* The operands of a helper (md, x, y, t) or (md, x, t): x, y, t of arity 4
   (T_OUT4) and t of arity 3 (T_OUT3). */
enum { T_X = G_AT(1, 0), T_Y = G_AT(2, 0), T_OUT3 = G_AT(2, 0), T_OUT4 = G_AT(3, 0) };

/* Fe K of operand O: block O + K, or 8 K words after O. */
static uint32_t t_fe(uint32_t o, uint32_t k) {
  return o < G_PARAM ? o + k : o + 8u * k;
}

/* F2 K of an F12 operand O (f12_at): K even in O.a, K odd in O.b, F2 K / 2
   of that F6. */
static uint32_t t_at(uint32_t o, uint32_t k) {
  return t_fe(o, 6u * (k % 2u) + 2u * (k / 2u));
}

/* The helper FN (md, X, OUT) of arity 3; md is local 0. */
static int t_op3(Sink *s, uint32_t fn, uint32_t x, uint32_t out) {
  return lget(s, 0) && g_addr(s, x) && g_addr(s, out) && ps_call(s, fn);
}

/* OUT := X FN Y over N Fe, Fe 0 first (f2_add, f2_sub, f6_add, f6_sub). */
static int t_each(Sink *s, uint32_t fn, uint32_t n, uint32_t x, uint32_t y, uint32_t out) {
  uint32_t k;
  int ok = 1;
  for (k = 0; k < n && ok; k++) ok = g_op(s, fn, t_fe(x, k), t_fe(y, k), t_fe(out, k));
  return ok;
}

static int t_add(Sink *s, uint32_t n, uint32_t x, uint32_t y, uint32_t out) {
  return t_each(s, KFN_ADD, n, x, y, out);
}

static int t_sub(Sink *s, uint32_t n, uint32_t x, uint32_t y, uint32_t out) {
  return t_each(s, KFN_SUB, n, x, y, out);
}

/* OUT := -X over N Fe: fp_neg is pt_sub (FE_NIL, x) (f2_neg, f6_neg). */
static int t_neg(Sink *s, uint32_t n, uint32_t x, uint32_t out) {
  uint32_t k;
  int ok = 1;
  for (k = 0; k < n && ok; k++) ok = g_op(s, KFN_SUB, PC_NIL, t_fe(x, k), t_fe(out, k));
  return ok;
}

/* OUT := X over N Fe (fe_copy, a struct copy). */
static int t_copy(Sink *s, uint32_t n, uint32_t x, uint32_t out) {
  uint32_t k;
  int ok = 1;
  for (k = 0; k < n && ok; k++) ok = g_copy(s, t_fe(x, k), t_fe(out, k));
  return ok;
}

/* f2_conj (x, t): t.a := x.a, t.b = -x.b. */
static int t_conj2(Sink *s, uint32_t x, uint32_t out) {
  return g_copy(s, x, out) && t_neg(s, 1, t_fe(x, 1), t_fe(out, 1));
}

/* fp_nine (x, t) in the region of f2_xi: x2 = x + x, x4 = x2 + x2, x2 =
   x4 + x4, t = x2 + x. */
static int t_nine(Sink *s, uint32_t x, uint32_t out) {
  return g_op(s, KFN_ADD, x, x, F2X_X2) && g_op(s, KFN_ADD, F2X_X2, F2X_X2, F2X_X4) &&
         g_op(s, KFN_ADD, F2X_X4, F2X_X4, F2X_X2) && g_op(s, KFN_ADD, F2X_X2, x, out);
}

/* bit_at (pair_exp[E], I). */
static int t_bit(uint32_t e, uint32_t i) {
  return ((pair_exp[e][i / 32u] >> (i % 32u)) & 1u) != 0u;
}

/* fp_pow (FN = KFN_MUL, N = 1) and f12_pow (FN = KFN_F12_MUL, N = 12) over
   the BITS low bits of pair_exp[E], the loop unrolled on the constant bits:
   b := x; r := 1 (Fe 0 := BN_ONE, the other Fe := 0); for each bit from the
   top r = r r, then r = r b on a 1 bit; out := r. R and B are in the region
   of the caller. */
static int t_pow(Sink *s, uint32_t fn, uint32_t n, uint32_t e, uint32_t bits, uint32_t x, uint32_t r, uint32_t b,
                 uint32_t out) {
  uint32_t i;
  uint32_t k;
  int ok = t_copy(s, n, x, b);
  for (k = 1; k < n && ok; k++) ok = g_zero(s, t_fe(r, k));
  ok = ok && g_copy(s, PC_ONE, r);
  for (i = bits; i > 0u && ok; i--) ok = g_op(s, fn, r, r, r) && (!t_bit(e, i - 1u) || g_op(s, fn, r, b, r));
  return ok && t_copy(s, n, r, out);
}

/* f2_mul (md, x, y, t): v0 = x.a y.a, v1 = x.b y.b, s = x.a + x.b, u =
   y.a + y.b, s = s u, t.a = v0 - v1, s = s - v0, t.b = s - v1. t can be x
   or y. */
static int part_f2_mul(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_MUL, T_X, T_Y, F2M_V0) &&
         g_op(s, KFN_MUL, t_fe(T_X, 1), t_fe(T_Y, 1), F2M_V1) && g_op(s, KFN_ADD, T_X, t_fe(T_X, 1), F2M_S) &&
         g_op(s, KFN_ADD, T_Y, t_fe(T_Y, 1), F2M_U) && g_op(s, KFN_MUL, F2M_S, F2M_U, F2M_S) &&
         g_op(s, KFN_SUB, F2M_V0, F2M_V1, T_OUT4) && g_op(s, KFN_SUB, F2M_S, F2M_V0, F2M_S) &&
         g_op(s, KFN_SUB, F2M_S, F2M_V1, t_fe(T_OUT4, 1)) && put_byte(s, OP_END);
}

/* f2_xi (md, x, t): a = 9 x.a, b = 9 x.b, a = a - x.b, t.b = b + x.a, t.a
   := a. */
static int part_f2_xi(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && t_nine(s, T_X, F2X_A) && t_nine(s, t_fe(T_X, 1), F2X_B) &&
         g_op(s, KFN_SUB, F2X_A, t_fe(T_X, 1), F2X_A) && g_op(s, KFN_ADD, F2X_B, T_X, t_fe(T_OUT3, 1)) &&
         g_copy(s, F2X_A, T_OUT3) && put_byte(s, OP_END);
}

/* f2_inv (md, x, t): n = x.a x.a, s = x.b x.b, n = n + s, n = n^(p - 2)
   (fp_pow over BN_PM2_RAW, 256 bits), t.a = x.a n, s = x.b n, t.b = -s. */
static int part_f2_inv(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_MUL, T_X, T_X, F2I_N) &&
         g_op(s, KFN_MUL, t_fe(T_X, 1), t_fe(T_X, 1), F2I_S) && g_op(s, KFN_ADD, F2I_N, F2I_S, F2I_N) &&
         t_pow(s, KFN_MUL, 1, PE_PM2, 256u, F2I_N, F2I_R, F2I_B, F2I_N) && g_op(s, KFN_MUL, T_X, F2I_N, T_OUT3) &&
         g_op(s, KFN_MUL, t_fe(T_X, 1), F2I_N, F2I_S) && t_neg(s, 1, F2I_S, t_fe(T_OUT3, 1)) && put_byte(s, OP_END);
}

/* f6_mul (md, x, y, t): Karatsuba with 6 f2_mul in the C order (eval.c
   2526-2550). F2 j of an F6 operand is its Fe 2 j. t can be x or y. */
static int part_f6_mul(Sink *s, const void *arg) {
  const uint32_t xb = t_fe(T_X, 2);
  const uint32_t xc = t_fe(T_X, 4);
  const uint32_t yb = t_fe(T_Y, 2);
  const uint32_t yc = t_fe(T_Y, 4);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F2_MUL, T_X, T_Y, F6M_V0) && g_op(s, KFN_F2_MUL, xb, yb, F6M_V1) &&
         g_op(s, KFN_F2_MUL, xc, yc, F6M_V2) && t_add(s, 2, xb, xc, F6M_S) && t_add(s, 2, yb, yc, F6M_U) &&
         g_op(s, KFN_F2_MUL, F6M_S, F6M_U, F6M_S) && t_sub(s, 2, F6M_S, F6M_V1, F6M_S) &&
         t_sub(s, 2, F6M_S, F6M_V2, F6M_S) && t_op3(s, KFN_F2_XI, F6M_S, F6M_S) &&
         t_add(s, 2, F6M_V0, F6M_S, F6M_C0) && t_add(s, 2, T_X, xb, F6M_S) && t_add(s, 2, T_Y, yb, F6M_U) &&
         g_op(s, KFN_F2_MUL, F6M_S, F6M_U, F6M_S) && t_sub(s, 2, F6M_S, F6M_V0, F6M_S) &&
         t_sub(s, 2, F6M_S, F6M_V1, F6M_S) && t_op3(s, KFN_F2_XI, F6M_V2, F6M_U) &&
         t_add(s, 2, F6M_S, F6M_U, F6M_C1) && t_add(s, 2, T_X, xc, F6M_S) && t_add(s, 2, T_Y, yc, F6M_U) &&
         g_op(s, KFN_F2_MUL, F6M_S, F6M_U, F6M_S) && t_sub(s, 2, F6M_S, F6M_V0, F6M_S) &&
         t_sub(s, 2, F6M_S, F6M_V2, F6M_S) && t_add(s, 2, F6M_S, F6M_V1, t_fe(T_OUT4, 4)) &&
         t_copy(s, 2, F6M_C0, T_OUT4) && t_copy(s, 2, F6M_C1, t_fe(T_OUT4, 2)) && put_byte(s, OP_END);
}

/* f6_mul_v (md, x, t): c = xi x.c, t.c := x.b, t.b := x.a, t.a := c. */
static int part_f6_mul_v(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && t_op3(s, KFN_F2_XI, t_fe(T_X, 4), F6V_C) && t_copy(s, 2, t_fe(T_X, 2), t_fe(T_OUT3, 4)) &&
         t_copy(s, 2, T_X, t_fe(T_OUT3, 2)) && t_copy(s, 2, F6V_C, T_OUT3) && put_byte(s, OP_END);
}

/* f6_inv (md, x, t): the C order of eval.c 2561-2581. */
static int part_f6_inv(Sink *s, const void *arg) {
  const uint32_t xb = t_fe(T_X, 2);
  const uint32_t xc = t_fe(T_X, 4);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F2_MUL, T_X, T_X, F6I_T0) && g_op(s, KFN_F2_MUL, xb, xc, F6I_S) &&
         t_op3(s, KFN_F2_XI, F6I_S, F6I_S) && t_sub(s, 2, F6I_T0, F6I_S, F6I_T0) &&
         g_op(s, KFN_F2_MUL, xc, xc, F6I_T1) && t_op3(s, KFN_F2_XI, F6I_T1, F6I_T1) &&
         g_op(s, KFN_F2_MUL, T_X, xb, F6I_S) && t_sub(s, 2, F6I_T1, F6I_S, F6I_T1) &&
         g_op(s, KFN_F2_MUL, xb, xb, F6I_T2) && g_op(s, KFN_F2_MUL, T_X, xc, F6I_S) &&
         t_sub(s, 2, F6I_T2, F6I_S, F6I_T2) && g_op(s, KFN_F2_MUL, xc, F6I_T1, F6I_N) &&
         g_op(s, KFN_F2_MUL, xb, F6I_T2, F6I_S) && t_add(s, 2, F6I_N, F6I_S, F6I_N) &&
         t_op3(s, KFN_F2_XI, F6I_N, F6I_N) && g_op(s, KFN_F2_MUL, T_X, F6I_T0, F6I_S) &&
         t_add(s, 2, F6I_S, F6I_N, F6I_N) && t_op3(s, KFN_F2_INV, F6I_N, F6I_N) &&
         g_op(s, KFN_F2_MUL, F6I_T0, F6I_N, T_OUT3) && g_op(s, KFN_F2_MUL, F6I_T1, F6I_N, t_fe(T_OUT3, 2)) &&
         g_op(s, KFN_F2_MUL, F6I_T2, F6I_N, t_fe(T_OUT3, 4)) && put_byte(s, OP_END);
}

/* f12_mul (md, x, y, t): Karatsuba with 3 f6_mul (eval.c 2604-2612). F6 j
   of an F12 operand is its Fe 6 j. t can be x or y. */
static int part_f12_mul(Sink *s, const void *arg) {
  const uint32_t xb = t_fe(T_X, 6);
  const uint32_t yb = t_fe(T_Y, 6);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F6_MUL, T_X, T_Y, F12M_V0) && g_op(s, KFN_F6_MUL, xb, yb, F12M_V1) &&
         t_add(s, 6, T_X, xb, F12M_S) && t_add(s, 6, T_Y, yb, F12M_U) && g_op(s, KFN_F6_MUL, F12M_S, F12M_U, F12M_S) &&
         t_sub(s, 6, F12M_S, F12M_V0, F12M_S) && t_sub(s, 6, F12M_S, F12M_V1, t_fe(T_OUT4, 6)) &&
         t_op3(s, KFN_F6_MUL_V, F12M_V1, F12M_V1) && t_add(s, 6, F12M_V0, F12M_V1, T_OUT4) && put_byte(s, OP_END);
}

/* f12_conj (md, x, t): t.a := x.a, t.b = -x.b. */
static int part_f12_conj(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && t_copy(s, 6, T_X, T_OUT3) && t_neg(s, 6, t_fe(T_X, 6), t_fe(T_OUT3, 6)) &&
         put_byte(s, OP_END);
}

/* f12_inv (md, x, t): eval.c 2625-2632. */
static int part_f12_inv(Sink *s, const void *arg) {
  const uint32_t xb = t_fe(T_X, 6);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F6_MUL, T_X, T_X, F12I_S) && g_op(s, KFN_F6_MUL, xb, xb, F12I_U) &&
         t_op3(s, KFN_F6_MUL_V, F12I_U, F12I_U) && t_sub(s, 6, F12I_S, F12I_U, F12I_S) &&
         t_op3(s, KFN_F6_INV, F12I_S, F12I_S) && g_op(s, KFN_F6_MUL, T_X, F12I_S, T_OUT3) &&
         g_op(s, KFN_F6_MUL, xb, F12I_S, F12I_U) && t_neg(s, 6, F12I_U, t_fe(T_OUT3, 6)) && put_byte(s, OP_END);
}

/* f12_frob (md, x, t): r := x; for k = 0 to 5, r_k = conj r_k, then for
   k > 0 r_k = r_k BN_G1F[k] (the constant blocks: the C copy g has the
   same values); t := r. */
static int part_f12_frob(Sink *s, const void *arg) {
  uint32_t k;
  int ok = put_uleb(s, 0) && t_copy(s, 12, T_X, F12F_R);
  (void)arg;
  for (k = 0; k < 6u && ok; k++)
    ok = t_conj2(s, t_at(F12F_R, k), t_at(F12F_R, k)) &&
         (k == 0u || g_op(s, KFN_F2_MUL, t_at(F12F_R, k), PC_G1F + 2u * (k - 1u), t_at(F12F_R, k)));
  return ok && t_copy(s, 12, F12F_R, T_OUT3) && put_byte(s, OP_END);
}

/* f12_frob2 (md, x, t): r := x; for k = 1 to 5, r_k = r_k BN_G2F[k]
   (f2_scale); t := r. */
static int part_f12_frob2(Sink *s, const void *arg) {
  uint32_t k;
  int ok = put_uleb(s, 0) && t_copy(s, 12, T_X, F12G_R);
  (void)arg;
  for (k = 1; k < 6u && ok; k++)
    ok = g_op(s, KFN_MUL, t_at(F12G_R, k), PC_G2F + k - 1u, t_at(F12G_R, k)) &&
         g_op(s, KFN_MUL, t_fe(t_at(F12G_R, k), 1), PC_G2F + k - 1u, t_fe(t_at(F12G_R, k), 1));
  return ok && t_copy(s, 12, F12G_R, T_OUT3) && put_byte(s, OP_END);
}

/* f12_pow (md, x, t) over BN_X_RAW, BN_X_BITS bits (the one exponent of
   final_exp). */
static int part_f12_pow(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && t_pow(s, KFN_F12_MUL, 12, PE_X, PE_X_BITS, T_X, F12P_R, F12P_B, T_OUT3) &&
         put_byte(s, OP_END);
}

/* S9b u3b W1b: the Miller, G2 and validity functions (eval.c 2746-3003). A
   G2P3 operand is 6 Fe (x, y, z), a G2A operand 4 Fe (x, y), a G1 point p
   operand 2 Fe (px, py). The C copies of the BN tables (bt in miller_dbl, g
   in miller, acc.x := BN_BT in g2_valid) read the constant blocks directly
   (the same values; acc.x is a copy because the C writes it). Regions after
   P_TOWER_END, as the tower regions. */
enum {
  MLD_A = P_TOWER_END, MLD_B = MLD_A + 2, MLD_C = MLD_B + 2, MLD_E = MLD_C + 2, /* miller_dbl */
  MLD_FF = MLD_E + 2, MLD_G = MLD_FF + 2, MLD_H = MLD_G + 2, MLD_J = MLD_H + 2,
  MLD_S = MLD_J + 2, MLD_L = MLD_S + 2,
  MLA_TH = MLD_L + 12, MLA_LA = MLA_TH + 2, MLA_C = MLA_LA + 2, MLA_DD = MLA_C + 2, /* miller_add */
  MLA_E = MLA_DD + 2, MLA_FF = MLA_E + 2, MLA_G = MLA_FF + 2, MLA_H = MLA_G + 2,
  MLA_S = MLA_H + 2, MLA_L = MLA_S + 2,
  MIL_T = MLA_L + 12, MIL_Q1 = MIL_T + 6,                                         /* miller */
  G2D_YY = MIL_Q1 + 4, G2D_S = G2D_YY + 2, G2D_XX = G2D_S + 2, G2D_MM = G2D_XX + 2, /* g2_dbl */
  G2D_X3 = G2D_MM + 2, G2D_Y8 = G2D_X3 + 2, G2D_YZ = G2D_Y8 + 2, G2D_T = G2D_YZ + 2,
  G2M_ZZ = G2D_T + 2, G2M_H = G2M_ZZ + 2, G2M_R = G2M_H + 2, G2M_HH = G2M_R + 2, /* g2_madd */
  G2M_HHH = G2M_HH + 2, G2M_V = G2M_HHH + 2, G2M_X3 = G2M_V + 2, G2M_T = G2M_X3 + 2,
  G2M_U = G2M_T + 2,
  G1V_L = G2M_U + 2, G1V_R,                                                       /* g1_valid */
  G2V_L = G1V_R + 1, G2V_R = G2V_L + 2, G2V_ACC = G2V_R + 2,                      /* g2_valid */
  P_CURVE_END = G2V_ACC + 6                                                       /* 283 */
};

/* The operands of a helper of arity 5 (md, x, y, w, t). */
enum { T_W3 = G_AT(3, 0), T_OUT5 = G_AT(4, 0) };

/* The helper FN (md, A, B, C, OUT) of arity 5. */
static int t_op5(Sink *s, uint32_t fn, uint32_t a, uint32_t b, uint32_t c, uint32_t out) {
  return lget(s, 0) && g_addr(s, a) && g_addr(s, b) && g_addr(s, c) && g_addr(s, out) && ps_call(s, fn);
}

/* f2_scale (x, k, t): t.a = x.a k, t.b = x.b k (pt_fm, K one Fe). */
static int t_scale(Sink *s, uint32_t x, uint32_t k, uint32_t out) {
  return g_op(s, KFN_MUL, x, k, out) && g_op(s, KFN_MUL, t_fe(x, 1), k, t_fe(out, 1));
}

/* OUT := 0 over N Fe (f2_zero, f6_zero). */
static int t_zero(Sink *s, uint32_t n, uint32_t out) {
  uint32_t k;
  int ok = 1;
  for (k = 0; k < n && ok; k++) ok = g_zero(s, t_fe(out, k));
  return ok;
}

/* OUT := 1 over N Fe: Fe 0 := BN_ONE, the other Fe := 0 (f2_one, f12_one). */
static int t_one(Sink *s, uint32_t n, uint32_t out) {
  return g_copy(s, PC_ONE, out) && t_zero(s, n - 1u, t_fe(out, 1));
}

/* Push (i64) the OR of the limbs of the N Fe at O: 0 when each is 0
   (fe_zero, f2_is_zero). */
static int t_or(Sink *s, uint32_t n, uint32_t o) {
  uint32_t k;
  int ok = 1;
  for (k = 0; k < n && ok; k++) ok = g_or(s, t_fe(o, k)) && (k == 0u || put_byte(s, OP_I64_OR));
  return ok;
}

/* Push limb J of the Fe at O; push limb J of the modulus of md, (word 1 of
   md) + 8 (fe_below reads d->m). */
static int t_limb(Sink *s, uint32_t o, uint32_t j) {
  return g_addr(s, o) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, j) && mask32(s);
}

static int t_mlimb(Sink *s, uint32_t j) {
  return lget(s, 0) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 1) && put_byte(s, OP_I32_WRAP_I64) &&
         memarg(s, OP_I64_LOAD, 1u + j) && mask32(s);
}

/* Push (i64) the OR of x[j] ^ y[j] over the limbs of N Fe: 0 when X and Y
   are the same (fe_same, f2_same). */
static int t_diff(Sink *s, uint32_t n, uint32_t x, uint32_t y) {
  uint32_t i;
  int ok = 1;
  for (i = 0; i < 8u * n && ok; i++)
    ok = t_limb(s, t_fe(x, i / 8u), i % 8u) && t_limb(s, t_fe(y, i / 8u), i % 8u) && put_byte(s, OP_I64_XOR) &&
         (i == 0u || put_byte(s, OP_I64_OR));
  return ok;
}

/* Push (i64) 1 when the Fe at X is below the modulus of md, else 0
   (fe_below): lt := 0, then from limb 0 up lt := x_j == m_j ? lt : x_j < m_j
   (select). */
static int t_below(Sink *s, uint32_t x) {
  uint32_t j;
  int ok = i64_const(s, 0);
  for (j = 0; j < 8u && ok; j++)
    ok = i64_const(s, 1) && i64_const(s, 0) && t_limb(s, x, j) && t_mlimb(s, j) && put_byte(s, OP_I64_LT_U) &&
         put_byte(s, OP_SELECT) && t_limb(s, x, j) && t_mlimb(s, j) && put_byte(s, OP_I64_EQ) &&
         put_byte(s, OP_SELECT);
  return ok;
}

/* Word 0 of OUT := V, then return (an early exit of g1_valid, g2_valid). */
static int t_ret(Sink *s, uint32_t out, uint64_t v) {
  return g_addr(s, out) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, v) && memarg(s, OP_I64_STORE, 0) &&
         put_byte(s, OP_RETURN);
}

/* if (!fe_below (X)) return 0: one g_if block. */
static int t_below_or_ret(Sink *s, uint32_t x, uint32_t out) {
  return t_below(s, x) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_ret(s, out, 0) && put_byte(s, OP_END);
}

/* Word 0 of OUT := 1 when the i64 that T_RES_POST follows is 0, else 0. */
static int t_res_pre(Sink *s, uint32_t out) {
  return g_addr(s, out) && put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 1) && i64_const(s, 0);
}

static int t_res_post(Sink *s) {
  return put_byte(s, OP_I64_EQZ) && put_byte(s, OP_SELECT) && memarg(s, OP_I64_STORE, 0);
}

/* miller_dbl (md, t, p, f): eval.c 2758-2792, the same Fe ops in the same
   order. l := 0 (f6_zero twice), then l.a.a, l.b.a and l.b.b (Fe 0, 6, 8). */
static int part_miller_dbl(Sink *s, const void *arg) {
  const uint32_t ty = t_fe(T_X, 2);
  const uint32_t tz = t_fe(T_X, 4);
  const uint32_t px = T_Y;
  const uint32_t py = t_fe(T_Y, 1);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F2_MUL, T_X, ty, MLD_A) && t_scale(s, MLD_A, PC_HALF, MLD_A) &&
         g_op(s, KFN_F2_MUL, ty, ty, MLD_B) && g_op(s, KFN_F2_MUL, tz, tz, MLD_C) &&
         t_add(s, 2, MLD_C, MLD_C, MLD_S) && t_add(s, 2, MLD_S, MLD_C, MLD_S) &&
         g_op(s, KFN_F2_MUL, PC_BT, MLD_S, MLD_E) && t_add(s, 2, MLD_E, MLD_E, MLD_FF) &&
         t_add(s, 2, MLD_FF, MLD_E, MLD_FF) && t_add(s, 2, MLD_B, MLD_FF, MLD_G) &&
         t_scale(s, MLD_G, PC_HALF, MLD_G) && t_add(s, 2, ty, tz, MLD_H) && g_op(s, KFN_F2_MUL, MLD_H, MLD_H, MLD_H) &&
         t_add(s, 2, MLD_B, MLD_C, MLD_S) && t_sub(s, 2, MLD_H, MLD_S, MLD_H) &&
         g_op(s, KFN_F2_MUL, T_X, T_X, MLD_J) && t_zero(s, 12, MLD_L) && t_neg(s, 2, MLD_H, MLD_S) &&
         t_scale(s, MLD_S, py, MLD_L) && t_add(s, 2, MLD_J, MLD_J, MLD_S) && t_add(s, 2, MLD_S, MLD_J, MLD_S) &&
         t_scale(s, MLD_S, px, t_fe(MLD_L, 6)) && t_sub(s, 2, MLD_E, MLD_B, t_fe(MLD_L, 8)) &&
         t_sub(s, 2, MLD_B, MLD_FF, MLD_S) && g_op(s, KFN_F2_MUL, MLD_A, MLD_S, T_X) &&
         g_op(s, KFN_F2_MUL, MLD_E, MLD_E, MLD_S) && t_add(s, 2, MLD_S, MLD_S, MLD_C) &&
         t_add(s, 2, MLD_C, MLD_S, MLD_S) && g_op(s, KFN_F2_MUL, MLD_G, MLD_G, ty) && t_sub(s, 2, ty, MLD_S, ty) &&
         g_op(s, KFN_F2_MUL, MLD_B, MLD_H, tz) && g_op(s, KFN_F12_MUL, T_OUT4, T_OUT4, T_OUT4) &&
         g_op(s, KFN_F12_MUL, T_OUT4, MLD_L, T_OUT4) && put_byte(s, OP_END);
}

/* miller_add (md, t, q, p, f): eval.c 2811-2837. */
static int part_miller_add(Sink *s, const void *arg) {
  const uint32_t ty = t_fe(T_X, 2);
  const uint32_t tz = t_fe(T_X, 4);
  const uint32_t qy = t_fe(T_Y, 2);
  const uint32_t px = T_W3;
  const uint32_t py = t_fe(T_W3, 1);
  const uint32_t lbb = t_fe(MLA_L, 8);
  (void)arg;
  return put_uleb(s, 0) && g_op(s, KFN_F2_MUL, qy, tz, MLA_S) && t_sub(s, 2, ty, MLA_S, MLA_TH) &&
         g_op(s, KFN_F2_MUL, T_Y, tz, MLA_S) && t_sub(s, 2, T_X, MLA_S, MLA_LA) &&
         g_op(s, KFN_F2_MUL, MLA_TH, MLA_TH, MLA_C) && g_op(s, KFN_F2_MUL, MLA_LA, MLA_LA, MLA_DD) &&
         g_op(s, KFN_F2_MUL, MLA_LA, MLA_DD, MLA_E) && g_op(s, KFN_F2_MUL, tz, MLA_C, MLA_FF) &&
         g_op(s, KFN_F2_MUL, T_X, MLA_DD, MLA_G) && t_add(s, 2, MLA_E, MLA_FF, MLA_H) &&
         t_sub(s, 2, MLA_H, MLA_G, MLA_H) && t_sub(s, 2, MLA_H, MLA_G, MLA_H) && t_zero(s, 12, MLA_L) &&
         t_scale(s, MLA_LA, py, MLA_L) && t_neg(s, 2, MLA_TH, MLA_S) && t_scale(s, MLA_S, px, t_fe(MLA_L, 6)) &&
         g_op(s, KFN_F2_MUL, MLA_TH, T_Y, lbb) && g_op(s, KFN_F2_MUL, MLA_LA, qy, MLA_S) &&
         t_sub(s, 2, lbb, MLA_S, lbb) && g_op(s, KFN_F2_MUL, MLA_LA, MLA_H, T_X) &&
         t_sub(s, 2, MLA_G, MLA_H, MLA_S) && g_op(s, KFN_F2_MUL, MLA_TH, MLA_S, MLA_S) &&
         g_op(s, KFN_F2_MUL, ty, MLA_E, MLA_C) && t_sub(s, 2, MLA_S, MLA_C, ty) &&
         g_op(s, KFN_F2_MUL, tz, MLA_E, tz) && g_op(s, KFN_F12_MUL, T_OUT5, MLA_L, T_OUT5) && put_byte(s, OP_END);
}

/* miller (md, p, q, f): eval.c 2849-2867; the loop over BN_ATE_RAW (i =
   BN_ATE_BITS - 1 down to 1, bit i - 1) unrolled on the constant bits.
   BN_G1F[2], BN_G1F[3] and BN_G2F[2] are the blocks PC_G1F + 2, PC_G1F + 4
   and PC_G2F + 1. */
static int part_miller(Sink *s, const void *arg) {
  const uint32_t qy = t_fe(T_Y, 2);
  const uint32_t q1y = t_fe(MIL_Q1, 2);
  uint32_t i;
  int ok = put_uleb(s, 0) && t_copy(s, 4, T_Y, MIL_T) && t_one(s, 2, t_fe(MIL_T, 4)) && t_one(s, 12, T_OUT4);
  (void)arg;
  for (i = (uint32_t)PE_ATE_BITS - 1u; i > 0u && ok; i--)
    ok = g_op(s, KFN_MILLER_DBL, MIL_T, T_X, T_OUT4) &&
         (!t_bit(PE_ATE, i - 1u) || t_op5(s, KFN_MILLER_ADD, MIL_T, T_Y, T_X, T_OUT4));
  return ok && t_conj2(s, T_Y, MIL_Q1) && g_op(s, KFN_F2_MUL, MIL_Q1, PC_G1F + 2u, MIL_Q1) &&
         t_conj2(s, qy, q1y) && g_op(s, KFN_F2_MUL, q1y, PC_G1F + 4u, q1y) &&
         t_op5(s, KFN_MILLER_ADD, MIL_T, MIL_Q1, T_X, T_OUT4) && t_scale(s, T_Y, PC_G2F + 1u, MIL_Q1) &&
         t_copy(s, 2, qy, q1y) && t_op5(s, KFN_MILLER_ADD, MIL_T, MIL_Q1, T_X, T_OUT4) && put_byte(s, OP_END);
}

/* g2_dbl (md, a, o): eval.c 2880-2905. The early exit: when a.z or a.y is
   0 (select (0, or (a.y), a.z == 0) == 0), o := 0 and return. o can be a. */
static int part_g2_dbl(Sink *s, const void *arg) {
  const uint32_t ay = t_fe(T_X, 2);
  const uint32_t az = t_fe(T_X, 4);
  (void)arg;
  return put_uleb(s, 0) && i64_const(s, 0) && t_or(s, 2, ay) && t_or(s, 2, az) && put_byte(s, OP_I64_EQZ) &&
         put_byte(s, OP_SELECT) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_zero(s, 6, T_OUT3) &&
         put_byte(s, OP_RETURN) && put_byte(s, OP_END) && g_op(s, KFN_F2_MUL, ay, ay, G2D_YY) &&
         g_op(s, KFN_F2_MUL, T_X, G2D_YY, G2D_S) && t_add(s, 2, G2D_S, G2D_S, G2D_S) &&
         t_add(s, 2, G2D_S, G2D_S, G2D_S) && g_op(s, KFN_F2_MUL, T_X, T_X, G2D_XX) &&
         t_add(s, 2, G2D_XX, G2D_XX, G2D_MM) && t_add(s, 2, G2D_MM, G2D_XX, G2D_MM) &&
         g_op(s, KFN_F2_MUL, G2D_MM, G2D_MM, G2D_T) && t_sub(s, 2, G2D_T, G2D_S, G2D_T) &&
         t_sub(s, 2, G2D_T, G2D_S, G2D_X3) && g_op(s, KFN_F2_MUL, G2D_YY, G2D_YY, G2D_Y8) &&
         t_add(s, 2, G2D_Y8, G2D_Y8, G2D_Y8) && t_add(s, 2, G2D_Y8, G2D_Y8, G2D_Y8) &&
         t_add(s, 2, G2D_Y8, G2D_Y8, G2D_Y8) && g_op(s, KFN_F2_MUL, ay, az, G2D_YZ) &&
         t_sub(s, 2, G2D_S, G2D_X3, G2D_T) && g_op(s, KFN_F2_MUL, G2D_MM, G2D_T, G2D_T) &&
         t_sub(s, 2, G2D_T, G2D_Y8, t_fe(T_OUT3, 2)) && t_add(s, 2, G2D_YZ, G2D_YZ, t_fe(T_OUT3, 4)) &&
         t_copy(s, 2, G2D_X3, T_OUT3) && put_byte(s, OP_END);
}

/* g2_madd (md, a, b, o): eval.c 2919-2957, the 3 early exits as g_if
   blocks; the inner one calls g2_dbl (a, o). o can be a. */
static int part_g2_madd(Sink *s, const void *arg) {
  const uint32_t ay = t_fe(T_X, 2);
  const uint32_t az = t_fe(T_X, 4);
  const uint32_t by = t_fe(T_Y, 2);
  (void)arg;
  return put_uleb(s, 0) && t_or(s, 4, T_Y) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_copy(s, 6, T_X, T_OUT4) &&
         put_byte(s, OP_RETURN) && put_byte(s, OP_END) && t_or(s, 2, az) && put_byte(s, OP_I64_EQZ) && g_if(s) &&
         t_copy(s, 2, T_Y, T_OUT4) && t_copy(s, 2, by, t_fe(T_OUT4, 2)) && t_one(s, 2, t_fe(T_OUT4, 4)) &&
         put_byte(s, OP_RETURN) && put_byte(s, OP_END) && g_op(s, KFN_F2_MUL, az, az, G2M_ZZ) &&
         g_op(s, KFN_F2_MUL, T_Y, G2M_ZZ, G2M_H) && t_sub(s, 2, G2M_H, T_X, G2M_H) &&
         g_op(s, KFN_F2_MUL, by, G2M_ZZ, G2M_R) && g_op(s, KFN_F2_MUL, G2M_R, az, G2M_R) &&
         t_sub(s, 2, G2M_R, ay, G2M_R) && t_or(s, 2, G2M_H) && put_byte(s, OP_I64_EQZ) && g_if(s) &&
         t_or(s, 2, G2M_R) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_op3(s, KFN_G2_DBL, T_X, T_OUT4) &&
         put_byte(s, OP_RETURN) && put_byte(s, OP_END) && t_zero(s, 6, T_OUT4) && put_byte(s, OP_RETURN) &&
         put_byte(s, OP_END) && g_op(s, KFN_F2_MUL, G2M_H, G2M_H, G2M_HH) &&
         g_op(s, KFN_F2_MUL, G2M_H, G2M_HH, G2M_HHH) && g_op(s, KFN_F2_MUL, T_X, G2M_HH, G2M_V) &&
         g_op(s, KFN_F2_MUL, G2M_R, G2M_R, G2M_T) && t_sub(s, 2, G2M_T, G2M_HHH, G2M_T) &&
         t_sub(s, 2, G2M_T, G2M_V, G2M_T) && t_sub(s, 2, G2M_T, G2M_V, G2M_X3) &&
         t_sub(s, 2, G2M_V, G2M_X3, G2M_T) && g_op(s, KFN_F2_MUL, G2M_R, G2M_T, G2M_T) &&
         g_op(s, KFN_F2_MUL, ay, G2M_HHH, G2M_U) && t_sub(s, 2, G2M_T, G2M_U, t_fe(T_OUT4, 2)) &&
         g_op(s, KFN_F2_MUL, az, G2M_H, t_fe(T_OUT4, 4)) && t_copy(s, 2, G2M_X3, T_OUT4) && put_byte(s, OP_END);
}

/* g1_valid (md, p, out): eval.c 2965-2973; word 0 of out := 1 (valid) or
   0. */
static int part_g1_valid(Sink *s, const void *arg) {
  const uint32_t py = t_fe(T_X, 1);
  (void)arg;
  return put_uleb(s, 0) && t_or(s, 2, T_X) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_ret(s, T_OUT3, 1) &&
         put_byte(s, OP_END) && t_below_or_ret(s, T_X, T_OUT3) && t_below_or_ret(s, py, T_OUT3) &&
         g_op(s, KFN_MUL, py, py, G1V_L) && g_op(s, KFN_MUL, T_X, T_X, G1V_R) && g_op(s, KFN_MUL, G1V_R, T_X, G1V_R) &&
         g_op(s, KFN_ADD, G1V_R, PC_THREE, G1V_R) && t_res_pre(s, T_OUT3) && t_diff(s, 1, G1V_L, G1V_R) &&
         t_res_post(s) && put_byte(s, OP_END);
}

/* g2_valid (md, q, out): eval.c 2983-3002; the loop over BN_R_RAW (256
   bits) unrolled on the constant bits. if (!f2_same (l, r)) is 0 <u the
   t_diff OR. */
static int part_g2_valid(Sink *s, const void *arg) {
  const uint32_t qy = t_fe(T_X, 2);
  uint32_t i;
  int ok = put_uleb(s, 0) && t_or(s, 4, T_X) && put_byte(s, OP_I64_EQZ) && g_if(s) && t_ret(s, T_OUT3, 1) &&
           put_byte(s, OP_END);
  (void)arg;
  for (i = 0; i < 4u && ok; i++) ok = t_below_or_ret(s, t_fe(T_X, i), T_OUT3);
  ok = ok && g_op(s, KFN_F2_MUL, qy, qy, G2V_L) && g_op(s, KFN_F2_MUL, T_X, T_X, G2V_R) &&
       g_op(s, KFN_F2_MUL, G2V_R, T_X, G2V_R) && t_copy(s, 2, PC_BT, G2V_ACC) &&
       t_add(s, 2, G2V_R, G2V_ACC, G2V_R) && i64_const(s, 0) && t_diff(s, 2, G2V_L, G2V_R) &&
       put_byte(s, OP_I64_LT_U) && g_if(s) && t_ret(s, T_OUT3, 0) && put_byte(s, OP_END) &&
       t_zero(s, 6, G2V_ACC);
  for (i = 256u; i > 0u && ok; i--)
    ok = t_op3(s, KFN_G2_DBL, G2V_ACC, G2V_ACC) && (!t_bit(PE_R, i - 1u) || g_op(s, KFN_G2_MADD, G2V_ACC, T_X, G2V_ACC));
  return ok && t_res_pre(s, T_OUT3) && t_or(s, 2, t_fe(G2V_ACC, 4)) && t_res_post(s) && put_byte(s, OP_END);
}

/* S9b u3b W1c: final_exp (md, x, t): eval.c 2702-2738, the same F12 calls
   on the same operands in the same order (the C in-place semantics: t is
   written only by the last f12_mul). The 18 F12 temporaries in its region
   after P_CURVE_END. */
enum {
  FX_T0 = P_CURVE_END, FX_T1 = FX_T0 + 12, FX_T2 = FX_T1 + 12, FX_FP = FX_T2 + 12, FX_FP2 = FX_FP + 12,
  FX_FP3 = FX_FP2 + 12, FX_FU = FX_FP3 + 12, FX_FU2 = FX_FU + 12, FX_FU3 = FX_FU2 + 12, FX_FU2P = FX_FU3 + 12,
  FX_FU3P = FX_FU2P + 12, FX_Y0 = FX_FU3P + 12, FX_Y1 = FX_Y0 + 12, FX_Y2 = FX_Y1 + 12, FX_Y3 = FX_Y2 + 12,
  FX_Y4 = FX_Y3 + 12, FX_Y5 = FX_Y4 + 12, FX_Y6 = FX_Y5 + 12,
  P_FINAL_END = FX_Y6 + 12 /* 499 */
};

static int part_final_exp(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 0) && t_op3(s, KFN_F12_CONJ, T_X, FX_T1) && t_op3(s, KFN_F12_INV, T_X, FX_T2) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_T2, FX_T1) && t_op3(s, KFN_F12_FROB2, FX_T1, FX_T2) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_T2, FX_T1) && t_op3(s, KFN_F12_FROB, FX_T1, FX_FP) &&
         t_op3(s, KFN_F12_FROB2, FX_T1, FX_FP2) && t_op3(s, KFN_F12_FROB, FX_FP2, FX_FP3) &&
         t_op3(s, KFN_F12_POW, FX_T1, FX_FU) && t_op3(s, KFN_F12_POW, FX_FU, FX_FU2) &&
         t_op3(s, KFN_F12_POW, FX_FU2, FX_FU3) && t_op3(s, KFN_F12_FROB, FX_FU, FX_Y3) &&
         t_op3(s, KFN_F12_FROB, FX_FU2, FX_FU2P) && t_op3(s, KFN_F12_FROB, FX_FU3, FX_FU3P) &&
         t_op3(s, KFN_F12_FROB2, FX_FU2, FX_Y2) && g_op(s, KFN_F12_MUL, FX_FP, FX_FP2, FX_Y0) &&
         g_op(s, KFN_F12_MUL, FX_Y0, FX_FP3, FX_Y0) && t_op3(s, KFN_F12_CONJ, FX_T1, FX_Y1) &&
         t_op3(s, KFN_F12_CONJ, FX_FU2, FX_Y5) && t_op3(s, KFN_F12_CONJ, FX_Y3, FX_Y3) &&
         g_op(s, KFN_F12_MUL, FX_FU, FX_FU2P, FX_Y4) && t_op3(s, KFN_F12_CONJ, FX_Y4, FX_Y4) &&
         g_op(s, KFN_F12_MUL, FX_FU3, FX_FU3P, FX_Y6) && t_op3(s, KFN_F12_CONJ, FX_Y6, FX_Y6) &&
         g_op(s, KFN_F12_MUL, FX_Y6, FX_Y6, FX_T0) && g_op(s, KFN_F12_MUL, FX_T0, FX_Y4, FX_T0) &&
         g_op(s, KFN_F12_MUL, FX_T0, FX_Y5, FX_T0) && g_op(s, KFN_F12_MUL, FX_Y3, FX_Y5, FX_T1) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_T0, FX_T1) && g_op(s, KFN_F12_MUL, FX_T0, FX_Y2, FX_T0) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_T1, FX_T1) && g_op(s, KFN_F12_MUL, FX_T1, FX_T0, FX_T1) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_T1, FX_T1) && g_op(s, KFN_F12_MUL, FX_T1, FX_Y1, FX_T0) &&
         g_op(s, KFN_F12_MUL, FX_T1, FX_Y0, FX_T1) && g_op(s, KFN_F12_MUL, FX_T0, FX_T0, FX_T0) &&
         g_op(s, KFN_F12_MUL, FX_T0, FX_T1, T_OUT3) && put_byte(s, OP_END);
}

/* Kernel pairCheckC (md, ps, out): pair_check_c (eval.c 3078-3103) without
   the spend (the count walk 3084-3090 is only for the spend). The locals
   after the parameters: x (the PairList node), a, b and c (the addresses of
   pair_read). The kernel region (PK_*) after P_FINAL_END: acc, f, p (px,
   py), q (a G2A) and the valid word v. Word 1 of out := 0 first; each
   return writes word 0 (0 = inl, 1 = inr). */
enum { PP_MD, PP_PS, PP_OUT, PP_X, PP_A, PP_B, PP_C, PP_END };
enum {
  PK_ACC = P_FINAL_END, PK_F = PK_ACC + 12, PK_P = PK_F + 12, PK_Q = PK_P + 2, PK_V = PK_Q + 4,
  P_PAIR_END = PK_V + 1 /* 530 */
};

/* BN_P and BN_N0 of eval.c (the md guard, Q-S9b-u3b-4). */
static const uint32_t pair_p[8] = {0xd87cfd47u, 0x3c208c16u, 0x6871ca8du, 0x97816a91u,
                                   0x8181585du, 0xb85045b6u, 0xe131a029u, 0x30644e72u};
#define PAIR_N0 0xe4866389u

/* Local L := word W of the block at the address in local A. */
static int t_ld(Sink *s, uint32_t a, uint32_t w, uint32_t l) {
  return lget(s, a) && put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, w) && lset(s, l);
}

/* Block O := the limbs of the Fe at word W of the block at local A, each
   modulo 2^32 (fe_limbs); local c holds the Fe address. */
static int t_rd(Sink *s, uint32_t a, uint32_t w, uint32_t o) {
  return t_ld(s, a, w, PP_C) && g_copy(s, G_AT(PP_C, 1), o);
}

/* pair_read (eval.c 3042-3054) of the node x (plPair p q next): p := (px,
   py) of the Pt1 at word 1, q := (x.a, x.b, y.a, y.b) of the Pt2 at word
   2. */
static int t_pair_read(Sink *s) {
  return t_ld(s, PP_X, 1, PP_A) && t_rd(s, PP_A, 1, PK_P) && t_rd(s, PP_A, 2, PK_P + 1) && t_ld(s, PP_X, 2, PP_A) &&
         t_ld(s, PP_A, 1, PP_B) && t_rd(s, PP_B, 1, PK_Q) && t_rd(s, PP_B, 2, PK_Q + 1) && t_ld(s, PP_A, 2, PP_B) &&
         t_rd(s, PP_B, 1, PK_Q + 2) && t_rd(s, PP_B, 2, PK_Q + 3);
}

/* Push (i64) the OR of the limb XORs of word 2 of md against BN_N0 and of
   the modulus of md against BN_P: 0 when md is the BN254 base field
   (eval.c 3080). */
static int t_md_diff(Sink *s) {
  uint32_t j;
  int ok = limb(s, PP_MD, 2) && i64_const(s, PAIR_N0) && put_byte(s, OP_I64_XOR);
  for (j = 0; j < 8u && ok; j++)
    ok = t_mlimb(s, j) && i64_const(s, pair_p[j]) && put_byte(s, OP_I64_XOR) && put_byte(s, OP_I64_OR);
  return ok;
}

/* The body: the constant blocks; word 1 of out := 0; the md guard (a
   mismatch returns inl); acc := f12_one; the run walk while the tag of x
   is not 0 (plEnd), as the C (no bound): pair_read, g1_valid, g2_valid (a
   0 returns inl), the infinity skip (miller and the acc f12_mul only when
   p and q are not 0), x := next; then final_exp (acc, f) and f12_is_one
   (f): Fe 0 the same as PC_ONE and Fe 1 to 11 zero. */
static int part_k_pair_check(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 1) && put_uleb(s, PP_END - PP_X) && put_byte(s, TYPE_I64) && p_consts(s) && lget(s, PP_OUT) &&
         put_byte(s, OP_I32_WRAP_I64) && i64_const(s, 0) && memarg(s, OP_I64_STORE, 1) && i64_const(s, 0) &&
         t_md_diff(s) && put_byte(s, OP_I64_LT_U) && g_if(s) && t_ret(s, T_OUT3, 0) && put_byte(s, OP_END) &&
         t_one(s, 12, PK_ACC) && lget(s, PP_PS) && lset(s, PP_X) && put_byte(s, OP_BLOCK) &&
         put_byte(s, TYPE_EMPTY) && put_byte(s, OP_LOOP) && put_byte(s, TYPE_EMPTY) && lget(s, PP_X) &&
         put_byte(s, OP_I32_WRAP_I64) && memarg(s, OP_I64_LOAD, 0) && put_byte(s, OP_I64_EQZ) &&
         op2(s, OP_BR_IF, 1) && t_pair_read(s) && t_op3(s, KFN_G1_VALID, PK_P, PK_V) && t_limb(s, PK_V, 0) &&
         put_byte(s, OP_I64_EQZ) && g_if(s) && t_ret(s, T_OUT3, 0) && put_byte(s, OP_END) &&
         t_op3(s, KFN_G2_VALID, PK_Q, PK_V) && t_limb(s, PK_V, 0) && put_byte(s, OP_I64_EQZ) && g_if(s) &&
         t_ret(s, T_OUT3, 0) && put_byte(s, OP_END) && i64_const(s, 0) && i64_const(s, 0) && t_or(s, 2, PK_P) &&
         t_or(s, 4, PK_Q) && put_byte(s, OP_I64_EQZ) && put_byte(s, OP_SELECT) && put_byte(s, OP_I64_LT_U) &&
         g_if(s) && g_op(s, KFN_MILLER, PK_P, PK_Q, PK_F) && g_op(s, KFN_F12_MUL, PK_ACC, PK_F, PK_ACC) &&
         put_byte(s, OP_END) && t_ld(s, PP_X, 3, PP_X) && op2(s, OP_BR, 0) && put_byte(s, OP_END) &&
         put_byte(s, OP_END) && t_op3(s, KFN_FINAL_EXP, PK_ACC, PK_F) && t_res_pre(s, T_OUT3) &&
         t_diff(s, 1, PK_F, PC_ONE) && t_or(s, 11, t_fe(PK_F, 1)) && put_byte(s, OP_I64_OR) && t_res_post(s) &&
         put_byte(s, OP_END);
}

/* Types 1 + the entry count + T, T < KERNEL_TYPES: (i64 x kernel_arity[T])
   -> (). */
static int kernel_type(Sink *s) {
  uint32_t t;
  uint32_t k;
  int ok = 1;
  for (t = 0; t < (uint32_t)KERNEL_TYPES && ok; t++) {
    ok = put_byte(s, TYPE_FUNC) && put_uleb(s, kernel_arity[t]);
    for (k = 0; k < kernel_arity[t] && ok; k++) ok = put_byte(s, TYPE_I64);
    ok = ok && put_uleb(s, 0);
  }
  return ok;
}

/* The code of the first N kernel functions, in the KFN order. */
static int kernel_code(Sink *s, uint32_t n) {
  static const Part parts[KERNEL_FUNCS_PAIR] = {part_k_fe_mul, part_k_keccak_f, part_k_poseidon_perm, part_k_pt_mul,
                                                part_fe_mul,   part_fe_add,     part_fe_sub,          part_g1_dbl,
                                                part_g1_madd,  part_k_pair_check, part_f2_mul, part_f2_xi,
                                                part_f2_inv,   part_f6_mul,   part_f6_mul_v, part_f6_inv,
                                                part_f12_mul,  part_f12_conj, part_f12_inv, part_f12_frob,
                                                part_f12_frob2, part_f12_pow, part_miller_dbl, part_miller_add,
                                                part_miller,   part_g2_dbl,   part_g2_madd,  part_g1_valid,
                                                part_g2_valid, part_final_exp};
  size_t i;
  int ok = 1;
  for (i = 0; i < (size_t)n && ok; i++) ok = sized(s, parts[i], NULL);
  return ok;
}

static int part_types(Sink *s, const void *arg) {
  const IrProgram *prog = arg;
  size_t i;
  size_t k;
  int ok = put_uleb(s, 1u + prog->func_count + (prog_kernel(prog) ? (unsigned)KERNEL_TYPES : 0u)) &&
           put_byte(s, TYPE_FUNC) && put_uleb(s, 1) && put_byte(s, TYPE_I32) &&
           put_uleb(s, 1) && put_byte(s, TYPE_I64);
  for (i = 0; i < prog->func_count && ok; i++) {
    ok = put_byte(s, TYPE_FUNC) && put_uleb(s, wasm_params(&prog->funcs[i]));
    for (k = 0; k < wasm_params(&prog->funcs[i]) && ok; k++) ok = put_byte(s, TYPE_I64);
    ok = ok && put_uleb(s, 1) && put_byte(s, TYPE_I64);
  }
  return ok && (!prog_kernel(prog) || kernel_type(s));
}

static int part_functions(Sink *s, const void *arg) {
  const IrProgram *prog = arg;
  size_t i;
  int kernel = prog_kernel(prog);
  int ok = put_uleb(s, 1u + prog->func_count + (kernel ? kernel_funcs(prog) : 0u));
  for (i = 0; i <= prog->func_count && ok; i++) ok = put_uleb(s, i);
  /* S9b u3a: kernel function K has type 1 + the entry count + kernel_type_of (K). */
  for (i = 0; kernel && i < (size_t)kernel_funcs(prog) && ok; i++)
    ok = put_uleb(s, 1u + prog->func_count + kernel_type_of((uint32_t)i));
  return ok;
}

/* The largest heap bound of an entry of PROG, 0 with no entry. S9a: the heap
   of a host-form entry starts at its heap base. */
static uint64_t module_heap_top(const IrProgram *prog) {
  uint64_t bytes = 0;
  uint64_t top;
  size_t i;
  for (i = 0; i < prog->func_count; i++) {
    top = prog->funcs[i].heap_base + 8u * prog->funcs[i].heap_words;
    bytes = top > bytes ? top : bytes;
  }
  return bytes;
}

/* One memory: minimum = maximum = the pages of the largest heap bound of an
   entry, at least 1. */
static int part_memory(Sink *s, const void *arg) {
  const IrProgram *prog = arg;
  uint64_t bytes = module_heap_top(prog);
  uint64_t pages;
  /* S9b u3a (Q-S9b-u3a-1 (a)): a module with a kernel adds the scratch area
     of KERNEL_SCRATCH_BYTES at the largest heap top rounded up to 8. */
  /* S9b u3b (Q-S9b-u3b-1): 65536 bytes in a module with the pairing kernel. */
  bytes = prog_kernel(prog) ? scratch_base(bytes) + kernel_scratch_bytes(prog) : bytes;
  pages = (bytes + WASM_PAGE_BYTES - 1u) / WASM_PAGE_BYTES;
  pages = pages == 0 ? 1u : pages;
  return put_uleb(s, 1) && put_byte(s, 1) && put_uleb(s, pages) && put_uleb(s, pages);
}

static int part_global(Sink *s, const void *arg) {
  (void)arg;
  return put_uleb(s, 1) && put_byte(s, TYPE_I64) && put_byte(s, 1) && i64_const(s, 0) && put_byte(s, OP_END);
}

static int part_exports(Sink *s, const void *arg) {
  const IrProgram *prog = arg;
  size_t i;
  int host = 0;
  int ok;
  /* S9a (Q-S9-1): a module with a host-form entry exports memory 0 as
     "memory". Each other module keeps its old bytes. */
  /* S9c u1a: an image entry is a host-form entry. */
  for (i = 0; i < prog->func_count; i++)
    host = host || prog->funcs[i].out_words != 0u || prog->funcs[i].image_words != 0u;
  ok = put_uleb(s, prog->func_count + (host ? 1u : 0u));
  for (i = 0; i < prog->func_count && ok; i++) {
    ok = put_name(s, prog->funcs[i].name) && put_byte(s, 0) && put_uleb(s, 1u + i);
  }
  return ok && (!host || (put_name(s, "memory") && put_byte(s, 2) && put_uleb(s, 0)));
}

static int part_code(Sink *s, const void *arg) {
  const IrProgram *prog = arg;
  size_t i;
  int kernel = prog_kernel(prog);
  int ok = put_uleb(s, 1u + prog->func_count + (kernel ? kernel_funcs(prog) : 0u)) && sized(s, part_alloc, NULL);
  for (i = 0; i < prog->func_count && ok; i++) ok = sized(s, part_entry, &prog->funcs[i]);
  return ok && (!kernel || kernel_code(s, kernel_funcs(prog)));
}

int target_abi_line(const IrFunc *fn, FILE *out, FILE *err) {
  (void)err;
  fprintf(out, "%s\n", fn->name);
  return 1;
}

/* Both parts are the module bytes. */
int target_write(const IrProgram *prog, TargetPart part, FILE *out, FILE *err) {
  static const unsigned char header[8] = {0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00};
  Sink s = {out, 0, err, 1u + (uint32_t)prog->func_count, scratch_base(module_heap_top(prog)), NULL, 0, 0, NULL};
  size_t i;
  int ok = 1;
  (void)part;
  for (i = 0; i < sizeof header && ok; i++) ok = put_byte(&s, header[i]);
  ok = ok && section(&s, SECTION_TYPE, part_types, prog) && section(&s, SECTION_FUNCTION, part_functions, prog) &&
       section(&s, SECTION_MEMORY, part_memory, prog) && section(&s, SECTION_GLOBAL, part_global, NULL) &&
       section(&s, SECTION_EXPORT, part_exports, prog) && section(&s, SECTION_CODE, part_code, prog);
  if (!ok && ferror(out)) fputs("langc: IO: -: cannot write the wasm module\n", err);
  return ok;
}
