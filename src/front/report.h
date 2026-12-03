/* The JSON report of `langc report` (S11, T5). See docs/REPORT-JSON.md. */
#ifndef GAVEL_FRONT_REPORT_H
#define GAVEL_FRONT_REPORT_H

#include <stdio.h>

#include "front/core.h"

/* Writes the report of the checked program on M to FILE: JSON Lines, each
   line one object in its RFC 8785 (JCS) form, then '\n'. Each line has
   "gavel":1 and "kind". All records are collected (and replay evaluated)
   before the first byte is written. Returns 1, or 0 after a diagnostic. */
int report_program(Machine *m, FILE *file);

#endif
