/* The JSON report of `langc report` (S11, T5). See docs/REPORT-JSON.md. */
#ifndef GAVEL_FRONT_REPORT_H
#define GAVEL_FRONT_REPORT_H

#include <stdint.h>
#include <stdio.h>

#include "front/core.h"

/* A decoded closed Params definition from the checked program. */
typedef struct {
  const char *name;
  const char *rule;
  int64_t reserve;
  int64_t n;
  int64_t t;
  int64_t f;
  int64_t ta;
  int64_t slot;
  int64_t stamp_end;
  int64_t release;
} ParamsRec;

/* Collects all closed program Params definitions in def order into an arena
   array on M. Non-program defs and defs that do not decode are skipped.
   Returns 1, or 0 after a diagnostic. */
int report_params(Machine *m, ParamsRec **out, uint32_t *count);

/* Writes the report of the checked program on M to FILE: JSON Lines, each
   line one object in its RFC 8785 (JCS) form, then '\n'. Each line has
   "gavel":1 and "kind". All records are collected (and replay evaluated)
   before the first byte is written. Returns 1, or 0 after a diagnostic. */
int report_program(Machine *m, FILE *file);

#endif
