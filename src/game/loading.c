/*
 * Loading and setup routines, as plain C.
 */
#include "kaw_game.h"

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
 * Level $1C (pointer mode 2, never seen) hands over to the original. */
void kaw_level_load_end(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t level = dp_get(s, DP_LEVEL);
  c->a = level;
  nat_setp(s, FLAG_C, level >= 0x1C); nat_nz16(s, (uint16_t)(level - 0x1C));
  if (level == 0x1C) { c->pc = 0xE47A; return; }          /* (never seen: original) */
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
 * $078D). The rest (from 0E:FDF8) goes on as original code. */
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
  c->pc = 0xFDF8;                                          /* the rest: original */
}
