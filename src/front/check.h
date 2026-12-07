/* The type checker, the refusals R1-R4 and the eval command. SHARED by the
   tcc kits. */
#ifndef LANG_FRONT_CHECK_H
#define LANG_FRONT_CHECK_H

#include "front/core.h"

#define ENTRY_PARAMS_MAX 64u /* 16 before sealed-lang S2 (R23): slashUsr takes 19
                                words. 32 before S8a: curveMadd takes 56 words. */

/* An entry: a program definition of type Nat, Flag, or a function of Nat and
   Flag arguments to a Nat or Flag result. S9a: a function of 1 or more
   arguments to a family result is a host-form entry, when the family has
   no parameter, no recursive field, one word for each field, and
   ENTRY_OUT_WORDS_MAX out words or less. */
#define ENTRY_OUT_WORDS_MAX 8u
/* S9b u4a (D1, D2): the largest slot word count of a slot entry: the slot
   bytes fit 32 bits. */
#define ENTRY_SLOT_WORDS_MAX 0x1FFFFFFFu
typedef struct {
  uint32_t param_count;
  int param_flag[ENTRY_PARAMS_MAX];
  int param_word[ENTRY_PARAMS_MAX]; /* S8: the parameter is a Word */
  int param_amount[ENTRY_PARAMS_MAX]; /* S9a: the parameter is an Amount */
  /* S9a (D36): the list family of the parameter plus 1 (0 = not a list).
     The list parameters come after the scalar parameters. */
  uint32_t param_list[ENTRY_PARAMS_MAX];
  uint32_t list_count;
  int result_flag;
  int result_option;
  /* S9b u4a W2 (D4): the result of a slot entry is `Sum Unit Unit`: 1 out
     word, its tag. result_family is then 0. */
  int result_sum;
  /* S9b u4a W2 (D5): the result of a slot entry is `Sum Unit R` (R not Unit,
     DEC-7): inl = the status 2 with no out word, inr = the out form of R.
     The other result fields then tell the form of R. */
  int result_status2;
  /* S9b u4a W2 (DEC-8): the result of a slot entry is a list family: the
     family + 1 (0 = no list result). Out word 0 = the count, and the out-list
     slot after the slots holds the count word, then the element words. */
  uint32_t result_list;
  /* The number of words stored in the out region. Zero for old-form and
     image entries. result_family identifies a family result. */
  uint32_t out_words;
  uint32_t result_family;
  /* S9b u4a (D1, D2): a slot entry has a parameter that is no S9a parameter
     (a record, an enum, a list of records). Each parameter is then a slot:
     param_slots is its slot words, slot_words is their sum, and param_list
     and list_count are 0. An S9a entry has slot 0 and no slot words. */
  int slot;
  uint32_t param_slots[ENTRY_PARAMS_MAX];
  uint32_t slot_words;
  /* S9c u1a (Q-S9c-9 (a), R-img-5): the slot words of an image result, 0 =
     no image. For an image, out_words is 0 and result_family is its family. */
  uint32_t image_words;
  /* S9c u1b (O-s1-1 (a), R-ref-1, Q-S9c-12 (a), the narrow rule): 1 when
     the parameters make a slot entry with a family parameter and the result
     is a Sum or a family that is not a word family, with no out form and no
     image form. entry_of gives 0 then, and the lowering refuses the
     definition. */
  int refused;
} Entry;

/* Checks the domain declarations, then the program, into M. Returns 1, or 0
   after a diagnostic. */
/* The check mode (orbit-lang S3). In guest mode a program declaration
   cannot use a kit item (REFUSE_KIT). Kit mode is the trusted test scope of
   the kit gate (`langc --kit`). */
typedef enum {
  CHECK_GUEST,
  CHECK_KIT
} CheckMode;

/* Law count table from docs/PLAN.md section 6 ("Count at S8b", Q-S11-8 (a),
   Q-S16-4 (a)). Shared by `langc report` and `langc check --json`. */
#define GAVEL_LAWS_TOTAL 31
#define GAVEL_LAWS_DISCHARGED 10
#define GAVEL_LAWS_AT_TARGET 2
#define GAVEL_LAWS_ASSUMED 13
#define GAVEL_LAWS_EXTERNAL 6

/* Progress summary of `check_program_progress` (A2, Q-S16-4 (a)).
   PARSED and TYPED count ORIGIN_PROGRAM declarations (an and-block counts
   each sort; TYPED stops before the first failing declaration). The LAWS_*
   counts are populated once the domain declarations check. */
typedef struct {
  uint32_t parsed;
  uint32_t typed;
  int laws_discharged;
  int laws_assumed;
  int laws_at_target;
  int laws_external;
  int laws_total;
} CheckProgress;

int check_program(Arena *arena, const DeclList *decls, Machine *m, Diag *diag, CheckMode mode);
int check_program_progress(Arena *arena, const DeclList *decls, Machine *m, Diag *diag, CheckMode mode, CheckProgress *progress);
/* Returns 1 when TYPE is the type of an entry. */
int entry_of(Machine *m, const Value *type, Entry *out);

/* S9a (D4): the bound of the list family FAMILY, or 0 (no bound). */
uint32_t family_bound(const Machine *m, uint32_t family);
/* Evaluates the definition NAME on ARGS and prints the result. Returns 0, 1
   after a diagnostic, or 2 after an EVAL_ARGS diagnostic. */
int eval_command(Machine *m, const char *name, char *const *args, int arg_count, FILE *out, FILE *err);

#endif
