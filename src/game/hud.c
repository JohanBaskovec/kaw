/*
 * Status bar (bank 04). The HUD is built in a tile buffer at 7F:5270 (rows of
 * $40 bytes; each item is a 2x2 block of tile words at +0, +2, +$40, +$42),
 * which the VBlank handler copies to VRAM.
 */
#include "kaw_util.h"

#define HUD 0x7F5270
#define HUD_TILES 0x02E0C8   /* 2x2 tile blocks, 8 bytes each */

static void put_block(Snes *s, uint16_t at, uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
  nat_w16(s, HUD + at, a);
  nat_w16(s, HUD + at + 2, b);
  nat_w16(s, HUD + at + 0x40, c);
  nat_w16(s, HUD + at + 0x42, d);
}
static uint16_t hud_tile(Snes *s, uint16_t off) { return long_get(s, HUD_TILES, off); }
static void put_tiles(Snes *s, uint16_t at, uint16_t block) {    /* block = offset into HUD_TILES */
  put_block(s, at, hud_tile(s, block), hud_tile(s, (uint16_t)(block + 2)),
            hud_tile(s, (uint16_t)(block + 4)), hud_tile(s, (uint16_t)(block + 6)));
}

/* 04:D046  The status bar's unit counters: each of the 7 counters
 * (W_UNIT_COUNTS) that changed since it was last shown gets its two digit
 * tiles in the status bar buffer (tens from tile $1441, units from $144B), or
 * two blanks ($946B) when its bit 15 is set. The digits come from repeated
 * subtraction of 10, then 1 (the table at DB:$924B), as the original does.
 * Leaves A, X, Y, the flags and the scratch variables as the original: the
 * next routine (04:CED4, original) gets them. */
void kaw_hud_counts(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t ten = nat_r16(s, db | 0x924B), one = nat_r16(s, db | 0x924D);
  for (uint16_t x = 0; x < 0x0E; x += 2) {
    uint16_t now = wram_get(s, W_UNIT_COUNTS + x);
    if (now == wram_get(s, W_UNIT_COUNTS_SHOWN + x)) continue;
    uint16_t tens_tile = 0x946B, units_tile = 0x946B;     /* blank */
    if (!(now & 0x8000)) {
      uint16_t v = now & 0x007F, y = 0x1441;
      while (v >= ten) { uint16_t r = (uint16_t)(v - ten); nat_setp(s, FLAG_V, (v ^ ten) & (v ^ r) & 0x8000); v = r; y++; }
      tens_tile = y;
      y = 0x144B;
      while (v >= one) { uint16_t r = (uint16_t)(v - one); nat_setp(s, FLAG_V, (v ^ one) & (v ^ r) & 0x8000); v = r; y++; }
      units_tile = y;
      dp_set(s, 0x08, v);
      c->y = y;
    }
    dp_set(s, 0x0A, tens_tile);
    dp_set(s, 0x0C, units_tile);
    dp_set(s, DP_CUR_OBJ, x);                      /* (used as a save slot here) */
    uint16_t at = nat_r16(s, db | (uint16_t)(0x92B3 + x));
    wram_set(s, (uint32_t)(W_HUD_COUNT_TILES + at) & 0x1FFFF, tens_tile);
    wram_set(s, (uint32_t)(W_HUD_COUNT_TILES + at + 2) & 0x1FFFF, units_tile);
    wram_set(s, W_UNIT_COUNTS_SHOWN + x, now);
  }
  c->a = wram_get(s, W_UNIT_COUNTS + 0x0C);       /* the last counter, loaded either way */
  c->x = 0x000E;
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);   /* cpx #$000e */
  nat_rtl(s);
}

/* 04:CD69  Per-frame HUD update: 04:D046 (kaw_hud_counts) and 04:CED4 (still original), the
 * selected group's icon (unit type of the leader in $FC; 0D:F04D draws the
 * count from $0729, or a blank block), the blocks chosen in $39/$3B/$3D, and
 * four indicator slots ($0769: >0 = shows $3D's block and counts down,
 * 0 = blank tile 02:E100, <0 = 02:E0F0's block and counts up), placed by the
 * table at 00:8712 (4 slots per unit type). */
void kaw_hud_update(Snes *s) {
  nat_call_long(s, 0x04D046);
  nat_call_near(s, 0xCED4);
  uint16_t type = obj_get(s, dp_get(s, DP_LEADER), OBJ_UNIT) & 0x00FF;
  bool blank = type == 6;                                      /* the king: no count */
  if (!blank) {
    uint16_t n = db_get(s, (uint16_t)(0x0729 + type));
    dp_set(s, 0x08, n);
    blank = !n;
    if (!blank) {
      s->cpu.x = nat_adc16(s, dp_get(s, 0x41), 0x000C, false);   /* (the adc's C and V go on) */
      s->cpu.a = n;
      nat_nz16(s, n);
      nat_call_long(s, 0x0DF04D);                              /* draw the count */
    }
  }
  if (blank) {                                                 /* CD9D */
    uint16_t at = nat_adc16(s, dp_get(s, 0x41), 0x000C, false);
    put_block(s, at, 0x3055, 0x3055, 0x3055, 0x3055);
  }
  /* CDB7 */
  uint16_t at = dp_get(s, 0x41);
  put_tiles(s, at, dp_get(s, 0x39));
  put_tiles(s, (uint16_t)(at + 6), dp_get(s, 0x3B));
  uint16_t b = dp_get(s, 0x3D);
  for (int i = 0; i < 4; i++) dp_set(s, (uint8_t)(0x08 + 2 * i), hud_tile(s, (uint16_t)(b + 2 * i)));
  db_set(s, 0x0114, hud_tile(s, 0x0038));                      /* the blank tile */
  uint16_t x = (uint16_t)((obj_get(s, dp_get(s, DP_LEADER), OBJ_UNIT) & 0x00FF) << 2), a = 0;
  for (uint16_t y = 0; y != 8; y += 2) {                       /* CE48: the four indicator slots */
    dp_set(s, DP_CUR_OBJ, y);
    dp_set(s, 0x45, x);
    uint16_t v = db_get(s, (uint16_t)(0x0769 + y)), pos = long_get(s, 0x008712, x);
    if (v & 0x8000) {
      db_set(s, (uint16_t)(0x0769 + y), (uint16_t)(v + 1));
      a = nat_r16(s, 0x02E0F6);
      put_block(s, pos, nat_r16(s, 0x02E0F0), nat_r16(s, 0x02E0F2), nat_r16(s, 0x02E0F4), a);
    } else if (!v) {
      a = db_get(s, 0x0114);
      put_block(s, pos, a, a, a, a);
    } else {
      db_set(s, (uint16_t)(0x0769 + y), (uint16_t)(v - 1));
      a = dp_get(s, 0x0E);
      put_block(s, pos, dp_get(s, 0x08), dp_get(s, 0x0A), dp_get(s, 0x0C), a);
    }
    x = (uint16_t)(dp_get(s, 0x45) + 2);                       /* CEC3 */
  }
  s->cpu.a = a;                                                /* (A, X, Y and the flags of the */
  s->cpu.x = x;                                                /* last cpy #8 as the original */
  s->cpu.y = 0x0008;                                           /* leaves them; V from the adc */
  nat_setp(s, FLAG_Z, true);                                   /* or 0D:F04D) */
  nat_setp(s, FLAG_C, true);
  nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* ---- written as plain C (names from kaw_mem.h) ---- */

/* hand the rest of the routine to the original code at `addr` (bank 04):
 * for blocks that never ran in testing, which stay original */

/* 04:D0C6 (jsl): set the 7 status bar counters (W_UNIT_COUNTS; $FFFE = an
 * empty box, $FFFF = nothing) for the camera mode (W_CAMERA_MODE):
 *   1 or 3 (following the leader): from the leader's unit type
 *   2: copy of 7F:FF0D (the army at the start, 7 values)
 *   others: all empty */
void kaw_status_counts_setup(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t mode = wram_get(s, W_CAMERA_MODE);
  if (mode == 2) {
    for (uint16_t x = 0; x < 0x0E; x += 2) { c->a = wram_get(s, W7F(0xFF0D) + x); wram_set(s, W_UNIT_COUNTS + x, c->a); }
  } else if (mode != 1 && mode != 3) {
    c->a = 0xFFFE;
    for (uint16_t x = 0; x < 0x0E; x += 2) wram_set(s, W_UNIT_COUNTS + x, 0xFFFE);
  } else {
    uint16_t type = obj_get(s, dp_get(s, DP_LEADER), OBJ_UNIT) & 0x00FF;
    if (type == 6) {
      wram_set(s, W_UNIT_COUNTS + 0, 0xFFFE);
      wram_set(s, W_UNIT_COUNTS + 2, 0xFFFE);
      for (uint16_t x = 4; x < 0x0E; x += 2) wram_set(s, W_UNIT_COUNTS + x, 0xFFFF);
      wram_set(s, W_UNIT_COUNTS + 0x0C, 0xFFFE);
      c->x = 0x000E;
      /* 04:D12C: boxes 2-5 empty for the bits 0-3 of 7F:6559 (bit 3 on
       * level 8; bits 0-2 never seen in play) */
      uint16_t got = wram_get(s, W7F(0x6559));
      nat_setp(s, FLAG_C, true);
      for (uint16_t b = 0; b < 4; b++) {
        c->a = got & (uint16_t)(1u << b);
        if (c->a) { c->a = 0xFFFE; wram_set(s, W_UNIT_COUNTS + 4 + 2 * b, 0xFFFE); }
      }
      nat_nz16(s, c->a);
      nat_rtl(s);
      return;
    }
    uint16_t t = wram_get(s, (uint32_t)(0xF340 + type) & 0x1FFFF);
    uint16_t v = nat_r16(s, 0x049EA8 + t);
    if (v == 0x000A || v == 0x000C) {                   /* (04:D1B0 / D1D8) */
      /* boxes 1..5 from the army counts at 7F:FF21 / 7F:FF2B, the first and
       * last boxes empty (the last written $FFFF, then $FFFE, as the original) */
      uint32_t from = W7F(v == 0x000A ? 0xFF21 : 0xFF2B);
      wram_set(s, W_UNIT_COUNTS + 0, 0xFFFE);
      wram_set(s, W_UNIT_COUNTS + 0x0C, 0xFFFF);
      for (uint16_t x = 0; x < 0x0A; x += 2) { c->a = wram_get(s, from + x); wram_set(s, W_UNIT_COUNTS + 2 + x, c->a); }
      wram_set(s, W_UNIT_COUNTS + 0x0C, 0xFFFE);
      c->a = 0xFFFE; c->x = 0x000A;
      nat_setp(s, FLAG_Z, false); nat_setp(s, FLAG_N, true); nat_setp(s, FLAG_C, true);   /* lda #$fffe (cpx: C) */
      nat_rtl(s);
      return;
    }
    uint16_t y = (uint16_t)(v << 3);
    for (uint16_t x = 0; x < 0x0E; x += 2, y += 2) {    /* (lda $0092c1,x: off the table, open bus reads */
      s->mdr = 0x00;                                     /* the operand's last byte; seen when forced) */
      wram_set(s, W_UNIT_COUNTS + x, nat_r16(s, 0x0092C1 + y));
    }
    wram_set(s, W_UNIT_COUNTS + 0x0C, 0xFFFE);
    c->a = 0xFFFE; c->y = y;
    c->x = 0x000E;
    nat_setp(s, FLAG_Z, false); nat_setp(s, FLAG_N, true);   /* lda #$fffe */
    nat_setp(s, FLAG_C, true);
    nat_rtl(s);
    return;
  }
  c->x = 0x000E;
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);   /* cpx #$000e */
  nat_rtl(s);
}

/* 04:CED4 (jsr): the status bar's leader icons: dp $39 = the health icon
 * (0 full, 8 hurt; from the leader's OBJ_COUNTDOWN against its type's full
 * value at 7E:F2F0), dp $3B = the state icon (from OBJ_STATE bits 1-3) and,
 * for a state, dp $08 / A = its direction from OBJ_LAYER; dp $3F = $38 when
 * there's no state. Also moves dp $90 from $802E to $83A9. */
void kaw_status_icons(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                  /* rep #$30 */
  uint16_t v90 = dp_get(s, 0x90);
  nat_setp(s, FLAG_C, v90 >= 0x802E);                   /* cmp #$802e (the carry the paths below keep) */
  if (v90 == 0x802E) dp_set(s, 0x90, 0x83A9);
  uint16_t lead = dp_get(s, DP_LEADER);
  uint16_t full = wram_get(s, (uint32_t)(0xF2F0 + (obj_get(s, lead, OBJ_UNIT) & 0x00FF)) & 0x1FFFF);
  dp_set(s, 0x08, full);
  c->x = lead;
  uint16_t h = obj_get(s, lead, OBJ_COUNTDOWN);
  uint16_t icon = 8;
  if (h == 0 || (h & 0x8000)) icon = 0x28;              /* (04:CF11: dead) */
  else if (h < 2) { icon = 0x10; nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false); }   /* (04:CF1F) clc ; adc #$10 */
  else if (h < 5) { nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false); }   /* clc ; adc #8 */
  else if (h == full) { icon = 0; nat_setp(s, FLAG_C, true); }                    /* cmp $08 */
  else { nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false); }
  dp_set(s, 0x39, icon);
  uint16_t st = obj_get(s, lead, OBJ_STATE);
  dp_set(s, 0x08, st);
  uint16_t state_icon;
  if (st & 0x0002) state_icon = 0x18;
  else if (st & 0x0004) { state_icon = 0x20; nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false); }
  else if (st & 0x0008) { state_icon = 0x28; nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false); }   /* (04:CF5B, never seen in play) */
  else {
    dp_set(s, 0x3B, 0x38);
    dp_set(s, 0x3F, 0x38);
    c->a = 0x38; nat_nz16(s, 0x38);
    nat_rts(s);
    return;
  }
  dp_set(s, 0x3B, state_icon);
  uint16_t layer = obj_get(s, lead, OBJ_LAYER);
  uint16_t d = layer & 0x0038;
  dp_set(s, 0x08, d);
  if (layer & 0x0040) {                                 /* lda #$38 ; sec ; sbc $08 */
    uint16_t r = (uint16_t)(0x38 - d);
    nat_setp(s, FLAG_V, (0x38 ^ d) & (0x38 ^ r) & 0x8000);
    d = r;
    dp_set(s, 0x08, d);
  }
  c->a = d & 0x0038;
  nat_nz16(s, c->a);
  nat_setp(s, FLAG_C, false);                           /* clc */
  nat_rts(s);
}

/* 0E:E75F (jsr): clear the BG1 text buffer (W_TEXT_BUFFER, 2 KB), then
 * 0E:E5F2 with A = 2 */
void kaw_clear_text(Snes *s) {
  Cpu *c = &s->cpu;
  for (uint16_t x = 0; x < 0x0800; x += 2) wram_set(s, (uint32_t)(W_TEXT_BUFFER + x), 0);
  c->x = 0x0800;
  nat_setp(s, FLAG_C, true);                               /* cpx #$0800, equal */
  c->a = 2;
  nat_nz16(s, 2);
  nat_call_near(s, 0xE5F2);
  nat_rts(s);
}

/* 04:C87A (jsl, from picking a unit type): copy a 64 x 6 picture block from
 * 03:98AC + (dp $D6 swapped) * 4 to 7F:3A68 + dp $D4 * 32: 6 times two rows
 * of 32 words ($200 apart in both), the source then stepping $40 on. The
 * original is unrolled (32 copies per row). Registers and flags as it
 * leaves them. */
void kaw_picture_copy(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t d6 = dp_get(s, 0xD6);
  dp_set(s, 0x45, (uint16_t)(((d6 >> 8) | (d6 << 8)) << 2));
  dp_set(s, 0x47, (uint16_t)(dp_get(s, 0xD4) << 5));
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x < 6; x++) {
    dp_set(s, 0x08, x);
    for (int half = 0; half < 2; half++) {
      uint16_t from = dp_get(s, 0x45), to = dp_get(s, 0x47);
      for (uint16_t i = 0; i < 0x40; i += 2)
        nat_w16(s, 0x7F3A68u + to + i, nat_r16(s, (0x0398ACu + from + i) & 0xFFFFFF));
      dp_set(s, 0x45, half ? nat_adc16(s, from, (uint16_t)~0x01C0, true) : nat_adc16(s, from, 0x0200, false));
      c->a = nat_adc16(s, to, 0x0200, false);
      dp_set(s, 0x47, c->a);
    }
  }
  c->x = 6;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);   /* cpx #6 */
  nat_rtl(s);
}

/* a fixed object (0E:8FCF), noted at DB:`slot`, its fields set in order
 * from `f` (field, value pairs ending with field $FF) */
static uint16_t fixed_object(Snes *s, uint16_t slot, const uint16_t *f) {
  Cpu *c = &s->cpu;
  nat_call_near(s, 0x8FCF);
  uint16_t o = c->x;
  nat_w16(s, ((uint32_t)c->db << 16) | slot, o);
  for (; f[0] != 0xFF; f += 2) obj_set(s, o, f[0], f[1]);
  return o;
}

/* 0E:BE11 (jsl, level start): the status bar's three objects: the marker
 * (DB $0126), the leader's picture (DB $0102), the unit type box (DB
 * $0104); 7F:646B / 646D = $1855 / $3E, W_CAMERA_MODE = 1 */
void kaw_hud_objects(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  static const uint16_t marker[] = { OBJ_TILE, 0x20, OBJ_ANIM_STEP, 0, OBJ_X, 0x38, OBJ_Y, 0xC7, OBJ_ANIM_STEP, 0,
    OBJ_PARTS, 0x0E8B, OBJ_DRAW, 0x60, OBJ_HANDLER, 0x877D, OBJ_MOVE, 0, OBJ_GRID_CELL, 0xA000, OBJ_UNIT, 0xFFFF,
    OBJ_KIND, 0, 0xFF };
  static const uint16_t picture[] = { OBJ_TILE, 0, OBJ_ANIM_STEP, 0, OBJ_X, 0x10, OBJ_Y, 0xC7, OBJ_ANIM_STEP, 0,
    OBJ_KIND, 0, OBJ_PARTS, 0x1855, OBJ_DRAW, 0x20, OBJ_HANDLER, 0x877D, OBJ_MOVE, 0, OBJ_GRID_CELL, 0xA000,
    OBJ_UNIT, 0xFFFF, OBJ_ANIM_STEP, 1, OBJ_ANIM_PERIOD, 4, OBJ_ANIM_TIME, 0, 0xFF };
  static const uint16_t box[] = { OBJ_TILE, 0, OBJ_ANIM_STEP, 0, OBJ_X, 0x18, OBJ_Y, 0xAF, OBJ_ANIM_STEP, 0,
    OBJ_PARTS, 0x0164, OBJ_DRAW, 0x60, OBJ_HANDLER, 0x877D, OBJ_MOVE, 0, OBJ_GRID_CELL, 0xA000, OBJ_UNIT, 0xFFFF,
    OBJ_KIND, 0, 0xFF };
  fixed_object(s, 0x0126, marker);
  fixed_object(s, 0x0102, picture);
  fixed_object(s, 0x0104, box);
  wram_set(s, W7F(0x646B), 0x1855);
  wram_set(s, W7F(0x646D), 0x003E);
  c->a = 1;
  wram_set(s, W_CAMERA_MODE, 1);
  nat_nz16(s, 1);
  nat_rtl(s);
}

/* 0E:BEE0 (jsl, level start): the mouse pointer (W $1FC2; an arrow, part
 * list $00AA, in mouse mode, else hidden) and its marker (W $1FC4), the
 * pointer at (128, 90) */
void kaw_pointer_objects(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t mode = wram_get(s, W_POINTER_MODE);
  const uint16_t parts = (mode != 0 && mode != 2) ? 0x00AA : 0x0E8B;
  const uint16_t pointer[] = { OBJ_TILE, 0, OBJ_ANIM_STEP, 0, OBJ_X, 0x32, OBJ_Y, 0x32, OBJ_ANIM_STEP, 0,
    OBJ_PARTS, parts, OBJ_DRAW, 0x60, OBJ_HANDLER, 0x877D, OBJ_HANDLER2, 0x877D, OBJ_MOVE, 0, OBJ_COLLIDE, 0,
    OBJ_GRID_CELL, 0xA000, OBJ_UNIT, 0xFFFF, OBJ_KIND, 0, 0xFF };
  static const uint16_t marker[] = { OBJ_TILE, 0, OBJ_ANIM_STEP, 0, OBJ_X, 0x32, OBJ_Y, 0x32, OBJ_ANIM_STEP, 0,
    OBJ_PARTS, 0x0E8B, OBJ_DRAW, 0x20, OBJ_HANDLER, 0x877D, OBJ_HANDLER2, 0x877D, OBJ_MOVE, 0, OBJ_COLLIDE, 0,
    OBJ_GRID_CELL, 0xA000, OBJ_UNIT, 0xFFFF, OBJ_KIND, 0, 0xFF };
  fixed_object(s, 0x1FC2, pointer);
  fixed_object(s, 0x1FC4, marker);
  nat_w16(s, ((uint32_t)c->db << 16) | 0x1FBD, 0x0080);
  c->a = 0x005A;
  nat_w16(s, ((uint32_t)c->db << 16) | 0x1FBF, 0x005A);
  nat_nz16(s, c->a);
  nat_rtl(s);
}
