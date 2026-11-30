/*
 * Animated map tiles.
 *
 * At level start, 0D:E5E7 scans the level map for tiles listed in a
 * per-level table and records each animated tile in a 12-byte record at
 * $0200 (dp-indexed, D + $0200 + 12 n), count in $07A1:
 *   +0 map address (bank 7E)   +2 current tile number   +4 end tile number
 *   +6 first tile number       +8 frame delay           +A countdown
 * Every frame 04:CFBD counts each record down and, when it reaches 0, steps
 * the tile in the map to the next frame (wrapping to the first, keeping the
 * map word's palette/priority bits $7C00).
 */
#include "kaw_game.h"

typedef struct { Snes *s; uint16_t d; } Ctx;

static uint16_t dp16(Ctx *k, uint16_t off) { return nat_r16(k->s, (uint16_t)(k->d + off)); }
static void set_dp16(Ctx *k, uint16_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + 1), v >> 8);
}
static uint32_t dba(Ctx *k, uint16_t a) { return ((uint32_t)k->s->cpu.db << 16) + a; }

/* 04:CFBD  (php ; phb ; DB=$7E ... plb ; plp ; rtl) */
void kaw_animate_tiles(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  uint8_t p_saved = s->cpu.p, db_saved = s->cpu.db;
  s->cpu.p &= ~(FLAG_M | FLAG_X);
  s->cpu.db = 0x7E;
  uint16_t a = nat_r16(s, dba(k, 0x07A1)), x = s->cpu.x, y = s->cpu.y;
  if (a) {
    set_dp16(k, 0x08, a);
    for (x = 0x0200;; ) {
      a = (uint16_t)(dp16(k, x + 0x0A) - 1);
      if (a == 0) {
        a = (uint16_t)(dp16(k, x + 0x02) + 1);
        y = dp16(k, x + 0x00);
        if (a == dp16(k, x + 0x04)) {                  /* last frame: back to the first */
          set_dp16(k, x + 0x02, dp16(k, x + 0x06));
          a = (uint16_t)((nat_r16(s, dba(k, y)) & 0x7C00) | dp16(k, x + 0x02));
        } else {
          set_dp16(k, x + 0x02, a);
          a = (uint16_t)(nat_r16(s, dba(k, y)) + 1);
        }
        nat_w16(s, dba(k, y), a);
        a = dp16(k, x + 0x08);                          /* restart the countdown */
      }
      set_dp16(k, x + 0x0A, a);
      uint16_t left = (uint16_t)(dp16(k, 0x08) - 1);
      set_dp16(k, 0x08, left);
      if (left == 0) break;
      x = (uint16_t)(x + 12);
      a = x;
    }
  }
  s->cpu.a = a; s->cpu.x = x; s->cpu.y = y;
  s->cpu.db = db_saved;
  s->cpu.p = p_saved;
  nat_rtl(s);
}

/* 0D:F009  Advance 128 two-byte accumulators at 7F:F70B (high byte at +0,
 * low byte at +1) by per-entry speeds from the ROM table at 00:8E75 (same
 * layout: low byte +0, high byte +1). Byte additions with the carry chained
 * from low to high, 8-bit accumulator; restores P (php/plp). Leaves X = $100,
 * A low byte = the last high byte stored. Probably background scrolling. */
void kaw_scroll_accumulators(Snes *s) {
  uint8_t p_saved = s->cpu.p;
  uint8_t last = s->cpu.a & 0xFF;
  for (uint16_t x = 0; x < 0x0100; x += 2) {
    uint8_t lo_add = nat_r8(s, 0x008E75 + x), hi_add = nat_r8(s, 0x008E76 + x);
    nat_w8(s, (uint16_t)(s->cpu.d + 0x08), lo_add);
    nat_w8(s, (uint16_t)(s->cpu.d + 0x0A), hi_add);
    unsigned lo = nat_r8(s, 0x7FF70C + x) + lo_add;
    nat_w8(s, 0x7FF70C + x, (uint8_t)lo);
    last = (uint8_t)(nat_r8(s, 0x7FF70B + x) + hi_add + (lo > 0xFF));
    nat_w8(s, 0x7FF70B + x, last);
  }
  s->cpu.a = (s->cpu.a & 0xFF00) | last;
  s->cpu.x = 0x0100;
  s->cpu.p = p_saved;
  nat_rtl(s);
}
