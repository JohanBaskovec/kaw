/*
 * Loading and setup routines, as plain C.
 */
#include "kaw_util.h"
#include "kaw_level.h"

/* 04:B6C0 (jsr, a screen script step; X = the script cursor W_SCRIPT_CURSOR):
 * copy a block to VRAM (at the address already set): source = 24-bit
 * pointer at 0B:D9EC + X (into dp $08), length in bytes at 0B:D9F0 + X (dp
 * $45), a word at a time to $2118; then the cursor moves past the step (04:B660,
 * which leaves dp $08 = 8 and A = the new cursor). Flags restored (plp). */
void kaw_script_vram_copy(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  uint16_t x = c->x;
  dp_set(s, 0x08, nat_r16(s, 0x0BD9EC + x));
  dp_set(s, 0x0A, nat_r16(s, 0x0BD9EE + x));
  uint16_t len = nat_r16(s, 0x0BD9F0 + x);
  dp_set(s, 0x45, len);
  uint32_t src = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x0A)) << 16) | dp_get(s, 0x08);
  uint16_t y = 0;
  do {
    nat_w16(s, 0x2118, nat_r16(s, (src + y) & 0xFFFFFF));
    y = (uint16_t)(y + 2);
  } while (y != len);
  c->y = y;
  dp_set(s, 0x08, 8);
  c->a = (uint16_t)(wram_get(s, W_SCRIPT_CURSOR) + 8);
  wram_set(s, W_SCRIPT_CURSOR, c->a);
  c->p = p;
  nat_rts(s);
}

/* 0D:F782 (in 0D:F781, jsr, after its php): copy dp $45 bytes from [dp $08]
 * to 7F:670B, then go on in 0D:F724 (original: it streams the data to VRAM
 * over several frames, then plp ; rts) with A = the length. Registered as
 * ending at 0D:F724, where verify compares (the stack is the same there). */
void kaw_copy_to_buffer(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  uint32_t src = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x0A)) << 16) | dp_get(s, 0x08);
  uint16_t len = dp_get(s, 0x45), y = 0;
  do {
    nat_w16(s, 0x7E0000 + W_MAP_COPY + y, nat_r16(s, (src + y) & 0xFFFFFF));
    y = (uint16_t)(y + 2);
  } while (y != len);
  c->x = c->y = y;
  c->a = len;
  nat_setp(s, FLAG_C, true);                             /* (cpy $45, equal) */
  nat_nz16(s, len);
  c->pc = 0xF724;
}

/* 0E:EE7B (jsl): setup for a new scene: the tile attributes (7E:E100: tile 0
 * = 0, tiles 1-$116 = $1800, the rest = 3), the BG text buffer and 7E:E900
 * (2 KB each) cleared, the map copied to 7F:670B, and the 7 army counters
 * at 7F:FF0D set to 500. */
void kaw_scene_setup(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  for (uint16_t x = 0; x < 0x022E; x += 2) wram_set(s, W_TILE_ATTR + x, 0x1800);
  wram_set(s, W_TILE_ATTR, 0);
  for (uint16_t x = 0x022E; x < 0x0800; x += 2) wram_set(s, W_TILE_ATTR + x, 0x0003);
  for (uint16_t x = 0; x < 0x0800; x += 2) wram_set(s, W_TEXT_BUFFER + x, 0);
  for (uint16_t x = 0; x < 0x0800; x += 2) wram_set(s, 0xE900u + x, 0);
  for (uint32_t x = 0; x < 0x8000; x += 2) wram_set(s, W_MAP_COPY + x, wram_get(s, W_LEVEL_MAP + x));
  for (uint16_t x = 0; x < 0x000E; x += 2) wram_set(s, W7F(0xFF0D) + x, 0x01F4);
  c->a = 0x01F4; c->x = 0x000E;
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:E35F (start of a level's loading, up to its first VBlank wait): the
 * VBlank handler = $80A7, dp $8C = 0, the palette (511 bytes from 08:8000),
 * 0D:F636 (the level's text and graphics setup), VRAM $6000 <- $940 bytes
 * from 07:E070, VRAM $7800 <- the text buffer (W_TEXT_BUFFER, 2 KB), the
 * screen registers (04:B588). Jump native ending at the wait (0D:E3BA). */
void kaw_level_load_start(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
  dp_set(s, DP_VBLANK, 0x80A7);
  dp_set(s, 0x8C, 0);
  c->p |= FLAG_M;                                          /* sep #$20 */
  nat_w8(s, 0x002121, 0);
  nat_w8(s, 0x002121, 0);
  uint8_t v = 0;
  for (uint16_t x = 0; x != 0x01FF; x++) { v = nat_r8(s, 0x088000u + x); nat_w8(s, 0x002122, v); }
  c->a = (uint16_t)(0x8000 | v);                           /* (B = $80 from lda #$80a7) */
  c->x = 0x01FF;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_call_long(s, 0x0DF636);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_w16(s, 0x002116, 0x6000);
  uint16_t w = 0;
  for (uint16_t x = 0; x != 0x0940; x += 2) { w = nat_r16(s, 0x07E070u + x); nat_w16(s, 0x002118, w); }
  nat_w16(s, 0x002116, 0x7800);
  for (uint16_t x = 0; x != 0x0800; x += 2) { w = wram_get(s, (uint32_t)(W_TEXT_BUFFER + x)); nat_w16(s, 0x002118, w); }
  c->a = w;
  c->x = 0x0800;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_call_long(s, 0x04B588);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  jump_to(s, 0x0DE3BA);
}

/* 0D:E473 (the end of a level's loading routine 0D:E35F, after its last
 * fade-out wait; registered as an RTL native, nothing being pushed there):
 * the screen off, NMI off, BG modes; VRAM $6000 <- 04:8706 ($7E0 bytes) and
 * 0C:AB3E (4 KB); VRAM $7C00 filled with $1055 (1 K words); 09:87A1 ->
 * 7F:5673 ($C0); VRAM $7800 <- 03:D8AC | $2000 (1 K words); 02:D924 | $2000
 * -> 7F:5270 (1 KB); 04:D67C -> 7F:5EC3 ($40); the level's map part
 * (03:F40C / 03:F44C, through 0D:F767 when present); VRAM $7F20 <- 7F:5673.
 * Level $1C first sets pointer mode 2 ($07AB). */
void kaw_level_load_end(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t level = dp_get(s, DP_LEVEL);
  c->a = level;
  nat_setp(s, FLAG_C, level >= 0x1C); nat_nz16(s, (uint16_t)(level - 0x1C));
  if (level == 0x1C) {                                     /* pointer mode 2 */
    wram_set(s, W_POINTER_MODE, 2);
  }
  c->p |= FLAG_M;                                          /* sep #$20 */
  nat_w8(s, (uint16_t)(c->d + DP_BRIGHTNESS), 0x80);
  nat_w8(s, 0x002100, 0x80);
  nat_w8(s, 0x004200, 0x00);
  nat_w8(s, 0x002105, 0x41);
  nat_w8(s, 0x00210C, 0x77);
  nat_w8(s, 0x00212C, 0x17);
  nat_w8(s, 0x00212D, 0x03);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
  nat_w16(s, 0x002116, 0x6000);
  for (uint16_t x = 0; x != 0x07E0; x += 2) nat_w16(s, 0x002118, nat_r16(s, 0x048706u + x));
  for (uint16_t x = 0; x != 0x1000; x += 2) nat_w16(s, 0x002118, nat_r16(s, 0x0CAB3Eu + x));
  nat_w16(s, 0x002116, 0x7C00);
  for (uint16_t x = 0; x != 0x0800; x += 2) nat_w16(s, 0x002118, 0x1055);
  for (uint16_t x = 0; x != 0x00C0; x += 2) wram_set(s, W7F(0x5673) + x, nat_r16(s, 0x0987A1u + x));
  nat_w16(s, 0x002116, 0x7800);
  for (uint16_t x = 0; x != 0x0800; x += 2) nat_w16(s, 0x002118, (uint16_t)(nat_r16(s, 0x03D8ACu + x) | 0x2000));
  for (uint16_t x = 0; x != 0x0400; x += 2) wram_set(s, W7F(0x5270) + x, (uint16_t)(nat_r16(s, 0x02D924u + x) | 0x2000));
  uint16_t v = 0;
  for (uint16_t x = 0; x != 0x0040; x += 2) { v = nat_r16(s, 0x04D67Cu + x); wram_set(s, W_HUD_COUNT_TILES + x, v); }
  c->x = (uint16_t)((dp_get(s, DP_LEVEL) - 1) << 1);
  dp_set(s, 0x08, nat_r16(s, 0x03F40Cu + c->x));
  dp_set(s, 0x0A, nat_r16(s, 0x03F44Cu + c->x));
  dp_set(s, 0x45, 0x0200);
  c->a = dp_get(s, 0x08);
  nat_setp(s, FLAG_C, c->a == 0xFFFF); nat_nz16(s, (uint16_t)(c->a + 1));   /* cmp #$ffff */
  if (c->a != 0xFFFF) {
    dp_set(s, 0x0C, 0x5F1F);
    c->a = 0x007F;
    dp_set(s, 0x0E, c->a);
    nat_nz16(s, c->a);
    uint8_t bank = (uint8_t)dp_get(s, 0x0A);
    if ((bank == 0x00 || bank == 0x7E) && dp_get(s, 0x08) < 0x2000) {
      /* a source in low WRAM (level $13 has pointer 0: the direct page and
       * the stack) copies the stack too, with the jsr's return address: the
       * original's call (0D:E55D) must push it, so it goes on from there */
      c->pc = 0xE55D;
      return;
    }
    nat_call_near(s, 0xF767);
  }
  nat_w16(s, 0x002116, 0x7F20);
  for (uint16_t x = 0; x != 0x00C0; x += 2) { v = wram_get(s, W7F(0x5673) + x); nat_w16(s, 0x002118, v); }
  c->a = v;
  c->x = 0x00C0;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* copy n bytes (words) from a ROM / WRAM address to WRAM, as an indexed
 * lda long ; sta long loop; returns the last word */
static uint16_t copy_words(Snes *s, uint32_t from, uint32_t to, uint16_t n) {
  uint16_t v = 0;
  for (uint16_t i = 0; i != n; i += 2) { v = nat_r16(s, (from + i) & 0xFFFFFF); nat_w16(s, (to + i) & 0xFFFFFF, v); }
  return v;
}

/* 0D:EF17 (jsl): for each of the 10 unit types with no army (7F:FF21[type]
 * = 0), the blank picture (02:FEB9, $120 bytes) over its panel graphics at
 * 7F:EF0B + 00:F586[type]. Registers and flags as the original. */
void kaw_panel_blank_pictures(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x != 0x14; x += 2) {
    c->a = wram_get(s, W7F(0xFF21) + x);
    if (c->a) continue;
    uint16_t at = nat_r16(s, 0x00F586 + x);
    c->a = copy_words(s, 0x02FEB9, 0x7FEF0B + at, 0x0120);
    c->y = 0x0120;
  }
  c->x = 0x0014;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:EF4B (jsl): the 7 unit counters' boxes in the text buffer: blank (02:FEB9)
 * where 7F:FF0D[i] = 0, else the box from 04:96C6; $120 bytes at
 * W_TEXT_BUFFER + 00:F59A[i]. Registers and flags as the original. */
void kaw_panel_boxes(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x != 0x0E; x += 2) {
    dp_set(s, 0x2B, x);
    uint16_t at = nat_r16(s, 0x00F59A + x);
    if (!wram_get(s, W7F(0xFF0D) + x)) c->a = copy_words(s, 0x02FEB9, 0x7EF368 + at, 0x0120);
    else c->a = copy_words(s, 0x0496C6 + at, 0x7EF368 + at, 0x0120);
    c->y = 0x0120;
  }
  c->x = 0x000E;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:EECA (jsl): the status bar panel's graphics and text from scratch: 2 KB
 * each of 04:8706 -> 7F:E70B, 0B:9962 -> 7F:F70B, 02:F6D9 -> 7F:EF0B, 04:96C6
 * -> W_TEXT_BUFFER; then 0D:EF17 and 0D:EF4B; the unit counters 0 (shown: 1).
 * Registers and flags as the original. */
void kaw_panel_rebuild(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x != 0x0800; x += 2) {
    nat_w16(s, 0x7FE70Bu + x, nat_r16(s, 0x048706u + x));
    nat_w16(s, 0x7FF70Bu + x, nat_r16(s, 0x0B9962u + x));
    nat_w16(s, 0x7FEF0Bu + x, nat_r16(s, 0x02F6D9u + x));
    nat_w16(s, 0x7EF368u + x, nat_r16(s, 0x0496C6u + x));
  }
  c->x = 0x0800;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_call_long(s, 0x0DEF17);
  nat_call_long(s, 0x0DEF4B);
  for (uint16_t x = 0; x != 0x0E; x += 2) { wram_set(s, W_UNIT_COUNTS + x, 0); wram_set(s, W_UNIT_COUNTS_SHOWN + x, 1); }
  c->a = 1;
  c->x = 0x000E;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:EC3C (jsl): VRAM $7800 <- the text buffer (W_TEXT_BUFFER, 2 KB) */
void kaw_text_upload(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w16(s, 0x002116, 0x7800);
  uint16_t v = 0;
  for (uint16_t x = 0; x != 0x0800; x += 2) { v = wram_get(s, (uint32_t)(W_TEXT_BUFFER + x)); nat_w16(s, 0x002118, v); }
  c->a = v;
  c->x = 0x0800;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:EC1B (in a menu / scene setup, after its fade-in wait): clear the
 * occupancy grid (W_GRID, 16 KB). A jump native ending at the call of
 * 0D:EAEA (0D:EC2E): it and 0D:EB5C wait for frames. */
void kaw_scene_setup_grid(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x != 0x4000; x += 2) wram_set(s, (uint32_t)(W_GRID + x), 0);
  c->a = 0;
  c->x = 0x4000;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  jump_to(s, 0x0DEC2E);
}

/* 0E:FCF4 (jsr, level start), first part: the level's fixed objects from
 * the table at 08:E7AF ($1A bytes an entry, ended by 0): for each entry of
 * this level (DP_LEVEL), an object (0E:8FCF) with handler, secondary
 * handler, position, animation, collision, drawing and countdown from the
 * entry, chained to the previous one through OBJ_TARGET ($FEFE ends the
 * chain), and listed at W $0771 (the one with handler $FC6C noted in W
 * $078D). Then the boss's script settings, if the level has a boss. */
void kaw_level_objects(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  dp_set(s, 0x08, 0xFEFE);
  dp_set(s, 0x0E, 0);
  uint16_t x = 0;
  for (;; x = (uint16_t)(x + 0x1A)) {
    c->a = nat_r16(s, 0x08E7AFu + x);
    if (!c->a) break;
    if (c->a != dp_get(s, DP_LEVEL)) continue;
    #define E(off) nat_r16(s, 0x08E7AFu + x + (off))
    dp_set(s, DP_CUR_OBJ, x);
    c->x = x;
    nat_call_near(s, 0x8FCF);
    uint16_t o = c->x;
    nat_w16(s, db | 0x0114, o);
    obj_set(s, o, OBJ_KIND, 1);
    uint16_t h = E(2);
    obj_set(s, o, OBJ_HANDLER, h);
    if (h == 0xFC6C) nat_w16(s, db | 0x078D, dp_get(s, 0x0E));
    obj_set(s, o, OBJ_HANDLER2, E(4));
    nat_w16(s, 0x000771u + dp_get(s, 0x0E), o);
    dp_set(s, 0x0E, (uint16_t)(dp_get(s, 0x0E) + 2));
    obj_set(s, o, OBJ_VX_FRAC, 0); obj_set(s, o, OBJ_VX, 0); obj_set(s, o, OBJ_VY, 0);
    obj_set(s, o, OBJ_VY_FRAC, 0); obj_set(s, o, OBJ_X_FRAC, 0); obj_set(s, o, OBJ_Y_FRAC, 0);
    obj_set(s, o, OBJ_X, E(6));
    obj_set(s, o, OBJ_Y, E(8));
    obj_set(s, o, OBJ_TILE, 0x01F0);
    obj_set(s, o, OBJ_LAYER, 0); obj_set(s, o, OBJ_MOVE, 0); obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_ATTR, 0x0C00);
    obj_set(s, o, OBJ_UNIT, 0xFFFF);
    obj_set(s, o, OBJ_ANIM_STEP, E(0x0A));
    obj_set(s, o, OBJ_COLLIDE, E(0x0C));
    obj_set(s, o, OBJ_ANIM_PERIOD, E(0x0E));
    obj_set(s, o, OBJ_TARGET, dp_get(s, 0x08));
    obj_set(s, o, OBJ_GOAL_X, E(0x10));
    obj_set(s, o, OBJ_GOAL_Y, E(0x12));
    obj_set(s, o, OBJ_STATE, 1);
    obj_set(s, o, OBJ_PARTS, E(0x14));
    obj_set(s, o, OBJ_DRAW, E(0x16));
    obj_set(s, o, OBJ_COUNTDOWN, E(0x18));
    obj_set(s, o, OBJ_COUNTER, 1);
    dp_set(s, 0x08, o);
    #undef E
  }
  c->x = x;
  nat_nz16(s, 0);                                          /* (lda: 0, the end) */
  /* FDF8: the boss's script (7E:0791..0797) from the table at 08:EABD (8
   * bytes an entry: level, step, start, step reader; ended by 0) */
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0xFFFF); wr_abs(r, 0x078F, 0, r->a);
  op_lda(r, 0x0000); nat_w16(s, 0x00079B, r->a);
  op_ldx(r, 0x0000);
  for (;;) {
    op_lda(r, rd_long(r, 0x08EABD, r->x));
    if (f_z(r)) break;
    op_cmp(r, rd_dp(r, DP_LEVEL));
    if (f_z(r)) {
      op_lda(r, rd_long(r, 0x08EABF, r->x)); wr_abs(r, 0x0795, 0, r->a);
      op_lda(r, rd_long(r, 0x08EAC1, r->x)); wr_abs(r, 0x0793, 0, r->a);
      op_sec(r); op_sbc(r, rd_abs(r, 0x0795, 0)); wr_abs(r, 0x0791, 0, r->a);
      op_lda(r, rd_long(r, 0x08EAC3, r->x)); wr_abs(r, 0x0797, 0, r->a);
      break;
    }
    op_txa(r); op_clc(r); op_adc(r, 0x0008); op_tax(r);
  }
  regs_leave(r);
  nat_rts(s);
}

/* 04:D3C6 (jsl, level start): the level's enemy waves and units.
 * Waves: the entries of this level in 0B:AA82 (6 bytes: level, template,
 * count; at most 20) to W_WAVE_TEMPLATE / W_WAVE_LEFT, W_WAVE_LAST = 2 x
 * entries - 2, W_SPAWNED = 0, W_SPAWNED_MAX from 0B:A9C2[level].
 * Unit types: 7E:F340 (template per type slot) reset to 1, 1, 1, $0304, then
 * empty. Units: each entry of this level in 0B:B670 ($C bytes: level,
 * x, y, goal x / y, template) is spawned (0E:BF7D, via 0E:BD56); one that
 * walks (kind 1, state 1) counts in W_SPAWNED (up to the maximum); its
 * template gets a type slot (new: the template's 7 words from 04:9ED6 to
 * 7E:F228...); position, goals, type slot (OBJ_UNIT), state 1. A failed
 * spawn and a full type table (the original's lock-up screen) were never
 * seen and hand over. Registers and flags as the original. */
void kaw_level_units(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  dp_set(s, 0x08, 0);
  wram_set(s, W_WAVE_INDEX, 0); wram_set(s, W_WAVE_LAST, 0); wram_set(s, W_SPAWNED, 0);
  for (uint16_t x = 0;; x = (uint16_t)(x + 6)) {           /* waves */
    dp_set(s, 0x45, x);
    uint16_t lv = kaw_level_tbl16(s, 0x0BAA82u, x);
    if (!lv) break;
    if (lv != dp_get(s, DP_LEVEL)) continue;
    uint16_t n = dp_get(s, 0x08);
    if (n == 0x28) break;
    dp_set(s, 0x0A, kaw_level_tbl16(s, 0x0BAA82u, (uint16_t)(x + 2)));
    dp_set(s, 0x0C, kaw_level_tbl16(s, 0x0BAA82u, (uint16_t)(x + 4)));
    wram_set(s, W_WAVE_TEMPLATE + n, dp_get(s, 0x0A));
    wram_set(s, W_WAVE_LEFT + n, dp_get(s, 0x0C));
    dp_set(s, 0x08, (uint16_t)(n + 2));
  }
  wram_set(s, W_WAVE_LAST, (uint16_t)(dp_get(s, 0x08) - 2));
  wram_set(s, W_SPAWNED_MAX, kaw_level_tbl16(s, 0x0BA9C2u, (uint16_t)((dp_get(s, DP_LEVEL) - 1) << 1)));
  wram_set(s, 0xF340, 1); wram_set(s, 0xF342, 1); wram_set(s, 0xF344, 1); wram_set(s, 0xF346, 0x0304);
  for (uint16_t x = 8; x != 0x28; x += 2) wram_set(s, (uint32_t)(0xF340 + x), 0);
  uint16_t x = 0;
  for (;;) {                                               /* units */
    c->a = kaw_level_tbl16(s, 0x0BB670u, x);
    if (!c->a) break;
    if (c->a == dp_get(s, DP_LEVEL)) {
      dp_set(s, DP_CUR_OBJ, x);
      uint16_t t = kaw_level_tbl16(s, 0x0BB670u, (uint16_t)(x + 10));
      dp_set(s, 0x08, t);
      c->a = c->x = t;
      nat_call_long(s, 0x0EBF7D);
      uint16_t o = c->x;
      if (o == 0xFFFF) {                                   /* no free object: the original goes on */
        x = 0xFFFF;                                        /* from X = $FFFF, so the next entry read */
        goto next;                                         /* is at offset $000B (as the original) */
      }
      nat_w16(s, db | 0x0114, o);
      if (obj_get(s, o, OBJ_KIND) == 1 && obj_get(s, o, OBJ_STATE) == 1 &&
          wram_get(s, W_SPAWNED) != wram_get(s, W_SPAWNED_MAX))
        wram_set(s, W_SPAWNED, (uint16_t)(wram_get(s, W_SPAWNED) + 1));
      uint16_t slot = 8;
      while (slot != 0x28 && wram_get(s, (uint32_t)(0xF340 + slot)) != t) slot += 2;
      dp_set(s, 0x0C, slot == 0x28 ? 0x0026 : slot);       /* (the search leaves its last slot) */
      if (slot == 0x28) {                                  /* a new type: the first free slot */
        for (slot = 8; slot != 0x28 && wram_get(s, (uint32_t)(0xF340 + slot)); slot += 2) {}
        if (slot == 0x28) { c->x = slot; c->pc = 0xD4D2; return; }   /* full (never seen: original) */
        wram_set(s, (uint32_t)(0xF340 + slot), t);
        dp_set(s, 0x0C, slot);
        static const uint16_t to[7] = { 0xF228, 0xF250, 0xF278, 0xF2A0, 0xF2C8, 0xF2F0, 0xF318 };
        for (int i = 0; i < 7; i++) wram_set(s, (uint32_t)(to[i] + slot), nat_r16(s, 0x049ED6u + t + 2 * i));
      }
      obj_set(s, o, OBJ_X, kaw_level_tbl16(s, 0x0BB670u, (uint16_t)(x + 2)));
      obj_set(s, o, OBJ_Y, kaw_level_tbl16(s, 0x0BB670u, (uint16_t)(x + 4)));
      obj_set(s, o, OBJ_GOAL_X, kaw_level_tbl16(s, 0x0BB670u, (uint16_t)(x + 6)));
      obj_set(s, o, OBJ_GOAL_Y, kaw_level_tbl16(s, 0x0BB670u, (uint16_t)(x + 8)));
      obj_set(s, o, OBJ_UNIT, dp_get(s, 0x0C));
      obj_set(s, o, OBJ_STATE, 1);
      x = dp_get(s, DP_CUR_OBJ);
    }
  next:
    x = nat_adc16(s, x, 0x000C, false);
  }
  c->x = x;
  nat_nz16(s, 0);
  nat_setp(s, FLAG_C, true);                               /* (cmp #$0000) */
  nat_rtl(s);
}

/* 0D:E752 (jsl, level start): the level's spawn points. W_SPAWN_CHANCE /
 * W_SPAWN_MASK from 0B:AA02[level x 4]; 7F:6605 = the level's entry in
 * 03:F9C8 ($C bytes an entry, $FFFF ends); the spawn points found by tile
 * pairs (0D:E858) for each entry of this level in 03:FC26 (8 bytes: level,
 * two tiles, x offset); W_SPAWN_COUNT; then each point takes its goal
 * (W_SPAWN_GOAL) and units left (W_SPAWN_LEFT) from the nearest entry of
 * this level in 0B:EADC (10 bytes: level, x, y, goal, units) closer than
 * 100 (|dx| + |dy|, one's complement for negatives, as the original).
 * Registers and flags as the original. */
void kaw_level_spawn_points(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t level = dp_get(s, DP_LEVEL), k = (uint16_t)(level << 2);
  nat_w16(s, 0x001FAD, nat_r16(s, 0x0BAA02u + k));
  nat_w16(s, 0x001FAF, nat_r16(s, 0x0BAA04u + k));
  wram_set(s, W7F(0x6605), 0);
  for (uint16_t x = 0;; x = (uint16_t)(x + 0x0C)) {
    uint16_t v = nat_r16(s, 0x03F9C8u + x);
    if (v == 0xFFFF) break;
    if (v == level) { wram_set(s, W7F(0x6605), x); break; }
  }
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0E, 0);
  uint16_t x = 0;
  for (;;) {
    uint16_t v = nat_r16(s, 0x03FC26u + x);
    if (!v) break;
    if (v == level) {
      nat_w16(s, ((uint32_t)c->db << 16) | 0x1C7D, 0);
      dp_set(s, 0x45, nat_r16(s, 0x03FC28u + x));
      dp_set(s, 0x49, nat_r16(s, 0x03FC2Au + x));
      dp_set(s, 0x0E, nat_r16(s, 0x03FC2Cu + x));
      nat_push8(s, (uint8_t)(x >> 8)); nat_push8(s, (uint8_t)x);   /* phx (the stack as the original's) */
      nat_call_near(s, 0xE858);
      nat_pull8(s); nat_pull8(s);
    }
    x = nat_adc16(s, x, 0x0008, false);
  }
  c->x = x;
  uint16_t count = dp_get(s, 0x0C);
  c->a = count;
  wram_set(s, W_SPAWN_COUNT, count);
  dp_set(s, 0x49, count);
  dp_set(s, 0x08, 0);
  nat_nz16(s, count);
  if (!count) { nat_rtl(s); return; }
  for (x = 0; x != count; x += 2) {
    dp_set(s, DP_CUR_OBJ, x);
    dp_set(s, 0x0A, wram_get(s, W_SPAWN_X + x));
    dp_set(s, 0x0C, wram_get(s, W_SPAWN_Y + x));
    wram_set(s, W_SPAWN_SCORE, 0x0064);
    dp_set(s, 0x45, 0xFFFF);
    for (uint16_t e = 0;; e = nat_adc16(s, e, 0x000A, false)) {
      c->a = nat_r16(s, 0x0BEADCu + e);
      if (!c->a) break;
      if (c->a != level) continue;
      uint16_t dx = nat_adc16(s, nat_r16(s, 0x0BEADEu + e), (uint16_t)~dp_get(s, 0x0A), true);
      if (dx & 0x8000) dx ^= 0xFFFF;
      dp_set(s, 0x0E, dx);
      uint16_t dy = nat_adc16(s, nat_r16(s, 0x0BEAE0u + e), (uint16_t)~dp_get(s, 0x0C), true);
      if (dy & 0x8000) dy ^= 0xFFFF;
      uint16_t d = nat_adc16(s, dy, dx, false);
      if (d < wram_get(s, W_SPAWN_SCORE)) { wram_set(s, W_SPAWN_SCORE, d); dp_set(s, 0x45, e); }
    }
    uint16_t best = dp_get(s, 0x45);
    if (best != 0xFFFF) {
      dp_set(s, 0x0E, nat_r16(s, 0x0BEAE4u + best));
      wram_set(s, W_SPAWN_GOAL + x, nat_r16(s, 0x0BEAE2u + best));
      c->a = dp_get(s, 0x0E);
      wram_set(s, W_SPAWN_LEFT + x, c->a);
    }
  }
  c->x = count;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);   /* cpx $49 */
  nat_rtl(s);
}

/* 0D:E198 (jsl): 7 words from 00:8F3D to 7F:65CF */
void kaw_init_65cf(Snes *s) {
  Cpu *c = &s->cpu;
  for (uint16_t x = 0; x != 0x0E; x += 2) { c->a = nat_r16(s, 0x008F3Du + x); wram_set(s, W7F(0x65CF) + x, c->a); }
  c->x = 0x0E;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:E1B9 (jsl): 7F:6559 = 0B:D4EC[level - 1] */
void kaw_init_6559(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t k = (uint16_t)(dp_get(s, DP_LEVEL) - 1);
  nat_setp(s, FLAG_C, k & 0x8000);                         /* (asl) */
  c->x = (uint16_t)(k << 1);
  c->a = nat_r16(s, 0x0BD4ECu + c->x);
  nat_nz16(s, c->a);
  wram_set(s, W7F(0x6559), c->a);
  nat_rtl(s);
}

/* 0D:E1C9 (jsl): 2 KB from 00:E919 to 7E:FB68; DP_GRID_PHASE = 4 */
void kaw_init_fb68(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t x = 0; x != 0x0800; x += 2) wram_set(s, (uint32_t)(0xFB68 + x), nat_r16(s, 0x00E919u + x));
  c->x = 0x0800;
  c->a = 4;
  dp_set(s, DP_GRID_PHASE, 4);
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, false); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 0D:E1E3 (jsl, level start): the object pool and unit tables reset: the
 * four group lists' offsets (W $0731: 0, $0C, $18, $24), the unit-type
 * tables at 7E:F200-F318 cleared and the first four types' entries set,
 * dp $39 / $3B / $3D = 0 / $18 / $30, the free list (W_FREE_LIST) holding
 * every object of the pool ($3E bytes each from W_OBJ_POOL to $1C7D, each
 * walking, kind 1, no type), DP_FREE_INDEX = 0, DP_ACTIVE_COUNT2 = 2, the
 * group lists emptied. Registers and flags as the original. */
void kaw_init_objects(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (uint16_t i = 0; i < 4; i++) nat_w16(s, db | (uint16_t)(0x0731 + 2 * i), (uint16_t)(0x0C * i));
  static const uint16_t tab[8] = { 0xF200, 0xF228, 0xF250, 0xF278, 0xF2A0, 0xF2C8, 0xF2F0, 0xF318 };
  for (uint16_t x = 0; x != 0x14; x += 2) for (int t = 0; t < 8; t++) wram_set(s, (uint32_t)(tab[t] + x), 0);
  static const uint16_t first[4][5] = {
    { 0x02C4, 0x041C, 0x0474, 0x053C, 0x0604 }, { 0x031A, 0x0432, 0x04A6, 0x056E, 0x0610 },
    { 0x0370, 0x0448, 0x04D8, 0x05A0, 0x061C }, { 0x03C6, 0x045E, 0x050A, 0x05D2, 0x0628 } };
  for (int i = 0; i < 4; i++) for (int t = 0; t < 5; t++) wram_set(s, (uint32_t)(tab[t + 1] + 2 * i), first[i][t]);
  dp_set(s, 0x39, 0); dp_set(s, 0x3B, 0x18); dp_set(s, 0x3D, 0x30);
  dp_set(s, DP_FREE_INDEX, 0);
  dp_set(s, DP_ACTIVE_COUNT2, 2);
  uint16_t y = 0, o = W_OBJ_POOL;
  do {
    nat_w16(s, db | (uint16_t)(W_FREE_LIST + y), o);
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_KIND, 1);
    obj_set(s, o, OBJ_UNIT, 0xFFFF);
    y += 2;
    o = nat_adc16(s, o, 0x003E, false);
  } while (o != 0x1C7D);
  for (uint16_t x = 0; x != 8; x += 2) {
    nat_w16(s, db | (uint16_t)(0x0721 + x), 0xFFFF);
    nat_w16(s, db | (uint16_t)(0x0729 + x), 0);
    c->y = nat_r16(s, db | (uint16_t)(0x0731 + x));
    for (uint16_t k = 0; k < 12; k += 2) nat_w16(s, db | (uint16_t)(W_UNIT_GROUPS + c->y + k), 0xFFFF);
  }
  c->a = 0xFFFF;
  c->x = 8;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}

/* 04:D2C5 (jsl, level start): the HDMA channels 1-6 (registers $43x0-$43x7:
 * mode, B-bus register, table address, bank, indirect bank) and the window
 * registers off; dp $67-$73 (the HDMA tables' first entries). On levels $15
 * and $0B in a level (W_LEVEL_FLAG) channel 7 too (to $2126 from 7F:65CF,
 * then 00:84B3) and BG3's window 1 on the main screen ($2124 = 3, $212E =
 * 4: the Steam Hammer's level, 11). Stores go through DB, as the
 * original's absolute addressing. php / plp. */
void kaw_hdma_setup(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint8_t p0 = c->p;
  c->p = (uint8_t)((c->p | FLAG_M) & ~FLAG_X);             /* sep #$20 ; rep #$10 */
  #define W8(a, v) nat_w8(s, db | (a), (v))
  #define W16(a, v) nat_w16(s, db | (a), (v))
  W8(0x2123, 0); W8(0x2124, 0); W8(0x2125, 0); W8(0x212E, 0);
  if (nat_r8(s, 0x000799)) {
    uint8_t level = nat_r8(s, (uint16_t)(c->d + DP_LEVEL));
    if (level == 0x15 || level == 0x0B) {                   /* D2E6 */
      W8(0x4370, 0x01); W8(0x4371, 0x26); W16(0x4372, 0x65CF); W8(0x4374, 0x7F);
      c->a = (uint16_t)((c->a & 0xFF00) | 0x7F); c->x = 0x65CF;
      nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, false); nat_setp(s, FLAG_N, false);
      nat_call_long(s, 0x0084B3);
      W8(0x2123, 0); W8(0x2124, 0x03); W8(0x2125, 0); W8(0x212E, 0x04);
    }
  }
  static const struct { uint8_t mode, bbad; uint16_t table; uint8_t bank; int8_t indirect; } ch[6] = {
    { 0x00, 0x21, 0x87D8, 0x00, -1 }, { 0x42, 0x22, 0x8CCB, 0x00, 0x7F }, { 0x00, 0x0B, 0x8D5E, 0x00, 0x00 },
    { 0x42, 0x0F, 0x8D68, 0x00, 0x00 }, { 0x42, 0x10, 0x0067, 0x00, 0x02 }, { 0x00, 0x31, 0x8776, 0x00, -1 } };
  for (int i = 0; i < 6; i++) {
    uint16_t r = (uint16_t)(0x4310 + 0x10 * i);
    W8(r, ch[i].mode); W8(r + 1, ch[i].bbad); W16(r + 2, ch[i].table); W8(r + 4, ch[i].bank);
    if (ch[i].indirect >= 0) W8(r + 7, (uint8_t)ch[i].indirect);
    if (i == 1) W8(0x2121, 0);                             /* (CGADD, between channels 2 and 3) */
  }
  #undef W8
  #undef W16
  static const struct { uint8_t at, count; uint16_t addr; } t[4] = {
    { 0x67, 0x64, 0x0065 }, { 0x6A, 0x63, 0x0065 }, { 0x6D, 0x98, 0xDEB8 }, { 0x70, 0x0C, 0x0065 } };
  for (int i = 0; i < 4; i++) {
    nat_w8(s, (uint16_t)(c->d + t[i].at), t[i].count);
    nat_w16(s, (uint16_t)(c->d + t[i].at + 1), t[i].addr);
  }
  nat_w8(s, (uint16_t)(c->d + 0x73), 0);
  c->a = (uint16_t)((c->a & 0xFF00) | 0x0C);
  c->x = 0x0065;
  c->p = p0;                                               /* plp */
  if (c->p & FLAG_X) c->x &= 0x00FF;
  nat_rtl(s);
}

/* 0E:BC7B (jsl, at a level's start): by the level's kind (03:FDF6[level -
 * 1]): kind 2 first 0D:E68B; then 0D:E752 for all (other kinds, which no
 * level has, as kinds 1 and 3). */
void kaw_level_kind_setup(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                     /* rep #$30 */
  uint16_t lv = (uint16_t)((dp_get(s, DP_LEVEL) - 1) << 1);
  c->x = lv;
  if (nat_r16(s, 0x03FDF6 + lv) == 2) nat_call_long(s, 0x0DE68B);
  nat_call_long(s, 0x0DE752);                              /* (its flags and A are what's left) */
  nat_rtl(s);
}

/* ---- level loading's decompression and streaming ---- */

/* 0D:F79D (jsr): decompress (02:E108) from dp $08 / $0A to dp $0C / $0E;
 * php / rep #$30 / plp around it */
static void unpack(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_long(s, 0x02E108);
  c->p = p;
}
void kaw_unpack(Snes *s) { unpack(s); nat_rts(s); }

/* the setup the loading wrappers share: dp $08 / $0A = a resource from two
 * per-level tables (bank 03, by level - 1), dp $45 = a size */
static void level_tables(Snes *s, uint16_t lo, uint16_t hi) {
  Cpu *c = &s->cpu;
  c->a = dp_get(s, DP_LEVEL); c->a--;                        /* lda $fe ; dec ; asl */
  s->cpu.p = (uint8_t)((s->cpu.p & ~FLAG_C) | ((c->a & 0x8000) ? FLAG_C : 0));
  c->a = (uint16_t)(c->a << 1);
  c->x = c->a;
  c->a = nat_r16(s, (0x030000u + lo + c->x) & 0xFFFFFF); dp_set(s, 0x08, c->a);
  c->a = nat_r16(s, (0x030000u + hi + c->x) & 0xFFFFFF); dp_set(s, 0x0A, c->a);
  nat_nz16(s, c->a);
}
static void level_resource(Snes *s, uint16_t lo, uint16_t hi, uint16_t size) {
  level_tables(s, lo, hi);
  s->cpu.a = size; dp_set(s, 0x45, size);
  nat_nz16(s, size);
}

/* 0D:EA3C (jsl): the level's tile attributes (03:F746 / F786) unpacked to
 * 7E:E100 */
void kaw_level_attrs(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  level_resource(s, 0xF746, 0xF786, 0x1000);
  s->cpu.a = 0xE100; dp_set(s, 0x0C, 0xE100);
  s->cpu.a = 0x007E; dp_set(s, 0x0E, 0x007E);
  nat_nz16(s, 0x007E);
  unpack(s);
  nat_rtl(s);
}

/* 0D:EB5C (jsl): 0F:F6E6 unpacked to 7E:2000 (size $8000) */
void kaw_unpack_2000(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x08, 0xF6E6); dp_set(s, 0x0A, 0x000F); dp_set(s, 0x45, 0x8000);
  dp_set(s, 0x0C, 0x2000); dp_set(s, 0x0E, 0x007E);
  c->a = 0x007E; nat_nz16(s, c->a);
  unpack(s);
  nat_rtl(s);
}

/* 0D:EAEE (jsr): the level's graphics to VRAM, in four steps between the
 * streaming calls (each streams over frames, so they stay calls the
 * original makes): VRAM address 0, the level's tiles (03:F30C / F34C, $800
 * bytes, 0D:F781); 01:8000 ($2400 bytes, 0D:F781); the level's packed tiles
 * (03:F28C / F2CC, $4000, 0D:F70D); then (0D:EB38, a native of its own: the
 * stream returns there) the level's map (03:F20C / F24C, $1800) unpacked to
 * 7F:3A68 */
void kaw_level_gfx_1(Snes *s) {                              /* 0D:EAEE -> the jsr at EB0A */
  Cpu *c = &s->cpu;
  c->a = 0; nat_w16(s, 0x002116, 0);
  level_resource(s, 0xF30C, 0xF34C, 0x0800);
  jump_to(s, 0x0DEB0A);
}
void kaw_level_gfx_2(Snes *s) {                              /* 0D:EB0D -> the jsr at EB1C */
  Cpu *c = &s->cpu;
  dp_set(s, 0x08, 0x8000); dp_set(s, 0x0A, 0x0001);
  c->a = 0x2400; dp_set(s, 0x45, c->a); nat_nz16(s, c->a);
  jump_to(s, 0x0DEB1C);
}
void kaw_level_gfx_3(Snes *s) {                              /* 0D:EB1F -> the jsr at EB35 */
  level_resource(s, 0xF28C, 0xF2CC, 0x4000);
  jump_to(s, 0x0DEB35);
}
void kaw_level_gfx_4(Snes *s) {                              /* 0D:EB38 (rts) */
  Cpu *c = &s->cpu;
  level_resource(s, 0xF20C, 0xF24C, 0x1800);
  c->a = 0x3A68; dp_set(s, 0x0C, c->a);
  c->a = 0x007F; dp_set(s, 0x0E, c->a); nat_nz16(s, c->a);
  unpack(s);
  nat_rts(s);
}

/* the stream (0D:F724 .. F766, after a php): dp $45 / $0A = the length
 * (from A), the source 7F:670B in dp $17 / $19; each frame up to $BB8
 * bytes (DB $0114) are sent by the VBlank handler, dp $8C = 1; the wait
 * itself (0D:F750) stays original. 0D:F70E: first the packed data (dp $08 /
 * $0A) unpacked to 7F:670B (02:E108), A = its length (7F:FF49). */
static void stream_chunk(Snes *s) {                          /* 0D:F734 .. F74E */
  Cpu *c = &s->cpu;
  uint16_t left = dp_get(s, 0x0A), n = left;
  if (n >= 0x0BB8) n = 0x0BB8;
  nat_w16(s, ((uint32_t)c->db << 16) | 0x0114, n);
  uint16_t rest = (uint16_t)(left - n);
  bool v = ((left ^ n) & (left ^ rest) & 0x8000) != 0;      /* sbc's overflow */
  dp_set(s, 0x0A, rest);
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = 1; dp_set(s, 0x8C, 1);
  nat_nz16(s, 1);
  nat_setp(s, FLAG_C, true);                                 /* (sbc: no borrow) */
  nat_setp(s, FLAG_V, v);
  jump_to(s, 0x0DF750);
}
static void stream_start(Snes *s) {                          /* 0D:F724 (dp $45 already set) */
  Cpu *c = &s->cpu;
  dp_set(s, 0x0A, c->a);
  dp_set(s, 0x47, 0);
  dp_set(s, DP_VBLANK_COUNT, 0);
  dp_set(s, 0x17, 0x670B); dp_set(s, 0x19, 0x007F);
  stream_chunk(s);
}
void kaw_stream_start(Snes *s) { stream_start(s); }
void kaw_unpack_stream(Snes *s) {                            /* 0D:F70E */
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  dp_set(s, 0x0C, 0x670B); dp_set(s, 0x0E, 0x007F);
  c->a = 0x007F;
  nat_call_long(s, 0x02E108);
  c->a = nat_r16(s, 0x7FFF49);
  dp_set(s, 0x45, c->a);                                     /* F722 */
  stream_start(s);
}
void kaw_stream_next(Snes *s) {                              /* 0D:F754 (after the wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t at = dp_get(s, 0x17);
  c->a = (uint16_t)(at + 0x0BB8);
  nat_setp(s, FLAG_C, (uint32_t)at + 0x0BB8 > 0xFFFF);
  nat_setp(s, FLAG_V, (~(at ^ 0x0BB8) & (at ^ c->a) & 0x8000) != 0);   /* adc's overflow */
  dp_set(s, 0x17, c->a);
  c->a = dp_get(s, 0x0A); nat_nz16(s, c->a);
  if (!c->a) { jump_to(s, 0x0DF765); return; }
  stream_chunk(s);
}

/* 0D:E35F after its first wait (0D:E3BE .. E44A): a fade in over 15 frames
 * (dp $96 counted up, one VBlank each: the wait at 0D:E3BA stays original),
 * then the level's resources between the streaming calls, each native
 * ending at the jsr to the stream (or at 0D:E407, where the "map loaded"
 * hooks are): the level's tiles (03:F08C / F0CC) to VRAM $2000; the level's
 * map (03:F48C / F4CC, $8000) unpacked to 7E:2000; then (after 0D:EAEE)
 * 03:F10C / F14C ($1000) to VRAM $7000 and 03:F18C / F1CC ($800) to $6C00 */
void kaw_load_fade_in(Snes *s) {                             /* 0D:E3BE (after the wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = (uint16_t)(dp_get(s, DP_BRIGHTNESS) + 1); dp_set(s, DP_BRIGHTNESS, c->a);
  nat_setp(s, FLAG_C, c->a >= 0x000F); nat_nz16(s, (uint16_t)(c->a - 0x000F));
  if (c->a != 0x000F) { jump_to(s, 0x0DE3BA); return; }
  level_tables(s, 0xF08C, 0xF0CC);
  c->a = 0x2000; nat_w16(s, 0x002116, c->a); nat_nz16(s, c->a);
  jump_to(s, 0x0DE3E1);                                      /* jsr $f70d */
}
void kaw_load_map(Snes *s) {                                 /* 0D:E3E4 (after the stream) */
  Cpu *c = &s->cpu;
  level_resource(s, 0xF48C, 0xF4CC, 0x8000);
  dp_set(s, 0x0C, 0x2000);
  c->a = 0x007E; dp_set(s, 0x0E, c->a); nat_nz16(s, c->a);
  unpack(s);
  jump_to(s, 0x0DE407);                                      /* the "map loaded" hooks */
}
void kaw_load_tiles(Snes *s) {                               /* 0D:E40C (after 0D:EAEE) */
  Cpu *c = &s->cpu;
  level_resource(s, 0xF10C, 0xF14C, 0x1000);
  c->a = 0x7000; nat_w16(s, 0x002116, c->a); nat_nz16(s, c->a);
  jump_to(s, 0x0DE428);                                      /* jsr $f70d */
}
void kaw_load_tiles_2(Snes *s) {                             /* 0D:E42B (after the stream) */
  Cpu *c = &s->cpu;
  level_resource(s, 0xF18C, 0xF1CC, 0x0800);
  c->a = 0x6C00; nat_w16(s, 0x002116, c->a); nat_nz16(s, c->a);
  jump_to(s, 0x0DE447);                                      /* jsr $f781 */
}

/* 0D:E44B: the fade out ending a level's loading, split at its wait
 * (0D:E469, original): dp $96 counted down one a frame, then the end of the
 * loading (0D:E473, kaw_level_load_end). Level $1C (the attract sequence)
 * first waits 4 frames (0D:E459, original) and then sets dp $00 = $8045
 * (0D:E460) */
void kaw_fade_out_start(Snes *s) {                           /* 0D:E44B */
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->a = dp_get(s, DP_LEVEL);
  nat_setp(s, FLAG_C, c->a >= 0x001C); nat_nz16(s, (uint16_t)(c->a - 0x001C));
  if (c->a == 0x001C) { dp_set(s, DP_VBLANK_COUNT, 0); jump_to(s, 0x0DE459); return; }   /* the demo: a 4-frame wait first */
  jump_to(s, 0x0DE467);
}
void kaw_fade_out_1c(Snes *s) {                              /* 0D:E460 (after level $1C's wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = 0x8045; dp_set(s, 0x00, c->a); nat_nz16(s, c->a);
  jump_to(s, 0x0DE467);
}
void kaw_fade_out_step(Snes *s) {                            /* 0D:E46D (after the wait) */
  dp_set(s, DP_VBLANK_COUNT, 0);
  uint16_t b = (uint16_t)(dp_get(s, DP_BRIGHTNESS) - 1);
  dp_set(s, DP_BRIGHTNESS, b); nat_nz16(s, b);
  jump_to(s, b ? 0x0DE469 : 0x0DE473);
}

/* 0D:EB79: a text screen's setup (screen script $0264 first, through
 * 04:B633 from 0D:EB79, original: its commands wait for frames), split at
 * its fade-in wait (0D:EC0B, original) and the streaming in 0D:EAEA:
 * 0D:E1AB, VBlank handler $80A7, VRAM $7C00 cleared (1 K words), the
 * palette (511 bytes from 08:8000), the text buffer cleared (0E:E75B), a
 * text (01:F82F the first time, marked by $5422 in 00:012C, then 01:F8D4)
 * written (0E:E839), uploaded (0D:EC3C), the screen registers (04:B588);
 * after the fade in, 7E:A000 cleared ($4000 bytes) and the level's graphics
 * (0D:EAEA, streamed); then 0F:F6E6 unpacked to 7E:2000 and the VBlank
 * handler $8051 */
void kaw_text_screen(Snes *s) {                              /* 0D:EB84 (after the script) */
  Cpu *c = &s->cpu;
  nat_call_long(s, 0x0DE1AB);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  dp_set(s, 0x8C, 0);
  dp_set(s, DP_VBLANK, 0x80A7);
  nat_w16(s, 0x002116, 0x7C00);
  for (uint16_t x = 0; x != 0x0800; x += 2) nat_w16(s, 0x002118, 0);
  c->p |= FLAG_M;                                            /* sep #$20 */
  nat_w8(s, 0x002121, 0);
  nat_w8(s, 0x002121, 0);
  uint8_t v = 0;
  for (uint16_t x = 0; x != 0x01FF; x++) { v = nat_r8(s, 0x088000u + x); nat_w8(s, 0x002122, v); }
  c->a = v;                                                  /* (B = 0 from lda #0) */
  c->x = 0x01FF;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_call_long(s, 0x0EE75B);
  c->a = nat_r16(s, 0x00012C);
  bool again = c->a == 0x5422;
  nat_setp(s, FLAG_C, c->a >= 0x5422); nat_nz16(s, (uint16_t)(c->a - 0x5422));
  dp_set(s, 0x0C, again ? 0xF8D4 : 0xF82F);
  dp_set(s, 0x0E, 0x0001);
  c->a = 0x0002; dp_set(s, 0x08, 2); dp_set(s, 0x0A, 2); nat_nz16(s, 2);
  nat_call_long(s, 0x0EE839);
  if (!again) { c->a = 0x5422; nat_w16(s, 0x00012C, c->a); nat_nz16(s, c->a); }
  nat_call_long(s, 0x0DEC3C);
  nat_call_long(s, 0x04B588);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  jump_to(s, 0x0DEC0B);
}
void kaw_text_screen_fade(Snes *s) {                         /* 0D:EC0F (after the wait) */
  Cpu *c = &s->cpu;
  dp_set(s, DP_VBLANK_COUNT, 0);
  c->a = (uint16_t)(dp_get(s, DP_BRIGHTNESS) + 1); dp_set(s, DP_BRIGHTNESS, c->a);
  nat_setp(s, FLAG_C, c->a >= 0x000F); nat_nz16(s, (uint16_t)(c->a - 0x000F));
  if (c->a != 0x000F) { jump_to(s, 0x0DEC0B); return; }
  c->a = 0;
  for (uint32_t x = 0; x < 0x4000; x += 2) wram_set(s, 0xA000u + x, 0);
  c->x = 0x4000;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  jump_to(s, 0x0DEC2E);                                      /* jsl $0deaea (streams) */
}
void kaw_text_screen_end(Snes *s) {                          /* 0D:EC32 (after the streaming) */
  nat_call_long(s, 0x0DEB5C);
  s->cpu.a = 0x8051; dp_set(s, DP_VBLANK, 0x8051); nat_nz16(s, 0x8051);
  nat_rtl(s);
}

/* 0E:BC3B (jsl): a level's display starts: DMA, HDMA and NMI off, its
 * windows (04:D2C5), the VBlank handler $8051, its HDMA channels (03:F706
 * by level) kept in dp $08, the screen at brightness 0 (dp $96), NMI on
 * with auto-joypad, dp $AA = 0; then the 10-frame wait (0E:BC6C, a frame
 * wait), and 0E:BC72 turns those HDMA channels on and returns (rtl). */
void kaw_level_display_start(Snes *s) {                      /* 0E:BC3B */
  Cpu *c = &s->cpu;
  c->p |= FLAG_M;                                            /* sep #$20 */
  nat_w8(s, 0x00420B, 0); nat_w8(s, 0x00420C, 0); nat_w8(s, 0x004200, 0);
  nat_call_long(s, 0x04D2C5);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  dp_set(s, DP_VBLANK, 0x8051);
  c->x = (uint16_t)((dp_get(s, DP_LEVEL) - 1) << 1);
  uint16_t ch = nat_r16(s, 0x03F706u + c->x);
  dp_set(s, 0x08, ch);
  c->p |= FLAG_M;                                            /* sep #$20 */
  nat_w8(s, 0x002100, 0); nat_w8(s, (uint16_t)(c->d + 0x96), 0);
  nat_w8(s, 0x004200, 0x81);
  c->a = (uint16_t)((ch & 0xFF00) | 0x81); nat_nz8(s, 0x81);
  nat_w8(s, (uint16_t)(c->d + DP_VBLANK_COUNT), 0);
  jump_to(s, 0x0EBC6C);
}
void kaw_level_display_on(Snes *s) {                         /* 0E:BC72 */
  Cpu *c = &s->cpu;
  uint8_t v = nat_r8(s, (uint16_t)(c->d + 0x08));
  c->a = (uint16_t)((c->a & 0xFF00) | v); nat_nz8(s, v);
  nat_w8(s, 0x00420C, v);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_rtl(s);
}

/* 0E:BF95 / 0E:BFA4 (in 0E:BF8F): banks 05 and 06 (64 KB of sound data)
 * copied to 7E:2000 and 7E:A000, a word at a time from the top (X = $8000
 * down to 0; at $8000 the source is low WRAM, and the second copy's last
 * word goes to 7F:2000). The copies take about 13 frames each: like the
 * frame waits, a pass charges the loop's time (146 master cycles; 140 for
 * the last) and the native leaves at the loop at the end of the scanline;
 * under verify one pass, only the last one verified (a guard). Ends with
 * X = $FFFE, A = the last word, N set (dex : bpl). */
enum { COPY_PASS = 146, COPY_LAST = 140 };
static void copy_sound_bank(Snes *s, uint32_t src, uint32_t dst, uint16_t loop, uint16_t done_pc) {
  Cpu *c = &s->cpu;
  bool once = s->native_mode == SNES_NATIVE_VERIFY;
  uint64_t deadline = s->line_start + MASTER_PER_LINE;
  for (;;) {
    c->a = nat_r16(s, src + c->x);
    nat_set_wram16(s, dst + c->x, c->a);                     /* (x = $8000: 7E:A000 / 7F:2000) */
    c->x = (uint16_t)(c->x - 2); nat_nz16(s, c->x);
    if (c->x & 0x8000) { nat_charge(s, COPY_LAST); c->pc = done_pc; return; }
    nat_charge(s, COPY_PASS);
    if (once || s->master >= deadline) { c->pc = loop; return; }
  }
}
void kaw_copy_sound_data_1(Snes *s) { copy_sound_bank(s, 0x058000, 0x2000, 0xBF95, 0xBFA1); }   /* 0E:BF95 */
void kaw_copy_sound_data_2(Snes *s) { copy_sound_bank(s, 0x068000, 0xA000, 0xBFA4, 0xBFB0); }   /* 0E:BFA4 */
static bool copy_last_pass(Snes *s) { return s->native_mode != SNES_NATIVE_VERIFY || s->cpu.x == 0; }
void kaw_copy_sound_data_install(Snes *s) {
  static const uint32_t ex1[] = { 0x0EBF95, 0x0EBFA1 }, ex2[] = { 0x0EBFA4, 0x0EBFB0 };
  snes_set_native_jump(s, 0x0EBF95, kaw_copy_sound_data_1, "copy_sound_data", 0, ex1, 2);
  snes_set_native_guard(s, 0x0EBF95, copy_last_pass);
  snes_set_native_jump(s, 0x0EBFA4, kaw_copy_sound_data_2, "copy_sound_data_2", 0, ex2, 2);
  snes_set_native_guard(s, 0x0EBFA4, copy_last_pass);
}

/* 04:B660 (jsr): the screen script's cursor + (A & $FF); dp $08 = that
 * step, A = the new cursor (the caller's plp restores the flags) */
static void script_skip(Snes *s, uint16_t n) {
  dp_set(s, 0x08, n);
  s->cpu.a = (uint16_t)(wram_get(s, W_SCRIPT_CURSOR) + n);
  wram_set(s, W_SCRIPT_CURSOR, s->cpu.a);
}

/* 04:B67D (jsr, a screen script step; X = the cursor): the palette, 511
 * bytes from the 24-bit pointer at 0B:D9EC + X (dp $08..$0A), to CGRAM
 * from colour 0; Y = $01FF; next step (+6). Flags restored (plp). */
void kaw_screen_palette(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  dp_set(s, 0x08, nat_r16(s, 0x0BD9EC + c->x));
  dp_set(s, 0x0A, nat_r16(s, 0x0BD9EE + c->x));
  uint32_t src = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x0A)) << 16) | dp_get(s, 0x08);
  nat_w8(s, 0x2121, 0); nat_w8(s, 0x2121, 0);
  for (uint16_t y = 0; y != 0x01FF; y++) nat_w8(s, 0x2122, nat_r8(s, (src + y) & 0xFFFFFF));
  c->y = 0x01FF;
  script_skip(s, 6);
  c->p = p;
  nat_rts(s);
}

/* 04:B6AE (jsr, a screen script step): the VRAM address (0B:D9EC + X);
 * next step (+4). Flags restored. */
void kaw_screen_vram_address(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  nat_w16(s, 0x2116, nat_r16(s, 0x0BD9EC + c->x));
  script_skip(s, 4);
  c->p = p;
  nat_rts(s);
}

/* 04:B6EB / 04:B70C (jsr, screen script steps): a byte / a word (0B:D9F0 +
 * X) written to the 24-bit address at 0B:D9EC + X (dp $08..$0A); next step
 * (+8). Flags restored. A write to $4200 that enables the NMI in VBlank has
 * it taken right after the store, as in the original: the store is done
 * here, then the routine is left as the original is at that point (P pushed,
 * 04:B702 / B721 next), and the NMI returns to screen_poke_end there. */
static void screen_poke(Snes *s, bool word) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  dp_set(s, 0x08, nat_r16(s, 0x0BD9EC + c->x));
  dp_set(s, 0x0A, nat_r16(s, 0x0BD9EE + c->x));
  uint16_t v = nat_r16(s, 0x0BD9F0 + c->x);
  uint32_t dst = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x0A)) << 16) | dp_get(s, 0x08);
  if (word) nat_w16(s, dst, v); else nat_w8(s, dst, (uint8_t)v);
  c->a = v;
  if ((dst & 0x40FFFF) == 0x004200) {                        /* NMITIMEN */
    nat_push8(s, p);
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);
    if (!word) c->p |= FLAG_M;                               /* (sep #$20 before the byte) */
    nat_nz16(s, v);
    c->pc = word ? 0xB721 : 0xB702;
    return;
  }
  script_skip(s, 8);
  c->p = p;
  nat_rts(s);
}

/* 04:B702 / 04:B721 (the end of 04:B6EB / B70C after a store to $4200,
 * where an NMI it enabled returns): next step (+8), P pulled, rts. */
void kaw_screen_poke_end(Snes *s) {
  script_skip(s, 8);
  s->cpu.p = nat_pull8(s);
  nat_rts(s);
}

void kaw_screen_poke8(Snes *s) { screen_poke(s, false); }
void kaw_screen_poke16(Snes *s) { screen_poke(s, true); }

/* 04:B798 (jsr, a screen script step): a call: the step after this one
 * pushed on the script's return stack (7F:657F, 7F:657D its top, 20
 * entries), the cursor to the operand (0B:D9EC + X). A full stack (never
 * seen: original from 04:B7CA) stops the game with a red screen. Flags
 * restored. */
void kaw_screen_call(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* (after php) rep #$30 */
  uint16_t to = nat_r16(s, 0x0BD9EC + c->x);
  dp_set(s, 0x0A, to);
  uint16_t back = (uint16_t)(wram_get(s, W_SCRIPT_CURSOR) + 4);
  dp_set(s, 0x08, back);
  c->x = wram_get(s, W7F(0x657D));
  wram_set(s, W7F(0x657F) + c->x, back);
  c->a = (uint16_t)(c->x + 2);
  if (c->a == 0x0028) {                                      /* (never seen: original) */
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);
    c->pc = 0xB7CA;
    return;
  }
  wram_set(s, W7F(0x657D), c->a);
  c->a = to;
  wram_set(s, W_SCRIPT_CURSOR, to);
  c->p = p;
  nat_rts(s);
}

/* 0D:E333 (jsl): the level's palette: 511 bytes from the 24-bit pointer at
 * 03:F38C / 03:F3CC by level (dp $08..$0A), to CGRAM from colour 0 */
void kaw_level_palette(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  c->x = (uint16_t)((dp_get(s, DP_LEVEL) - 1) << 1);
  dp_set(s, 0x08, nat_r16(s, 0x03F38Cu + c->x));
  uint16_t hi = nat_r16(s, 0x03F3CCu + c->x);
  dp_set(s, 0x0A, hi);
  uint32_t src = ((uint32_t)(hi & 0xFF) << 16) | dp_get(s, 0x08);
  nat_w8(s, 0x2121, 0); nat_w8(s, 0x2121, 0);
  uint8_t v = 0;
  for (uint16_t y = 0; y != 0x01FF; y++) { v = nat_r8(s, (src + y) & 0xFFFFFF); nat_w8(s, 0x2122, v); }
  c->a = (uint16_t)((hi & 0xFF00) | v);
  c->y = 0x01FF;
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);   /* cpy #$01ff */
  nat_rtl(s);
}

/* 0D:EF9C (jsl): four blocks at 7F:E70B + (00:F59A + 4..10): $120 bytes
 * from 02:FEB9, or when its bit in 7F:6559 is set (level 8) $240 bytes from
 * 04:8706 + the same offset (0D:EFE8) */
void kaw_unit_blocks_init(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  r->s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                /* rep #$30 */
  op_lda(r, 0x0001); op_ldx(r, 0x0004); op_ldy(r, 0x0000);
  do {
    op_push16(r, r->y);                                      /* phy */
    wr_dp(r, 0x0A, r->x);
    wr_dp(r, 0x08, r->a);
    op_lda(r, nat_r16(s, 0x7F6559)); op_and(r, rd_dp(r, 0x08));
    if (!f_z(r)) {                                           /* 0D:EFE8 */
      op_lda(r, rd_long(r, 0x00F59A, r->x)); op_tax(r); op_tay(r);
      wr_dp(r, 0x2B, 0);
      do {                                                   /* ($120 words: $240 bytes) */
        op_lda(r, rd_long(r, 0x048706, r->y));
        nat_set_wram16(s, 0x1E70Bu + r->x, r->a);
        r->x = (uint16_t)(r->x + 2); r->y = (uint16_t)(r->y + 2);
        wr_dp(r, 0x2B, (uint16_t)(rd_dp(r, 0x2B) + 1));
        op_lda(r, rd_dp(r, 0x2B)); op_cmp(r, 0x0120);
      } while (!f_z(r));
    } else {
      op_lda(r, rd_long(r, 0x00F59A, r->x)); op_tax(r);     /* 0D:EFCB */
      for (op_ldy(r, 0); ; ) {
        op_lda(r, rd_long(r, 0x02FEB9, r->y));
        nat_set_wram16(s, 0x1E70Bu + r->x, r->a);
        r->x = (uint16_t)(r->x + 2); r->y = (uint16_t)(r->y + 2);
        op_cmp_v(r, r->y, 0x0120);
        if (f_z(r)) break;
      }
    }
    op_ldx(r, rd_dp(r, 0x0A)); r->x = (uint16_t)(r->x + 2);
    op_lda(r, rd_dp(r, 0x08)); nat_setp(s, FLAG_C, r->a & 0x8000); op_lda(r, (uint16_t)(r->a << 1));
    op_ldy(r, op_pull16(r));                                 /* ply */
    r->y = (uint16_t)(r->y + 1);
    op_cmp_v(r, r->y, 0x0004);
  } while (!f_z(r));
  regs_leave(r);
  nat_rtl(s);
}

/* 04:B75A (jsr, a screen script step): calls the routine at the step's
 * 24-bit operand (0B:D9EC + X, kept in 7E:07D3..07D5) as if by jsl, its
 * return 04:B784 pushed by hand, with the cursor and state (7F:6575, 6577)
 * saved on the stack under it; B784 (below) restores them and moves on
 * (+6). The flags were pushed (php) for B784's plp. */
void kaw_screen_jsl(Snes *s) {
  Cpu *c = &s->cpu;
  nat_push8(s, c->p);                                        /* php */
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  uint16_t lo = nat_r16(s, 0x0BD9EC + c->x), hi = nat_r16(s, 0x0BD9EE + c->x);
  nat_w16(s, 0x0007D3, lo); nat_w16(s, 0x0007D5, hi);
  uint16_t v = wram_get(s, W_SCRIPT_CURSOR); nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);
  v = wram_get(s, W7F(0x6577)); nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);
  nat_push8(s, 0x04);                                        /* (sep #$20 : lda #$04 : pha) */
  nat_push8(s, 0xB7); nat_push8(s, 0x83);                    /* (lda #$b784 : dec a : pha) */
  c->a = 0xB783; nat_nz16(s, c->a);
  c->pb = (uint8_t)hi; c->pc = lo;                           /* jml [$07d3] */
}

/* 04:B784 (the routine called by 04:B75A returns here, by its rtl; the
 * flags and 7F:6575 / 6577 pushed by B75A are above the jsr's return: a
 * 5-byte frame) and 04:B746 (the same for 04:B729's routine, by its rts):
 * 7F:6577 and 6575 pulled back, the cursor moved on (+6 / +4, 04:B660),
 * the flags pulled; rts */
static void screen_call_end(Snes *s, uint16_t step) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  uint16_t v = nat_pull8(s); v |= (uint16_t)(nat_pull8(s) << 8);
  wram_set(s, W7F(0x6577), v);
  v = nat_pull8(s); v |= (uint16_t)(nat_pull8(s) << 8);
  wram_set(s, W_SCRIPT_CURSOR, v);
  c->a = step; nat_nz16(s, step);
  nat_call_near(s, 0xB660);
  c->p = nat_pull8(s);                                       /* plp */
  nat_rts(s);
}
void kaw_screen_jsl_end(Snes *s) { screen_call_end(s, 6); }   /* 04:B784 */
void kaw_screen_jsr_end(Snes *s) { screen_call_end(s, 4); }   /* 04:B746 */

/* 04:B729 (jsr, a screen script step): the step's routine (0B:D9EC + the
 * cursor, bank 04) entered by jmp ($0008), its rts returning to 04:B746
 * (pushed by hand) with the flags and 7F:6575 / 6577 saved under it. It
 * leaves by the indirect jump: verify runs 13 original instructions */
void kaw_screen_jsr(Snes *s) {
  Cpu *c = &s->cpu;
  nat_push8(s, c->p);                                        /* php */
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  uint16_t to = nat_r16(s, 0x0BD9EC + c->x);
  dp_set(s, 0x08, to);
  uint16_t v = wram_get(s, W_SCRIPT_CURSOR); nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);
  v = wram_get(s, W7F(0x6577)); nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v);
  c->a = 0xB745; nat_nz16(s, c->a);                          /* lda #$b746 : dec a */
  nat_push8(s, 0xB7); nat_push8(s, 0x45);
  c->pc = to;                                                /* jmp ($0008) */
}

/* screen_jsl's guard: under verify, calls to routines that wait for frames
 * run as the original (verify couldn't see them return: it would spin to
 * its bound); in play the native always runs */
static const uint32_t screen_jsl_waits[] = {
  0x04B5B7, 0x0DE35F, 0x0DE44B, 0x0DEB79, 0x0DEC64, 0x0E81B4, 0x0EBC3B, 0x0EE3BD, 0x0EEEE9, 0x0EEF9E,
};
bool kaw_screen_jsl_checkable(Snes *s) {
  if (s->native_mode != SNES_NATIVE_VERIFY) return true;
  uint32_t to = ((uint32_t)nat_r8(s, 0x0BD9EE + s->cpu.x) << 16) | nat_r16(s, 0x0BD9EC + s->cpu.x);
  for (size_t i = 0; i < sizeof screen_jsl_waits / sizeof screen_jsl_waits[0]; i++)
    if (screen_jsl_waits[i] == to) return false;
  return true;
}

/* 04:B646 (jsr, in 04:B633's loop): the screen script's next step: its
 * type (0B:D9EA + the cursor) picks the routine (0B:E386 table), entered
 * by jmp with X = the cursor (and the routine's rts returns to the loop).
 * The original's time is charged (334 master cycles), as the script runs
 * the level loads. Under verify, steps that call routines which wait for
 * frames are left to the original (04:B729's, and 04:B75A's waiting ones;
 * B729 itself is a native up to its routine's jump, verified on its own). */
void kaw_screen_step(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t cur = wram_get(s, W_SCRIPT_CURSOR);
  uint16_t type = (uint16_t)(nat_r16(s, 0x0BD9EA + cur) - 1);
  nat_setp(s, FLAG_C, type & 0x8000);                        /* (asl) */
  uint16_t to = nat_r16(s, 0x0BE386 + (uint16_t)(type << 1));
  dp_set(s, 0x08, to);
  c->a = cur; c->x = cur; nat_nz16(s, cur);
  nat_charge(s, 334);
  c->pc = to;                                                /* jmp ($0008) */
}
bool kaw_screen_step_checkable(Snes *s) {
  if (s->native_mode != SNES_NATIVE_VERIFY) return true;
  uint16_t cur = wram_get(s, W_SCRIPT_CURSOR);
  uint16_t to = nat_r16(s, 0x0BE386 + (uint16_t)((nat_r16(s, 0x0BD9EA + cur) - 1) << 1));
  if (to == 0xB729) return false;
  if (to != 0xB75A) return true;
  uint16_t x = s->cpu.x; s->cpu.x = cur;
  bool ok = kaw_screen_jsl_checkable(s);
  s->cpu.x = x;
  return ok;
}

/* 04:B660 (jsr): the screen script's position + the low byte of A (dp
 * $08 = it); A = the new position. Flags restored (plp). Charges the
 * original's time. */
void kaw_script_skip_a(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  script_skip(s, (uint16_t)(c->a & 0xFF));
  c->p = p;
  nat_charge(s, 312);
  nat_rts(s);
}

/* 04:B675 (jsr, a screen script step): the end (7F:6577 = 1) */
void kaw_screen_end(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 1; nat_nz16(s, 1);
  wram_set(s, W7F(0x6577), 1);
  nat_charge(s, 114);
  nat_rts(s);
}

/* 04:B7F2 (jsr, a screen script step): return from a call: the cursor
 * from the top of the script's return stack (7F:657D, 7F:657F). Flags
 * restored. */
void kaw_screen_return(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p = c->p;
  uint16_t sp = (uint16_t)(wram_get(s, W7F(0x657D)) - 2);
  wram_set(s, W7F(0x657D), sp);
  c->x = sp;
  c->a = nat_r16(s, 0x7F657F + sp);
  wram_set(s, W_SCRIPT_CURSOR, c->a);
  c->p = p;
  nat_charge(s, 348);
  nat_rts(s);
}

/* The level load's timing is kept: these natives charge the original's
 * time (master cycles: 8 a ROM or WRAM access, 6 an internal cycle), as a
 * level started from a scripted run must be at the same frame. */
/* 0D:F6EB (jsl): the level's 20 bytes (10 words) from 0B:A742 + the
 * level's offset (03:F81E + 2 x (level - 1)) to 7F:FF21 */
enum { FF21_START = 160, FF21_PASS = 278, FF21_LAST = 272, FF21_RTL = 44 };
void kaw_level_words_ff21(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_dp(r, 0xFE)); r->a = (uint16_t)((r->a - 1) << 1); op_tax(r);
  op_lda(r, rd_long(r, 0x03F81E, r->x)); op_tax(r);
  op_ldy(r, 0);
  do {
    op_lda(r, rd_long(r, 0x0BA742, r->x));
    op_push16(r, r->x);                                      /* phx : tyx */
    nat_set_wram16(s, 0x1FF21u + r->y, r->a);
    op_pull16(r);                                            /* plx */
    r->x = (uint16_t)(r->x + 2); r->y = (uint16_t)(r->y + 2);
    op_cmp_v(r, r->y, 0x0014);
    nat_charge(s, f_z(r) ? FF21_LAST : FF21_PASS);
  } while (!f_z(r));
  nat_charge(s, FF21_START + FF21_RTL);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:F767 (jsr): copies $45 bytes (in words) from [$08] to [$0C]. An odd
 * count would never end: left to the original. Time charged (a pass 302,
 * the last 296; php, rep, ldy, ldx 92; plp, rts 70). */
enum { COPY45_START = 92, COPY45_PASS = 302, COPY45_LAST = 296, COPY45_END = 70 };
void kaw_copy_long_45(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  nat_push8(s, s->cpu.p);                                    /* php */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  uint16_t n = rd_dp(r, 0x45);
  if (n & 1) { s->cpu.pc = 0xF76A; return; }                 /* (original) */
  uint32_t src = rd_dp(r, 0x08) | (uint32_t)(rd_dp(r, 0x0A) & 0xFF) << 16;
  uint32_t dst = rd_dp(r, 0x0C) | (uint32_t)(rd_dp(r, 0x0E) & 0xFF) << 16;
  r->x = 0; r->y = 0;
  do {
    r->a = nat_r16(s, (src + r->y) & 0xFFFFFF);
    op_push16(r, r->y);                                      /* phy : txy */
    nat_w16(s, (dst + r->x) & 0xFFFFFF, r->a);
    op_pull16(r);                                            /* ply */
    r->x = (uint16_t)(r->x + 2); r->y = (uint16_t)(r->y + 2);
    nat_charge(s, r->x != n ? COPY45_PASS : COPY45_LAST);
  } while (r->x != n);
  nat_charge(s, COPY45_START + COPY45_END);
  regs_leave(r);
  s->cpu.p = nat_pull8(s);                                   /* plp */
  nat_rts(s);
}

/* 0D:F636 (jsl, entered with m set): the level's title text: clears the
 * text (0E:E75B), then draws the text whose pointer is 0B:81FA + 4 x
 * (level - 1) at 2, 2 (0E:E839) */
void kaw_level_title(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  jsl_keep(r, 0x0EE75B);
  op_lda(r, rd_dp(r, 0xFE)); r->a = (uint16_t)(r->a - 1);
  nat_setp(s, FLAG_C, r->a & 0x4000);                        /* (asl : asl) */
  r->a = (uint16_t)(r->a << 2); op_tax(r);
  wr_dp(r, 0x0C, op_lda(r, rd_long(r, 0x0B81FA, r->x)));
  wr_dp(r, 0x0E, op_lda(r, rd_long(r, 0x0B81FC, r->x)));
  op_lda(r, 0x0002); wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->a);
  jsl_keep(r, 0x0EE839);
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:EF68 (jsl, a menu item): the object in 7F:65F7 at 7F:65F1 - 12,
 * 7F:65F3 + 4 (the menu pointer beside the item) */
void kaw_menu_pointer_place(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, wram_get(s, W7F(0x65F7)));
  op_lda(r, wram_get(s, W7F(0x65F1))); op_sec(r); op_sbc(r, 0x000C); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, wram_get(s, W7F(0x65F3))); op_clc(r); op_adc(r, 0x0004); wr_f(r, r->x, OBJ_Y, r->a);
  regs_leave(r); nat_rtl(s);
}

/* 04:D5E5 (jsl): when 7F:65EB is set, command 4 to the sound
 * CPU (port 0); then 7F:65EB = 1 */
void kaw_sound_cmd4_once(Snes *s) {
  Cpu *c = &s->cpu;
  if (wram_get(s, W7F(0x65EB))) nat_w8(s, 0x002140, 0x04);
  c->a = 1; nat_nz16(s, 1);
  wram_set(s, W7F(0x65EB), 1);
  nat_rtl(s);
}
