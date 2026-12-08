/* Static PLAN section 4 (base names) and section 6 (law rows) tables (S17).
   No domain load here so build/fronttool links this file standalone. */
#ifndef GAVEL_FRONT_PLANTAB_H
#define GAVEL_FRONT_PLANTAB_H

#include <stddef.h>

typedef enum {
  LAW_DISCHARGED,
  LAW_ASSUMED,
  LAW_AT_TARGET,
  LAW_EXTERNAL
} LawKind;

typedef struct {
  const char *id;
  const char *statement;
  LawKind kind;
  const char *kind_text;
  const char *how;
  const char *const *proofs; /* NULL-terminated domain decl names; NULL unless LAW_DISCHARGED */
} LawRow;

typedef enum {
  BASE_TYPE,
  BASE_OP
} BaseSort;

typedef struct {
  const char *name;
  BaseSort sort;
} BaseRow;

size_t law_count(void);
const LawRow *law_row(size_t index);
const LawRow *law_find(const char *id);

size_t base_count(void);
const BaseRow *base_row(size_t index);

#endif
