/*
 * Unit tables (bank 04), as plain C.
 */
#include "kaw_game.h"

/* 04:C595 (jsr, Y = an index): look through up to 6 entries: entry i (0, 2,
 * .. 10) of list Y gives, through DB:$0731[Y] + i, an index into DB:$0739; a
 * non-negative value there names a direct-page flag ($08 + it). Returns A =
 * 1 at the first such flag that is 0, else A = 0 (also when DB:$0721[Y] is
 * negative, which ends the search at once). Leaves dp $08 = 2 x entries
 * looked at, $0A = Y, and X, Y and the flags as the original. */
void kaw_find_free_entry(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t list = c->y;
  dp_set(s, 0x0A, list);
  dp_set(s, 0x08, 0);
  uint16_t found = 0;
  for (uint16_t i = 0;;) {
    c->y = list;
    uint16_t head = nat_r16(s, db + 0x0721u + list);
    if (head & 0x8000) { nat_setp(s, FLAG_N, true); break; }          /* (N from the load) */
    uint16_t base = nat_r16(s, db + 0x0731u + list);
    uint32_t sum = (uint32_t)i + base;                                 /* clc ; adc */
    nat_setp(s, FLAG_C, sum > 0xFFFF);
    nat_setp(s, FLAG_V, ~(i ^ base) & (i ^ (uint16_t)sum) & 0x8000);
    c->y = (uint16_t)sum;
    uint16_t v = nat_r16(s, db + 0x0739u + c->y);
    if (!(v & 0x8000)) {
      c->x = v;
      uint16_t flag = nat_r16(s, (uint16_t)(c->d + 0x08 + v));
      nat_setp(s, FLAG_C, true);                                       /* cmp #$0000 */
      if (flag == 0) { found = 1; break; }
    }
    i = (uint16_t)(i + 2);
    dp_set(s, 0x08, i);
    nat_setp(s, FLAG_C, i >= 0x0C);                                    /* cmp #$000c */
    if (i == 0x0C) break;
  }
  c->a = found;
  nat_nz16(s, found);
  nat_rts(s);
}

/* 04:C564 (jsl): for each of the 4 lists 0, 2, 4, 6 with a free entry
 * (04:C595), 0E:932E. */
void kaw_check_lists(Snes *s) {
  Cpu *c = &s->cpu;
  for (uint16_t y = 0; y < 8; y += 2) {
    c->y = y;
    nat_call_near(s, 0xC595);
    if (c->a) nat_call_long(s, 0x0E932E);
  }
  nat_rtl(s);
}
