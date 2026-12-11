/* SHA-256 (FIPS 180-4) for test/tokcount.c (S21, Q-S21-3 (a)).
   Test-only port of rampart-lang 4b6d8c3 src/sha256.h. */
#ifndef TEST_SHA256_H
#define TEST_SHA256_H
#include <stddef.h>
#include <stdint.h>

void sha256(const unsigned char *data, size_t size, unsigned char digest[32]);
/* The round constants K (section 4.2.2) and the initial hash H(0) (section
   5.3.3). */
extern const uint32_t sha256_round_constant[64];
extern const uint32_t sha256_initial_hash[8];
#endif
