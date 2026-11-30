/*
 * Selection cursor (bank 0D). The cursor is an object; X = its pointer.
 * Positions are screen pixels, kept within x $11-$D4, y $11-$C2.
 */
#include "kaw_util.h"

static uint16_t lda_f(Regs *r, uint16_t off) { return op_lda(r, rd_f(r, r->x, off)); }
static void sta_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, r->a); }
static void stz_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, 0); }

/* step towards the target ($0A/$0C) on one axis: velocity hi:lo pair */
static void step_axis(Regs *r, uint16_t target, uint16_t pos, uint16_t hi, uint16_t lo) {
  lda_f(r, target); op_sec(r); op_sbc(r, rd_f(r, r->x, pos));
  if (f_z(r)) { stz_f(r, hi); stz_f(r, lo); return; }
  if (!f_n(r)) { op_lda(r, 0xFFFF); sta_f(r, lo); op_lda(r, 0x0000); sta_f(r, hi); }
  else         { op_lda(r, 0x0001); sta_f(r, lo); op_lda(r, 0xFFFF); sta_f(r, hi); }
}

/* |v| as the original: bpl + ; eor #$ffff ; inc a */
static void abs_a(Regs *r) {
  if (f_n(r)) { op_eor(r, 0xFFFF); op_lda(r, (uint16_t)(r->a + 1)); }
}

/* keep a coordinate on screen: lda ; bmi low ; cmp #max ; bcs high ; cmp #$11 ; bcc low.
 * Returns false when it's at the high limit: that block (0D:EE38 / EE5E)
 * never ran in testing, so the caller hands over to the original there. */
static bool clamp(Regs *r, uint16_t pos, uint16_t max, uint16_t vhi, uint16_t vlo) {
  lda_f(r, pos);
  bool low = f_n(r);
  if (!low) {
    op_cmp(r, max);
    if (f_c(r)) return false;
    op_cmp(r, 0x0011); low = !f_c(r);
  }
  if (low) { op_lda(r, 0x0011); sta_f(r, pos); stz_f(r, vlo); stz_f(r, vhi); }
  return true;
}

/* 0D:ECE0  Move the cursor. With the mouse ($07AB) it follows the mouse
 * deltas (04:BD60 -> $08/$0A). Otherwise it glides towards its target
 * ($0A/$0C); when it's there, the d-pad ($F6 bits 8-11: right, left, down, up)
 * picks the nearest unit (object type $1E in field $26) in that direction,
 * by |dx| + |dy| from the cursor's hot spot (+$0F, -$05), as the new target.
 * 0E:ED79 then updates it (original). */
void kaw_cursor_move(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  nat_cpu(s)->p &= ~(FLAG_M | FLAG_X);                          /* rep #$30 */
  op_lda(r, nat_r16(s, 0x0007AB));
  if (!f_z(r)) {
    /* mouse */
    jsl_keep(r, 0x04BD60);
    op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X)); sta_f(r, OBJ_X);
    op_lda(r, rd_dp(r, 0x0A)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_Y)); sta_f(r, OBJ_Y);
    stz_f(r, OBJ_VX);
    op_lda(r, rd_dp(r, 0x08)); sta_f(r, OBJ_VX_FRAC);
    stz_f(r, OBJ_VY);
    op_lda(r, rd_dp(r, 0x0A)); sta_f(r, OBJ_VY_FRAC);
    goto clamp_pos;
  }
  lda_f(r, OBJ_VX_FRAC); op_ora(r, rd_f(r, r->x, OBJ_VY_FRAC));
  if (!f_z(r)) {                                               /* ED12: still gliding */
    step_axis(r, 0x0A, 0x00, 0x14, 0x16);
    step_axis(r, 0x0C, 0x04, 0x18, 0x1A);
  }
  lda_f(r, OBJ_VX_FRAC); op_ora(r, rd_f(r, r->x, OBJ_VY_FRAC));              /* ED5C */
  if (f_z(r)) {
    /* ED65: arrived: look for the nearest unit in the pressed direction */
    lda_f(r, OBJ_X); op_clc(r); op_adc(r, 0x000F); wr_dp(r, 0x08, r->a);
    lda_f(r, OBJ_Y); op_sec(r); op_sbc(r, 0x0005); wr_dp(r, 0x0A, r->a);
    op_lda(r, 0xFFFF); wr_dp(r, 0x45, r->a);
    op_lda(r, 0x7FFF); wr_dp(r, 0x47, r->a);
    op_ldy(r, rd_dp(r, DP_ACTIVE_COUNT2));
    op_ldy(r, (uint16_t)(r->y - 2));
    op_ldy(r, (uint16_t)(r->y - 2));
    op_push16(r, r->x);
    do {
      op_ldx(r, rd_abs(r, 0x0665, r->y));
      wr_dp(r, DP_CUR_OBJ, r->x);
      lda_f(r, OBJ_KIND); op_cmp(r, 0x001E);
      if (!f_z(r)) goto next;
      op_lda(r, rd_dp(r, DP_JOY)); op_bit_imm(r, 0x0400);
      if (!f_z(r)) {                                           /* up: must be above */
        op_lda(r, rd_dp(r, 0x0A)); op_cmp(r, rd_f(r, r->x, OBJ_Y));
        if (f_c(r)) goto next;
      } else {
        op_lda(r, rd_dp(r, DP_JOY)); op_bit_imm(r, 0x0800);     /* down: below */
        if (!f_z(r)) { lda_f(r, OBJ_Y); op_cmp(r, rd_dp(r, 0x0A)); if (f_c(r)) goto next; }
      }
      op_lda(r, rd_dp(r, DP_JOY)); op_bit_imm(r, 0x0100);       /* EDB7: right */
      if (!f_z(r)) {
        op_lda(r, rd_dp(r, 0x08)); op_cmp(r, rd_f(r, r->x, OBJ_X));
        if (f_c(r)) goto next;
      } else {
        op_lda(r, rd_dp(r, DP_JOY)); op_bit_imm(r, 0x0200);     /* left */
        if (!f_z(r)) { lda_f(r, OBJ_X); op_cmp(r, rd_dp(r, 0x08)); if (f_c(r)) goto next; }
      }
      op_cmp_v(r, r->x, rd_dp(r, 0x45));                       /* EDD3 */
      if (f_z(r)) goto next;
      lda_f(r, OBJ_X); op_sec(r); op_sbc(r, rd_dp(r, 0x08)); abs_a(r);
      wr_dp(r, 0x0C, r->a);
      lda_f(r, OBJ_Y); op_sec(r); op_sbc(r, rd_dp(r, 0x0A)); abs_a(r);
      op_clc(r); op_adc(r, rd_dp(r, 0x0C));
      op_cmp(r, rd_dp(r, 0x47));
      if (f_c(r)) goto next;
      wr_dp(r, 0x47, r->a);
      wr_dp(r, 0x45, r->x);
      lda_f(r, OBJ_X); wr_dp(r, 0x2B, r->a);
      lda_f(r, OBJ_Y); wr_dp(r, 0x2F, r->a);
    next:
      op_ldy(r, (uint16_t)(r->y - 1));
      op_ldy(r, (uint16_t)(r->y - 1));
    } while (!f_z(r));
    r->x = op_pull16(r);                                       /* EE09 */
    op_lda(r, rd_dp(r, 0x45));
    if (f_n(r)) goto clamp_pos;
    op_lda(r, rd_dp(r, 0x47));
    if (f_z(r)) goto clamp_pos;
    op_lda(r, rd_dp(r, 0x2B)); op_sec(r); op_sbc(r, 0x000F); sta_f(r, OBJ_GOAL_X);
    op_lda(r, rd_dp(r, 0x2F)); op_clc(r); op_adc(r, 0x0005); sta_f(r, OBJ_GOAL_Y);
    uint16_t v = (uint16_t)(rd_f(r, r->x, OBJ_VX_FRAC) + 1);          /* inc $16,x */
    wr_f(r, r->x, OBJ_VX_FRAC, v); nat_nz16(s, v);
  }
  jsl_keep(r, 0x0EED79);                                       /* EE24 */
clamp_pos:;                                                    /* EE28 */
  uint16_t original = 0;
  if (!clamp(r, 0x04, 0x00C2, 0x18, 0x1A)) original = 0xEE38;
  else if (!clamp(r, 0x00, 0x00D4, 0x14, 0x16)) original = 0xEE5E;
  regs_leave(r);
  if (original) { nat_cpu(s)->pc = original; return; }      /* the original finishes (rtl) */
  nat_rtl(s);
}
