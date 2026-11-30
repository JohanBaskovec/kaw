/*
 * Status bar (bank 04). The HUD is built in a tile buffer at 7F:5270 (rows of
 * $40 bytes; each item is a 2x2 block of tile words at +0, +2, +$40, +$42),
 * which the VBlank handler copies to VRAM.
 */
#include "kaw_util.h"

#define HUD 0x7F5270
#define HUD_TILES 0x02E0C8   /* 2x2 tile blocks, 8 bytes each */

static void put_block(Regs *r, uint16_t at, uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
  nat_w16(r->s, HUD + at, a);
  nat_w16(r->s, HUD + at + 2, b);
  nat_w16(r->s, HUD + at + 0x40, c);
  nat_w16(r->s, HUD + at + 0x42, d);
}
static void put_tiles(Regs *r, uint16_t at, uint16_t block) {    /* block = offset into HUD_TILES */
  put_block(r, at, rd_long(r, HUD_TILES, block), rd_long(r, HUD_TILES + 2, block),
            rd_long(r, HUD_TILES + 4, block), rd_long(r, HUD_TILES + 6, block));
}

/* 04:CD69  Per-frame HUD update: 04:D046 and 04:CED4 (still original), the
 * selected group's icon (unit type of the leader in $FC; 0D:F04D draws the
 * count from $0729, or a blank block), the blocks chosen in $39/$3B/$3D, and
 * four indicator slots ($0769: >0 = shows $3D's block and counts down,
 * 0 = blank tile 02:E100, <0 = 02:E0F0's block and counts up), placed by the
 * table at 00:8712 (4 slots per unit type). */
void kaw_hud_update(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsl_keep(r, 0x04D046);
  jsr_keep(r, 0xCED4);
  op_ldx(r, rd_dp(r, DP_LEADER));
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, 0x0006);
  bool blank = f_z(r);
  if (!blank) {
    op_ldx(r, rd_dp(r, DP_LEADER));
    op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
    op_lda(r, rd_abs(r, 0x0729, r->x)); wr_dp(r, 0x08, r->a);
    blank = f_z(r);
    if (!blank) {
      op_lda(r, rd_dp(r, 0x41)); op_clc(r); op_adc(r, 0x000C); op_tax(r);
      op_lda(r, rd_dp(r, 0x08));
      jsl_keep(r, 0x0DF04D);                                   /* draw the count */
    }
  }
  if (blank) {                                                 /* CD9D */
    op_lda(r, rd_dp(r, 0x41)); op_clc(r); op_adc(r, 0x000C); op_tax(r);
    op_lda(r, 0x3055);
    put_block(r, r->x, r->a, r->a, r->a, r->a);
  }
  /* CDB7 */
  uint16_t at = rd_dp(r, 0x41);
  put_tiles(r, at, rd_dp(r, 0x39));
  put_tiles(r, (uint16_t)(at + 6), rd_dp(r, 0x3B));
  uint16_t b = rd_dp(r, 0x3D);
  for (int i = 0; i < 4; i++) wr_dp(r, (uint16_t)(0x08 + 2 * i), rd_long(r, HUD_TILES + 2 * i, b));
  wr_abs(r, 0x0114, 0, rd_long(r, HUD_TILES, 0x0038));
  op_ldx(r, rd_dp(r, DP_LEADER));
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_asl(r); op_asl(r); op_tax(r);
  op_ldy(r, 0x0000);
  do {                                                         /* CE48 */
    wr_dp(r, DP_CUR_OBJ, r->y);
    wr_dp(r, 0x45, r->x);
    op_lda(r, rd_abs(r, 0x0769, r->y));
    uint16_t pos = rd_long(r, 0x008712, r->x);
    if (f_n(r)) {
      op_lda(r, (uint16_t)(r->a + 1)); wr_abs(r, 0x0769, r->y, r->a);
      op_lda(r, pos); op_tax(r);
      put_block(r, r->x, nat_r16(s, 0x02E0F0), nat_r16(s, 0x02E0F2), nat_r16(s, 0x02E0F4), r->a = nat_r16(s, 0x02E0F6));
    } else if (f_z(r)) {
      op_lda(r, pos); op_tax(r);
      r->a = rd_abs(r, 0x0114, 0);
      put_block(r, r->x, r->a, r->a, r->a, r->a);
    } else {
      op_lda(r, (uint16_t)(r->a - 1)); wr_abs(r, 0x0769, r->y, r->a);
      op_lda(r, pos); op_tax(r);
      put_block(r, r->x, rd_dp(r, 0x08), rd_dp(r, 0x0A), rd_dp(r, 0x0C), r->a = rd_dp(r, 0x0E));
    }
    r->x = (uint16_t)(rd_dp(r, 0x45) + 2);                     /* CEC3 */
    r->y = (uint16_t)(rd_dp(r, DP_CUR_OBJ) + 2);
    op_cmp_v(r, r->y, 0x0008);
  } while (!f_z(r));
  regs_leave(r);
  nat_rtl(s);
}
