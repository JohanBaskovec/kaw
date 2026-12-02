/*
 * The game's decompressor (02:E108, kaw_decompress for the machine) as a
 * plain function on the host: reads the compressed resource from the ROM
 * and writes the output to a buffer. A port of tools/analysis/kawlz.py
 * (byte-exact against the game). The format: a header (size word, 2 bytes
 * unused), a Huffman tree's shape and leaves ($1B1 bytes), then the coded
 * stream: literals and (length, position) pairs into a 4 KB ring.
 */
#include <string.h>
#include "kaw_game.h"
#include "kaw_lz.h"

#define POS_HIGH_TABLE 0x02E28Eu   /* 256 words */
#define POS_BITS_TABLE 0x02E48Eu   /* 256 words */
#define HEADER_LEN 0x1B1
#define ROOT 0x4E4

typedef struct { Snes *s; uint32_t addr; } Src;
/* (the 65816 code steps a 16-bit pointer: the data never crosses a bank) */
static unsigned sbyte(const Src *r, unsigned off) { return snes_peek(r->s, (r->addr & 0xFF0000u) | ((r->addr + off) & 0xFFFFu)); }
static unsigned sword(const Src *r, unsigned off) { return sbyte(r, off) | (sbyte(r, off + 1) << 8); }
static unsigned rom16(Snes *s, uint32_t a) { return snes_peek(s, a) | (snes_peek(s, a + 1) << 8); }

typedef struct { unsigned off, n, w; } Bits;
static unsigned bit_msb(const Src *r, Bits *b) {
  if (b->n == 0) {
    unsigned w = sword(r, 4 + b->off);
    b->w = ((w & 0xFF) << 8) | (w >> 8);
    b->off += 2;
    b->n = 16;
  }
  b->n--;
  unsigned v = (b->w >> 15) & 1;
  b->w = (b->w << 1) & 0xFFFF;
  return v;
}

int kaw_lz_decompress(Snes *s, uint32_t addr, uint8_t *out, int max) {
  Src r = { s, addr };
  int size = (int)sword(&r, 0);
  static uint16_t son[ROOT + 4];
  static uint8_t leaf[ROOT + 4];
  memset(son, 0, sizeof son); memset(leaf, 0, sizeof leaf);
  /* the tree (02:E68E): a depth-first shape, left child first */
  Bits shape = { 0, 0, 0 }, hi = { 0x4F, 0, 0 };
  unsigned lo_off = 0x77, next = ROOT;
  unsigned stack[512];
  int sp = 0;
  stack[sp++] = ROOT;
  while (sp) {
    unsigned x = stack[--sp];
    if (x > ROOT) return 0;
    if (bit_msb(&r, &shape)) {
      if (next < 4) return 0;
      next -= 4;
      son[x] = (uint16_t)next; leaf[x] = 0;
      if (sp + 2 > (int)(sizeof stack / sizeof stack[0])) return 0;
      stack[sp++] = next + 2;
      stack[sp++] = next;
    } else {
      unsigned sym = sbyte(&r, 4 + lo_off);
      lo_off++;
      if (bit_msb(&r, &hi)) sym |= 0x100;
      son[x] = (uint16_t)sym; leaf[x] = 1;
    }
  }
  /* the stream (02:E14D) */
  unsigned p = 4 + HEADER_LEN, n = 0, w = 0;
  #define GETBIT() (n == 0 ? (w = sword(&r, p), p += 2, n = 16) : 0, n--, (w & 1) ? (w >>= 1, 1u) : (w >>= 1, 0u))
  static uint8_t ring[0x1000];
  memset(ring, 0, sizeof ring);
  unsigned rp = 0xFC4;
  int o = 0;
  while (o < size) {
    unsigned y = ROOT;
    int guard = 0;
    while (!leaf[y]) { y = son[y] + 2 * GETBIT(); if (y > ROOT || ++guard > 64) return 0; }
    unsigned c = son[y];
    if (c < 0x100) {
      if (o < max) out[o] = (uint8_t)c;
      o++;
      ring[rp] = (uint8_t)c; rp = (rp + 1) & 0xFFF;
      continue;
    }
    unsigned length = c - 0xFD, i = 0;
    for (int k = 0; k < 8; k++) i = (i << 1) | GETBIT();
    unsigned high = rom16(s, POS_HIGH_TABLE + 2 * i), nb = rom16(s, POS_BITS_TABLE + 2 * i), a = i;
    for (unsigned k = 0; k < nb && k < 16; k++) a = (a << 1) | GETBIT();
    unsigned pos = high | (a & 0x3F);
    unsigned sx = (rp - pos - 1) & 0xFFF;
    for (unsigned k = 0; k < length; k++) {
      uint8_t v = ring[sx];
      ring[rp] = v;
      if (o < max) out[o] = v;
      o++;
      rp = (rp + 1) & 0xFFF; sx = (sx + 1) & 0xFFF;
    }
  }
  #undef GETBIT
  return size;
}

/* a level's map (table 03:F48C / F4CC by level - 1), 256 x 64 entries */
bool kaw_lz_level_map(Snes *s, int level, uint16_t *map) {
  if (level < 1 || level > 32) return false;
  uint32_t a = rom16(s, 0x03F48Cu + (uint32_t)(level - 1) * 2) | ((uint32_t)(rom16(s, 0x03F4CCu + (uint32_t)(level - 1) * 2) & 0xFF) << 16);
  static uint8_t buf[0x8000];
  int n = kaw_lz_decompress(s, a, buf, sizeof buf);
  if (n < 0x8000) return false;
  for (int i = 0; i < 256 * 64; i++) map[i] = (uint16_t)(buf[i * 2] | buf[i * 2 + 1] << 8);
  return true;
}
