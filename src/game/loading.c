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
