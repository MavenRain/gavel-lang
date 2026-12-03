/* The T2 Noir library export of `langc noir` (S12). */
#ifndef GAVEL_FRONT_NOIR_H
#define GAVEL_FRONT_NOIR_H

#include <stdio.h>

#include "front/core.h"

/* Writes the T2 Noir library for the checked program on M to OUT: the
   fixed gavel-lang relations (r_elig, r_outcome, r_share) and, for each
   closed program Params definition P in def order, pub globals RULE_<P>,
   RESERVE_<P>, N_<P> and T_<P> where <P> maps a-z to A-Z, keeps A-Z0-9_
   and turns other characters into '_'. All refusals (REFUSE_NOIR:
   clashing Noir names or committee/threshold values above the u32 range)
   happen before the first byte is written. Returns 1, or 0 after a
   diagnostic. */
int report_noir(Machine *m, FILE *out);

#endif
