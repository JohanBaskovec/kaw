/*
 * Object slot allocator (docs/ROM_ANALYSIS.md §8).
 *
 * 84 object slots of $3E bytes live at $07E7; free slots are a stack of
 * pointers at $05B7 (index in dp $5D), active slots a list at $0665 (count x2
 * in dp $5F, at most $A8). Both routines are called with JSR, M=0 and X=0,
 * and address the lists through DB (whose bank maps them to low WRAM).
 */
#include "kaw_game.h"

static uint32_t db_addr(Snes *s, uint16_t a) { return ((uint32_t)s->cpu.db << 16) | a; }

/* 0E:8FCF  Take a free slot and append it to the active list.
 * Returns X = slot pointer, or X = $FFFF if none is free. As in the original,
 * filling the last entry of the active list also returns $FFFF (and sets the
 * count to $A6) even though the slot was taken. */
void kaw_obj_alloc(Snes *s) {
  Cpu *c = nat_cpu(s);
  uint16_t free_i = nat_dp16(s, DP_FREE_INDEX);
  bool full = free_i == 0x00A8;                      /* cpx #$00a8 */
  if (!full) {
    uint16_t slot = nat_r16(s, db_addr(s, (uint16_t)(0x05B7 + free_i)));
    nat_set_dp16(s, DP_FREE_INDEX, (uint16_t)(free_i + 2));
    uint16_t n = nat_dp16(s, DP_ACTIVE_COUNT2);
    nat_w16(s, db_addr(s, (uint16_t)(0x0665 + n)), slot);
    c->x = slot;
    n = (uint16_t)(n + 2);
    nat_set_dp16(s, DP_ACTIVE_COUNT2, n);
    c->a = n;
    nat_setp(s, FLAG_C, n >= 0x00A8);                /* cmp #$00a8 */
    nat_nz16(s, (uint16_t)(n - 0x00A8));
    if (n != 0x00A8) { nat_rts(s); return; }
  }
  c->a = 0x00A6;
  nat_set_dp16(s, DP_ACTIVE_COUNT2, 0x00A6);
  if (full) nat_setp(s, FLAG_C, true);               /* from cpx #$00a8 (equal) */
  c->x = 0xFFFF;
  nat_nz16(s, 0xFFFF);                                /* ldx #$ffff */
  nat_rts(s);
}

/* 0E:8FF9  Free slot X: push it back on the free stack, and replace its entry
 * in the active list (at index Y) with the last active entry. X and Y are
 * preserved; A = the moved entry. */
void kaw_obj_free(Snes *s) {
  Cpu *c = nat_cpu(s);
  uint16_t slot = c->x, idx = c->y;
  uint16_t f = (uint16_t)(nat_dp16(s, DP_FREE_INDEX) - 2);
  nat_set_dp16(s, DP_FREE_INDEX, f);
  nat_w16(s, db_addr(s, (uint16_t)(0x05B7 + f)), slot);
  uint16_t n = (uint16_t)(nat_dp16(s, DP_ACTIVE_COUNT2) - 2);
  nat_set_dp16(s, DP_ACTIVE_COUNT2, n);
  uint16_t last = nat_r16(s, db_addr(s, (uint16_t)(0x0665 + n)));
  nat_w16(s, db_addr(s, (uint16_t)(0x0665 + idx)), last);
  c->a = last;
  c->x = slot;
  c->y = idx;
  nat_nz16(s, idx);                                  /* flags from the final ply */
  nat_rts(s);
}

