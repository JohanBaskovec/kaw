/*
 * Level setup tables (bank 0D): what a level starts with, copied from the
 * ROM's per-level tables (indexed by the level, dp $FE). Plain C; most of
 * these are reached through tables whose callers can't all be found, so
 * each leaves the registers and flags the original does (docs/TRANSLATION.md,
 * "Routines whose callers can't all be found"). The routines that
 * decompress (0D:F79D and others) wait for frames and stay original.
 */
#include "kaw_util.h"
#include "kaw_level.h"

/* lda $fe ; dec a ; asl a ; tax: the per-level word's index */
static uint16_t level_index(Snes *s) {
  uint16_t v = (uint16_t)(dp_get(s, DP_LEVEL) - 1);
  nat_setp(s, FLAG_C, v & 0x8000);
  x_set(s, a_set(s, (uint16_t)(v << 1)));
  return s->cpu.x;
}
/* lda $fe ; dec a ; asl a x n ; tax: the index of the level's n-byte record */
static uint16_t level_index_shl(Snes *s, int n) {
  uint16_t v = (uint16_t)(dp_get(s, DP_LEVEL) - 1);
  nat_setp(s, FLAG_C, (uint16_t)(v << (n - 1)) & 0x8000);
  x_set(s, a_set(s, (uint16_t)(v << n)));
  return s->cpu.x;
}

/* a 16-bit store at each byte from start to end - 1 (lda #v ; sta long,x ;
 * inx ; cpx #end): every byte v, then 0 after the last */
static void byte_fill(Snes *s, uint32_t base, uint16_t start, uint16_t end, uint8_t v) {
  for (uint16_t x = start; x != end; x++) nat_w16(s, base + x, v);
}

/* 0D:E8ED (jsl, at a level's start): the camera's start (03:F50C / F54C),
 * dp $81 = $63 = 1, DB $0118 = 0; the sprite buffers' size and x-negative
 * flags filled (1 at $1F21, $64 at $1C81, $AA at $1E81), $0120 = $200; two
 * 128-byte tables (00:F41A / F48A to 7E:F100 / F180); four palette words
 * by the level's set (0B:D968, then 0B:D9A8.. to 7F:63A1..); the camera's
 * limits (0B:D528 / D568 to dp $55 / $57). */
void kaw_level_camera_setup(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t i = level_index(s);
  dp_set(s, DP_CAMERA_X, kaw_level_tbl16(s, 0x03F50C, i));
  dp_set(s, DP_CAMERA_Y, kaw_level_tbl16(s, 0x03F54C, i));
  dp_set(s, 0x81, 0x0001);
  dp_set(s, 0x63, 0x0001);
  db_set(s, 0x0118, 0);
  byte_fill(s, 0x001F21, 0, 0x0080, 0x01);
  byte_fill(s, 0x001C81, 0, 0x0220, 0x64);
  byte_fill(s, 0x001C81, 0x0200, 0x0220, 0xAA);
  db_set(s, 0x0120, 0x0200);
  for (uint16_t x = 0; x < 0x80; x += 2) {
    nat_w16(s, 0x7EF100 + x, nat_r16(s, 0x00F41A + x));
    nat_w16(s, 0x7EF180 + x, nat_r16(s, 0x00F48A + x));
  }
  uint16_t set = long_get(s, 0x0BD968, level_index(s));
  for (int k = 0; k < 4; k++) nat_w16(s, 0x7F63A1 + 2 * k, long_get(s, 0x0BD9A8 + 2 * k, set));
  i = level_index(s);
  dp_set(s, 0x55, kaw_level_tbl16(s, 0x0BD528, i));
  dp_set(s, 0x57, a_set(s, kaw_level_tbl16(s, 0x0BD568, i)));
  nat_rtl(s);
}

/* 0D:E999 (jsl): the level's entries in 0B:B288 (6-byte records: level,
 * two words) into DB $07AD / $07BD (count x 2 in $07CF); 256 bytes from
 * the level's long address (0B:B330, bank $0B) into 7F:3968; dp $33 from
 * 0B:D928; six words from 0B:D5A8 + 16 x (level - 1) into DB $07DB.. */
void kaw_level_tables(Snes *s) {
  db_set(s, 0x07CF, 0);
  dp_set(s, 0x08, 0);
  for (uint16_t x = 0;; x = nat_adc16(s, x, 0x0006, false)) {   /* (C, V of the last adc) */
    uint16_t lv = kaw_level_tbl16(s, 0x0BB288, x);
    if (!lv) break;
    if (lv == dp_get(s, DP_LEVEL)) {
      dp_set(s, 0x0A, kaw_level_tbl16(s, 0x0BB288, (uint16_t)(x + 2)));
      dp_set(s, 0x0C, kaw_level_tbl16(s, 0x0BB288, (uint16_t)(x + 4)));
      uint16_t n = dp_get(s, 0x08);
      nat_w16(s, (0x0007AD + n) & 0xFFFFFF, dp_get(s, 0x0A));
      nat_w16(s, (0x0007BD + n) & 0xFFFFFF, dp_get(s, 0x0C));
      dp_set(s, 0x08, (uint16_t)(n + 2));
    }
  }
  db_set(s, 0x07CF, dp_get(s, 0x08));
  dp_set(s, 0xA6, long_get(s, 0x0BB330, level_index(s)));
  dp_set(s, 0xA8, 0x000B);
  uint32_t src = ((uint32_t)(dp_get(s, 0xA8) & 0xFF) << 16) | dp_get(s, 0xA6);
  for (uint16_t x = 0; x < 0x100; x += 2) nat_w16(s, 0x7F3968 + x, nat_r16(s, (src + x) & 0xFFFFFF));
  s->cpu.y = 0x0100;                                          /* (the copy's index) */
  dp_set(s, 0x33, long_get(s, 0x0BD928, level_index(s)));
  uint16_t i = level_index_shl(s, 4);
  uint16_t v = 0;
  for (int k = 0; k < 6; k++) db_set(s, (uint16_t)(0x07DB + 2 * k), v = long_get(s, 0x0BD5A8 + 2 * k, i));
  a_set(s, v);
  nat_rtl(s);
}

/* 0D:EA62 (jsl): the level's scripted events from 0B:AB5A (10-byte
 * records: level, four words) into 7F:6609 / 6649 / 6689 / 66C9, counted
 * in 7F:655B */
void kaw_level_events(Snes *s) {
  dp_set(s, 0x08, 0);
  nat_w16(s, 0x7F655B, 0x0000);
  uint16_t x = 0;
  for (;; x = nat_adc16(s, x, 0x000A, false)) {               /* (C, V of the last adc) */
    uint16_t lv = long_get(s, 0x0BAB5A, x);
    if (!lv) break;
    if (lv == dp_get(s, DP_LEVEL)) {
      dp_set(s, 0x0C, long_get(s, 0x0BAB5C, x));
      dp_set(s, 0x0E, long_get(s, 0x0BAB5E, x));
      dp_set(s, 0x45, long_get(s, 0x0BAB60, x));
      dp_set(s, 0x47, long_get(s, 0x0BAB62, x));
      uint16_t n = dp_get(s, 0x08);
      static const uint8_t from[4] = { 0x0C, 0x0E, 0x45, 0x47 };
      static const uint32_t to[4] = { 0x7F6609, 0x7F6649, 0x7F6689, 0x7F66C9 };
      for (int k = 0; k < 4; k++) nat_w16(s, (to[k] + n) & 0xFFFFFF, dp_get(s, from[k]));
      dp_set(s, 0x08, (uint16_t)(n + 2));
      nat_w16(s, 0x7F655B, (uint16_t)(nat_r16(s, 0x7F655B) + 1));
    }
  }
  s->cpu.x = x;
  a_set(s, 0);
  nat_rtl(s);
}

/* 0D:EAC1 (jsl): the unit type slots' starting values (7F:FF35..: 1, 5, 5,
 * 5, 1, 1, 1) */
void kaw_unit_slots_init(Snes *s) {
  static const uint16_t v[7] = { 1, 5, 5, 5, 1, 1, 1 };
  for (int i = 0; i < 7; i++) nat_w16(s, 0x7FFF35 + 2 * i, v[i]);
  a_set(s, 0x0001);
  nat_rtl(s);
}

/* 0D:E578 (jsl): the status bar's starting tables (7F:647B.. eight
 * addresses, 7F:649F.. eight values) and its panel state ($21) 0 */
void kaw_panel_tables_init(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  static const uint16_t a[8] = { 0xE8AC, 0xEEF9, 0x8EE6, 0xE719, 0xB9BE, 0xEF0B, 0xF70B, 0xE70B };
  static const uint16_t v[8] = { 3, 2, 4, 2, 12, 0x7F, 0x7F, 0x7F };
  for (int i = 0; i < 8; i++) nat_w16(s, 0x7F647B + 2 * i, a[i]);
  for (int i = 0; i < 8; i++) nat_w16(s, 0x7F649F + 2 * i, v[i]);
  a_set(s, 0x007F);
  dp_set(s, DP_PANEL_STATE, 0);
  nat_rtl(s);
}

/* 0D:EC80 (jsl): HDMA channels 4 (to $2111, indirect, table 00:8D72, data
 * bank $7F), 1 (to $2121, table 00:8819) and 2 (to $2122, indirect, table
 * 00:89FA, data bank $7F); and 512 bytes from 04:FDC7 into 7F:5F1F */
void kaw_hdma_tables(Snes *s) {
  nat_w8(s, 0x4340, 0x42); nat_w8(s, 0x4341, 0x11); nat_w16(s, 0x4342, 0x8D72);
  nat_w8(s, 0x4344, 0x00); nat_w8(s, 0x4347, 0x7F);
  nat_w8(s, 0x4310, 0x00); nat_w8(s, 0x4311, 0x21); nat_w16(s, 0x4312, 0x8819);
  nat_w8(s, 0x4314, 0x00);
  nat_w8(s, 0x4320, 0x42); nat_w8(s, 0x4321, 0x22); nat_w16(s, 0x4322, 0x89FA);
  nat_w8(s, 0x4324, 0x00); nat_w8(s, 0x4327, 0x7F);
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  for (uint16_t x = 0; x < 0x200; x += 2) nat_w16(s, 0x7F5F1F + x, nat_r16(s, 0x04FDC7 + x));
  s->cpu.a = nat_r16(s, 0x04FDC7 + 0x1FE);                   /* (the copy's last word, */
  s->cpu.x = 0x0200; cmp_flags(s, 0x0200, 0x0200);           /* its index and cpx) */
  nat_rtl(s);
}

/* The digits of a number: for each place value (DB table, 2 bytes each,
 * `n` of them) the tile from `tile0` + 2 per subtraction, written by
 * `put` (V and Y as the last digit's loop leaves them) */
static uint16_t digit(Snes *s, uint16_t place, uint16_t tile0) {
  uint16_t y = tile0;
  for (;;) {
    uint16_t v = dp_get(s, 0x08), d = db_get(s, place);
    if (v < d) break;
    dp_set(s, 0x08, nat_adc16(s, v, (uint16_t)~d, true));    /* sec ; sbc */
    y = (uint16_t)(y + 2);
  }
  return s->cpu.y = y;
}

/* 0D:F04D (jsl, A = a number 0-99, X = a place in 7F:5270): its two digits
 * (by subtracting DB $924B / $924D, tiles from $109E, into 7F:642D / 642F)
 * as two 8 x 16 characters: the tile and the one below it, palette bit 13 */
void kaw_number_tiles(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  dp_set(s, 0x08, s->cpu.a);
  uint16_t x = s->cpu.x;
  for (uint16_t i = 0; i < 4; i += 2) nat_w16(s, (0x7F642D + i) & 0xFFFFFF, digit(s, (uint16_t)(0x924B + i), 0x109E));
  dp_set(s, 0x08, nat_r16(s, 0x7F642D));
  dp_set(s, 0x0A, nat_r16(s, 0x7F642F));
  static const uint32_t at[4] = { 0x7F5270, 0x7F52B0, 0x7F5272, 0x7F52B2 };
  uint16_t a = 0;
  for (int i = 0; i < 4; i++) {
    a = (uint16_t)((dp_get(s, i < 2 ? 0x08 : 0x0A) + (i & 1)) | 0x2000);
    nat_w16(s, (at[i] + x) & 0xFFFFFF, a);
  }
  s->cpu.x = x;
  a_set(s, a); nat_setp(s, FLAG_C, true);                     /* (C from the last cpx) */
  nat_rtl(s);
}

/* 0D:F0A9 (jsl, A = a number 0-99999, X = a place in the text buffer
 * 7E:F368): its five digits (by subtracting DB $9259.. $9261, tiles from
 * $044A) as 8 x 16 characters, the tile and the one below it ($40 on),
 * palette bit 13; dp $2B steps along */
void kaw_number5(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  dp_set(s, 0x08, s->cpu.a);
  dp_set(s, 0x2B, s->cpu.x);
  uint16_t a = 0;
  for (uint16_t i = 0; i < 0x0A; i += 2) {
    a = (uint16_t)(digit(s, (uint16_t)(0x9259 + i), 0x044A) | 0x2000);
    uint16_t at = dp_get(s, 0x2B);
    nat_w16(s, (0x7EF368 + at) & 0xFFFFFF, a);
    nat_w16(s, (0x7EF3A8 + at) & 0xFFFFFF, ++a);
    dp_set(s, 0x2B, (uint16_t)(at + 2));
  }
  s->cpu.a = a;
  s->cpu.x = 0x000A; cmp_flags(s, 0x000A, 0x000A);           /* (the last cpx) */
  nat_rtl(s);
}

/* 0D:F0E3 (jsl): the level's entry point (0B:B208 / B248) into dp $E6 / $E8 */
void kaw_level_entry(Snes *s) {
  uint16_t i = level_index(s);
  dp_set(s, 0xE6, kaw_level_tbl16(s, 0x0BB208, i));
  dp_set(s, 0xE8, a_set(s, kaw_level_tbl16(s, 0x0BB248, i)));
  nat_rtl(s);
}

/* 0D:F0F5 (jsl): the level's record in 0B:8000 (17 bytes: the level, then
 * 16 digits '0'..) gives the 16 option bytes 7F:641B.. (the digit - '0') */
void kaw_level_options(Snes *s) {
  for (uint16_t x = 0;; x = nat_adc16(s, x, 0x0011, false)) {   /* (C, V of the last adc) */
    uint16_t lv = long_get(s, 0x0B8000, x) & 0x00FF;
    if (!lv) { s->cpu.x = x; a_set(s, 0); break; }
    if (lv == dp_get(s, DP_LEVEL)) {
      uint16_t a = 0;
      for (uint16_t y = 0; y < 0x10; y++, x++) {
        a = nat_adc16(s, long_get(s, 0x0B8001, x) & 0x00FF, (uint16_t)~0x0030, true);   /* sec ; sbc #$30 */
        nat_w8(s, (0x7F641B + y) & 0xFFFFFF, (uint8_t)a);
      }
      s->cpu.a = a; s->cpu.x = x; s->cpu.y = 0x0010;
      cmp_flags(s, 0x0010, 0x0010);                           /* (the last cpy) */
      break;
    }
  }
  nat_rtl(s);
}

/* 04:B588 (jsl, setting up a text screen): HDMA off; BG3 / BG4 tile base
 * $66, BG mode 9 (mode 1 with BG3 on top), only BG1 on the main screen, no
 * window mask on it, window 1 covering 0-255; NMI on and joypad auto-read
 * ($0081), the VBlank count dp $AA = 0, brightness dp $96 = 0 and the
 * screen on ($2100 = 0). Leaves A = $0081 (16-bit), P = M0 X0. */
void kaw_text_screen_setup(Snes *s) {
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  nat_w8(s, 0x420C, 0);
  nat_w8(s, 0x210C, 0x66);
  nat_w8(s, 0x2105, 0x09);
  nat_w8(s, 0x212C, 0x01);
  nat_w8(s, 0x212E, 0);
  nat_w8(s, 0x2126, 0);
  nat_w8(s, 0x2127, 0xFF);
  s->cpu.p &= (uint8_t)~FLAG_M;                              /* rep #$20 */
  dp_set(s, DP_VBLANK_COUNT, 0);
  nat_w16(s, 0x4200, a_set(s, 0x0081));
  dp_set(s, DP_BRIGHTNESS, 0);
  nat_w16(s, 0x2100, 0);
  nat_rtl(s);
}

/* 0E:E4BA (the end of the scene driver at 0E:E446, reached by a branch;
 * nothing pushed since its entry, so it returns with its caller's rtl):
 * the VBlank handler dp $00 = $8051, only BG2 and OBJ on the main screen,
 * HDMA and NMI off, the screen blanked ($2100 = $80, dp $96 = $80). */
void kaw_scene_driver_end(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  dp_set(s, DP_VBLANK, a_set(s, 0x8051));
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  nat_w8(s, 0x212C, 0x12);
  nat_w8(s, 0x420C, 0);
  nat_w8(s, 0x4200, 0);
  s->cpu.a = 0x8080;                                         /* lda #$80 (8-bit; N/Z as after $8051) */
  nat_w8(s, (uint16_t)(s->cpu.d + DP_BRIGHTNESS), 0x80);
  nat_w8(s, 0x2100, 0x80);
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  nat_rtl(s);
}

/* 01:FE97 (jsl, at a level's start and restart): the level's units in the
 * tent, seven counts (7F:FF0D..FF19, from 0B:A142 + 16 per level; 7F:FF1B =
 * 0), and 7F:FF0B from 0B:A35E + 32 per level */
void kaw_level_tent(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t i = level_index_shl(s, 4);
  for (uint16_t k = 0; k < 14; k += 2) nat_w16(s, 0x7FFF0D + k, long_get(s, 0x0BA142 + k, i));
  nat_w16(s, 0x7FFF1B, 0x0000);
  i = level_index_shl(s, 5);
  nat_w16(s, 0x7FFF0B, a_set(s, long_get(s, 0x0BA35E, i)));
  nat_rtl(s);
}

/* 01:FEF2 (jsl, X = an object): Y = A = the level map address (from 7E:2200)
 * of the tile left of the object's x + 4, on its row (DB $1C7D / $1C7E) */
void kaw_tile_addr_left(Snes *s) {
  uint16_t o = s->cpu.x;
  db_set(s, 0x1C7D, 0);
  db_set(s, 0x1C7E, (obj_get(s, o, OBJ_Y) >> 2) & 0x00FE);
  uint16_t col = (uint16_t)(((uint16_t)(nat_adc16(s, obj_get(s, o, OBJ_X), 0x0004, false) >> 2) - 1) & 0x01FE);
  uint16_t a = nat_adc16(s, col | db_get(s, 0x1C7D), 0x2200, false);   /* (C, V of this adc) */
  s->cpu.y = a_set(s, a);
  nat_rtl(s);
}

/* 04:B407 (jsr, a cutscene script's step): clear the text buffer, 7E:F368
 * (2 KB) */
void kaw_text_buffer_clear(Snes *s) {
  for (uint16_t x = 0; x < 0x0800; x += 2) nat_w16(s, (0x7EF368u + x) & 0xFFFFFF, 0);
  s->cpu.a = 0; s->cpu.x = 0x0800; cmp_flags(s, 0x0800, 0x0800);   /* (the last cpx) */
  nat_rts(s);
}

/* 04:B5B7 (jsl, from 04:B43A: a cutscene screen's start): 7F:5268-526F
 * cleared, NMI on, three indirect HDMA channels set up (1: brightness
 * $2100 from 7F:65CF; 4: BG2 x scroll from 00:8D68; 5: BG2 y scroll from
 * 00:0067, data in bank 02); then the VBlank wait (04:B623), after which
 * the original turns channels 1, 4 and 5 on. */
void kaw_cutscene_hdma(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  for (uint32_t a = 0x7F5268; a <= 0x7F526E; a += 2) nat_w16(s, a, 0);
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  static const struct { uint16_t reg; uint8_t v; } w[] = {
    { 0x4200, 0x81 }, { 0x4310, 0x40 }, { 0x4311, 0x00 }, { 0x4314, 0x7F }, { 0x4317, 0x7F },
    { 0x4340, 0x42 }, { 0x4341, 0x0F }, { 0x4344, 0x00 }, { 0x4347, 0x00 },
    { 0x4350, 0x42 }, { 0x4351, 0x10 }, { 0x4354, 0x00 }, { 0x4357, 0x02 },
  };
  for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++) {
    nat_w8(s, w[i].reg, w[i].v);
    if (w[i].reg == 0x4311) nat_w16(s, 0x4312, 0x65CF);
    if (w[i].reg == 0x4341) nat_w16(s, 0x4342, 0x8D68);
    if (w[i].reg == 0x4351) nat_w16(s, 0x4352, 0x0067);
  }
  s->cpu.a = 0x0002; s->cpu.x = 0x0067; nat_nz8(s, 0x02);   /* (lda #$02, the last; ldx #$0067) */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  dp_set(s, DP_VBLANK_COUNT, 0);                             /* 04:B623: stz $aa */
  jump_to(s, 0x04B625);                                      /* the wait (a native) */
}

/* 04:B629 (after the wait): HDMA channels 1, 4, 5 on (420C = $32), rtl */
void kaw_cutscene_hdma_on(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)((c->a & 0xFF00) | 0x32); nat_nz8(s, 0x32);
  nat_w8(s, ((uint32_t)c->db << 16) | 0x420C, 0x32);
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                       /* rep #$30 */
  nat_rtl(s);
}
