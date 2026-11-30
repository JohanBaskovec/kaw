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
#include "kaw_util.h"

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

/* 0D:E5E7  Level start: find the map tiles that animate. For each range
 * record of the level (0B:D7A8 indexed by level, 8-byte records at 0B:D7E8:
 * first tile, last tile, +4 param, +6 frames; 0-terminated), every map word
 * at 7E:2000-9FFF whose tile number is in the range gets a 12-byte record at
 * dp $0200 + 12n (map address, tile, param+1, first tile, frames, frames),
 * at most $4F of them ($07A1 = count - 1). 04:CFBD animates them. */
void kaw_find_animated_tiles(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  Cpu *c = nat_cpu(s);
  c->p &= ~(FLAG_M | FLAG_X);                                  /* rep #$30 */
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_tax(r);
  op_lda(r, rd_long(r, 0x0BD7A8, r->x)); wr_dp(r, 0x45, r->a);
  wr_abs(r, 0x07A1, 0, 0);
  op_ldx(r, 0x0200); wr_dp(r, 0x0E, r->x);
  op_ldx(r, 0x0200);
  for (;;) {
    op_ldx(r, rd_dp(r, 0x45));
    op_lda(r, rd_long(r, 0x0BD7E8, r->x)); op_cmp(r, 0x0000);
    if (f_z(r)) break;                                         /* end of the list */
    wr_dp(r, 0x08, r->a);
    op_lda(r, rd_long(r, 0x0BD7EA, r->x)); wr_dp(r, 0x0C, r->a);
    uint16_t first = rd_dp(r, 0x08), last = rd_dp(r, 0x0C);
    for (r->x = 0; r->x != 0x8000; r->x += 2) {
      uint16_t tile = nat_wram16(s, 0x2000 + r->x) & 0x03FF;
      wr_abs(r, 0x0114, 0, tile);
      if (tile < first || (tile != first && tile > last)) continue;
      /* E630: record it */
      op_push16(r, r->x);
      op_txa(r); op_clc(r); op_adc(r, 0x2000);
      uint16_t rec = rd_dp(r, 0x0E), list = rd_dp(r, 0x45);
      wr_dp(r, rec + 0x00, r->a);
      wr_dp(r, rec + 0x06, rd_long(r, 0x0BD7E8, list));
      wr_dp(r, rec + 0x02, rd_abs(r, 0x0114, 0));
      wr_dp(r, rec + 0x04, (uint16_t)(rd_long(r, 0x0BD7EC, list) + 1));
      uint16_t frames = rd_long(r, 0x0BD7EE, list);
      wr_dp(r, rec + 0x08, frames);
      wr_dp(r, rec + 0x0A, frames);
      op_lda(r, rd_abs(r, 0x07A1, 0)); op_cmp(r, 0x004E);
      if (f_z(r)) {                                            /* full: plx ; rtl */
        r->x = op_pull16(r);
        regs_leave(r);
        nat_rtl(s);
        return;
      }
      uint16_t n = (uint16_t)(rd_abs(r, 0x07A1, 0) + 1);       /* inc $07a1 */
      wr_abs(r, 0x07A1, 0, n); nat_nz16(s, n);
      op_lda(r, rd_dp(r, 0x0E)); op_clc(r); op_adc(r, 0x000C); wr_dp(r, 0x0E, r->a);
      r->x = op_pull16(r);
    }
    /* flags of the last cpx #$8000 don't survive: the next lda/adc set them */
    op_lda(r, rd_dp(r, 0x45)); op_clc(r); op_adc(r, 0x0008); wr_dp(r, 0x45, r->a);
  }
  regs_leave(r);
  nat_rtl(s);
}
