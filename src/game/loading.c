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
    nat_call_near(s, 0xF767);
  }
  nat_w16(s, 0x002116, 0x7F20);
  for (uint16_t x = 0; x != 0x00C0; x += 2) { v = wram_get(s, W7F(0x5673) + x); nat_w16(s, 0x002118, v); }
  c->a = v;
  c->x = 0x00C0;
  nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}
