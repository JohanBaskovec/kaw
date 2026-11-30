/*
 * Small routines the gameplay loop (0E:8219) calls each frame, as plain C.
 * Registers and flags at the exits are as the original leaves them (the
 * loop hands them on to the next routine).
 */
#include "kaw_game.h"

#define W_UNIT_SELECTED 0x011A        /* DB: selected unit type, 0..6 */

/* 04:D200 (jsl): make the selected unit type (DB $011A) one the status bar
 * shows: step back (wrapping to 6) while its counter is $FFFF. */
void kaw_select_valid_unit(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t at = ((uint32_t)c->db << 16) | W_UNIT_SELECTED;
  for (;;) {
    uint16_t i = nat_r16(s, at);
    if (i & 0x8000) { i = 6; nat_w16(s, at, i); }
    c->x = (uint16_t)(i << 1);
    c->a = wram_get(s, W_UNIT_COUNTS + c->x);
    if (c->a != 0xFFFF) break;
    nat_w16(s, at, (uint16_t)(i - 1));
  }
  nat_setp(s, FLAG_C, false); nat_nz16(s, (uint16_t)(c->a + 1));   /* cmp #$ffff, not equal */
  nat_rtl(s);
}

/* 04:CBC1 / 04:CCD9 (jsl): jump through the table at DB:$85A4 / DB:$85B0
 * by dp $04 / $06 (jmp ($00e0)). Verified by instruction count. */
static void table_jump(Snes *s, int index_dp, uint16_t table) {
  Cpu *c = &s->cpu;
  c->y = (uint16_t)(dp_get(s, index_dp) << 1);
  c->a = nat_r16(s, ((uint32_t)c->db << 16) + table + c->y);
  dp_set(s, 0xE0, c->a);
  nat_nz16(s, c->a);
  uint16_t v = dp_get(s, index_dp);
  nat_setp(s, FLAG_C, v & 0x8000);              /* (asl's carry; the loads don't change it) */
  c->pc = c->a;
}
void kaw_table_jump_04(Snes *s) { table_jump(s, 0x04, 0x85A4); }
void kaw_table_jump_06(Snes *s) { table_jump(s, 0x06, 0x85B0); }

/* 0E:E258 (jsr): while dp $D2 and 7F:6477 are set, 0E:E2B0, until it
 * returns X = $FFFF. */
void kaw_repeat_e2b0(Snes *s) {
  Cpu *c = &s->cpu;
  for (;;) {
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);        /* rep #$30 */
    c->a = dp_get(s, 0xD2);
    if (!c->a) break;
    c->a = wram_get(s, W7F(0x6477));
    if (!c->a) break;
    nat_nz16(s, c->a);
    nat_call_near(s, 0xE2B0);
    nat_setp(s, FLAG_C, c->x == 0xFFFF);        /* cpx #$ffff */
    nat_nz16(s, (uint16_t)(c->x + 1));
    if (c->x == 0xFFFF) { nat_rts(s); return; }
  }
  nat_nz16(s, 0);
  nat_rts(s);
}

/* 0F:EB33 / 0E:FCB1 (jsl): jsr 0F:EB37 / 0E:FCB5 ; rtl */
void kaw_call_eb37(Snes *s) { nat_call_near(s, 0xEB37); nat_rtl(s); }
void kaw_call_fcb5(Snes *s) { nat_call_near(s, 0xFCB5); nat_rtl(s); }

/* 0F:F3E1 (jsl): dp $B2 = the level map address of the camera's top-left
 * tile (7E:2000 + (y / 4 & $FE) * $100 + (x / 4 & $1FE)); dp $A6-$A8 are
 * written as the original does (stz $a6 ; sta $a7). Flags restored (plp). */
void kaw_camera_map_address(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  dp_set(s, 0xA6, 0);
  dp_set(s, 0xA7, (uint16_t)((dp_get(s, DP_CAMERA_Y) >> 2) & 0x00FE));
  c->a = (uint16_t)((((dp_get(s, DP_CAMERA_X) >> 2) & 0x01FE) | dp_get(s, 0xA6)) + 0x2000);
  dp_set(s, 0xB2, c->a);
  c->p = p;
  nat_rtl(s);
}

/* 0E:9360 (jsr): the scroll the VBlank upload uses: dp $A0 / $A4 = camera +
 * DB $010A / $010C, dp $B6 = dp $B2. */
void kaw_scroll_values(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  dp_set(s, DP_MAP_SCROLL_X, (uint16_t)(dp_get(s, DP_CAMERA_X) + nat_r16(s, db | 0x010A)));
  uint16_t a = dp_get(s, DP_CAMERA_Y), m = nat_r16(s, db | 0x010C);
  uint32_t sum = (uint32_t)a + m;
  nat_setp(s, FLAG_C, sum > 0xFFFF);
  nat_setp(s, FLAG_V, ~(a ^ m) & (a ^ (uint16_t)sum) & 0x8000);
  dp_set(s, DP_MAP_SCROLL_Y, (uint16_t)sum);
  c->a = dp_get(s, 0xB2);
  dp_set(s, 0xB6, c->a);
  nat_nz16(s, c->a);
  nat_rts(s);
}
