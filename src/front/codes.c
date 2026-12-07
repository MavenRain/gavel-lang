#include "front/codes.h"

#include <string.h>

typedef struct {
  const char *code;
  const char *fix;
} CodeRow;

/* Sorted by code name in byte order: code_fix does a binary search. */
static const CodeRow ROWS[] = {
  {"BLOCK_ORDER", "In a header, name only the earlier sorts of the block, or move the sort up in the block."},
  {"CHECK_DEPTH", "Divide the term into smaller definitions to decrease its nesting depth."},
  {"DOMAIN_FAMILY", "Give the recursive field the family type at the parameters of its own family."},
  {"EVAL_ARGS", "Give the operation an argument of the kind that the message names."},
  {"EVAL_DEPTH", "Decrease the nesting of the computation, or divide it into smaller definitions."},
  {"EVAL_ENTRY", "Make sure that the entry is a closed term that computes a number."},
  {"EVAL_FUEL", "Decrease the size of the computation. The evaluator has a fixed step limit."},
  {"EVAL_PRINT", "Use a term whose normal form has source syntax."},
  {"FIN_CASE", "Correct the case that the message names so that it checks for that value of Fin."},
  {"FIN_RANGE", "Use a literal that is less than the bound of the Fin type."},
  {"FMT_SIZE", "Decrease the size of the program text."},
  {"GLUE_BINDER", "Write _ for the tube binder of the branch."},
  {"GLUE_BOUNDARY", "Make unglue of the branch equal to the base of glue where the key of the branch holds."},
  {"GLUE_EQUIV", "Make each branch a pack T e with T : Type 0 and e : Equiv T of the base type."},
  {"HCOMP_CAP", "Make the base of hcomp equal to each branch at i0."},
  {"HCOMP_UNIVERSE", "Move the composition to Type 0. A composition in a higher universe is not available."},
  {"HIT_BOUNDARY", "Correct the boundary terms or the fold cases of the path constructor that the message names."},
  {"HIT_INDEX", "Give each boundary term of the path constructor the family type at the index of the constructor."},
  {"INTERNAL", "Report this failure. It is a defect in langc, not in the program."},
  {"INTERVAL_TYPE", "Bind an interval variable only with a path abstraction or a PathP line."},
  {"IO", "Make sure that the input file exists and can be read, and that the output can be written."},
  {"IO_SIZE", "Decrease the size of the input file."},
  {"LEX_CHAR", "Remove or replace the character that the span marks."},
  {"LEX_NAT_RANGE", "Use a Nat literal that is not larger than 2^64 - 1."},
  {"LEX_WORD_RANGE", "Use a Word literal that is not larger than 0xffffffff."},
  {"NAME_UNKNOWN", "Declare the name before its use, or correct its spelling."},
  {"OOM", "Decrease the size of the program, or make more memory available."},
  {"PARSE_DEPTH", "Decrease the nesting of the term, or divide it into smaller definitions."},
  {"PARSE_EXPECT", "Write the expected token at the position that the span marks."},
  {"PATH_END", "Change the path so that its end is the term that the type needs."},
  {"PATH_UIP", "Give an explicit proof that the two ends are equal. No rule of unique identity proofs applies."},
  {"REFUSE_AMOUNT", "On an Amount that is not a literal, use only compare, select, max and second max."},
  {"REFUSE_APPROX", "Rename the item. The words ckks, approx, approximate, float and double are not permitted."},
  {"REFUSE_AXIOM", "Give the definition a proof term. A program cannot declare an axiom."},
  {"REFUSE_BOUND", "Decrease the closed value to 1024 entries or less."},
  {"REFUSE_BRISTOL", "Give one closed Params (or --params NAME) whose values are in the range of the circuit."},
  {"REFUSE_CELL", "Use FreeMon of domain/domain.lang as the cell monad, not a cons-list name."},
  {"REFUSE_CENSOR", "Change the Params so that the G2 field checks: t + f <= n."},
  {"REFUSE_CLOCK", "Use a Height (the log height) for time, and rename the item."},
  {"REFUSE_DATA", "Remove the family declaration. Only domain/domain.lang can declare a family."},
  {"REFUSE_DEADLINE", "Change the Params so that the prOrder field checks: prStampEnd < prRelease."},
  {"REFUSE_DEPTH", "Use a reserve that fits in the --bits width, and keep the circuit at 65536 gates or less."},
  {"REFUSE_ENTRY_RESULT", "Give the entry a result type that has an out form."},
  {"REFUSE_FIXPOINT", "Remove the recursion (a def can use earlier defs only), or make the eaOk field of the amendment check."},
  {"REFUSE_FORK", "Change the Params so that the G3 field checks: n + f < ta + ta."},
  {"REFUSE_FORMER", "Use only the CM and CC type constructors of domain/domain.lang."},
  {"REFUSE_HISTORY_WRITE", "In a definition with State in its type, refer only to names that the history rule checks."},
  {"REFUSE_KIT", "Remove the kit item, or use the kit mode langc --kit."},
  {"REFUSE_LAW", "Give the definition a law type, or remove the law-only name."},
  {"REFUSE_LOWER", "Remove from the entry the item that the Wasm host does not lower."},
  {"REFUSE_MAP", "Use Nat as the key type of the Map."},
  {"REFUSE_NAME", "Use a different name for the item (rule R4)."},
  {"REFUSE_NOIR", "Give each closed Params definition a different Noir name, and keep n and t in the u32 range."},
  {"REFUSE_PARTIAL", "Use a total kit word, not the partial name."},
  {"REFUSE_PEEK", "Do not read a Sealed value in a guest def, and make the opOk field check."},
  {"REFUSE_RUNTIME_CLOSURE", "Apply the function fully, so that no function value stays at run time."},
  {"REFUSE_RUNTIME_TREE", "Change the entry so that the fold over the tree computes before run time."},
  {"REFUSE_SAFETY", "Change the Params so that the G1 field checks: the members are distinct and f < t."},
  {"REFUSE_SIG", "Give the slot the type that the message names."},
  {"REFUSE_STATE", "Correct the state declaration as the message tells you. A program has one state."},
  {"REFUSE_WORD", "Remove the Word type, the Word op or the Word literal. Only domain/domain.lang and langc --kit can use them."},
  {"SYSTEM_COVER", "Add branches so that the join of the keys covers the face that the message names."},
  {"SYSTEM_OVERLAP", "Make the two branches equal where both keys hold."},
  {"TRANSP_LINE", "Make the line of transp constant where the face holds."},
  {"TYPE_ARITY", "Give the number of arguments that the message names."},
  {"TYPE_INFER", "Add a declared type at the position that the message names."},
  {"TYPE_MISMATCH", "Change the term so that it has the expected type, or change the declared type."},
  {"TYPE_NOT_FUNCTION", "Apply only a term that has a function type."},
  {"TYPE_UNIVERSE", "Use a universe level that is not above the largest universe."},
  {"UNGLUE_TYPE", "Apply unglue only to a term of a type Glue A phi sys."},
  {"USAGE", "Correct the command line. The usage line shows the permitted forms."},
};

size_t code_count(void) {
  return sizeof ROWS / sizeof ROWS[0];
}

const char *code_name(size_t index) {
  return index < code_count() ? ROWS[index].code : NULL;
}

const char *code_fix(const char *code) {
  size_t lo = 0;
  size_t hi = code_count();
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    int cmp = strcmp(code, ROWS[mid].code);
    if (cmp == 0) return ROWS[mid].fix;
    if (cmp < 0) hi = mid;
    if (cmp > 0) lo = mid + 1;
  }
  return NULL;
}
