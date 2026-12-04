/*
 * Level setup tables (bank 0D): what a level starts with, copied from the
 * ROM's per-level tables (indexed by the level, dp $FE). Written with the
 * register mirror of kaw_util.h, so registers and flags match the
 * original's. The routines that decompress (0D:F79D and others) wait for
 * frames and stay original.
 */
#include "kaw_util.h"
#include "kaw_level.h"

/* lda $fe ; dec a ; asl a ; tax */
static void level_index(Regs *r) {
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_tax(r);
}

/* a 16-bit store at each byte from start to end - 1 (lda #v ; sta long,x ;
 * inx ; cpx #end): every byte v, then 0 after the last */
static void byte_fill(Regs *r, uint32_t base, uint16_t start, uint16_t end, uint8_t v) {
  for (uint16_t x = start; x != end; x++) nat_w16(r->s, base + x, v);
  op_lda(r, v);
  op_ldx(r, end); op_cmp_v(r, end, end);
}

/* 0D:E8ED (jsl, at a level's start): the camera's start (03:F50C / F54C),
 * dp $81 = $63 = 1, DB $0118 = 0; the sprite buffers' size and x-negative
 * flags filled (1 at $1F21, $64 at $1C81, $AA at $1E81), $0120 = $200; two
 * 128-byte tables (00:F41A / F48A to 7E:F100 / F180); four palette words
 * by the level's set (0B:D968, then 0B:D9A8.. to 7F:63A1..); the camera's
 * limits (0B:D528 / D568 to dp $55 / $57). */
void kaw_level_camera_setup(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  level_index(r);
  op_lda(r, kaw_level_tbl16(s, 0x03F50C, r->x)); wr_dp(r, DP_CAMERA_X, r->a);
  op_lda(r, kaw_level_tbl16(s, 0x03F54C, r->x)); wr_dp(r, DP_CAMERA_Y, r->a);
  op_lda(r, 0x0001); wr_dp(r, 0x81, r->a);
  op_lda(r, 0x0001); wr_dp(r, 0x63, r->a);
  wr_abs(r, 0x0118, 0, 0);
  op_ldx(r, 0x0000); byte_fill(r, 0x001F21, 0, 0x0080, 0x01);
  op_ldx(r, 0x0000); byte_fill(r, 0x001C81, 0, 0x0220, 0x64);
  op_ldx(r, 0x0200); byte_fill(r, 0x001C81, 0x0200, 0x0220, 0xAA);
  op_lda(r, 0x0200); wr_abs(r, 0x0120, 0, r->a);
  for (uint16_t x = 0; x < 0x80; x += 2) {
    nat_w16(s, 0x7EF100 + x, nat_r16(s, 0x00F41A + x));
    nat_w16(s, 0x7EF180 + x, nat_r16(s, 0x00F48A + x));
  }
  op_lda(r, nat_r16(s, 0x00F48A + 0x7E)); op_ldx(r, 0x0080); op_cmp_v(r, 0x0080, 0x0080);
  level_index(r);
  op_lda(r, rd_long(r, 0x0BD968, r->x)); op_tax(r);
  for (int i = 0; i < 4; i++) { op_lda(r, rd_long(r, 0x0BD9A8 + 2 * i, r->x)); nat_w16(s, 0x7F63A1 + 2 * i, r->a); }
  level_index(r);
  op_lda(r, kaw_level_tbl16(s, 0x0BD528, r->x)); wr_dp(r, 0x55, r->a);
  op_lda(r, kaw_level_tbl16(s, 0x0BD568, r->x)); wr_dp(r, 0x57, r->a);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:E999 (jsl): the level's entries in 0B:B288 (6-byte records: level,
 * two words) into DB $07AD / $07BD (count x 2 in $07CF); 256 bytes from
 * the level's long address (0B:B330, bank $0B) into 7F:3968; dp $33 from
 * 0B:D928; six words from 0B:D5A8 + 16 x (level - 1) into DB $07DB.. */
void kaw_level_tables(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_abs(r, 0x07CF, 0, 0);
  wr_dp(r, 0x08, 0);
  op_ldx(r, 0x0000);
  for (;;) {
    op_lda(r, kaw_level_tbl16(s, 0x0BB288, r->x));
    if (f_z(r)) break;
    op_cmp(r, rd_dp(r, DP_LEVEL));
    if (f_z(r)) {
      op_push16(r, r->x);
      op_lda(r, kaw_level_tbl16(s, 0x0BB288, (uint16_t)(r->x + 2))); wr_dp(r, 0x0A, r->a);
      op_lda(r, kaw_level_tbl16(s, 0x0BB288, (uint16_t)(r->x + 4))); wr_dp(r, 0x0C, r->a);
      op_ldx(r, rd_dp(r, 0x08));
      op_lda(r, rd_dp(r, 0x0A)); nat_w16(s, (0x0007AD + r->x) & 0xFFFFFF, r->a);
      op_lda(r, rd_dp(r, 0x0C)); nat_w16(s, (0x0007BD + r->x) & 0xFFFFFF, r->a);
      op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);
      op_ldx(r, op_pull16(r));
    }
    op_txa(r); op_clc(r); op_adc(r, 0x0006); op_tax(r);
  }
  op_lda(r, rd_dp(r, 0x08)); wr_abs(r, 0x07CF, 0, r->a);
  level_index(r);
  op_lda(r, rd_long(r, 0x0BB330, r->x)); wr_dp(r, 0xA6, r->a);
  op_lda(r, 0x000B); wr_dp(r, 0xA8, r->a);
  uint32_t src = ((uint32_t)(rd_dp(r, 0xA8) & 0xFF) << 16) | rd_dp(r, 0xA6);
  for (uint16_t x = 0; x < 0x100; x += 2) nat_w16(s, 0x7F3968 + x, nat_r16(s, (src + x) & 0xFFFFFF));
  op_lda(r, nat_r16(s, (src + 0xFE) & 0xFFFFFF));
  op_ldx(r, 0x0100); op_ldy(r, 0x0100); op_cmp_v(r, 0x0100, 0x0100);
  level_index(r);
  op_lda(r, rd_long(r, 0x0BD928, r->x)); wr_dp(r, 0x33, r->a);
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1));
  for (int i = 0; i < 4; i++) op_asl(r);
  op_tax(r);
  for (int i = 0; i < 6; i++) { op_lda(r, rd_long(r, 0x0BD5A8 + 2 * i, r->x)); wr_abs(r, (uint16_t)(0x07DB + 2 * i), 0, r->a); }
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:EA62 (jsl): the level's scripted events from 0B:AB5A (10-byte
 * records: level, four words) into 7F:6609 / 6649 / 6689 / 66C9, counted
 * in 7F:655B */
void kaw_level_events(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x08, 0);
  op_lda(r, 0x0000); nat_w16(s, 0x7F655B, r->a);
  op_ldx(r, 0x0000);
  for (;;) {
    op_lda(r, rd_long(r, 0x0BAB5A, r->x));
    if (f_z(r)) break;
    op_push16(r, r->x);
    op_cmp(r, rd_dp(r, DP_LEVEL));
    if (f_z(r)) {
      op_lda(r, rd_long(r, 0x0BAB5C, r->x)); wr_dp(r, 0x0C, r->a);
      op_lda(r, rd_long(r, 0x0BAB5E, r->x)); wr_dp(r, 0x0E, r->a);
      op_lda(r, rd_long(r, 0x0BAB60, r->x)); wr_dp(r, 0x45, r->a);
      op_lda(r, rd_long(r, 0x0BAB62, r->x)); wr_dp(r, 0x47, r->a);
      op_ldx(r, rd_dp(r, 0x08));
      static const uint8_t from[4] = { 0x0C, 0x0E, 0x45, 0x47 };
      static const uint32_t to[4] = { 0x7F6609, 0x7F6649, 0x7F6689, 0x7F66C9 };
      for (int i = 0; i < 4; i++) { op_lda(r, rd_dp(r, from[i])); nat_w16(s, (to[i] + r->x) & 0xFFFFFF, r->a); }
      op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
      wr_dp(r, 0x08, r->x);
      op_lda(r, (uint16_t)(nat_r16(s, 0x7F655B) + 1)); nat_w16(s, 0x7F655B, r->a);
    }
    op_lda(r, op_pull16(r)); op_clc(r); op_adc(r, 0x000A); op_tax(r);
  }
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:EAC1 (jsl): the unit type slots' starting values (7F:FF35..: 1, 5, 5,
 * 5, 1, 1, 1) */
void kaw_unit_slots_init(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t v[7] = { 1, 5, 5, 5, 1, 1, 1 };
  for (int i = 0; i < 7; i++) nat_w16(s, 0x7FFF35 + 2 * i, v[i]);
  op_lda(r, 0x0001);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:E578 (jsl): the status bar's starting tables (7F:647B.. eight
 * addresses, 7F:649F.. eight values) and its panel state ($21) 0 */
void kaw_panel_tables_init(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  static const uint16_t a[8] = { 0xE8AC, 0xEEF9, 0x8EE6, 0xE719, 0xB9BE, 0xEF0B, 0xF70B, 0xE70B };
  static const uint16_t v[8] = { 3, 2, 4, 2, 12, 0x7F, 0x7F, 0x7F };
  for (int i = 0; i < 8; i++) nat_w16(s, 0x7F647B + 2 * i, a[i]);
  for (int i = 0; i < 8; i++) nat_w16(s, 0x7F649F + 2 * i, v[i]);
  op_lda(r, 0x007F);
  wr_dp(r, DP_PANEL_STATE, 0);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:EC80 (jsl): HDMA channels 4 (to $2111, indirect, table 00:8D72, data
 * bank $7F), 1 (to $2121, table 00:8819) and 2 (to $2122, indirect, table
 * 00:89FA, data bank $7F); and 512 bytes from 04:FDC7 into 7F:5F1F */
void kaw_hdma_tables(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  nat_w8(s, 0x4340, 0x42); nat_w8(s, 0x4341, 0x11); nat_w16(s, 0x4342, 0x8D72);
  nat_w8(s, 0x4344, 0x00); nat_w8(s, 0x4347, 0x7F);
  nat_w8(s, 0x4310, 0x00); nat_w8(s, 0x4311, 0x21); nat_w16(s, 0x4312, 0x8819);
  nat_w8(s, 0x4314, 0x00);
  nat_w8(s, 0x4320, 0x42); nat_w8(s, 0x4321, 0x22); nat_w16(s, 0x4322, 0x89FA);
  nat_w8(s, 0x4324, 0x00); nat_w8(s, 0x4327, 0x7F);
  r->a = (uint16_t)((r->a & 0xFF00) | 0x7F);                 /* (lda #$7f, 8-bit) */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  for (uint16_t x = 0; x < 0x200; x += 2) nat_w16(s, 0x7F5F1F + x, nat_r16(s, 0x04FDC7 + x));
  op_lda(r, nat_r16(s, 0x04FDC7 + 0x1FE));
  op_ldx(r, 0x0200); op_cmp_v(r, 0x0200, 0x0200);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:F04D (jsl, A = a number 0-99, X = a place in 7F:5270): its two digits
 * (by subtracting DB $924B / $924D, tiles from $109E, into 7F:642D / 642F)
 * as two 8 x 16 characters: the tile and the one below it, palette bit 13 */
void kaw_number_tiles(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  wr_dp(r, 0x08, r->a);
  op_push16(r, r->x);
  op_ldx(r, 0x0000);
  do {
    op_ldy(r, 0x109E);
    for (;;) {
      op_lda(r, rd_dp(r, 0x08)); op_cmp(r, rd_abs(r, 0x924B, r->x));
      if (!f_c(r)) break;
      op_sec(r); op_sbc(r, rd_abs(r, 0x924B, r->x)); wr_dp(r, 0x08, r->a);
      op_ldy(r, (uint16_t)(r->y + 1)); op_ldy(r, (uint16_t)(r->y + 1));
    }
    op_lda(r, r->y); nat_w16(s, (0x7F642D + r->x) & 0xFFFFFF, r->a);
    op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
    op_cmp_v(r, r->x, 0x0004);
  } while (!f_c(r));
  op_lda(r, nat_r16(s, 0x7F642D)); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(s, 0x7F642F)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, op_pull16(r));
  static const uint32_t at[4] = { 0x7F5270, 0x7F52B0, 0x7F5272, 0x7F52B2 };
  for (int i = 0; i < 4; i++) {
    op_lda(r, rd_dp(r, i < 2 ? 0x08 : 0x0A));
    if (i & 1) op_lda(r, (uint16_t)(r->a + 1));
    op_ora(r, 0x2000);
    nat_w16(s, (at[i] + r->x) & 0xFFFFFF, r->a);
  }
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:F0A9 (jsl, A = a number 0-99999, X = a place in the text buffer
 * 7E:F368): its five digits (by subtracting DB $9259.. $9261, tiles from
 * $044A) as 8 x 16 characters, the tile and the one below it ($40 on),
 * palette bit 13; dp $2B steps along */
void kaw_number5(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  wr_dp(r, 0x08, r->a);
  wr_dp(r, 0x2B, r->x);
  op_ldx(r, 0x0000);
  do {
    op_ldy(r, 0x044A);
    for (;;) {
      op_lda(r, rd_dp(r, 0x08)); op_cmp(r, rd_abs(r, 0x9259, r->x));
      if (!f_c(r)) break;
      op_sec(r); op_sbc(r, rd_abs(r, 0x9259, r->x)); wr_dp(r, 0x08, r->a);
      op_ldy(r, (uint16_t)(r->y + 1)); op_ldy(r, (uint16_t)(r->y + 1));
    }
    op_lda(r, r->y);
    op_push16(r, r->x);
    op_ldx(r, rd_dp(r, 0x2B));
    op_ora(r, 0x2000);
    nat_w16(s, (0x7EF368 + r->x) & 0xFFFFFF, r->a);
    op_inc(r);
    nat_w16(s, (0x7EF3A8 + r->x) & 0xFFFFFF, r->a);
    op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
    wr_dp(r, 0x2B, r->x);
    op_ldx(r, op_pull16(r));
    op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
    op_cmp_v(r, r->x, 0x000A);
  } while (!f_c(r));
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:F0E3 (jsl): the level's entry point (0B:B208 / B248) into dp $E6 / $E8 */
void kaw_level_entry(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  level_index(r);
  op_lda(r, kaw_level_tbl16(s, 0x0BB208, r->x)); wr_dp(r, 0xE6, r->a);
  op_lda(r, kaw_level_tbl16(s, 0x0BB248, r->x)); wr_dp(r, 0xE8, r->a);
  regs_leave(r);
  nat_rtl(s);
}

/* 0D:F0F5 (jsl): the level's record in 0B:8000 (17 bytes: the level, then
 * 16 digits '0'..) gives the 16 option bytes 7F:641B.. (the digit - '0') */
void kaw_level_options(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x0000);
  for (;;) {
    op_lda(r, rd_long(r, 0x0B8000, r->x)); op_and(r, 0x00FF);
    if (f_z(r)) break;
    op_cmp(r, rd_dp(r, DP_LEVEL));
    if (f_z(r)) {
      op_ldy(r, 0x0000);
      do {
        op_lda(r, rd_long(r, 0x0B8001, r->x)); op_and(r, 0x00FF);
        op_push16(r, r->x);
        op_ldx(r, r->y);
        op_sec(r); op_sbc(r, 0x0030);
        nat_w8(s, (0x7F641B + r->x) & 0xFFFFFF, (uint8_t)r->a);
        op_ldx(r, op_pull16(r));
        op_ldx(r, (uint16_t)(r->x + 1)); op_ldy(r, (uint16_t)(r->y + 1));
        op_cmp_v(r, r->y, 0x0010);
      } while (!f_z(r));
      break;
    }
    op_txa(r); op_clc(r); op_adc(r, 0x0011); op_tax(r);
  }
  regs_leave(r);
  nat_rtl(s);
}

/* 04:B588 (jsl, setting up a text screen): HDMA off; BG3 / BG4 tile base
 * $66, BG mode 9 (mode 1 with BG3 on top), only BG1 on the main screen, no
 * window mask on it, window 1 covering 0-255; NMI on and joypad auto-read
 * ($0081), the VBlank count dp $AA = 0, brightness dp $96 = 0 and the
 * screen on ($2100 = 0). Leaves A = $0081 (16-bit), P = M0 X0. */
void kaw_text_screen_setup(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  nat_w8(s, 0x420C, 0);
  nat_w8(s, 0x210C, 0x66);
  nat_w8(s, 0x2105, 0x09);
  nat_w8(s, 0x212C, 0x01);
  nat_w8(s, 0x212E, 0);
  nat_w8(s, 0x2126, 0);
  nat_w8(s, 0x2127, 0xFF);
  s->cpu.p &= (uint8_t)~FLAG_M;                              /* rep #$20 */
  wr_dp(r, DP_VBLANK_COUNT, 0);
  op_lda(r, 0x0081);
  nat_w16(s, 0x4200, r->a);
  wr_dp(r, DP_BRIGHTNESS, 0);
  nat_w16(s, 0x2100, 0);
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:E4BA (the end of the scene driver at 0E:E446, reached by a branch;
 * nothing pushed since its entry, so it returns with its caller's rtl):
 * the VBlank handler dp $00 = $8051, only BG2 and OBJ on the main screen,
 * HDMA and NMI off, the screen blanked ($2100 = $80, dp $96 = $80). */
void kaw_scene_driver_end(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  op_lda(r, 0x8051); wr_dp(r, DP_VBLANK, r->a);
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  nat_w8(s, 0x212C, 0x12);
  nat_w8(s, 0x420C, 0);
  nat_w8(s, 0x4200, 0);
  r->a = (uint16_t)((r->a & 0xFF00) | 0x80);
  nat_w8(s, (uint16_t)(r->d + DP_BRIGHTNESS), 0x80);
  nat_w8(s, 0x2100, 0x80);
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  regs_leave(r);
  nat_rtl(s);
}

/* 01:FE97 (jsl, at a level's start and restart): the level's units in the
 * tent, seven counts (7F:FF0D..FF19, from 0B:A142 + 16 per level; 7F:FF1B =
 * 0), and 7F:FF0B from 0B:A35E + 32 per level */
void kaw_level_tent(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1));
  for (int i = 0; i < 4; i++) op_asl(r);
  op_tax(r);
  for (uint16_t i = 0; i < 14; i += 2) {
    op_lda(r, rd_long(r, 0x0BA142 + i, r->x)); nat_w16(s, 0x7FFF0D + i, r->a);
  }
  op_lda(r, 0x0000); nat_w16(s, 0x7FFF1B, r->a);
  op_lda(r, rd_dp(r, DP_LEVEL)); op_lda(r, (uint16_t)(r->a - 1));
  for (int i = 0; i < 5; i++) op_asl(r);
  op_tax(r);
  op_lda(r, rd_long(r, 0x0BA35E, r->x)); nat_w16(s, 0x7FFF0B, r->a);
  regs_leave(r);
  nat_rtl(s);
}

/* 01:FEF2 (jsl, X = an object): Y = A = the level map address (from 7E:2200)
 * of the tile left of the object's x + 4, on its row (DB $1C7D / $1C7E) */
void kaw_tile_addr_left(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_abs(r, 0x1C7D, 0, 0);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_lsr(r); op_lsr(r); op_and(r, 0x00FE);
  wr_abs(r, 0x1C7E, 0, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x0004); op_lsr(r); op_lsr(r);
  op_lda(r, (uint16_t)(r->a - 1)); op_and(r, 0x01FE); op_ora(r, rd_abs(r, 0x1C7D, 0));
  op_clc(r); op_adc(r, 0x2200); op_tay(r);
  regs_leave(r);
  nat_rtl(s);
}

/* 04:B407 (jsr, a cutscene script's step): clear the text buffer, 7E:F368
 * (2 KB) */
void kaw_text_buffer_clear(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x0000); op_ldx(r, 0x0000);
  do {
    nat_w16(s, (0x7EF368u + r->x) & 0xFFFFFF, r->a);
    op_ldx(r, (uint16_t)(r->x + 2));
    op_cmp_v(r, r->x, 0x0800);                               /* (cpx) */
  } while (!f_z(r));
  regs_leave(r);
  nat_rts(s);
}

/* 04:B5B7 (jsl, from 04:B43A: a cutscene screen's start): 7F:5268-526F
 * cleared, NMI on, three indirect HDMA channels set up (1: brightness
 * $2100 from 7F:65CF; 4: BG2 x scroll from 00:8D68; 5: BG2 y scroll from
 * 00:0067, data in bank 02); then the VBlank wait (04:B623), after which
 * the original turns channels 1, 4 and 5 on. */
void kaw_cutscene_hdma(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  op_lda(r, 0x0000);
  for (uint32_t a = 0x7F5268; a <= 0x7F526E; a += 2) nat_w16(s, a, r->a);
  s->cpu.p |= FLAG_M;                                        /* sep #$20 */
  static const struct { uint16_t reg; uint8_t v; } w[] = {
    { 0x4200, 0x81 }, { 0x4310, 0x40 }, { 0x4311, 0x00 }, { 0x4314, 0x7F }, { 0x4317, 0x7F },
    { 0x4340, 0x42 }, { 0x4341, 0x0F }, { 0x4344, 0x00 }, { 0x4347, 0x00 },
    { 0x4350, 0x42 }, { 0x4351, 0x10 }, { 0x4354, 0x00 }, { 0x4357, 0x02 },
  };
  for (unsigned i = 0; i < sizeof w / sizeof w[0]; i++) {
    nat_w8(s, w[i].reg, w[i].v);
    if (w[i].reg == 0x4311) { op_ldx(r, 0x65CF); nat_w16(s, 0x4312, r->x); }
    if (w[i].reg == 0x4341) { op_ldx(r, 0x8D68); nat_w16(s, 0x4342, r->x); }
    if (w[i].reg == 0x4351) { op_ldx(r, 0x0067); nat_w16(s, 0x4352, r->x); }
  }
  r->a = 0x0002; nat_nz8(s, 0x02);                           /* (lda #$02: the last one) */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  regs_leave(r);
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
