/*
 * Small routines the gameplay loop (0E:8219) calls each frame, as plain C.
 * Registers and flags at the exits are as the original leaves them (the
 * loop hands them on to the next routine).
 */
#include "kaw_util.h"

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

/* 04:D221 (jsl): the other way: step forward while the selected unit
 * type's counter is $FFFF, wrapping after 6 (after 5 when 00:07AB is 2). */
void kaw_select_next_unit(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t at = ((uint32_t)c->db << 16) | W_UNIT_SELECTED;
  for (;;) {
    uint16_t i = nat_r16(s, at);
    if (i == (nat_r16(s, 0x0007AB) == 2 ? 6 : 7)) nat_w16(s, at, i = 0);
    c->x = (uint16_t)(i << 1);
    c->a = wram_get(s, W_UNIT_COUNTS + c->x);
    if (c->a != 0xFFFF) break;
    nat_w16(s, at, (uint16_t)(i + 1));
  }
  nat_setp(s, FLAG_C, false); nat_nz16(s, (uint16_t)(c->a + 1));   /* cmp #$ffff, not equal */
  nat_rtl(s);
}

/* 04:D255 (jsl): when the leader (dp $FC) is the current object ($59), the
 * nearest unit in the unit groups (DB $0739, 19 entries) becomes the leader:
 * one with no target (0, $FEFE, $FFFF), not the leader, not leaving ($0E bit
 * 11), by |dx| + |dy| (a negative difference complemented, not negated);
 * none: the king (00:00E4). */
void kaw_nearest_unit(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x7FFF); wr_dp(r, 0x08, r->a);
  op_lda(r, 0xFFFF); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, DP_LEADER)); op_cmp_v(r, r->x, rd_dp(r, 0x59));
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x2B, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x2F, r->a);
    op_ldy(r, 0x0024);
    do {
      op_lda(r, rd_abs(r, W_UNIT_GROUPS, r->y));
      if (!f_n(r)) {
        op_tax(r); op_lda(r, rd_f(r, r->x, OBJ_TARGET));
        bool free = f_z(r);
        if (!free) { op_cmp(r, 0xFEFE); free = f_z(r); }
        if (!free) { op_cmp(r, 0xFFFF); free = f_z(r); }
        if (free) op_cmp_v(r, r->x, rd_dp(r, DP_LEADER));
        if (free && !f_z(r)) {
          op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
          if (f_z(r)) {
            op_lda(r, rd_f(r, r->x, OBJ_X)); op_sec(r); op_sbc(r, rd_dp(r, 0x2B));
            if (f_n(r)) op_eor(r, 0xFFFF);
            wr_dp(r, 0x0C, r->a);
            op_lda(r, rd_f(r, r->x, OBJ_Y)); op_sec(r); op_sbc(r, rd_dp(r, 0x2F));
            if (f_n(r)) op_eor(r, 0xFFFF);
            op_clc(r); op_adc(r, rd_dp(r, 0x0C));
            op_cmp(r, rd_dp(r, 0x08));
            if (!f_c(r)) { wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->x); }
          }
        }
      }
      op_ldy(r, (uint16_t)(r->y - 1)); op_ldy(r, (uint16_t)(r->y - 1));   /* dey ; dey */
    } while (!f_n(r));
    op_ldx(r, rd_dp(r, 0x0A)); op_cmp_v(r, r->x, 0xFFFF);
    if (f_z(r)) { op_lda(r, nat_r16(s, 0x0000E4)); op_tax(r); }
    wr_dp(r, DP_LEADER, r->x);
  }
  regs_leave(r);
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
/* 04:CCD8 / 04:CD68: state 0 of those tables (nothing to do): rtl */
void kaw_table_idle(Snes *s) { nat_rtl(s); }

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

/* ---- 0E:830B: the status bar panel for the leader's unit type ---- */

static uint16_t db16(Snes *s, uint16_t a) { return nat_r16(s, ((uint32_t)s->cpu.db << 16) | a); }
static void db16_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, ((uint32_t)s->cpu.db << 16) | a, v); }

static uint16_t leader_type(Snes *s) { return obj_get(s, dp_get(s, DP_LEADER), OBJ_UNIT) & 0x00FF; }

/* 0E:831C: Y = the leader's unit type, X = 2 x its group (DB:$0721[Y]),
 * returns the panel graphics for it (7F:647B[X]) */
static uint16_t panel_graphics(Snes *s) {
  Cpu *c = &s->cpu;
  c->y = leader_type(s);
  c->x = (uint16_t)(db16(s, (uint16_t)(0x0721 + c->y)) << 1);
  s->mdr = 0x7F;                    /* (long,x past bank $7F, as with a group of -1: open bus, the operand's last byte) */
  return nat_r16(s, (0x7F647B + c->x) & 0xFFFFFF);
}

/* the timer: += 2 each frame; true once it reaches `n` */
static bool panel_wait(Snes *s, uint16_t n) {
  uint16_t t = (uint16_t)(dp_get(s, DP_PANEL_TIMER) + 2);
  dp_set(s, DP_PANEL_TIMER, t);
  return t >= n;
}

/* 0E:8342: start a change: new graphics (dp $1D, bank $1F), state 2, the
 * marker object (DB $0126) animation $0158, the status bar from the type's
 * layout (03:F7C6 -> dp $1B; $41 = 03:F7CE) uploaded next VBlank (00:83A9),
 * the object at DB $0104 gets part list 03:F7D6 */
static void panel_change(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x1D, panel_graphics(s));
  s->mdr = 0x7F;
  dp_set(s, 0x1F, nat_r16(s, (0x7F649F + c->x) & 0xFFFFFF));
  dp_set(s, DP_PANEL_STATE, 2);
  obj_set(s, db16(s, 0x0126), OBJ_PARTS, 0x0158);
  dp_set(s, DP_VBLANK_JOB, 0x83A9);
  uint16_t t = leader_type(s);
  dp_set(s, 0x1B, nat_r16(s, 0x03F7C6 + t));
  dp_set(s, 0x41, nat_r16(s, 0x03F7CE + t));
  obj_set(s, db16(s, 0x0104), OBJ_PARTS, nat_r16(s, 0x03F7D6 + t));
}

/* 0E:830B (jsr, each gameplay frame; DB = 00): a random number, then the
 * state in DP_PANEL_STATE (table 00:8580). When the leader's unit type
 * changes, the panel graphics (2 KB to VRAM $6000 by 00:8377) and the
 * status bar layout (00:83A9) are swapped in timed steps, with the marker
 * object's animation. Every state ends at 0E:84E4: the marker's x from
 * 00:F5A8[DB $011A]. States never seen in play hand over to the original. */
void kaw_leader_panel(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~FLAG_M;                               /* rep #$20 */
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t state = dp_get(s, DP_PANEL_STATE);
  c->y = (uint16_t)(state << 1);
  c->a = nat_r16(s, ((uint32_t)c->db << 16) | (uint16_t)(0x8580 + c->y));
  dp_set(s, 0xE0, c->a);
  bool job_free = dp_get(s, DP_VBLANK_JOB) == 0x802E;
  switch (c->a) {
  case 0x832E:                                            /* waiting for a change */
    if (!job_free) break;
    if (panel_graphics(s) != dp_get(s, 0x17)) { panel_change(s); break; }
    /* fall through - same graphics: check the layout */
  case 0x837F:
    if (nat_r16(s, 0x03F7C6 + leader_type(s)) == dp_get(s, 0x1B)) break;
    {                                                     /* 0E:8392: a new layout */
      uint16_t t = leader_type(s);
      dp_set(s, 0x1B, nat_r16(s, 0x03F7C6 + t));
      dp_set(s, 0x41, nat_r16(s, 0x03F7CE + t));
      obj_set(s, db16(s, 0x0104), OBJ_PARTS, nat_r16(s, 0x03F7D6 + t));
      if (job_free) dp_set(s, DP_VBLANK_JOB, 0x83A9);     /* (00:83A9 draws it) */
    }
    break;
  case 0x8342:
    panel_change(s);
    break;
  case 0x83C1:                                            /* after the change: wait, */
    if (!panel_wait(s, 0x2A)) break;
    dp_set(s, DP_PANEL_TIMER, 0);
    dp_set(s, DP_PANEL_STATE, 0x0C);
    /* fall through */
  case 0x83D6:                                            /* then the graphics upload */
    if (dp_get(s, DP_VBLANK_JOB) != 0x802E) { break; }  /* (upload busy: next frame) */
    if (leader_type(s) == 6 && !db16(s, 0x011A)) db16_set(s, 0x011A, 1);
    dp_set(s, DP_VBLANK_JOB, 0x8377);
    dp_set(s, DP_PANEL_SRC, dp_get(s, 0x1D));
    dp_set(s, 0x19, dp_get(s, 0x1F));
    dp_set(s, DP_PANEL_STATE, 3);
    dp_set(s, DP_PANEL_TIMER, 0);
    break;
  case 0x84BA:                                            /* graphics in: wait, back to 0 */
    if (!panel_wait(s, 0x16)) break;
    dp_set(s, DP_PANEL_STATE, 0);
    if (panel_graphics(s) == dp_get(s, 0x17)) obj_set(s, db16(s, 0x0126), OBJ_PARTS, 0x0017);
    break;
  case 0x840E:
    if (!panel_wait(s, 0x2A)) break;
    dp_set(s, DP_PANEL_TIMER, 0);
    dp_set(s, DP_PANEL_STATE, 0x0D);
    /* fall through */
  case 0x8423:
    if (dp_get(s, DP_VBLANK_JOB) != 0x802E) { break; }  /* (upload busy: next frame) */
    dp_set(s, DP_VBLANK_JOB, 0x8377);
    dp_set(s, DP_PANEL_SRC, W_TEXT_BUFFER);
    dp_set(s, 0x19, 0x007E);
    dp_set(s, DP_PANEL_STATE, 6);
    dp_set(s, DP_PANEL_TIMER, 0);
    break;
  case 0x849C:
    if (!panel_wait(s, 0x16)) break;
    dp_set(s, DP_PANEL_STATE, 7);
    obj_set(s, db16(s, 0x0126), OBJ_PARTS, 0x0017);
    break;
  case 0x8446:                                            /* state 8: wait, */
    if (!panel_wait(s, 0x2A)) break;
    dp_set(s, DP_PANEL_TIMER, 0);
    dp_set(s, DP_PANEL_STATE, 0x0E);
    /* fall through */
  case 0x845B:                                            /* then upload 04:F5E7 */
    if (dp_get(s, DP_VBLANK_JOB) != 0x802E) break;
    dp_set(s, DP_VBLANK_JOB, 0x8377);
    dp_set(s, DP_PANEL_SRC, 0xF5E7);
    dp_set(s, 0x19, 0x0004);
    dp_set(s, DP_PANEL_STATE, 9);
    dp_set(s, DP_PANEL_TIMER, 0);
    break;
  case 0x847E:                                            /* state 9: wait, state 10 */
    if (!panel_wait(s, 0x16)) break;
    dp_set(s, DP_PANEL_STATE, 0x0A);
    obj_set(s, db16(s, 0x0126), OBJ_PARTS, 0x0017);
    break;
  default:                                                /* (no other states in the table) */
    c->pc = c->a;
    return;
  }
  /* 0E:84E4 */
  uint16_t k = db16(s, 0x011A);
  c->x = (uint16_t)(k << 1);
  c->a = nat_r16(s, 0x00F5A8 + c->x);
  c->x = db16(s, 0x0126);
  obj_set(s, c->x, OBJ_X, c->a);
  nat_setp(s, FLAG_C, k & 0x8000);
  nat_nz16(s, c->x);
  nat_rts(s);
}

/* ---- the gameplay loop (0E:8219), between its VBlank waits ---- */

/* 0E:8219: the first half of a gameplay frame: input mode, frame timers,
 * the selected unit, unit spawning, animated tiles, the occupancy grid
 * cleared; then the wait for the first VBlank (0E:822F, original) */
static void gameplay_first_half(Snes *s) {
  nat_call_long(s, 0x04C111);
  nat_call_near(s, 0x82CE);
  nat_call_long(s, 0x04D200);
  nat_call_near(s, 0x9014);
  nat_call_long(s, 0x04CFBD);
  nat_call_long(s, 0x04B80A);
  jump_to(s, 0x0E822F);
}
void kaw_gameplay_first_half(Snes *s) { gameplay_first_half(s); }

/* 0E:8236 (after the first VBlank; guarded like 04:C22A, and handing the
 * input over when it may wait for frames): input, the two
 * per-frame table jumps, the status bar panel and HUD, 0E:E258, the camera,
 * 0E:FCB5, all objects (0E:875F), lists, the occupancy grid; when the level
 * has ended (W_OUTCOME) on to the fade-out (0E:828D); else sprites, the
 * camera's map address, scroll values, counters, then the wait for the
 * second VBlank (0E:8273). */
void kaw_gameplay_second_half(Snes *s) {
  Cpu *c = &s->cpu;
  if (kaw_input_may_wait(s)) {
    /* the input may wait for frames (the pause, a unit action): its call
     * (jsl at 0E:8236) is handed over, so it runs at the top level; the
     * original loop goes on after it (its callees still run natively) */
    nat_push8(s, 0x0E); nat_push8(s, 0x82); nat_push8(s, 0x39);
    c->pb = 0x04; c->pc = 0xC22A;
    return;
  }
  nat_call_long(s, 0x04C22A);
  kaw_gameplay_after_input(s);
}

/* 0E:823A: the rest of the second half after the input (a native of its
 * own too: the original reaches it when the input was handed over) */
void kaw_gameplay_after_input(Snes *s) {
  Cpu *c = &s->cpu;
  nat_call_long(s, 0x04CBC1);
  nat_call_long(s, 0x04CCD9);
  nat_call_near(s, 0x830B);
  nat_call_long(s, 0x04CD69);
  nat_call_near(s, 0xE258);
  nat_call_long(s, 0x0FEB33);
  nat_call_long(s, 0x0EFCB1);
  nat_call_near(s, 0x875F);
  nat_call_long(s, 0x04C564);
  nat_call_long(s, 0x04B915);
  c->a = wram_get(s, W_OUTCOME);
  nat_nz16(s, c->a);
  if (c->a) { jump_to(s, 0x0E828D); return; }
  nat_call_long(s, 0x0FECAD);
  nat_call_long(s, 0x0FF3E1);
  nat_call_near(s, 0x9360);
  nat_call_near(s, 0x84F3);
  jump_to(s, 0x0E8273);
}

/* 0E:827A (after the second VBlank): dp $8C = 1, the VBlank count back to 0,
 * brighten one step while fading in (DP_BRIGHTNESS up to 15), then the next
 * frame's first half */
void kaw_gameplay_next_frame(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x8C, 1);
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t b = dp_get(s, DP_BRIGHTNESS);
  nat_setp(s, FLAG_C, b >= 0x0F); nat_nz16(s, (uint16_t)(b - 0x0F));   /* cmp #$000f */
  c->a = b;
  if (b != 0x0F) { b++; dp_set(s, DP_BRIGHTNESS, b); nat_nz16(s, b); }  /* inc $96 */
  gameplay_first_half(s);
}

/* 0E:FCB5 (jsr, each gameplay frame): on levels $15 and $0B, DB $0128 /
 * $012A = the position of the object at DB $0771 relative to the camera
 * (x - camera x - $58, y - camera y); X = that object. Those two levels
 * weren't reached in testing, so that part hands over to the original. */
void kaw_camera_offset(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
  c->x = nat_r16(s, db | 0x0771);
  uint16_t level = dp_get(s, DP_LEVEL);
  c->a = level;
  if (level != 0x15 && level != 0x0B) {
    nat_setp(s, FLAG_C, level >= 0x0B); nat_nz16(s, (uint16_t)(level - 0x0B));   /* cmp #$000b */
    nat_rts(s);
    return;
  }
  /* FCC6 / FCDB (the same): the head's position on screen, less $58 in x,
   * into DB $0128 / $012A (the Steam Hammer's and level $15's window) */
  uint16_t o = c->x;
  uint16_t v = nat_adc16(s, obj_get(s, o, OBJ_X), (uint16_t)~dp_get(s, 0x9E), true);
  v = nat_adc16(s, v, (uint16_t)~0x0058, true);
  nat_w16(s, db | 0x0128, v);
  v = nat_adc16(s, obj_get(s, o, OBJ_Y), (uint16_t)~dp_get(s, 0xA2), true);
  nat_w16(s, db | 0x012A, v);
  c->a = v;
  nat_rts(s);
}

/* ---- the title / attract scene loop (0E:E4D8), between its waits ---- */

/* 0E:E4F0: input mode and the scene script's command (0E:E598), then the
 * leader (dp $FC) pushed (pulled back at 0E:E530); on to the first half
 * (0E:E4FA, two bytes deeper: snes_set_native_frame) */
static void scene_frame_start(Snes *s) {
  nat_call_long(s, 0x04C111);
  nat_call_near(s, 0xE598);
  uint16_t v = dp_get(s, DP_LEADER);
  s->cpu.a = v; nat_nz16(s, v);
  nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);   /* pha */
  jump_to(s, 0x0EE4FA);
}
void kaw_scene_frame_start(Snes *s) { scene_frame_start(s); }

/* 0E:E4D8: the scene loop's start: dp $DC and the brightness 0, the script
 * words 7F:6575 / 6577 cleared, 7F:6477 = 1; then its first frame (0E:E4F0) */
void kaw_scene_start(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  dp_set(s, 0xDC, 0); dp_set(s, DP_BRIGHTNESS, 0);
  nat_w16(s, 0x7F6575, 0); nat_w16(s, 0x7F6577, 0);
  nat_w16(s, 0x7F6477, 1);
  scene_frame_start(s);
}

/* 0E:E808 (the scene script's command, from 0E:E598's jmp ($0008), X = the
 * script's place): the screen script named by 0A:E7B8,x runs (04:B633, with
 * 7F:6575 / 6577 kept), then the scene script steps on by 4 (0E:E5F2). (It
 * runs inside the scene's first native, as the original does from there:
 * these screen scripts don't wait.) */
void kaw_scene_screen(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  uint16_t id = nat_r16(s, 0x0AE7B8u + c->x);
  dp_set(s, 0x08, id);
  uint16_t a75 = nat_r16(s, 0x7F6575), a77 = nat_r16(s, 0x7F6577);
  nat_push8(s, (uint8_t)(a75 >> 8)); nat_push8(s, (uint8_t)a75);   /* pha (x2) */
  nat_push8(s, (uint8_t)(a77 >> 8)); nat_push8(s, (uint8_t)a77);
  nat_nz16(s, a77);
  nat_push8(s, c->p);                                        /* php */
  c->a = id; nat_nz16(s, id);
  nat_w16(s, 0x7F6575, id);
  nat_call_long(s, 0x04B633);
  c->p = nat_pull8(s);                                       /* plp */
  a77 = nat_pull8(s); a77 |= (uint16_t)(nat_pull8(s) << 8);
  nat_w16(s, 0x7F6577, a77);
  a75 = nat_pull8(s); a75 |= (uint16_t)(nat_pull8(s) << 8);
  nat_w16(s, 0x7F6575, a75);
  c->a = 4;
  nat_call_near(s, 0xE5F2);
  c->p = p0;                                                 /* plp */
  nat_rts(s);
}

/* 0E:E446: the title's start: its screen script ($05AA) through 04:B419,
 * whose commands wait for frames: the call is pushed and handed over (the
 * stack 3 bytes deeper at 04:B419); 0E:E45A goes on after it */
void kaw_title_start(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_w16(s, 0x7F6577, 0);
  c->a = 0x05AA; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x05AA);
  nat_push8(s, 0x0E); nat_push8(s, 0xE4); nat_push8(s, 0x59);   /* jsl $04b419 */
  jump_to(s, 0x04B419);
}

/* 0E:E45A: after the title's script: 7F:6573 = 1 goes on at 0E:E465 (never
 * seen: original), else 0E:E4BA */
void kaw_title_after(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = nat_r16(s, 0x7F6573);
  nat_setp(s, FLAG_C, c->a >= 1); nat_nz16(s, (uint16_t)(c->a - 1));
  jump_to(s, c->a == 1 ? 0x0EE465 : 0x0EE4BA);
}

static void push_ret_long(Snes *s, uint8_t bank, uint16_t last);
static void push_ret(Snes *s, uint16_t last);
/* 0E:E465 (from title_after when the title ran out, 7F:6573 = 1): the
 * attract demo. Level $1C, W_POINTER_MODE 2 (kaw_demo_input), no buttons
 * held, the demo script from its start (W_SCRIPT_CURSOR, W_DEMO_STATE),
 * 7F:6559 and 00:00AC / AE / B0 = 0; then 0D:F0E3, the scene's parameters
 * (01:FE97) and the level's screen script (0E:80A1, the level played), each
 * handed over (they can run over many frames) and returning to the next
 * native: kaw_title_demo_play, _screen, _end */
void kaw_title_demo(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, DP_LEVEL, 0x001C);
  nat_w16(s, 0x0007AB, 2);                                   /* W_POINTER_MODE */
  dp_set(s, DP_JOY_HELD, 0);
  wram_set(s, W_SCRIPT_CURSOR, 0);
  wram_set(s, W_DEMO_STATE, 0);
  nat_w16(s, 0x7F6559, 0);
  nat_w16(s, 0x0000AC, 0); nat_w16(s, 0x0000AE, 0); nat_w16(s, 0x0000B0, 0);
  c->a = 0; nat_nz16(s, 0);
  push_ret_long(s, 0x0E, 0xE491);
  jump_to(s, 0x0DF0E3);
}
void kaw_title_demo_play(Snes *s) { push_ret_long(s, 0x0E, 0xE495); jump_to(s, 0x01FE97); }   /* 0E:E492 */
void kaw_title_demo_screen(Snes *s) { push_ret(s, 0xE498); jump_to(s, 0x0E80A1); }          /* 0E:E496 */
/* 0E:E499 (after the demo): the screen off (dp $96 and INIDISP $80), NMI
 * and HDMA off; ended by a button (W_DEMO_END 2): on to 0E:E4BA (the main
 * menu), else the title again (0E:E446) */
void kaw_title_demo_end(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w8(s, (uint16_t)(c->d + 0x96), 0x80);
  nat_w8(s, 0x002100, 0x80);
  nat_w8(s, 0x004200, 0);
  nat_w8(s, 0x00420C, 0);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = wram_get(s, W_DEMO_END);
  nat_setp(s, FLAG_C, c->a >= 2); nat_nz16(s, (uint16_t)(c->a - 2));
  jump_to(s, c->a == 2 ? 0x0EE4BA : 0x0EE446);
}

/* 04:B419 (jsl): 7F:657D = 0, then the screen script (04:B633, its commands
 * wait for frames: pushed and handed over, 3 bytes deeper; 04:B424, the
 * rtl, after it) */
void kaw_screen_script_run(Snes *s) {
  s->cpu.a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F657D, 0);
  nat_push8(s, 0x04); nat_push8(s, 0xB4); nat_push8(s, 0x23);   /* jsl $04b633 */
  jump_to(s, 0x04B633);
}
void kaw_rtl_only(Snes *s) { nat_rtl(s); }                  /* 04:B424 */

/* 04:B331 (jsl): the fade out, one step a frame: the VBlank count's low
 * byte cleared, the wait (04:B335, a native), then 04:B339 */
void kaw_fade_down_start(Snes *s) {
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  nat_w8(s, 0x0000AA, 0);
  jump_to(s, 0x04B335);
}
/* 04:B339: brightness (dp $96, low byte) down one; not 0: again (04:B331),
 * else 04:B33F (rep #$30 : rtl, a native) */
void kaw_fade_down_step(Snes *s) {
  uint8_t b = (uint8_t)(nat_r8(s, 0x000096) - 1);
  nat_w8(s, 0x000096, b);
  s->cpu.a = (s->cpu.a & 0xFF00) | b; nat_nz8(s, b);
  jump_to(s, b ? 0x04B331 : 0x04B33F);
}
void kaw_fade_down_end(Snes *s) {                            /* 04:B33F */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_rtl(s);
}

/* 0D:EC64 (jsl): the fade out, one step a frame (16-bit): the wait
 * (0D:EC66, a native) after rep #$30 */
void kaw_fade_out2_start(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  jump_to(s, 0x0DEC66);
}
/* 0D:EC6A (after the wait): the VBlank count cleared, the brightness down
 * one; not 0: the wait again, else 0D:EC73 */
void kaw_fade_out2_step(Snes *s) {
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t b = (uint16_t)(dp_get(s, DP_BRIGHTNESS) - 1);
  dp_set(s, DP_BRIGHTNESS, b);
  s->cpu.a = b; nat_nz16(s, b);
  jump_to(s, b ? 0x0DEC66 : 0x0DEC73);
}
/* 0D:EC73: brightness and NMI off ($2100, $4200, dp $96's low byte); rtl */
void kaw_fade_out2_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->p |= FLAG_M;                                            /* sep #$20 */
  uint32_t db = (uint32_t)c->db << 16;
  nat_w8(s, db | 0x2100, 0);
  nat_w8(s, db | 0x4200, 0);
  nat_w8(s, 0x000096, 0);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_rtl(s);
}

/* 0E:BF8F (jsr): the sound program: 05:8000 and 06:8000 copied to
 * 7E:2000 / 7E:A000 (the copy loops 0E:BF95, 0E:BFA4 are natives), then
 * uploaded to the sound CPU (0E:C0A4: its handshake steps are natives that
 * wait), the ports cleared. Here its glue: */
void kaw_sound_program_start(Snes *s) {                      /* 0E:BF8F: php, X = $8000 for the first copy */
  Cpu *c = &s->cpu;
  nat_push8(s, c->p);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->x = 0x8000; nat_nz16(s, c->x);
  jump_to(s, 0x0EBF95);
}
void kaw_sound_program_copy2(Snes *s) {                      /* 0E:BFA1: X = $8000 for the second */
  s->cpu.x = 0x8000; nat_nz16(s, 0x8000);
  jump_to(s, 0x0EBFA4);
}
void kaw_sound_program_upload(Snes *s) {                     /* 0E:BFB0: dp $14 = 7E:2000, jsr 0E:C0A4 (pushed, handed over) */
  Cpu *c = &s->cpu;
  dp_set(s, 0x14, 0x2000);
  c->p |= FLAG_M;                                            /* sep #$20 */
  c->a = 0x207E; nat_nz8(s, 0x7E);                           /* (lda #$2000 ... lda #$7e: B = $20) */
  nat_w8(s, 0x000016, 0x7E);
  nat_push8(s, 0xBF); nat_push8(s, 0xBD);
  jump_to(s, 0x0EC0A4);
}
void kaw_sound_upload_begin(Snes *s) {                       /* 0E:C0A4: php, Y = 0, A = $BBAA; on to the handshake (0E:C0AD) */
  Cpu *c = &s->cpu;
  nat_push8(s, c->p);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->y = 0;
  c->a = 0xBBAA; nat_nz16(s, 0xBBAA);
  jump_to(s, 0x0EC0AD);
}
void kaw_sound_program_end(Snes *s) {                        /* 0E:BFBE: the four ports cleared, plp, rts (the php's byte above the return) */
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  for (uint16_t a = 0x2140; a <= 0x2143; a++) nat_w8(s, db | a, 0);
  c->p = nat_pull8(s);
  nat_rts(s);
}

/* ---- screen scripts run by the frame (04:B517's loop), and their callers ---- */

static void push_ret_long(Snes *s, uint8_t bank, uint16_t last) {   /* a jsl's push: bank, then the address of its last byte */
  nat_push8(s, bank); nat_push8(s, (uint8_t)(last >> 8)); nat_push8(s, (uint8_t)last);
}
static void push_ret(Snes *s, uint16_t last) { nat_push8(s, (uint8_t)(last >> 8)); nat_push8(s, (uint8_t)last); }
void kaw_rts_only(Snes *s) { nat_rts(s); }

/* 04:B3AE (jsl): after 0D:E1AB, the end screen by the score (7F:6567 +
 * 7F:6569): 100 or more $01B0, none $020E, else $01EC, through 04:B419
 * (its commands wait for frames: pushed and handed over, 3 bytes deeper;
 * each jsl's rtl after it is a native of its own) */
void kaw_score_screen(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_call_long(s, 0x0DE1AB);
  uint16_t a = nat_r16(s, 0x7F6567), b = nat_r16(s, 0x7F6569);
  uint16_t sum = nat_adc16(s, a, b, false);                  /* clc : adc */
  uint16_t v = nat_adc16(s, sum, (uint16_t)~0x0064, true);   /* sec : sbc #$0064 */
  uint16_t id, last;
  if (!(v & 0x8000)) { id = 0x01B0; last = 0xB3CD; }
  else {
    sum = nat_adc16(s, a, b, false);
    nat_setp(s, FLAG_C, true); nat_nz16(s, sum);            /* cmp #$0000 */
    if (!sum) { id = 0x020E; last = 0xB3F3; }
    else { id = 0x01EC; last = 0xB3E7; }
  }
  c->a = id; nat_nz16(s, id);
  nat_w16(s, 0x7F6575, id);
  push_ret_long(s, 0x04, last);
  jump_to(s, 0x04B419);
}

/* 04:B3F5 (jsl): after 0D:E1AB, screen $023A through 04:B419 (handed over
 * as above) */
void kaw_screen_023a(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_call_long(s, 0x0DE1AB);
  c->a = 0x023A; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x023A);
  push_ret_long(s, 0x04, 0xB405);
  jump_to(s, 0x04B419);
}

/* 04:B4CB / 04:B4DF (jsr): the frame-by-frame script $0776 / $0782 (7F:6575,
 * its state 7F:6577 = 0) run by 04:B517 (it waits for frames: the jsr is
 * pushed and handed over, 2 bytes deeper; the rts after it a native) */
static void frame_script(Snes *s, uint16_t id, uint16_t last) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_w16(s, 0x7F6575, id);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6577, 0);
  push_ret(s, last);
  jump_to(s, 0x04B517);
}
void kaw_frame_script_0776(Snes *s) { frame_script(s, 0x0776, 0xB4DD); }
void kaw_frame_script_0782(Snes *s) { frame_script(s, 0x0782, 0xB4F1); }

/* 04:B517, each frame of the loop: the script's step (jsl 0E:E594, pushed
 * and handed over: a command can run a screen script that waits; 3 bytes
 * deeper), then 04:B51B */
void kaw_frame_script_step(Snes *s) {
  push_ret_long(s, 0x04, 0xB51A);
  jump_to(s, 0x0EE594);
}
/* 0E:E594 (jsl): 0E:E598 (jsr, pushed and handed over: 2 bytes deeper;
 * the rtl, 0E:E597, a native) */
void kaw_script_step_long(Snes *s) {
  push_ret(s, 0xE596);
  jump_to(s, 0x0EE598);
}
/* 04:B51B: the VBlank count cleared, then the two-frame wait (04:B51D) */
void kaw_frame_script_wait(Snes *s) {
  dp_set(s, DP_VBLANK_COUNT, 0);
  jump_to(s, 0x04B51D);
}
/* 04:B524 (after the wait): the script over (7F:6577 = 2): 04:B576; else
 * the next step, every second time with dp $DC and the VBlank count
 * cleared (04:B539) */
void kaw_frame_script_next(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x7F6577);
  nat_setp(s, FLAG_C, c->a >= 2); nat_nz16(s, (uint16_t)(c->a - 2));
  if (c->a == 2) { jump_to(s, 0x04B576); return; }
  uint16_t dc = (uint16_t)(dp_get(s, 0xDC) + 1);
  dp_set(s, 0xDC, dc);
  c->a = dc;
  nat_setp(s, FLAG_C, dc >= 2); nat_nz16(s, (uint16_t)(dc - 2));
  if (dc == 2) {
    dp_set(s, 0xDC, 0);
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
    dp_set(s, DP_VBLANK_COUNT, 0);
  }
  jump_to(s, 0x04B517);
}
/* 04:B43F, B453, B467, B47B, B48F (jsr, screen script commands): the
 * scrolling frame script $05D0 / $05DC / $0620 / $06D6 / $06E6 (7F:6575,
 * its state 7F:6577 = 0) run by 04:B541 (it waits for frames: the jsr is
 * pushed and handed over, 2 bytes deeper; the rts after it a native).
 * ($05D0 first seen in the fourth exploration round, level 1.) */
static void scroll_script(Snes *s, uint16_t id, uint16_t last) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_w16(s, 0x7F6575, id);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6577, 0);
  push_ret(s, last);
  jump_to(s, 0x04B541);
}
void kaw_scroll_script_05d0(Snes *s) { scroll_script(s, 0x05D0, 0xB451); }
void kaw_scroll_script_05dc(Snes *s) { scroll_script(s, 0x05DC, 0xB465); }
void kaw_scroll_script_0620(Snes *s) { scroll_script(s, 0x0620, 0xB479); }
void kaw_scroll_script_06d6(Snes *s) { scroll_script(s, 0x06D6, 0xB48D); }
void kaw_scroll_script_06e6(Snes *s) { scroll_script(s, 0x06E6, 0xB4A1); }
/* 04:B541 / B543, each frame of the scrolling loop: the script's step (jsl
 * 0E:E594, pushed and handed over, 3 bytes deeper), then 04:B547 */
void kaw_scroll_script_step(Snes *s) {
  push_ret_long(s, 0x04, 0xB546);
  jump_to(s, 0x0EE594);
}
void kaw_scroll_script_start(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  kaw_scroll_script_step(s);
}
/* 04:B547: the VBlank count cleared, then the two-frame wait (04:B549) */
void kaw_scroll_script_wait(Snes *s) {
  dp_set(s, DP_VBLANK_COUNT, 0);
  jump_to(s, 0x04B549);
}
/* 04:B550 (after the wait): the script over (7F:6577 = 2): 04:B576; else
 * the next step (04:B543), every second time with dp $DC cleared, the text
 * layer scrolled a pixel (dp $9E + 1 into BG1's horizontal scroll, $2111,
 * high byte 0) and the VBlank count cleared */
void kaw_scroll_script_next(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x7F6577);
  nat_setp(s, FLAG_C, c->a >= 2); nat_nz16(s, (uint16_t)(c->a - 2));
  if (c->a == 2) { jump_to(s, 0x04B576); return; }
  uint16_t dc = (uint16_t)(dp_get(s, 0xDC) + 1);
  dp_set(s, 0xDC, dc);
  c->a = dc;
  nat_setp(s, FLAG_C, dc >= 2); nat_nz16(s, (uint16_t)(dc - 2));
  if (dc == 2) {
    dp_set(s, 0xDC, 0);
    uint32_t db = (uint32_t)c->db << 16;
    uint16_t at = (uint16_t)(c->d + 0x9E);
    uint8_t v = (uint8_t)(nat_r8(s, at) + 1);                /* sep #$20 : inc $9e : lda $9e */
    nat_w8(s, at, v);
    c->a = (uint16_t)((c->a & 0xFF00) | v); nat_nz8(s, v);
    nat_w8(s, db | 0x2111, v);
    nat_w8(s, db | 0x2111, 0);
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
    dp_set(s, DP_VBLANK_COUNT, 0);
  }
  jump_to(s, 0x04B543);
}

/* 0E:E897 (jsl): the VBlank handler's second part at 00:80DB becomes
 * 00:8074, which uploads the BG1 text buffer once */
void kaw_text_upload_later(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = dp_get(s, DP_VBLANK2);
  nat_setp(s, FLAG_C, c->a >= 0x80DB); nat_nz16(s, (uint16_t)(c->a - 0x80DB));
  if (c->a == 0x80DB) { c->a = 0x8074; nat_nz16(s, c->a); dp_set(s, DP_VBLANK2, c->a); }
  nat_rtl(s);
}

/* 0D:EE73 (the menu $0148's setup, from 0E:ED74): digits 0-3, 5, 6 of
 * 7F:FF35 (every second byte) as characters ('0' + it, at 7F:642D) at column
 * 20, rows 6, 8, 10, 12, 16, 18 (0E:E839), then the upload (0E:E897) */
static void option_digits(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x0000); wr_dp(r, 0x2F, r->a);
  op_ldx(r, 0x0000);
  do {
    wr_dp(r, 0x59, r->x);
    uint8_t lo = (uint8_t)(r->x << 1);                       /* sep #$20 : txa : asl a : tax */
    r->a = (uint16_t)((r->a & 0xFF00) | lo);
    op_ldx(r, r->a);
    uint8_t ch = (uint8_t)(nat_r8(s, (0x7FFF35u + r->x) & 0xFFFFFF) + 0x30);   /* lda : clc : adc #$30 */
    { uint8_t m = (uint8_t)(ch - 0x30); bool v = (~(m ^ 0x30) & (m ^ ch) & 0x80) != 0;
      nat_setp(s, FLAG_C, m + 0x30 > 0xFF); nat_setp(s, FLAG_V, v); }
    nat_w8(s, 0x7F642D, ch);
    r->a = (uint16_t)(r->a & 0xFF00); nat_nz8(s, 0);
    nat_w8(s, 0x7F642E, 0);
    op_lda(r, 0x0014); wr_dp(r, 0x08, r->a);
    op_lda(r, 0x0006); op_clc(r); op_adc(r, rd_dp(r, 0x2F)); wr_dp(r, 0x0A, r->a);
    op_lda(r, 0x642D); wr_dp(r, 0x0C, r->a);
    op_lda(r, 0x007F); wr_dp(r, 0x0E, r->a);
    jsl_keep(r, 0x0EE839);
    op_ldx(r, rd_dp(r, 0x59));
    do {
      op_lda(r, rd_dp(r, 0x2F)); op_clc(r); op_adc(r, 0x0002); wr_dp(r, 0x2F, r->a);
      op_ldx(r, (uint16_t)(r->x + 1));
      op_cmp_v(r, r->x, 0x0004);
    } while (f_z(r));
    op_cmp_v(r, r->x, 0x0007);
  } while (!f_z(r));
  jsl_keep(r, 0x0EE897);
  regs_leave(r);
}
void kaw_option_digits(Snes *s) { option_digits(s); nat_rtl(s); }
/* 0E:ED74 (jsr): jsl 0D:EE73 ; rts */
void kaw_option_digits_near(Snes *s) {
  push_ret_long(s, 0x0E, 0xED77);
  option_digits(s);
  nat_rtl(s);
  nat_rts(s);
}

/* 04:B576 (the loop's end): HDMA and NMI off, forced blank ($80 in dp $96,
 * $2100); rts */
void kaw_frame_script_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->p |= FLAG_M;                                            /* sep #$20 */
  uint32_t db = (uint32_t)c->db << 16;
  nat_w8(s, db | 0x420C, 0);
  nat_w8(s, db | 0x4200, 0);
  c->a = (c->a & 0xFF00) | 0x80; nat_nz8(s, 0x80);
  nat_w8(s, 0x000096, 0x80);
  nat_w8(s, db | 0x2100, 0x80);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_rts(s);
}

/* 04:B425 (jsr, a screen script's command): VBlank handler $8045, NMI and
 * the joypad read on ($4200 = $81), brightness 0 (dp $96, $2100), then
 * 04:B5B7 (it can wait for frames: pushed and handed over, 3 bytes deeper;
 * the rts after it, 04:B43E, a native) */
void kaw_screen_level_on(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0x8045; dp_set(s, DP_VBLANK, 0x8045);
  c->p |= FLAG_M;                                            /* sep #$20 */
  uint32_t db = (uint32_t)c->db << 16;
  nat_w8(s, db | 0x4200, 0x81);
  nat_w8(s, 0x000096, 0);
  nat_w8(s, db | 0x2100, 0);
  c->a = (c->a & 0xFF00) | 0x81; nat_nz8(s, 0x81);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  push_ret_long(s, 0x04, 0xB43D);
  jump_to(s, 0x04B5B7);
}

/* 0E:E8A4: a menu screen's script ($0852) through 04:B633 (its commands
 * wait for frames: pushed and handed over, 3 bytes deeper); 0E:E8AF after */
void kaw_menu_script(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x0852; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x0852);
  nat_push8(s, 0x0E); nat_push8(s, 0xE8); nat_push8(s, 0xAE);   /* jsl $04b633 */
  jump_to(s, 0x04B633);
}

/* ---- the ending (0E:E3BD): the credits and the parade, between waits ---- */

/* 0E:E3DE: input mode and the scene script's command (0E:E598), with the
 * leader (dp $FC) kept on the stack; the frame's work (timers, the
 * per-frame tables, the units, objects, lists, the grid, sprites); then
 * the end when the script's state (7F:6577) is 2 or 3 (0E:E445, rtl), else
 * the VBlank wait (0E:E41D) */
static void ending_frame(Snes *s) {
  Cpu *c = &s->cpu;
  nat_call_long(s, 0x04C111);
  nat_call_near(s, 0xE598);
  uint16_t v = dp_get(s, DP_LEADER);
  c->a = v; nat_nz16(s, v);
  nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);   /* pha */
  nat_call_near(s, 0x82CE);
  nat_call_long(s, 0x04CCD9);
  nat_call_long(s, 0x04CBC1);
  nat_call_long(s, 0x04D200);
  nat_call_long(s, 0x04B80A);
  nat_call_near(s, 0xE258);
  nat_call_near(s, 0x875F);
  nat_call_long(s, 0x04C564);
  nat_call_long(s, 0x04B915);
  nat_call_near(s, 0x84F3);
  v = nat_pull8(s); v |= (uint16_t)(nat_pull8(s) << 8);       /* pla : sta $fc */
  dp_set(s, DP_LEADER, v);
  uint16_t st = nat_r16(s, 0x7F6577);
  c->a = st;
  if (st == 2) { nat_setp(s, FLAG_C, true); nat_nz16(s, 0); jump_to(s, 0x0EE445); return; }
  nat_setp(s, FLAG_C, st >= 3); nat_nz16(s, (uint16_t)(st - 3));  /* cmp #$0003 */
  jump_to(s, st == 3 ? 0x0EE445 : 0x0EE41D);
}

/* 0E:E3BD: dp $DC, the brightness, $AC/$AE/$B0 and the VBlank count 0, the
 * script 7F:6575 = $016A (state 7F:6577 0), 7F:6477 = 1; its first frame */
void kaw_ending_start(Snes *s) {
  dp_set(s, 0xDC, 0); dp_set(s, DP_BRIGHTNESS, 0);
  dp_set(s, 0xAC, 0); dp_set(s, 0xAE, 0); dp_set(s, 0xB0, 0); dp_set(s, DP_VBLANK_COUNT, 0);
  nat_w16(s, 0x7F6575, 0x016A); nat_w16(s, 0x7F6577, 0);
  nat_w16(s, 0x7F6477, 1);
  s->cpu.a = 1; nat_nz16(s, 1);                              /* (lda #1 ; sta) */
  ending_frame(s);
}

/* 0E:E424 (after the wait, every second frame): the camera at ($24, $24)
 * with the 0 high words ($9E/$A0, $A2/$A4), the camera's map address and
 * scroll values (0F:ECA7, 0F:F3E1), $B6 = $B2, the VBlank count 0, $8C = 1;
 * the next frame (0E:E3DE) */
void kaw_ending_next_frame(Snes *s) {
  dp_set(s, 0x9E, 0x24); dp_set(s, 0xA0, 0x24);
  dp_set(s, 0xA2, 0); dp_set(s, 0xA4, 0);
  nat_call_long(s, 0x0FECA7);
  nat_call_long(s, 0x0FF3E1);
  dp_set(s, 0xB6, dp_get(s, 0xB2));
  dp_set(s, DP_VBLANK_COUNT, 0);
  s->cpu.a = 1; nat_nz16(s, 1);
  dp_set(s, 0x8C, 1);
  ending_frame(s);
}

/* 0E:E4FA: timers, the two per-frame tables, the selected unit, the grid
 * cleared; then the first VBlank wait (0E:E50D) */
void kaw_scene_first_half(Snes *s) {
  nat_call_near(s, 0x82CE);
  nat_call_long(s, 0x04CCD9);
  nat_call_long(s, 0x04CBC1);
  nat_call_long(s, 0x04D200);
  nat_call_long(s, 0x04B80A);
  jump_to(s, 0x0EE50D);
}

/* 0E:E514: units being made, all objects, lists, the grid, sprites, the
 * camera's map address, scroll values, counters; then the leader pulled
 * back (0E:E530, pushed by 0E:E4F7: the stack 2 bytes higher at 0E:E533) */
void kaw_scene_second_half(Snes *s) {
  nat_call_near(s, 0xE258);
  nat_call_near(s, 0x875F);
  nat_call_long(s, 0x04C564);
  nat_call_long(s, 0x04B915);
  nat_call_long(s, 0x0FECAD);
  nat_call_long(s, 0x0FF3E1);
  nat_call_near(s, 0x9360);
  nat_call_near(s, 0x84F3);
  uint16_t v = nat_pull8(s); v |= (uint16_t)(nat_pull8(s) << 8);   /* pla : sta $fc (pushed at 0E:E4F7) */
  dp_set(s, DP_LEADER, v);
  s->cpu.a = v; nat_nz16(s, v);
  jump_to(s, 0x0EE533);
}

/* 0E:E533: the scene ends when its state (7F:6577) is 2 or 3 (0E:E593,
 * rts); a button pressed while skipping is allowed (7F:6573) jumps the
 * script to $05BC; then the second VBlank wait (0E:E577). In mouse mode
 * (0E:E547) the mouse is read (04:C15C) and its button bit 0 (DB $1FBB)
 * is the button pressed. */
void kaw_scene_checks(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t st = wram_get(s, W7F(0x6577));
  c->a = st;
  nat_setp(s, FLAG_C, st >= 2); nat_nz16(s, (uint16_t)(st - 2));
  if (st == 2) { jump_to(s, 0x0EE593); return; }
  nat_setp(s, FLAG_C, st >= 3); nat_nz16(s, (uint16_t)(st - 3));
  if (st == 3) { jump_to(s, 0x0EE593); return; }
  c->a = wram_get(s, W_POINTER_MODE);
  nat_nz16(s, c->a);
  if (c->a) {
    nat_call_long(s, 0x04C15C);
    c->a = nat_r16(s, (((uint32_t)c->db << 16) + 0x1FBB) & 0xFFFFFF) & 1;
  } else c->a = dp_get(s, DP_JOY);
  nat_nz16(s, c->a);
  if (c->a) {
    c->a = wram_get(s, W7F(0x6573));
    nat_setp(s, FLAG_C, true); nat_nz16(s, c->a);          /* cmp #$0000 */
    if (c->a) {
      wram_set(s, W_SCRIPT_CURSOR, 0x05BC);
      wram_set(s, W7F(0x6577), 0);
      c->a = 0;
      wram_set(s, W7F(0x6573), 0);
      nat_nz16(s, 0);
    }
  }
  jump_to(s, 0x0EE577);
}

/* 0E:E57E (after the second VBlank): the camera at x $124, y 0, the VBlank
 * count back to 0, dp $8C = 1; then the next frame */
void kaw_scene_next_frame(Snes *s) {
  dp_set(s, DP_CAMERA_X, 0x0124);
  dp_set(s, DP_MAP_SCROLL_X, 0x0124);
  dp_set(s, DP_CAMERA_Y, 0);
  dp_set(s, DP_MAP_SCROLL_Y, 0);
  dp_set(s, DP_VBLANK_COUNT, 0);
  s->cpu.a = 1;
  nat_nz16(s, 1);
  dp_set(s, 0x8C, 1);
  scene_frame_start(s);
}

/* 02:DD24 (jsl from the reset handler 00:8000, once): the hardware at
 * power-on. Screen off (forced blank, $2100 = $8F), every PPU and CPU I/O
 * register to its start value (the double-write ones twice; VRAM increment
 * after the high byte, Mode 7 matrix identity, $2130 = $30, colour math
 * backdrop $E0, joypad I/O port $FF), then VRAM cleared (64K word writes:
 * the whole of it, twice), OAM's 128 sprites at (-2, -2) with tile 0 and
 * the high table cleared, the direct page and WRAM from 7E:2000 to 7F:FFFF
 * zeroed. Ends with D = 0, DB = 0, A = X = Y = 0, 16-bit registers. */
void kaw_boot_init(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
#define IO(a, v) nat_w8(s, db | (a), (uint8_t)(v))
  IO(0x2100, 0x8F);
  static const uint16_t once[] = { 0x2101, 0x2102, 0x2103, 0x2105, 0x2106, 0x2107, 0x2108, 0x2109,
                                   0x210A, 0x210B, 0x210C };
  for (size_t i = 0; i < sizeof once / sizeof once[0]; i++) IO(once[i], 0);
  for (uint16_t a = 0x210D; a <= 0x2114; a++) { IO(a, 0); IO(a, 0); }   /* scroll offsets */
  IO(0x2115, 0x80); IO(0x2116, 0); IO(0x2117, 0); IO(0x211A, 0);
  IO(0x211B, 0); IO(0x211B, 1);                                         /* Mode 7 matrix: A = 1 */
  IO(0x211C, 0); IO(0x211C, 0); IO(0x211D, 0); IO(0x211D, 0);
  IO(0x211E, 0); IO(0x211E, 1);                                         /* D = 1 */
  IO(0x211F, 0); IO(0x211F, 0); IO(0x2120, 0); IO(0x2120, 0);
  for (uint16_t a = 0x2121; a <= 0x212F; a++) IO(a, 0);
  IO(0x2130, 0x30); IO(0x2131, 0); IO(0x2132, 0xE0); IO(0x2133, 0);
  IO(0x4200, 0); IO(0x4201, 0xFF);
  for (uint16_t a = 0x4202; a <= 0x420D; a++) IO(a, 0);
#undef IO
  c->e = false;                                                         /* clc ; xce (C = old E = 0) */
  c->d = 0; c->db = 0;
  nat_w8(s, 0x2116, 0); nat_w8(s, 0x2117, 0);
  for (int i = 0; i < 0x10000; i++) { nat_w8(s, 0x2118, 0); nat_w8(s, 0x2119, 0); }
  nat_w8(s, 0x2102, 0); nat_w8(s, 0x2103, 0);
  for (int i = 0; i < 0x80; i++) {
    nat_w8(s, 0x2104, 0xFE); nat_w8(s, 0x2104, 0xFE); nat_w8(s, 0x2104, 0); nat_w8(s, 0x2104, 0);
  }
  for (int i = 0; i < 0x40; i++) nat_w8(s, 0x2104, 0);
  for (uint32_t a = 0; a < 0x100; a++) nat_w8(s, a, 0);
  for (uint32_t a = 0x7E2000; a < 0x800000; a++) nat_w8(s, a, 0);
  c->a = 0; c->x = 0; c->y = 0;
  c->p = (uint8_t)((c->p & ~(FLAG_M | FLAG_X | FLAG_N)) | FLAG_Z | FLAG_C);   /* rep #$30; cpx: C; inx: Z */
  nat_rtl(s);
}

/* 0E:81B4: the gameplay loop's start: the cutscene script's state, 7F:63B1,
 * 00:0023, dp $AC / $AE / $B0 / $DC and 7F:6567 cleared; the status bar's
 * unit type 1 ($011A, 00:0799); the leader's object (dp $E4) state 4, $3C =
 * $F1; the level's music to the sound CPU ($2140: 0B:D9C0 + level - 1 when
 * 7F:65E7 is set; else music 1, never seen in play);
 * brightness 0; then the loop (0E:8219) */
void kaw_gameplay_start(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  op_lda(r, 0x0000);
  nat_w16(s, 0x7F65FB, 0); nat_w16(s, 0x7F6575, 0); nat_w16(s, 0x7F6577, 0);
  nat_w16(s, 0x7F63B1, 0); nat_w16(s, 0x000023, 0);
  wr_dp(r, 0xAC, 0); wr_dp(r, 0xAE, 0); wr_dp(r, 0xB0, 0); wr_dp(r, 0xDC, 0);
  op_lda(r, 0x0000); nat_w16(s, 0x7F6567, 0);
  op_lda(r, 0x0001); wr_abs(r, 0x011A, 0, r->a); nat_w16(s, 0x000799, r->a);
  op_ldx(r, rd_dp(r, 0xE4));
  op_lda(r, 0x0004); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, 0x00F1); wr_f(r, r->x, OBJ_LAYER, r->a);
  op_lda(r, nat_r16(s, 0x7F65E7));
  bool own = !f_z(r);
  s->cpu.p |= FLAG_M;                                        /* sep #$20 ; rep #$10 */
  uint8_t v = 0x01;                                          /* 0E:8209: music 1 (never seen in play) */
  if (own) {
    op_ldx(r, (uint16_t)(rd_dp(r, DP_LEVEL) - 1));           /* ldx $fe ; dex */
    v = nat_r8(s, (0x0BD9C0u + r->x) & 0xFFFFFF);
  }
  r->a = (uint16_t)((r->a & 0xFF00) | v); nat_nz8(s, v);
  nat_w8(s, 0x002140, (uint8_t)r->a);
  s->cpu.p &= (uint8_t)~FLAG_M;                              /* rep #$20 */
  wr_dp(r, DP_BRIGHTNESS, 0);
  wr_dp(r, DP_VBLANK_COUNT, 0);
  regs_leave(r);
  jump_to(s, 0x0E8219);
}

/* 0E:E92F: the menu loop's frame after its input (0E:E92B, jsl 04:C111, where
 * the menus layer hooks in: menus.c): the mouse (04:C15C), the scroll
 * accumulators (0D:F009), all objects (0E:875F: the pointer, the buttons);
 * when a button has chosen where to go (7F:6603) on to the fade-out and the
 * jump there (0E:E940, original: it waits for frames), else the VBlank wait
 * (0E:E953) */
void kaw_menu_frame(Snes *s) {
  Cpu *c = &s->cpu;
  nat_call_long(s, 0x04C15C);
  nat_call_long(s, 0x0DF009);
  nat_call_near(s, 0x875F);
  c->a = nat_r16(s, 0x7F6603);                               /* lda $7f6603 */
  nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x0EE940 : 0x0EE953);
}

/* 0E:E957 (after the menu loop's VBlank wait): sprites (0F:ECA7), dp $8C =
 * 1, the VBlank count back to 0, the brightness noted (7F:5268); fading in
 * (below 15), on to its step (0E:E96F: inc $96, which the menus layer
 * replaces with a faster one), else the next frame (0E:E92B) */
void kaw_menu_after_vblank(Snes *s) {
  Cpu *c = &s->cpu;
  nat_call_long(s, 0x0FECA7);
  dp_set(s, 0x8C, 1); c->a = 1;
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t b = dp_get(s, DP_BRIGHTNESS);
  nat_w16(s, 0x7F5268, b);
  c->a = b;
  nat_setp(s, FLAG_C, b >= 0x0F); nat_nz16(s, (uint16_t)(b - 0x0F));   /* cmp #$000f */
  jump_to(s, b == 0x0F ? 0x0EE92B : 0x0EE96F);
}

/* 0E:E8AF: a menu screen's setup after its screen script ($0852, run by
 * 04:B633 from 0E:E8A4, original: its commands wait for frames), up to the
 * menu loop's top (0E:E92B, where the menus layer hooks in): the VBlank
 * handler $806A, then by the screen (7F:6601): $0148 also runs 0E:ED74;
 * brightness 0 and the script words 7F:6575 / 6577 cleared. Screens $0356
 * (two texts), $02CC (the options texts, 0D:F12E) and $0380 (0D:F238)
 * instead, never seen in play */
void kaw_menu_setup(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0x806A; dp_set(s, DP_VBLANK, c->a);
  c->a = nat_r16(s, 0x7F6601);
  static const uint16_t other[] = { 0x0356, 0x02CC, 0x0380 };
  for (int i = 0; i < 3; i++) {
    nat_setp(s, FLAG_C, c->a >= other[i]); nat_nz16(s, (uint16_t)(c->a - other[i]));
    if (c->a != other[i]) continue;
    if (i == 0) {                                            /* E8E3: two texts (the level's from 0D:8003) */
      Regs rr = regs_enter(s), *r = &rr;
      op_lda(r, 0x000E); wr_dp(r, 0x08, r->a);
      op_lda(r, 0x0008); wr_dp(r, 0x0A, r->a);
      op_lda(r, 0x8000); wr_dp(r, 0x0C, r->a);
      op_lda(r, 0x000D); wr_dp(r, 0x0E, r->a);
      jsl_keep(r, 0x0EE839);
      op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_asl(r); op_tax(r);
      op_lda(r, rd_long(r, 0x0D8003, r->x)); wr_dp(r, 0x0C, r->a);
      op_lda(r, rd_long(r, 0x0D8005, r->x)); wr_dp(r, 0x0E, r->a);
      op_lda(r, 0x0001); wr_dp(r, 0x08, r->a);
      op_lda(r, 0x000A); wr_dp(r, 0x0A, r->a);
      jsl_keep(r, 0x0EE839);
      jsl_keep(r, 0x0EE897);
      regs_leave(r);
    } else nat_call_long(s, i == 1 ? 0x0DF12E : 0x0DF238);  /* E927: the options texts; E921 */
    jump_to(s, 0x0EE92B);                                    /* (brightness and script words left as they are) */
    return;
  }
  nat_setp(s, FLAG_C, c->a >= 0x0148); nat_nz16(s, (uint16_t)(c->a - 0x0148));
  if (c->a == 0x0148) nat_call_near(s, 0xED74);
  dp_set(s, DP_BRIGHTNESS, 0);
  c->a = 0; nat_w16(s, 0x7F6575, 0); nat_w16(s, 0x7F6577, 0);
  nat_nz16(s, 0);
  jump_to(s, 0x0EE92B);
}

/* 0E:93AA: the original pause, split at its waits (each `lda $aa : cmp #2 :
 * bcc`, two frames, stays original): dims the screen from 15 to 8, one step
 * per wait; reads the input (04:C111, 04:C15C) and 0E:E974 until it says
 * to go on (dp $08); then brightens back to 15 (the step 0E:93EF is the
 * menus layer's, menus.c). Not at full brightness: nothing */
void kaw_pause_start(Snes *s) {                              /* 0E:93AA */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->a = dp_get(s, DP_BRIGHTNESS);
  nat_setp(s, FLAG_C, c->a >= 0x000F); nat_nz16(s, (uint16_t)(c->a - 0x000F));
  jump_to(s, c->a == 0x000F ? 0x0E93B5 : 0x0E93F3);
}
void kaw_pause_dim(Snes *s) {                                /* 0E:93BC (after a wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = (uint16_t)(dp_get(s, DP_BRIGHTNESS) - 1); dp_set(s, DP_BRIGHTNESS, c->a);
  nat_setp(s, FLAG_C, c->a >= 0x0008); nat_nz16(s, (uint16_t)(c->a - 0x0008));
  jump_to(s, c->a == 0x0008 ? 0x0E93C7 : 0x0E93B5);
}
void kaw_pause_input(Snes *s) {                              /* 0E:93CE (after a wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  nat_call_long(s, 0x04C111);
  nat_call_long(s, 0x04C15C);
  nat_call_near(s, 0xE974);
  c->a = dp_get(s, 0x08); nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x0E93DF : 0x0E93C7);
}
/* 0E:E96F / 0E:93EF: inc $96 (the brightness, 16-bit) and back round the
 * menu loop (0E:E92B) / to the pause's fade-in wait (0E:93DF). The menus
 * layer (menus.c) puts its faster fade-in here in enhanced mode */
static void brighten_then(Snes *s, uint32_t to) {
  uint16_t v = (uint16_t)(dp_get(s, DP_BRIGHTNESS) + 1);
  dp_set(s, DP_BRIGHTNESS, v);
  nat_nz16(s, v);
  jump_to(s, to);
}
void kaw_menu_brighten(Snes *s) { brighten_then(s, 0x0EE92B); }
void kaw_pause_brighten_step(Snes *s) { brighten_then(s, 0x0E93DF); }
void kaw_pause_brighten(Snes *s) {                           /* 0E:93E6 (after a wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = dp_get(s, DP_BRIGHTNESS);
  nat_setp(s, FLAG_C, c->a >= 0x000F); nat_nz16(s, (uint16_t)(c->a - 0x000F));
  jump_to(s, c->a == 0x000F ? 0x0E93F3 : 0x0E93EF);
}

/* ---- The frame waits: `lda $aa : beq *` or `lda $aa : cmp #n : bcc *` ----
 *
 * The main code waits for the VBlank handler to count frames in dp $AA. One
 * native runs all these loops: it reads the counter and, until it's there,
 * lets emulated time pass (the loop's own cycles per pass) up to the end of
 * the current scanline, then leaves at the loop so line events, the NMI and
 * the frame go on as usual; once the count has come it leaves at the loop's
 * exit, registers and flags as the loop leaves them. Under verify it does
 * one pass, as far as the original goes, and only the pass that leaves is
 * verified (a guard). Exec hooks at a loop (the editor's,
 * the sandbox's at 0E:822F) still run at each dispatch, and exactly one of
 * those sees the count arrived. */
typedef struct { uint32_t addr; uint16_t n; uint8_t m8; } FrameWait;   /* n = 0: the beq form; m8: cmp #n is 8-bit */
static const FrameWait frame_waits[] = {
  { 0x04B335, 0, 0 }, { 0x04B51D, 2, 0 }, { 0x04B549, 2, 0 }, { 0x04B625, 0, 0 },
  { 0x0DE3BA, 0, 0 }, { 0x0DE459, 4, 0 }, { 0x0DE469, 0, 0 }, { 0x0DEC0B, 0, 0 }, { 0x0DEC66, 0, 0 },
  { 0x0DF750, 0, 0 },
  { 0x0E822F, 1, 0 }, { 0x0E8273, 2, 0 }, { 0x0E828D, 2, 0 }, { 0x0E82BD, 5, 0 },
  { 0x0E93B5, 2, 0 }, { 0x0E93C7, 2, 0 }, { 0x0E93DF, 2, 0 },
  { 0x0EBC6C, 10, 1 },
  { 0x0EE41D, 2, 0 }, { 0x0EE50D, 1, 0 }, { 0x0EE577, 2, 0 }, { 0x0EE953, 0, 0 }, { 0x0EEF84, 3, 0 },
};
enum { WAIT_PASS_BEQ = 54, WAIT_PASS_CMP = 78, WAIT_PASS_CMP8 = 62 };   /* master cycles per pass (slow ROM, WRAM) */
static uint16_t wait_len(const FrameWait *w) { return w->n ? (w->m8 ? 6 : 7) : 4; }   /* the loop's bytes */

void kaw_frame_wait(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t at = ((uint32_t)c->pb << 16) | c->pc;
  const FrameWait *w = NULL;
  for (size_t i = 0; i < sizeof frame_waits / sizeof frame_waits[0]; i++)
    if (frame_waits[i].addr == at) { w = &frame_waits[i]; break; }
  if (!w) return;                                            /* (not registered here) */
  bool once = s->native_mode == SNES_NATIVE_VERIFY, m8 = c->p & FLAG_M;
  uint64_t deadline = s->line_start + MASTER_PER_LINE;
  for (;;) {
    uint16_t v = m8 ? nat_r8(s, (uint16_t)(c->d + DP_VBLANK_COUNT)) : dp_get(s, DP_VBLANK_COUNT);
    bool done;
    if (m8) {
      c->a = (uint16_t)((c->a & 0xFF00) | v);
      if (w->n) { nat_setp(s, FLAG_C, v >= w->n); nat_nz8(s, (uint8_t)(v - w->n)); done = v >= w->n; }
      else { nat_nz8(s, (uint8_t)v); done = v != 0; }
    } else {
      c->a = v;
      if (w->n) { nat_setp(s, FLAG_C, v >= w->n); nat_nz16(s, (uint16_t)(v - w->n)); done = v >= w->n; }
      else { nat_nz16(s, v); done = v != 0; }
    }
    nat_charge(s, w->n ? (w->m8 ? WAIT_PASS_CMP8 : WAIT_PASS_CMP) : WAIT_PASS_BEQ);
    if (done) { c->pc = (uint16_t)(c->pc + wait_len(w)); return; }
    if (once || s->master >= deadline) return;
  }
}

/* the guard: under verify only the pass that leaves (one a wait; the other
 * passes are the original's, one lda / cmp / branch each) */
static bool frame_wait_done(Snes *s) {
  if (s->native_mode != SNES_NATIVE_VERIFY) return true;
  uint32_t at = ((uint32_t)s->cpu.pb << 16) | s->cpu.pc;
  for (size_t i = 0; i < sizeof frame_waits / sizeof frame_waits[0]; i++)
    if (frame_waits[i].addr == at) {
      uint16_t v = (s->cpu.p & FLAG_M) ? nat_r8(s, (uint16_t)(s->cpu.d + DP_VBLANK_COUNT)) : dp_get(s, DP_VBLANK_COUNT);
      if (s->cpu.p & FLAG_M) v &= 0xFF;
      return frame_waits[i].n ? v >= frame_waits[i].n : v != 0;
    }
  return false;
}

void kaw_frame_waits_install(Snes *s) {
  for (size_t i = 0; i < sizeof frame_waits / sizeof frame_waits[0]; i++) {
    uint32_t exits[2] = { frame_waits[i].addr, frame_waits[i].addr + wait_len(&frame_waits[i]) };
    snes_set_native_jump(s, frame_waits[i].addr, kaw_frame_wait, "frame_wait", 0, exits, 2);
    snes_set_native_guard(s, frame_waits[i].addr, frame_wait_done);
  }
}

/* 0E:8294: the gameplay loop's end (a level left: 7F:6465 set), after each
 * two-frame wait (0E:828D): the screen dims one step; at 0 the VBlank
 * handler $8051, 00:0799 / 079B cleared, colour math windows and HDMA off,
 * forced blank, then the 5-frame wait (0E:82BD); after it (0E:82C4) NMI and
 * auto-joypad off (a 16-bit store: $4201 too), 0D:E198, and the loop's rtl */
void kaw_gameplay_fade_out(Snes *s) {                        /* 0E:8294 (after the wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t b = (uint16_t)(dp_get(s, DP_BRIGHTNESS) - 1);
  dp_set(s, DP_BRIGHTNESS, b); nat_nz16(s, b);
  if (b) { jump_to(s, 0x0E828D); return; }
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0x8051; dp_set(s, DP_VBLANK, c->a);
  c->a = 0; nat_w16(s, 0x000799, 0); nat_w16(s, 0x00079B, 0);
  c->p |= FLAG_M;                                            /* sep #$20 */
  nat_w8(s, 0x00212E, 0); nat_w8(s, 0x00420C, 0);
  c->a = 0x0080; nat_w8(s, 0x002100, 0x80); nat_nz8(s, 0x80);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  dp_set(s, DP_VBLANK_COUNT, 0);
  jump_to(s, 0x0E82BD);
}
void kaw_gameplay_end(Snes *s) {                             /* 0E:82C4 (after the wait; rtl) */
  nat_w16(s, 0x004200, 0);
  s->cpu.p &= (uint8_t)~FLAG_M;                              /* rep #$20 */
  nat_call_long(s, 0x0DE198);
  nat_rtl(s);
}

/* ---- The game's start (0E:8000, once from the reset handler) ----
 *
 * After the sound data and driver (0E:BF8F, left to the original: it waits
 * on the APU): sound and unit state set up (7F:65E7..65FF, 00:07D1,
 * 0D:EAC1, 0D:E198, 0D:F039), then a delay of $FA00 passes of `nop : nop :
 * inx : cpx #$fa00 : bne` (88 master cycles a pass, about 16 frames) for
 * the sound driver to start, then command $10 to APU port 0. The delay is a
 * wait like the frame waits: it lets time pass to the end of the scanline
 * and leaves at the loop (X = the pass) so the frame goes on; under verify
 * one pass, and only the last pass is verified (a guard). */
void kaw_boot_setup(Snes *s) {                               /* 0E:8004, to 0E:803C */
  Cpu *c = &s->cpu;
  nat_w16(s, 0x7F65E9, 0x007F);
  nat_w16(s, 0x7F65E7, 0x0001);
  nat_w16(s, 0x7F65F9, 0); nat_w16(s, 0x0007D1, 0); nat_w16(s, 0x7F65EB, 0);
  nat_w16(s, 0x7F65FF, 0); nat_w16(s, 0x7F65ED, 0); nat_w16(s, 0x7F65EF, 0);
  c->a = 0; nat_nz16(s, 0);
  nat_call_long(s, 0x0DEAC1);
  nat_call_long(s, 0x0DE198);
  nat_call_long(s, 0x0DF039);
  c->x = 0; nat_nz16(s, 0);
  jump_to(s, 0x0E803C);
}

enum { BOOT_DELAY_PASS = 88, BOOT_DELAY_LAST = 82, BOOT_DELAY_N = 0xFA00 };
void kaw_boot_delay(Snes *s) {                               /* 0E:803C, to 0E:804E */
  Cpu *c = &s->cpu;
  bool once = s->native_mode == SNES_NATIVE_VERIFY;
  uint64_t deadline = s->line_start + MASTER_PER_LINE;
  for (;;) {
    c->x = (uint16_t)(c->x + 1);
    nat_setp(s, FLAG_C, c->x >= BOOT_DELAY_N); nat_nz16(s, (uint16_t)(c->x - BOOT_DELAY_N));
    if (c->x == BOOT_DELAY_N) {
      nat_charge(s, BOOT_DELAY_LAST);
      c->p |= FLAG_M;                                        /* sep #$20 */
      c->a = (uint16_t)((c->a & 0xFF00) | 0x10); nat_nz8(s, 0x10);
      nat_w8(s, 0x002140, 0x10);
      c->p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
      jump_to(s, 0x0E804E);
      return;
    }
    nat_charge(s, BOOT_DELAY_PASS);
    if (once || s->master >= deadline) return;
  }
}
static bool boot_delay_last(Snes *s) {
  return s->native_mode != SNES_NATIVE_VERIFY || s->cpu.x == BOOT_DELAY_N - 1;
}

/* 0D:F039 (jsl): 7F:641B..642A (16 bytes) = 1 */
void kaw_flags_641b_init(Snes *s) {
  Cpu *c = &s->cpu;
  c->p |= FLAG_M;                                            /* sep #$20 */
  for (uint16_t x = 0; x < 0x10; x++) nat_w8(s, 0x7F641Bu + x, 1);
  c->a = (uint16_t)((c->a & 0xFF00) | 1);
  c->x = 0x0010; nat_setp(s, FLAG_C, true); nat_nz16(s, 0);  /* (cpx #$0010 : bne) */
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_rtl(s);
}

/* 00:8000 (the reset vector): interrupts off, native mode, D = 0, the stack
 * at 01FF, 8-bit registers, DB = 0, interrupts on, then the boot setup
 * (jsl $02dd24, pushed and handed over). Verified by instruction count (13):
 * the stack pointer it starts with is whatever power-on left. */
void kaw_reset(Snes *s) {
  Cpu *c = &s->cpu;
  c->p |= FLAG_I;                                            /* sei */
  nat_setp(s, FLAG_C, c->e); c->e = false;                   /* clc : xce */
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0; c->d = 0;                                        /* lda #0 : tcd */
  c->x = 0x01FF; c->s = 0x01FF;                              /* ldx : txs */
  c->p |= FLAG_M | FLAG_X; c->x &= 0xFF; c->y &= 0xFF;       /* sep #$30 */
  nat_push8(s, 0); c->db = nat_pull8(s); nat_nz8(s, 0);      /* pha : plb */
  c->p &= (uint8_t)~FLAG_I;                                  /* cli */
  nat_push8(s, 0x00); nat_push8(s, 0x80); nat_push8(s, 0x15);   /* jsl $02dd24 */
  c->pb = 0x02; c->pc = 0xDD24;
}
/* 00:8016: jsl $0e8000 (the game; it never returns) */
void kaw_reset_game(Snes *s) {
  Cpu *c = &s->cpu;
  nat_push8(s, 0x00); nat_push8(s, 0x80); nat_push8(s, 0x19);
  c->pb = 0x0E; c->pc = 0x8000;
}
/* 0E:8000: the sound driver's upload (0E:BF8F, pushed and handed over: it
 * waits for the sound CPU), then 0E:8004 */
void kaw_boot_sound(Snes *s) {
  Cpu *c = &s->cpu;
  nat_push8(s, 0x0E); nat_push8(s, 0x80); nat_push8(s, 0x03);
  c->pc = 0xBF8F;
}

void kaw_boot_install(Snes *s) {
  static const uint32_t setup_ex[] = { 0x0E803C }, delay_ex[] = { 0x0E803C, 0x0E804E }, to_bf8f[] = { 0x0EBF8F };
  snes_set_native_steps(s, 0x008000, kaw_reset, "reset", 0, 13);
  snes_set_native_steps(s, 0x008016, kaw_reset_game, "reset_game", 0, 1);
  snes_set_native_jump(s, 0x0E8000, kaw_boot_sound, "boot_sound", 0, to_bf8f, 1);
  snes_set_native_frame(s, 0x0E8000, -3);
  snes_set_native_jump(s, 0x0E8004, kaw_boot_setup, "boot_setup", 0, setup_ex, 1);
  snes_set_native_jump(s, 0x0E803C, kaw_boot_delay, "boot_delay", 0, delay_ex, 2);
  snes_set_native_guard(s, 0x0E803C, boot_delay_last);
  snes_set_native(s, 0x0DF039, kaw_flags_641b_init, "flags_641b_init", SNES_NATIVE_RTL);
}

/* 0E:BC1C (jsl, starting a level's gameplay): the panel graphics from
 * 7F:E70B queued for VBlank (00:8377), the level VBlank handler ($8045),
 * and 0E:830B's panel state $0B with its timer at $16 */
void kaw_panel_start(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x19, 0x007F);
  dp_set(s, DP_PANEL_SRC, 0xE70B);
  dp_set(s, DP_VBLANK_JOB, 0x8377);
  dp_set(s, DP_VBLANK, 0x8045);
  dp_set(s, DP_PANEL_STATE, 0x000B);
  dp_set(s, DP_PANEL_TIMER, 0x0016);
  c->a = 0x0016; nat_nz16(s, c->a);
  nat_rtl(s);
}

/* ---- The game's main flow (0E:804E..0E:8152) ----
 *
 * A chain of jsl's, each to a routine that waits for frames (the scene
 * driver, level loading, the menus): every straight piece between two calls
 * is a native that pushes the call's return address and hands it over (3
 * bytes deeper), and the next piece starts at the return. */

/* 0E:804E (a new game): the score words 7F:6569 / 7F:6567 cleared, then
 * 0D:EAC1 */
void kaw_main_new_game(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6569, 0); nat_w16(s, 0x7F6567, 0);
  push_ret_long(s, 0x0E, 0x805C);
  jump_to(s, 0x0DEAC1);
}
/* 0E:805D: the scene driver (0E:E446) */
void kaw_main_title(Snes *s) { push_ret_long(s, 0x0E, 0x8060); jump_to(s, 0x0EE446); }
/* 0E:8061: dp $FE = $18 (the first level), then 0E:8066: 01:FE97, the
 * level (two natives: kaw-headless's level warp hooks 0E:8066) */
void kaw_main_after_title(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x0018; nat_nz16(s, c->a);
  dp_set(s, 0xFE, 0x0018);
  jump_to(s, 0x0E8066);
}
void kaw_main_play(Snes *s) { push_ret_long(s, 0x0E, 0x8069); jump_to(s, 0x01FE97); }
/* 0E:806A: 7F:6601 and 00:0799 cleared, then the menu script (0E:E8A4) */
void kaw_main_menu(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6601, 0); nat_w16(s, 0x000799, 0);
  push_ret_long(s, 0x0E, 0x8078);
  jump_to(s, 0x0EE8A4);
}
/* 0E:8079, 0E:807D: 0D:F0E3, then 0D:E1B9 */
void kaw_main_call_f0e3(Snes *s) { push_ret_long(s, 0x0E, 0x807C); jump_to(s, 0x0DF0E3); }
void kaw_main_call_e1b9(Snes *s) { push_ret_long(s, 0x0E, 0x8080); jump_to(s, 0x0DE1B9); }
/* 0E:8081 (each level): 00:07AB = 00:0799 = 1, then 0E:80A1 (jsr, 2 bytes
 * deeper) */
void kaw_main_level(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 1; nat_nz16(s, 1);
  nat_w16(s, 0x0007AB, 1); nat_w16(s, 0x000799, 1);
  push_ret(s, 0x8090);
  jump_to(s, 0x0E80A1);
}
/* 0E:80A1: unless 00:07AB = 2, sound command 7 (port 2140); the level's
 * screen script $0786 (04:B419, 3 bytes deeper; the rts, 0E:80BF, a native) */
void kaw_main_level_screen(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x0007AB);
  nat_setp(s, FLAG_C, c->a >= 2); nat_nz16(s, (uint16_t)(c->a - 2));
  if (c->a != 2) {
    c->a = (uint16_t)((c->a & 0xFF00) | 0x07);               /* sep #$20 : lda #$07 */
    nat_w8(s, 0x002140, 0x07);
  }
  c->a = 0x0786; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x0786);
  push_ret_long(s, 0x0E, 0x80BE);
  jump_to(s, 0x04B419);
}
/* 0E:8091: on by the level's outcome (7F:6465): jmp (00:8572 + 2 * (it - 1))
 * through dp $E0. Verified by instruction count (7). */
void kaw_main_outcome(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t v = (uint16_t)(nat_r16(s, 0x7F6465) - 1);
  nat_setp(s, FLAG_C, v & 0x8000);                           /* asl */
  c->x = (uint16_t)(v << 1);
  c->a = nat_r16(s, (uint32_t)(0x008572 + c->x)); nat_nz16(s, c->a);
  dp_set(s, 0xE0, c->a);
  c->pc = c->a;
}
/* 0E:8141 (outcome: a level won): dp $FE >= $16 goes on at 0E:8170 (never
 * seen: original), else 0E:8148 */
void kaw_main_won(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = dp_get(s, 0xFE);
  nat_setp(s, FLAG_C, c->a >= 0x16); nat_nz16(s, (uint16_t)(c->a - 0x16));
  jump_to(s, c->a >= 0x16 ? 0x0E8170 : 0x0E8148);
}
/* 0E:8148: the end screen by the score (04:B3AE, 3 bytes deeper) */
void kaw_main_score(Snes *s) { push_ret_long(s, 0x0E, 0x814B); jump_to(s, 0x04B3AE); }
/* 0E:814C: no score: a new game (0E:804E); else 0E:8155 (never seen with a
 * score: original) */
void kaw_main_after_score(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x7F6569); nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x0E8155 : 0x0E804E);
}

/* ---- A level won (0E:80C0, the outcome table's second entry: 7F:6465 = 2) ----
 * The level's end screen, the score added up, the next level (0B:81BA), the
 * password screen (menu screen $01D2), then the next level's loading and the
 * level (0E:8081). Each call waits for frames, so each is handed over as in
 * the main flow above; the plain jsl's and jmp's between are glue
 * (glue.c). */

/* 0E:80C0: dp $FE = $15 goes on at 0E:811B, $16 and up at 0E:8107; else at
 * 0E:80CE: the end screen (04:B353, glue), then 0E:80D2 */
void kaw_won_level(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t fe = dp_get(s, 0xFE);
  c->a = fe;
  if (fe == 0x15) { nat_setp(s, FLAG_C, true); nat_nz16(s, 0); jump_to(s, 0x0E811B); return; }
  nat_setp(s, FLAG_C, fe >= 0x16); nat_nz16(s, (uint16_t)(fe - 0x16));
  jump_to(s, fe >= 0x16 ? 0x0E8107 : 0x0E80CE);
}
/* 0E:80D2: the level's score (7F:6567) added to the total (7F:6569) and
 * cleared; the next level: dp $FE = 0B:81BA[$FE - 1] (0E:81A8); 0D:F0F5;
 * then the password screen: menu screen $01D2 (0E:E8A4, 3 bytes deeper) */
void kaw_won_score(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t t = nat_adc16(s, nat_r16(s, 0x7F6569), nat_r16(s, 0x7F6567), false);   /* clc : adc */
  nat_w16(s, 0x7F6569, t);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6567, 0);
  uint16_t v = (uint16_t)(dp_get(s, 0xFE) - 1);             /* 0E:81A8 (jsr): dec : asl : tax */
  nat_setp(s, FLAG_C, v & 0x8000);
  c->x = (uint16_t)(v << 1);
  c->a = nat_r16(s, 0x0B81BA + c->x); nat_nz16(s, c->a);
  dp_set(s, 0xFE, c->a);
  nat_call_long(s, 0x0DF0F5);
  c->a = 0x01D2; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6601, 0x01D2);
  push_ret_long(s, 0x0E, 0x80F7);
  jump_to(s, 0x0EE8A4);
}
/* 0E:8107 (dp $FE >= $16, the training levels): a score: screen 04:B38A,
 * else 04:B39C (3 bytes deeper; then 0E:80D2) */
void kaw_won_training(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x7F6567); nat_nz16(s, c->a);
  if (c->a) { push_ret_long(s, 0x0E, 0x8110); jump_to(s, 0x04B38A); }
  else { push_ret_long(s, 0x0E, 0x8117); jump_to(s, 0x04B39C); }
}
/* 0E:8123 (after level $15's screens): dp $FE = $18, then its loading
 * (0E:8128) */
void kaw_won_last(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x0018; nat_nz16(s, c->a);
  dp_set(s, 0xFE, 0x0018);
  jump_to(s, 0x0E8128);
}
/* 0E:817F (outcome 3, the outcome table 00:8572): back to the first level
 * (dp $FE = $18; its loading, 0E:8184, and 0D:E1B9 are glue), then 0E:818C */
void kaw_outcome_restart(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x0018; nat_nz16(s, c->a);
  dp_set(s, 0xFE, 0x0018);
  jump_to(s, 0x0E8184);                                      /* (kaw-headless's level warp hooks 0E:8184) */
}
/* 0E:818C: the scores (7F:6567, 7F:6569) cleared, sound command 4 (port
 * 2140), then the menus (0E:806A) */
void kaw_outcome_restart_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6567, 0); nat_w16(s, 0x7F6569, 0);
  c->a = 0x0004; nat_nz16(s, c->a);
  nat_w8(s, 0x002140, 0x04);                                 /* sep #$20 : sta : rep #$30 */
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  jump_to(s, 0x0E806A);
}

/* 04:B353, B37A, B38A, B39C (jsl): after 0D:E1AB, a text screen through
 * 04:B419 (handed over, 3 bytes deeper; their rtl's are natives): B353 the
 * level's end ($0000 with a score, else $0026), B37A $004C, B38A $00CC,
 * B39C $00DA */
static void text_screen(Snes *s, uint16_t id, uint16_t last) {
  Cpu *c = &s->cpu;
  c->a = id; nat_nz16(s, id);
  nat_w16(s, 0x7F6575, id);
  push_ret_long(s, 0x04, last);
  jump_to(s, 0x04B419);
}
void kaw_screen_level_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_call_long(s, 0x0DE1AB);
  uint16_t a = nat_r16(s, 0x7F6567);
  nat_setp(s, FLAG_C, true); nat_nz16(s, a);                 /* cmp #$0000 */
  if (a) text_screen(s, 0x0000, 0xB36C);
  else text_screen(s, 0x0026, 0xB378);
}
void kaw_screen_004c(Snes *s) { nat_call_long(s, 0x0DE1AB); text_screen(s, 0x004C, 0xB388); }
void kaw_screen_00cc(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_long(s, 0x0DE1AB); text_screen(s, 0x00CC, 0xB39A);
}
void kaw_screen_00da(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_long(s, 0x0DE1AB); text_screen(s, 0x00DA, 0xB3AC);
}
/* 0E:E3A8 (jsl): the screen script $05FE, its state 7F:6577 = 0 (04:B419,
 * handed over; the rtl, 0E:E3BC, a native) */
void kaw_screen_05fe(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6577, 0);
  c->a = 0x05FE; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x05FE);
  push_ret_long(s, 0x0E, 0xE3BB);
  jump_to(s, 0x04B419);
}

/* 0E:EF9E (jsl): the three-frame wait below (jsr, 2 bytes deeper; the rtl,
 * 0E:EFA1, a native) */
void kaw_wait3_long(Snes *s) { push_ret(s, 0xEFA0); jump_to(s, 0x0EEF82); }
/* 0E:EF82: the VBlank count cleared, then the wait (0E:EF84, a native) */
void kaw_wait3_start(Snes *s) { dp_set(s, DP_VBLANK_COUNT, 0); jump_to(s, 0x0EEF84); }
/* 0E:EF8B (after the wait): HDMA channels 1, 2, 4 on (420C = $16), rts */
void kaw_wait3_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)((c->a & 0xFF00) | 0x16); nat_nz8(s, 0x16);
  nat_w8(s, 0x00420C, 0x16);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_rts(s);
}

/* 04:B633 (jsl): the screen script: 7F:6577 = 0, then a step (04:B646, jsr:
 * 2 bytes deeper; its commands can wait for frames) until 7F:6577 is set */
void kaw_screen_script(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0; nat_nz16(s, 0);
  nat_w16(s, 0x7F6577, 0);
  push_ret(s, 0xB63E);
  jump_to(s, 0x04B646);
}
void kaw_screen_script_step(Snes *s) { push_ret(s, 0xB63E); jump_to(s, 0x04B646); }   /* 04:B63C */
/* 04:B63F: 7F:6577 still 0: another step (04:B63C), else the rtl (04:B645) */
void kaw_screen_script_more(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nat_r16(s, 0x7F6577); nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x04B645 : 0x04B63C);
}

/* 0E:9302 (jsl, a unit action): unless the selected object (dp $FC) has bit
 * $0800 of $0E set, 0E:930B: the action (0E:930F, jsr: 2 bytes deeper; it
 * can wait for frames); the rtl, 0E:930E, a native */
void kaw_unit_action_long(Snes *s) {
  Cpu *c = &s->cpu;
  c->x = dp_get(s, 0xFC); nat_nz16(s, c->x);
  c->a = (uint16_t)(nat_r16(s, (uint16_t)(c->d + 0x0E + c->x)) & 0x0800);   /* lda $0e,x (bank 00) */ nat_nz16(s, c->a);
  jump_to(s, c->a ? 0x0E930E : 0x0E930B);
}
void kaw_unit_action_call(Snes *s) { push_ret(s, 0x930D); jump_to(s, 0x0E930F); }   /* 0E:930B */

/* 0D:EB79: the screen script $0264 (04:B633, 3 bytes deeper; 0D:EB84 after
 * it is a native) */
void kaw_screen_0264(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x0264; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x0264);
  push_ret_long(s, 0x0D, 0xEB83);
  jump_to(s, 0x04B633);
}
/* 0D:E1AB (jsl): the screen script $0338 (04:B633, 3 bytes deeper; the rtl,
 * 0D:E1B8, a native) */
void kaw_screen_0338(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = 0x0338; nat_nz16(s, c->a);
  nat_w16(s, 0x7F6575, 0x0338);
  push_ret_long(s, 0x0D, 0xE1B7);
  jump_to(s, 0x04B633);
}
