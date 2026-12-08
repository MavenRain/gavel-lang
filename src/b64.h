/* Strict RFC 4648 Base64 for the x402 headers of `langc serve` (S18,
   Q-S18-5 (a); port of rampart-lang a14f8ef src/b64.h). Standard alphabet
   ('+' and '/') with '=' padding. No line breaks and no URL-safe bytes. */
#ifndef GAVEL_B64_H
#define GAVEL_B64_H

#include <stddef.h>

/* Gives the byte count of the Base64 text of N bytes, without a NUL. */
size_t b64_encoded_len(size_t n);
/* Gives the largest byte count that N bytes of Base64 text can decode to. */
size_t b64_decoded_max(size_t n);
/* Writes the Base64 text of the N bytes at SRC to DST and adds a NUL.
   Returns 1, or 0 when CAP is less than b64_encoded_len(N) + 1. */
int b64_encode(const unsigned char *src, size_t n, char *dst, size_t cap);
/* Decodes the N bytes of Base64 text at SRC to DST and sets *OUT_LEN.
   Returns 0 and writes no length when N is not a multiple of 4, a byte is
   not in the alphabet, the padding is not 0, 1 or 2 '=' bytes at the end,
   the unused bits of the last symbol are not 0, or the result does not fit
   in CAP bytes. It adds no NUL. */
int b64_decode(const char *src, size_t n, unsigned char *dst, size_t cap, size_t *out_len);

#endif
