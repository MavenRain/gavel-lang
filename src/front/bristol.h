/* The T4 Bristol Fashion Boolean circuit export of `langc bristol` (S14).
   One pure Bristol Fashion text circuit over the Free-XOR WRK gate set
   {AND, XOR, INV} (Q-S14-1 (a), Q-S14-2 (a), Q-S14-3 (a)).
   See docs/PLAN.md sec 8.2.

   Auction (--kind auction): M inputs of W + 1 bits each (live, then the bid
   LSB-first, the T3 wire order), 3 outputs: sale (1 bit), winner
   (clog2(M) bits LSB-first, lowest index wins ties, 0 on noSale), price
   (W bits LSB-first, 0 on noSale).
   Tally (--kind tally): n inputs of 1 bit each (vote[i] of member i),
   1 output: accepted = (sum of the votes >= ta), the guest `authorize`.

   Wire IDs are strictly topological: gate g defines wire inputs + g, and the
   outputs are the last wires. */
#ifndef GAVEL_FRONT_BRISTOL_H
#define GAVEL_FRONT_BRISTOL_H

#include <stdint.h>
#include <stdio.h>

#include "front/core.h"

#define BRISTOL_GATE_MAX 65536u
#define BRISTOL_BIDS_MIN 2u
#define BRISTOL_BIDS_MAX 1024u
#define BRISTOL_BIDS_DEF 8u
#define BRISTOL_BITS_MIN 1u
#define BRISTOL_BITS_MAX 64u
#define BRISTOL_BITS_DEF 16u
#define BRISTOL_IDX_BITS_MAX 10u
#define BRISTOL_MEMBERS_MIN 1u
#define BRISTOL_MEMBERS_MAX 1024u
#define BRISTOL_TALLY_BITS_MAX 11u

#define BRISTOL_NONE 0xFFFFFFFDu
#define BRISTOL_K0 0xFFFFFFFEu
#define BRISTOL_K1 0xFFFFFFFFu

typedef enum {
  BRISTOL_AUCTION = 0,
  BRISTOL_TALLY = 1
} BristolKind;

typedef enum {
  BRISTOL_AND = 0,
  BRISTOL_XOR = 1,
  BRISTOL_INV = 2
} BristolOp;

typedef struct {
  BristolOp op;
  uint32_t a;
  uint32_t b;
} BristolGate;

/* Selects one closed Params definition of M (PARAMS_NAME, or the only one
   when PARAMS_NAME is NULL), builds and validates the KIND circuit, then
   writes it to FILE as Bristol Fashion text. All refusals (REFUSE_BRISTOL)
   happen before the first byte is written. Returns 1, or 0 after a
   diagnostic. */
int report_bristol(Machine *m, BristolKind kind, const char *params_name,
                   uint32_t bids, uint32_t bid_bits, FILE *file);

#endif
