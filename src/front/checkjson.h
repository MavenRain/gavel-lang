/* The JSON output of `langc check --json` (S16, A2). See docs/CHECK-JSON.md. */
#ifndef GAVEL_FRONT_CHECKJSON_H
#define GAVEL_FRONT_CHECKJSON_H

#include <stdio.h>

#include "front/base.h"
#include "front/check.h"

/* Writes one RFC 8785 (JCS) JSON object followed by '\n' to FILE.
   When DIAG is non-NULL and DIAG->set is 1, writes a 1-element diagnostics
   array; otherwise writes an empty diagnostics array. PATH is the CLI path
   used in `span.file`. Any arena, JSON or write failure is recorded in
   OUT_DIAG and returns 0; otherwise returns 1. */
int check_json_write(Arena *arena, FILE *file, const char *path,
                     const Diag *diag, const CheckProgress *progress,
                     Diag *out_diag);

#endif
