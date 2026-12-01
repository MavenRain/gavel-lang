/* The first-order IR between the front end and a target. SHARED by the tcc
   kits.

   Each value is one unsigned 64-bit word: a Nat, a Flag (0 or 1), a
   Word (below 2^32, S8), a constructor tag, or a heap address. Locals are numbered from 0. The
   parameters of an entry are locals 0 to param_count - 1. A heap block is a
   run of words. A target sets its own word width in memory (Wasm: 8 bytes,
   EVM: 32 bytes) and resets its bump allocator at each call. An entry has a
   static heap bound (heap_words); the lowering refuses an entry without one.

   Each op is total (S3): no expression traps, and a value has no trap
   flag. ADD and MUL wrap; ADD_CARRY gives 1 on an overflow. A heap block is
   word 0 = the tag, then field K at word 1 + K. */
#ifndef LANG_IR_H
#define LANG_IR_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
  IR_SCALAR_NAT,
  IR_SCALAR_FLAG,
  IR_SCALAR_WORD, /* S8: a Word; the entry keeps the low 32 bits */
  IR_SCALAR_AMOUNT, /* S9a: an Amount; one unsigned i64 word */
  IR_SCALAR_LIST    /* S9a (D37): a host list; no Wasm parameter */
} IrScalar;

typedef enum {
  IR_OP_ADD,       /* the sum modulo 2^64 */
  IR_OP_SUB,       /* truncates at 0 */
  IR_OP_MUL,       /* the product modulo 2^64 */
  IR_OP_EQ,        /* 1 when equal, else 0 */
  IR_OP_LE,        /* 1 when left <= right, else 0 */
  IR_OP_ADD_CARRY, /* 1 when the sum is larger than 2^64 - 1, else 0 */
  IR_OP_DIV,       /* the quotient; the right operand is a NonZero (S3) */
  IR_OP_MOD,       /* the remainder; the right operand is a NonZero (S3) */
  IR_OP_LT,        /* 1 when left < right, else 0 (S8: wLt) */
  /* S8: the Word ops. Each operand of a Word op is below 2^32, and the
     result is below 2^32. A shift count is the right operand modulo 32. */
  IR_OP_W_ADD,     /* the sum modulo 2^32 */
  IR_OP_W_SUB,     /* the difference modulo 2^32 */
  IR_OP_W_MUL,     /* the product modulo 2^32 */
  IR_OP_W_MULHI,   /* the product divided by 2^32 */
  IR_OP_W_AND,     /* the bitwise and */
  IR_OP_W_OR,      /* the bitwise or */
  IR_OP_W_XOR,     /* the bitwise exclusive or */
  IR_OP_W_SHL,     /* left shifted left by the count, modulo 2^32 */
  IR_OP_W_SHR,     /* left shifted right by the count */
  IR_OP_W_ROTL,    /* left rotated left by the count */
  IR_OP_W_ROTR     /* left rotated right by the count */
} IrOp;

typedef enum {
  IR_EXPR_CONST,  /* value */
  IR_EXPR_LOCAL,  /* local */
  IR_EXPR_BINARY, /* op left right */
  IR_EXPR_LOAD    /* word number field of the block at address left */
} IrExprKind;

typedef struct IrExpr IrExpr;
struct IrExpr {
  IrExprKind kind;
  uint64_t value;
  uint32_t local;
  IrOp op;
  uint32_t field;
  const IrExpr *left;
  const IrExpr *right;
};

typedef struct IrStmt IrStmt;

typedef struct {
  const IrStmt *const *items;
  size_t count;
} IrBlock;

typedef enum {
  IR_STMT_SET,    /* local := expr */
  IR_STMT_ALLOC,  /* local := address of a new block; word k := fields[k] */
  IR_STMT_IF,     /* expr != 0: body, else: otherwise */
  IR_STMT_SWITCH, /* run arms[expr]; a value outside 0 to arm_count - 1 runs the last arm */
  IR_STMT_REPEAT, /* counter := expr, then run body counter times */
  IR_STMT_WHILE,  /* counter := expr; run body while counter > 0 and local != 0,
                     counter decreasing by 1 at each run; body sets local */
  IR_STMT_RETURN, /* return expr */
  IR_STMT_STORE,  /* S9a: out word local := expr (the host form) */
  IR_STMT_KERNEL, /* S9b u3a: local := the address of a new result region of
                     IR_KERNEL_WORDS (counter) words, then kernel counter
                     (expr, fields) writes each word of the region */
  IR_STMT_POKE    /* S9b u4a W2 (DEC-8): the word at the byte address expr :=
                     fields[0] (field_count 1) */
} IrStmtKind;

/* S9b u3a (USER ruling Q-S9-4 (a)): the counter of an IR_STMT_KERNEL names
   the C builtin that the kernel computes. The arguments are expr, then the
   fields, in the builtin order: feMulC md a b; keccakFC rcs s;
   poseidonPermC md mx rcs s; S9b u3a2: ptMulC md k p. The result region:
   an Fe is 9 words; a KState is 26 + 25 x 3 = 101 words (Lane i at word 26
   + 3 i); a PsState is 4 + 3 x 9 = 31 words; a Pt1 is 3 + 2 x 9 = 21 words
   (Fe x at word 3, Fe y at word 12). */
/* S9b u3b: IR_KERNEL_PAIR_CHECK = pairCheckC md ps; the result is a Sum
   Unit Unit of 2 words (word 0 = the tag, 0 = inl = no, 1 = inr = yes; word
   1 = 0). */
enum { IR_KERNEL_FE_MUL, IR_KERNEL_KECCAK_F, IR_KERNEL_POSEIDON_PERM, IR_KERNEL_PT_MUL, IR_KERNEL_PAIR_CHECK };
#define IR_KERNEL_WORDS(k)                                                                              \
  ((k) == IR_KERNEL_FE_MUL ? 9u : (k) == IR_KERNEL_KECCAK_F ? 101u : (k) == IR_KERNEL_PT_MUL ? 21u \
   : (k) == IR_KERNEL_PAIR_CHECK                             ? 2u                                    \
                                                             : 31u)

struct IrStmt {
  IrStmtKind kind;
  uint32_t local;
  uint32_t counter;
  const IrExpr *expr;
  const IrExpr *const *fields;
  size_t field_count;
  IrBlock body;
  IrBlock otherwise;
  const IrBlock *arms;
  size_t arm_count;
  int reset;    /* S9b DEC-11b: REPEAT and WHILE: != 0 = local top keeps the
                   heap top (Wasm global 0) before the loop, and each step
                   sets the heap top back to it */
  uint32_t top; /* S9b DEC-11b: that local */
};

/* The largest heap bound: 1 GiB of 8-byte words, the arena limit of langc
   eval. */
#define IR_HEAP_WORDS_MAX ((uint64_t)1 << 27)

/* S9a: the host region. Bytes 0 to 63 of the memory hold the 8 out words of
   a host-form entry: word 0 = the constructor tag of the result, word 1 + K
   = field K, and 0 in each word that the constructor does not use. The
   entry returns the status 0. An old-form entry has no host region. */
#define IR_OUT_WORDS_MAX 8u
#define IR_HOST_HEAP_BASE ((uint64_t)8 * IR_OUT_WORDS_MAX)

/* S9a (D37): the host lists. List J of a host-form entry starts at the byte
   IR_HOST_HEAP_BASE + J * IR_HOST_LIST_BYTES: the count word, then the
   element words (at most IR_HOST_LIST_MAX). The heap starts after the last
   list. */
#define IR_HOST_LIST_MAX 1024u
#define IR_HOST_LIST_BYTES ((uint64_t)8 * (1u + IR_HOST_LIST_MAX))

/* One exported entry. The body block ends in RETURN on each path. */
typedef struct {
  const char *name;
  const IrScalar *params;
  size_t param_count;
  IrScalar result;
  uint32_t local_count; /* includes the parameters */
  IrBlock body;
  uint64_t heap_words; /* the ALLOC words on the longest path (S3) */
  /* out_words is the count of words the entry stores in the out region.
     heap_base is the first byte of the heap. For a host-form entry it
     follows the reserved out region, parameter and result list slots,
     fixed parameter slots and result image, as applicable. */
  uint32_t out_words;
  uint64_t heap_base;
  /* S9c u1a (Q-S9c-9 (a)): the image of an image result is the image_words
     words before heap_base. 0 = no image. */
  uint32_t image_words;
} IrFunc;

typedef struct {
  const IrFunc *funcs;
  size_t func_count;
} IrProgram;

#endif
