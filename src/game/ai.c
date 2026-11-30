/*
 * Unit behaviour (bank 0E).
 */
#include "kaw_util.h"

#define WAYPOINTS 0x0BE39A   /* 8-byte records: +0 x, +2 y, +4 flags/param, +6 next list (0-terminated words) */
#define RANDOM    0x9379     /* 0E:9379, the game's random number routine */
#define TURN      0xB38E     /* 0E:B38E, turn the object around */

/* 0E:A257  Walk towards the current waypoint (object field $0A = waypoint
 * offset, 0 = none).
 *   $0C: frames left before re-deciding the direction ($FFFF = waiting,
 *        $2C counts the wait down); when it runs out, a new random delay
 *        (120-375 frames) is picked and the object turns to face the target.
 *   Reaching the target's x (or when $00B0's low 12 bits are $FA0) picks the
 *   next waypoint at random from the waypoint's list, or waits there when its
 *   parameter byte is 1.
 *   $0E bits 14/15 are set from the vertical position relative to the target
 *   (above / below by more than $12), both cleared when level with it.
 * Called with X = object; registers reproduced (callers ignore the flags). */
static void next_waypoint(Regs *r);

static void at_waypoint(Regs *r) {                       /* A30B */
  r->x = rd_dp(r, 0x45);
  r->a = rd_long(r, WAYPOINTS + 4, r->x);
  wr_dp(r, 0x0E, r->a);
  if (r->a == 0) { next_waypoint(r); return; }
  r->a &= 0x00FF;
  if (r->a != 1) { next_waypoint(r); return; }
  r->x = rd_dp(r, DP_CUR_OBJ);
  r->a = rd_f(r, r->x, OBJ_PARTS);
  if (r->a) { next_waypoint(r); return; }
  wr_f(r, r->x, OBJ_MOVE, rd_f(r, r->x, OBJ_MOVE) | 0x0002);   /* stop and wait */
  wr_f(r, r->x, OBJ_TILE, rd_f(r, r->x, OBJ_TILE) | 0x0020);
  r->a = (rd_dp(r, 0x0E) >> 8) & 0x00FF;
  wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  r->a = 0xFFFF;
  wr_f(r, r->x, OBJ_GOAL_Y, r->a);
}

static void next_waypoint(Regs *r) {                     /* A348 */
  call_near(r, RANDOM);
  r->a = (uint16_t)((r->a & 0x000F) + 1);
  wr_dp(r, 0x0E, r->a);
  r->x = rd_dp(r, 0x45);
  r->a = rd_long(r, WAYPOINTS + 6, r->x);
  if (r->a == 0) {                                       /* no exits: stop */
    r->x = rd_dp(r, DP_CUR_OBJ);
    wr_f(r, r->x, OBJ_GOAL_X, 0);
    wr_f(r, r->x, OBJ_GOAL_Y, 0);
    return;
  }
  for (;;) {                                             /* the n-th exit, cycling */
    uint16_t n = (uint16_t)(rd_dp(r, 0x0E) - 1);
    wr_dp(r, 0x0E, n);
    if (n == 0) break;
    r->x = (uint16_t)(r->x + 2);
    r->a = rd_long(r, WAYPOINTS + 6, r->x);
    if (r->a == 0) r->x = rd_dp(r, 0x45);
  }
  r->a = rd_long(r, WAYPOINTS + 6, r->x);
  r->x = rd_dp(r, DP_CUR_OBJ);
  wr_f(r, r->x, OBJ_GOAL_X, r->a);
  wr_f(r, r->x, OBJ_GOAL_Y, 0);
}

void kaw_follow_waypoint(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  r->a = rd_f(r, r->x, OBJ_GOAL_X);
  if (r->a == 0) { regs_leave(r); nat_rts(s); return; }
  wr_dp(r, 0x45, r->a);
  r->x = r->a;
  wr_dp(r, 0x08, rd_long(r, WAYPOINTS + 0, r->x));       /* target x, y */
  wr_dp(r, 0x0A, rd_long(r, WAYPOINTS + 2, r->x));
  r->a = nat_r16(s, 0x0000B0) & 0x0FFF;
  if (r->a == 0x0FA0) { at_waypoint(r); goto done; }
  r->x = rd_dp(r, DP_CUR_OBJ);
  r->a = rd_f(r, r->x, OBJ_GOAL_Y);
  if (r->a == 0xFFFF) {                                  /* waiting */
    r->a = rd_f(r, r->x, OBJ_ANIM_PERIOD);
    if (r->a) { wr_f(r, r->x, OBJ_ANIM_PERIOD, (uint16_t)(r->a - 1)); goto done; }
    wr_f(r, r->x, OBJ_GOAL_Y, 0);
    r->a = rd_f(r, r->x, OBJ_MOVE) & 0xFFFD; wr_f(r, r->x, OBJ_MOVE, r->a);
    r->a = rd_f(r, r->x, OBJ_TILE) & 0xFFDF; wr_f(r, r->x, OBJ_TILE, r->a);
    next_waypoint(r);
    goto done;
  }
  r->a = rd_f(r, r->x, OBJ_X);
  if (r->a == rd_dp(r, 0x08)) { at_waypoint(r); goto done; }
  r->a = rd_f(r, r->x, OBJ_GOAL_Y);
  if (r->a) {
    wr_f(r, r->x, OBJ_GOAL_Y, (uint16_t)(r->a - 1));
  } else {
    /* new delay; face the target */
    call_near(r, RANDOM);
    r->a = (uint16_t)((r->a & 0x00FF) + 0x0078 + carry(r));
    wr_f(r, r->x, OBJ_GOAL_Y, r->a);
    r->a = rd_f(r, r->x, OBJ_X);
    bool right_of = r->a >= rd_dp(r, 0x08);
    r->a = rd_f(r, r->x, OBJ_ATTR) & 0x4000;
    if (right_of ? r->a != 0 : r->a == 0) call_near(r, TURN);
  }
  /* A2D6: vertical relation to the target */
  {
    uint16_t y12 = (uint16_t)(rd_f(r, r->x, OBJ_Y) + 0x0012);
    uint16_t ty = rd_dp(r, 0x0A);
    if (y12 < ty) {
      r->a = (uint16_t)((rd_f(r, r->x, OBJ_MOVE) & 0x3FFF) | 0x8000);
    } else if ((uint16_t)(y12 - 0x0024) >= ty) {
      r->a = (uint16_t)((rd_f(r, r->x, OBJ_MOVE) & 0x3FFF) | 0x4000);
    } else {
      r->a = rd_f(r, r->x, OBJ_MOVE) & 0x3FFF;
    }
    wr_f(r, r->x, OBJ_MOVE, r->a);
  }
done:
  regs_leave(r);
  nat_rts(s);
}

/* 0E:9379  Random number: the next of 100 table words at 00:85CC (index dp
 * $AE), saved in $AC, mixed into the running value $B0 (adc, with the carry
 * from the index wrap; eor #$fefe). Returns A = $B0; X kept (N/Z from it). */
void kaw_random(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_ldx(r, rd_dp(r, DP_RNG_B));
  op_lda(r, rd_long(r, 0x0085CC, r->x));
  r->x = (uint16_t)(r->x + 2);
  op_cmp_v(r, r->x, 0x00C8);
  if (f_z(r)) op_ldx(r, 0x0000);
  wr_dp(r, DP_RNG_B, r->x);
  wr_dp(r, DP_RNG_A, r->a);
  op_adc(r, rd_dp(r, DP_RANDOM));
  op_eor(r, 0xFEFE);
  wr_dp(r, DP_RANDOM, r->a);
  r->x = op_pull16(r);                                       /* plx */
  regs_leave(r);
  nat_rts(s);
}
