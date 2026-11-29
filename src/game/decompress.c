/*
 * 02:E108  Decompressor (LZSS + static Huffman, see docs/ROM_ANALYSIS.md §6).
 *
 * Translated from the original routine together with its helpers 02:E68E/E6AC
 * (tree builder) and 02:E216 (match position decoder). The translation is
 * deliberately literal: every working variable lives at its original WRAM
 * address and gets the same final value, including side effects such as the
 * 16-bit ring-buffer store that also clears the following byte, so the
 * verifier can check it byte for byte against the original.
 *
 * In:  dp $08-$0A  source pointer (24-bit), dp $0C-$0E  WRAM destination
 *      (bank bit = bit 0 of $0E). M=0, X=0.
 * Out: data written through the WRAM port ($2180); size also in 7F:FF49;
 *      dp $08 advanced past the consumed input (16-bit, no bank carry);
 *      A=0, DB=0, X = ring position, Y = bytes produced (as the original).
 *
 * WRAM work area (bank 7E, the routine runs with DB=7E):
 *   A000 size        A002 bits left    A004 bit buffer   A008 ring pos (match)
 *   A00A count       A00C next node    A00E match length A010 match position
 *   A012/A014/A016   tree-shape bit counter / offset / buffer
 *   A018/A01A/A01C   leaf-bit-8 counter / offset / buffer
 *   A01E             leaf low byte offset
 *   A020+            node children / leaf symbols (word per node, index = byte offset)
 *   A506+            leaf flags (word per node)
 *   B3B8-C3B7        4 KB ring buffer
 */
#include "kaw_game.h"

#define POS_HIGH 0x02E28E   /* 256 words: match position high bits << 6 */
#define POS_BITS 0x02E48E   /* 256 words: number of extra bits */

/* working state of the translated routine: registers + carry */
typedef struct {
  Snes *s;
  uint16_t a, x, y;
  bool c;
} Ctx;

#define WR(off) nat_wram16(k->s, 0x0000 + (off))          /* 7E:off */
#define SETWR(off, v) nat_set_wram16(k->s, 0x0000 + (off), (v))

static uint32_t src_ptr(Ctx *k) {               /* [$08] as a 24-bit pointer */
  return nat_dp16(k->s, 0x08) | ((uint32_t)nat_r8(k->s, (uint16_t)(k->s->cpu.d + 0x0A)) << 16);
}
static uint16_t read_src(Ctx *k, uint16_t y) {  /* lda [$08],y (16-bit) */
  uint32_t p = (src_ptr(k) + y) & 0xFFFFFF;
  return nat_r8(k->s, p) | (nat_r8(k->s, (p + 1) & 0xFFFFFF) << 8);
}
static void inc_src2(Ctx *k) {                  /* inc $08 ; inc $08 */
  nat_set_dp16(k->s, 0x08, (uint16_t)(nat_dp16(k->s, 0x08) + 2));
}
/* 16-bit shifts on WRAM words, with the carry like the 65816 */
static void lsr_w(Ctx *k, uint16_t off) { uint16_t v = WR(off); k->c = v & 1; SETWR(off, v >> 1); }
static void rol_w(Ctx *k, uint16_t off) {
  uint16_t v = WR(off); bool c = v & 0x8000;
  SETWR(off, (uint16_t)((v << 1) | k->c)); k->c = c;
}
static void rol_a(Ctx *k) { bool c = k->a & 0x8000; k->a = (uint16_t)((k->a << 1) | k->c); k->c = c; }
/* adc/sbc (binary mode): returns result, sets carry and V in P */
static uint16_t adc16(Ctx *k, uint16_t a, uint16_t v) {
  uint32_t r = (uint32_t)a + v + k->c;
  nat_setp(k->s, FLAG_V, ~(a ^ v) & (a ^ r) & 0x8000);
  k->c = r > 0xFFFF;
  return (uint16_t)r;
}
static uint16_t sbc16(Ctx *k, uint16_t a, uint16_t v) { return adc16(k, a, (uint16_t)~v); }

/* ---- 02:E68E / E6AC: build the Huffman tree from the header ---- */
static void tree_node(Ctx *k) {
  for (;;) {
    /* E6AC: next tree-shape bit */
    uint16_t cnt = WR(0xA012) - 1; SETWR(0xA012, cnt);
    if (cnt & 0x8000) {
      k->y = WR(0xA014);
      uint16_t w = read_src(k, k->y);
      SETWR(0xA016, (uint16_t)((w >> 8) | (w << 8)));        /* xba */
      k->y += 2; SETWR(0xA014, k->y);
      SETWR(0xA012, 0x000F);
    }
    rol_w(k, 0xA016);
    if (!k->c) break;                                        /* leaf */
    /* internal node: allocate two children */
    k->c = true;
    uint16_t nn = sbc16(k, WR(0xA00C), 4); SETWR(0xA00C, nn);
    SETWR(0xA020 + k->x, nn);
    SETWR(0xA506 + k->x, 0);
    k->x = nn;
    uint16_t saved = k->x;
    tree_node(k);                                            /* left child */
    k->x = saved + 2;                                        /* then the right child (loop) */
  }
  /* E6E5: leaf: symbol bit 8 from one stream, bits 0-7 from another */
  uint16_t cnt = WR(0xA018) - 1; SETWR(0xA018, cnt);
  if (cnt & 0x8000) {
    k->y = WR(0xA01A);
    uint16_t w = read_src(k, k->y);
    SETWR(0xA01C, (uint16_t)((w >> 8) | (w << 8)));
    k->y += 2; SETWR(0xA01A, k->y);
    SETWR(0xA018, 0x000F);
  }
  k->y = WR(0xA01E);
  k->a = read_src(k, k->y) & 0x00FF;
  k->y++; SETWR(0xA01E, k->y);
  rol_w(k, 0xA01C);
  if (k->c) k->a |= 0x0100;
  SETWR(0xA020 + k->x, k->a);
  SETWR(0xA506 + k->x, (uint16_t)(WR(0xA506 + k->x) + 1));
}

static void build_tree(Ctx *k) {
  k->x = 0x04E4;
  SETWR(0xA00C, k->x);
  SETWR(0xA01A, 0x004F);
  SETWR(0xA01E, 0x0077);
  k->y = 0;
  SETWR(0xA014, 0); SETWR(0xA012, 0); SETWR(0xA018, 0);
  tree_node(k);
}

/* one bit from the code stream (dex/bmi refill, lsr $a004) */
static void next_bit(Ctx *k) {
  k->x--;
  if (k->x & 0x8000) {
    SETWR(0xA004, read_src(k, 0));
    inc_src2(k);
    k->x = 0x000F;
  }
  lsr_w(k, 0xA004);
}

/* ---- 02:E216: decode a match position into $A010 ---- */
static void decode_position(Ctx *k) {
  k->a = 0;
  k->x = WR(0xA002);
  for (int i = 0; i < 8; i++) {                 /* 8 bits, MSB first */
    uint16_t save = k->a;
    next_bit(k);
    k->a = save;
    rol_a(k);
  }
  SETWR(0xA002, k->x);
  k->x = (uint16_t)(k->a << 1);                 /* asl a ; tax  (carry: bit 15 of a, always 0 here) */
  k->c = k->a & 0x8000;
  SETWR(0xA010, nat_r16(k->s, POS_HIGH + k->x));
  k->y = nat_r16(k->s, POS_BITS + k->x);
  k->a = k->x;
  k->c = k->a & 1; k->a >>= 1;                  /* txa ; lsr a */
  k->x = WR(0xA002);
  do {                                          /* the extra bits */
    uint16_t save = k->a;
    next_bit(k);
    k->a = save;
    rol_a(k);
    k->y--;
  } while (k->y != 0);
  SETWR(0xA002, k->x);
  k->a &= 0x003F;
  k->a |= WR(0xA010);
  SETWR(0xA010, k->a);
}

static void put_byte(Ctx *k, uint8_t v) { nat_w8(k->s, 0x002180, v); }

void kaw_decompress(Snes *s) {
  Ctx kk = { s, s->cpu.a, s->cpu.x, s->cpu.y, (s->cpu.p & FLAG_C) != 0 }, *k = &kk;

  /* E108: point the WRAM port at the destination */
  k->a = nat_dp16(s, 0x0C);
  nat_w8(s, 0x2181, k->a & 0xFF); nat_w8(s, 0x2182, k->a >> 8);
  k->a = nat_r16(s, (uint16_t)(s->cpu.d + 0x0D)) & 0x01FF;
  nat_w8(s, 0x2182, k->a & 0xFF); nat_w8(s, 0x2183, k->a >> 8);
  /* DB = $7E for the work area */
  SETWR(0xA002, 0);
  SETWR(0xA004, 0);
  k->a = read_src(k, 0);
  SETWR(0xA000, k->a);
  nat_w16(s, 0x7FFF49, k->a);
  k->c = false;
  nat_set_dp16(s, 0x08, adc16(k, nat_dp16(s, 0x08), 4));
  build_tree(k);
  k->c = false;
  nat_set_dp16(s, 0x08, adc16(k, 0x01B1, nat_dp16(s, 0x08)));

  /* E13D: clear the ring buffer (bytes 1..$FC4, as the original's word stores do) */
  for (int x = 0x0FC3; x >= 1; x -= 2) SETWR(0xB3B8 + x, 0);
  k->x = 0x0FC4;
  k->y = 0;

  for (;;) {
    /* E14D: decode one symbol */
    uint16_t ring = k->x, count = k->y;
    k->y = 0x04E4;
    k->x = WR(0xA002);
    while (WR(0xA506 + k->y) == 0) {
      next_bit(k);
      k->y = WR(0xA020 + k->y);
      if (k->c) k->y += 2;
    }
    k->a = WR(0xA020 + k->y);
    SETWR(0xA002, k->x);
    k->y = count; k->x = ring;
    k->c = k->a >= 0x0100;                       /* cmp #$0100 */
    if (!k->c) {
      /* literal */
      put_byte(k, k->a & 0xFF);
      SETWR(0xB3B8 + k->x, k->a);                /* 16-bit store: also clears the next byte */
      k->x = (k->x + 1) & 0x0FFF;
      k->a = k->x;
      k->y++;
      k->c = k->y >= WR(0xA000);                 /* cpy $a000 */
      if (k->c) break;
      continue;
    }
    /* match: length = symbol - $FD */
    k->c = true;
    k->a = sbc16(k, k->a, 0x00FD);
    SETWR(0xA00E, k->a);
    SETWR(0xA008, k->x);
    SETWR(0xA00A, k->y);
    decode_position(k);
    k->c = true;
    k->a = sbc16(k, WR(0xA008), WR(0xA010));
    k->a = (uint16_t)(k->a - 1) & 0x0FFF;
    k->y = k->a;
    k->x = WR(0xA008);
    do {
      uint8_t v = nat_wram(s)[0xB3B8 + k->y];
      nat_wram(s)[0xB3B8 + k->x] = v;
      k->a = (k->a & 0xFF00) | v;
      put_byte(k, v);
      k->x = (k->x + 1) & 0x0FFF;
      k->y = (k->y + 1) & 0x0FFF;
      k->a = k->y;
      SETWR(0xA00A, (uint16_t)(WR(0xA00A) + 1));
      SETWR(0xA00E, (uint16_t)(WR(0xA00E) - 1));
    } while (WR(0xA00E) != 0);
    SETWR(0xA008, k->x);
    k->y = WR(0xA00A);
    k->c = k->y >= WR(0xA000);
    if (k->c) break;
  }

  /* E20F: lda #0 ; pha ; plb ; plb ; rtl */
  Cpu *c = nat_cpu(s);
  c->a = 0;
  c->x = k->x;
  c->y = k->y;
  c->db = 0;
  nat_setp(s, FLAG_C, k->c);
  nat_setp(s, FLAG_Z, true);
  nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}
