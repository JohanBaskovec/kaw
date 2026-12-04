/*
 * Camera (bank 0F). The camera position is dp $9E (x) / $A2 (y), the top-left
 * of the 256x224 view in map pixels. Widescreen will need to change the
 * centring offsets here ($72, $6A: half the view minus half a unit) and the
 * limits ($55/$57 for x; -$10..$14C for y).
 */
#include "kaw_util.h"

#define STATE 0x7F646F   /* camera mode: 1 = follow the leader, 6/7 = hold (7: for $7F6471 frames), 3/4 = ... */

/* camera x/y += (target - camera) / 8, at least one pixel (x only) */
static void ease_x(Regs *r) {
  op_lda(r, rd_dp(r, DP_CAMERA_X)); op_clc(r); op_adc(r, 0x0072); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (f_n(r)) {                                               /* EC18: target to the right */
    op_eor(r, 0xFFFE);
    if (!f_z(r)) {
      op_lsr(r); op_lsr(r); op_lsr(r);
      if (f_z(r)) { uint16_t v = (uint16_t)(rd_dp(r, DP_CAMERA_X) + 1); wr_dp(r, DP_CAMERA_X, v); nat_nz16(r->s, v); return; }
    }
    wr_dp(r, 0x45, r->a);
    op_lda(r, rd_dp(r, DP_CAMERA_X)); op_clc(r); op_adc(r, rd_dp(r, 0x45)); wr_dp(r, DP_CAMERA_X, r->a);
    return;
  }
  if (!f_z(r)) {
    op_lsr(r); op_lsr(r); op_lsr(r);
    if (f_z(r)) { uint16_t v = (uint16_t)(rd_dp(r, DP_CAMERA_X) - 1); wr_dp(r, DP_CAMERA_X, v); nat_nz16(r->s, v); return; }
  }
  wr_dp(r, 0x45, r->a);                                        /* EC0D */
  op_lda(r, rd_dp(r, DP_CAMERA_X)); op_sec(r); op_sbc(r, rd_dp(r, 0x45)); wr_dp(r, DP_CAMERA_X, r->a);
}
static void ease_y(Regs *r) {
  op_lda(r, rd_dp(r, DP_CAMERA_Y)); op_clc(r); op_adc(r, 0x006A); op_sec(r); op_sbc(r, rd_dp(r, 0x0A));
  if (f_n(r)) {
    op_eor(r, 0xFFFE); op_lsr(r); op_lsr(r); op_lsr(r); wr_dp(r, 0x45, r->a);
    op_lda(r, rd_dp(r, DP_CAMERA_Y)); op_clc(r); op_adc(r, rd_dp(r, 0x45)); wr_dp(r, DP_CAMERA_Y, r->a);
  } else {
    op_lsr(r); op_lsr(r); op_lsr(r); wr_dp(r, 0x45, r->a);
    op_lda(r, rd_dp(r, DP_CAMERA_Y)); op_sec(r); op_sbc(r, rd_dp(r, 0x45)); wr_dp(r, DP_CAMERA_Y, r->a);
  }
}

/* Returns 0 when done, else an original address to finish from. */
static uint16_t follow(Regs *r) {
  op_ldy(r, rd_dp(r, DP_LEADER));
  op_cmp_v(r, r->y, 0xFFFF);
  if (f_z(r)) {                                               /* EB3E: no leader (never seen in play) */
    op_lda(r, 0x0E8B); wr_f(r, r->x, OBJ_PARTS, r->a);
    return 0xEC98;
  }
  /* EB46: the leader marker (object $0102) sits on the leader ($FC) */
  op_ldx(r, rd_abs(r, 0x0126, 0));
  op_lda(r, nat_r16(r->s, 0x7F646D)); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_ldx(r, rd_abs(r, 0x0102, 0));
  op_lda(r, rd_abs(r, 0x0000, r->y)); wr_abs(r, 0x0000, r->x, r->a);
  op_lda(r, rd_abs(r, 0x0004, r->y)); wr_abs(r, 0x0004, r->x, r->a);
  op_lda(r, 0x0000); wr_abs(r, 0x002A, r->x, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, 0x0014); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  op_lda(r, nat_r16(r->s, 0x7F646B)); wr_abs(r, 0x002E, r->x, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  op_lda(r, nat_r16(r->s, STATE));
  op_cmp(r, 0x0007);
  if (f_z(r)) {                                                /* EBAB: hold, count down */
    op_lda(r, nat_r16(r->s, 0x7F6471)); op_lda(r, (uint16_t)(r->a - 1));
    if (f_n(r)) { op_lda(r, 0x0001); nat_w16(r->s, STATE, r->a); }
    else nat_w16(r->s, 0x7F6471, r->a);
    return 0xECA6;                                             /* rts (after the marker) */
  }
  op_cmp(r, 0x0006);
  bool hold = f_z(r);
  if (hold) { op_lda(r, 0x0001); nat_w16(r->s, STATE, r->a); }  /* EBC3 */
  else {
    op_cmp(r, 0x0004);
    if (f_z(r)) {                                              /* EBCD: count down, then state 1 */
      op_lda(r, nat_r16(r->s, 0x7F6471)); op_lda(r, (uint16_t)(r->a - 1));
      nat_w16(r->s, 0x7F6471, r->a);
      op_cmp(r, 0x0001);
      if (f_z(r)) { op_lda(r, 0x0001); nat_w16(r->s, STATE, r->a); }
      return 0xECA6;
    }
    op_cmp(r, 0x0003);
    if (f_z(r)) {                                             /* EBE8: look at the object in 7F:6475 (never seen in play) */
      op_lda(r, nat_r16(r->s, 0x7F6475)); op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
      op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
    } else if (op_cmp(r, 0x0001), !f_z(r)) {
      /* look at the marked spot instead */
      op_push16(r, r->x);
      op_ldx(r, rd_abs(r, 0x0126, 0));
      op_lda(r, 0x0017); wr_f(r, r->x, OBJ_PARTS, r->a);
      r->x = op_pull16(r);
      op_lda(r, rd_dp(r, DP_FOCUS_X)); wr_dp(r, 0x08, r->a);
      op_lda(r, rd_dp(r, DP_FOCUS_Y)); wr_dp(r, 0x0A, r->a);
    }
    ease_x(r);                                                 /* EBF5 */
    ease_y(r);                                                 /* EC31 */
  }
  /* EC5A: keep x within $55..$57 (signed, then unsigned compare) */
  op_lda(r, rd_dp(r, DP_CAMERA_X)); op_cmp(r, rd_dp(r, DP_LEVEL_MIN_X));
  bool low = f_n(r) || f_z(r);
  if (!low) { op_cmp(r, rd_dp(r, DP_LEVEL_MIN_X)); low = !f_c(r); }
  if (low) { op_lda(r, rd_dp(r, DP_LEVEL_MIN_X)); wr_dp(r, DP_CAMERA_X, r->a); }
  else {
    op_cmp(r, rd_dp(r, DP_LEVEL_MAX_X));
    if (f_c(r)) { op_lda(r, rd_dp(r, DP_LEVEL_MAX_X)); wr_dp(r, DP_CAMERA_X, r->a); }
  }
  /* EC76: y within -16..$14C */
  op_lda(r, rd_dp(r, DP_CAMERA_Y));
  if (f_n(r)) {
    op_cmp(r, 0xFFF0);
    if (!f_c(r)) { op_lda(r, 0xFFF0); wr_dp(r, DP_CAMERA_Y, r->a); }
    return 0xEC98;
  }
  op_cmp(r, 0x014C);
  if (f_c(r)) { op_lda(r, 0x014C); wr_dp(r, DP_CAMERA_Y, r->a); }
  return 0xEC98;                                               /* marker graphics (below) */
}

/* 0F:EB37  Per frame: put the leader marker on the leader and move the
 * camera towards it (or towards the marked spot), within the level limits. */
void kaw_camera_follow(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t at = follow(r);
  if (at == 0xEC98) {
    op_lda(r, 0x1855); nat_w16(s, 0x7F646B, r->a);
    op_lda(r, 0x003E); nat_w16(s, 0x7F646D, r->a);
    at = 0xECA6;
  }
  regs_leave(r);
  if (at == 0xECA6) { nat_rts(s); return; }
  nat_cpu(s)->pc = at;                                         /* the original finishes */
}
