/* Strict RFC 4648 Base64 (S18; port of rampart-lang a14f8ef src/b64.c).
   See b64.h. */
#include "b64.h"

#include <stdint.h>

static const char b64_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t b64_encoded_len(size_t n) {
  return (n + 2) / 3 * 4;
}

size_t b64_decoded_max(size_t n) {
  return n / 4 * 3;
}

int b64_encode(const unsigned char *src, size_t n, char *dst, size_t cap) {
  size_t i = 0;
  size_t o = 0;
  if (n > (SIZE_MAX - 1) / 4 * 3 || cap < b64_encoded_len(n) + 1) {
    return 0;
  }
  while (n - i >= 3) {
    unsigned long v = ((unsigned long)src[i] << 16) | ((unsigned long)src[i + 1] << 8) | (unsigned long)src[i + 2];
    dst[o++] = b64_alphabet[(v >> 18) & 63];
    dst[o++] = b64_alphabet[(v >> 12) & 63];
    dst[o++] = b64_alphabet[(v >> 6) & 63];
    dst[o++] = b64_alphabet[v & 63];
    i += 3;
  }
  if (n - i > 0) {
    /* The last group has 1 or 2 bytes and gets 2 or 1 '=' bytes. */
    int two = n - i == 2;
    unsigned long v = ((unsigned long)src[i] << 16) | (two ? (unsigned long)src[i + 1] << 8 : 0UL);
    dst[o++] = b64_alphabet[(v >> 18) & 63];
    dst[o++] = b64_alphabet[(v >> 12) & 63];
    dst[o++] = two ? b64_alphabet[(v >> 6) & 63] : '=';
    dst[o++] = '=';
  }
  dst[o] = '\0';
  return 1;
}

/* symbol_value gives the 6-bit value of the Base64 byte c, or -1 when c is
   not in the alphabet. '=' is not in the alphabet. */
static int symbol_value(char c) {
  if (c >= 'A' && c <= 'Z') {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z') {
    return c - 'a' + 26;
  }
  if (c >= '0' && c <= '9') {
    return c - '0' + 52;
  }
  if (c == '+') {
    return 62;
  }
  return c == '/' ? 63 : -1;
}

int b64_decode(const char *src, size_t n, unsigned char *dst, size_t cap, size_t *out_len) {
  size_t pad = 0;
  size_t body;
  size_t need;
  size_t i;
  size_t o = 0;
  if (n % 4 != 0) {
    return 0;
  }
  if (n > 0 && src[n - 1] == '=') {
    pad = src[n - 2] == '=' ? 2 : 1;
  }
  body = n - pad;
  need = n / 4 * 3 - pad;
  if (need > cap) {
    return 0;
  }
  for (i = 0; i < body; i += 4) {
    int v[4] = {0, 0, 0, 0};
    size_t k;
    size_t have = body - i < 4 ? body - i : 4;
    for (k = 0; k < have; k++) {
      v[k] = symbol_value(src[i + k]);
      if (v[k] < 0) {
        return 0;
      }
    }
    /* A group with padding must have 0 in the bits that it does not use. */
    if ((have == 2 && (v[1] & 15) != 0) || (have == 3 && (v[2] & 3) != 0)) {
      return 0;
    }
    dst[o++] = (unsigned char)((v[0] << 2) | (v[1] >> 4));
    if (have >= 3) {
      dst[o++] = (unsigned char)(((v[1] & 15) << 4) | (v[2] >> 2));
    }
    if (have == 4) {
      dst[o++] = (unsigned char)(((v[2] & 3) << 6) | v[3]);
    }
  }
  *out_len = o;
  return 1;
}
