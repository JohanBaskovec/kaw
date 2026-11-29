/* SHA-256 (FIPS 180-4), used to identify the user's ROM. */
#include <string.h>
#include "sha256.h"

static const uint32_t K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(uint32_t h[8], const uint8_t *p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  size_t i = 0;
  for (; i + 64 <= len; i += 64) block(h, data + i);
  uint8_t buf[128] = {0};
  size_t rest = len - i;
  memcpy(buf, data + i, rest);
  buf[rest] = 0x80;
  size_t total = (rest + 9 <= 64) ? 64 : 128;
  uint64_t bits = (uint64_t)len * 8;
  for (int k = 0; k < 8; k++) buf[total - 1 - k] = (uint8_t)(bits >> (8 * k));
  block(h, buf);
  if (total == 128) block(h, buf + 64);
  for (int k = 0; k < 8; k++) {
    out[k * 4] = h[k] >> 24; out[k * 4 + 1] = h[k] >> 16; out[k * 4 + 2] = h[k] >> 8; out[k * 4 + 3] = h[k];
  }
}

/* King Arthur's World (USA) v1.0, unheadered (see docs/ROM.md) */
static const char *const KAW_USA_SHA256 = "aca9eb59d6783e2cae3787c69053888fea98f5dfe4c8af8b5a6360e0afb3b5d7";

KawRomCheck kaw_check_rom(const uint8_t *data, size_t len) {
  if (len % 1024 == 512) { data += 512; len -= 512; }
  uint8_t d[32];
  char hex[65];
  sha256(data, len, d);
  for (int i = 0; i < 32; i++) {
    static const char digits[] = "0123456789abcdef";
    hex[i * 2] = digits[d[i] >> 4];
    hex[i * 2 + 1] = digits[d[i] & 15];
  }
  hex[64] = 0;
  if (strcmp(hex, KAW_USA_SHA256) == 0) return KAW_ROM_OK;
  /* a different dump of something with this game's internal title */
  if (len >= 0x8000 && memcmp(data + 0x7FC0, "King Arthurs World", 18) == 0) return KAW_ROM_OTHER_VERSION;
  return KAW_ROM_WRONG_GAME;
}

const char *kaw_rom_message(KawRomCheck c) {
  switch (c) {
  case KAW_ROM_OK: return "OK";
  case KAW_ROM_OTHER_VERSION:
    return "This is King Arthur's World, but not the supported version. "
           "Please use the North American (USA) v1.0 ROM, unmodified.";
  default:
    return "This file isn't the King Arthur's World (USA) ROM.";
  }
}
