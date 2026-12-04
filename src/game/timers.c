/*
 * Per-frame timers (bank 0E), as plain C.
 */
#include "kaw_game.h"

/* 0E:82CE (jsr, from the gameplay loop): every 5th frame dp $87 steps by
 * $400 from $3A68 to $4E68 and round again; 7F:63B1 and 7F:65E3 count down
 * to 0; 7F:655D counts up. Registers and flags as the original (they go on
 * to 04:D200). */
void kaw_frame_timers(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t at = ((uint32_t)c->db << 16) | 0x0110;
  uint16_t t = (uint16_t)(nat_r16(s, at) - 1);
  nat_w16(s, at, t);
  if (t & 0x8000) {
    nat_w16(s, at, 4);
    uint16_t a = dp_get(s, 0x87), r = (uint16_t)(a + 0x0400);
    nat_setp(s, FLAG_V, ~(a ^ 0x0400) & (a ^ r) & 0x8000);
    nat_setp(s, FLAG_C, r >= 0x5268);                 /* cmp #$5268 */
    dp_set(s, 0x87, r == 0x5268 ? 0x3A68 : r);
  }
  uint16_t v = wram_get(s, W7F(0x63B1));
  if (v) wram_set(s, W7F(0x63B1), (uint16_t)(v - 1));
  wram_set(s, W7F(0x655D), (uint16_t)(wram_get(s, W7F(0x655D)) + 1));
  v = wram_get(s, W7F(0x65E3));
  if (v) { v = (uint16_t)(v - 1); wram_set(s, W7F(0x65E3), v); }
  c->a = v;
  nat_nz16(s, v);
  nat_rts(s);
}

/* 0E:84F3 (jsr): dp $DC counts 0..199 round; 7F:65FF counts down to 0 (a
 * step never seen in play: checked with the counter poked) */
void kaw_frame_counters(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t n = (uint16_t)(dp_get(s, 0xDC) + 1);
  nat_setp(s, FLAG_C, n >= 0x00C8);                 /* cmp #$00c8 */
  dp_set(s, 0xDC, n == 0x00C8 ? 0 : n);
  c->a = wram_get(s, W7F(0x65FF));
  nat_nz16(s, c->a);
  if (c->a) {
    c->a = (uint16_t)(c->a - 1); nat_nz16(s, c->a);
    wram_set(s, W7F(0x65FF), c->a);
  }
  nat_rts(s);
}
