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
 *        (120-376 frames) is picked and the object turns to face the target.
 *   Reaching the target's x (or when $00B0's low 12 bits are $FA0) picks the
 *   next waypoint at random from the waypoint's list, or waits there when its
 *   parameter byte is 1.
 *   $0E bits 14/15 are set from the vertical position relative to the target
 *   (above / below by more than $12), both cleared when level with it.
 * Called with X = object. Plain C: its one caller (0E:A1F0) reads no
 * register after it (SNES_NATIVE_AXY_DEAD). */
/* a waypoint's word (an offset past the ROM reads open bus, as on level 12) */
static uint16_t waypoint(Snes *s, uint16_t field, uint16_t wp) { return long_get(s, WAYPOINTS + field, wp); }
static uint16_t cur(Snes *s) { return dp_get(s, DP_CUR_OBJ); }

static void next_waypoint(Snes *s) {                     /* A348 */
  nat_call_near(s, RANDOM);                              /* (reads no register) */
  dp_set(s, 0x0E, (uint16_t)((s->cpu.a & 0x000F) + 1));
  uint16_t i = dp_get(s, 0x45);
  if (!waypoint(s, 6, i)) {                              /* no exits: stop */
    obj_set(s, cur(s), OBJ_GOAL_X, 0);
    obj_set(s, cur(s), OBJ_GOAL_Y, 0);
    return;
  }
  for (;;) {                                             /* the n-th exit, cycling */
    uint16_t n = (uint16_t)(dp_get(s, 0x0E) - 1);
    dp_set(s, 0x0E, n);
    if (!n) break;
    i = (uint16_t)(i + 2);
    if (!waypoint(s, 6, i)) i = dp_get(s, 0x45);
  }
  uint16_t o = cur(s);
  obj_set(s, o, OBJ_GOAL_X, waypoint(s, 6, i));
  obj_set(s, o, OBJ_GOAL_Y, 0);
}

static void at_waypoint(Snes *s) {                       /* A30B */
  uint16_t prm = waypoint(s, 4, dp_get(s, 0x45));
  dp_set(s, 0x0E, prm);
  uint16_t o = cur(s);
  if ((prm & 0x00FF) != 1 || obj_get(s, o, OBJ_PARTS)) { next_waypoint(s); return; }
  unit_wait(s, o, true);                                 /* stop and wait $0F frames */
  obj_set(s, o, OBJ_ANIM_PERIOD, dp_get(s, 0x0E) >> 8);
  obj_set(s, o, OBJ_GOAL_Y, 0xFFFF);
}

void kaw_follow_waypoint(Snes *s) {
  uint16_t i = obj_get(s, s->cpu.x, OBJ_GOAL_X);
  if (!i) { nat_rts(s); return; }
  dp_set(s, 0x45, i);
  dp_set(s, 0x08, waypoint(s, 0, i));                    /* target x, y */
  dp_set(s, 0x0A, waypoint(s, 2, i));
  if ((nat_r16(s, 0x0000B0) & 0x0FFF) == 0x0FA0) { at_waypoint(s); nat_rts(s); return; }
  uint16_t o = cur(s), wait = obj_get(s, o, OBJ_GOAL_Y);
  if (wait == 0xFFFF) {                                  /* waiting */
    uint16_t n = obj_get(s, o, OBJ_ANIM_PERIOD);
    if (n) obj_set(s, o, OBJ_ANIM_PERIOD, (uint16_t)(n - 1));
    else {
      obj_set(s, o, OBJ_GOAL_Y, 0);
      unit_wait(s, o, false);
      next_waypoint(s);
    }
    nat_rts(s);
    return;
  }
  if (obj_get(s, o, OBJ_X) == dp_get(s, 0x08)) { at_waypoint(s); nat_rts(s); return; }
  if (wait) obj_set(s, o, OBJ_GOAL_Y, (uint16_t)(wait - 1));
  else {                                                 /* a new delay; face the target */
    nat_call_near(s, RANDOM);                            /* (keeps X; its adc's carry is added too) */
    obj_set(s, o, OBJ_GOAL_Y, (uint16_t)((s->cpu.a & 0x00FF) + 0x0078 + ((s->cpu.p & FLAG_C) != 0)));
    bool right_of = obj_get(s, o, OBJ_X) >= dp_get(s, 0x08);
    bool facing_right = obj_get(s, o, OBJ_ATTR) & 0x4000;
    if (right_of == facing_right) { s->cpu.x = o; nat_call_near(s, TURN); }
  }
  /* A2D6: vertical relation to the target */
  uint16_t y12 = (uint16_t)(obj_get(s, o, OBJ_Y) + 0x0012), ty = dp_get(s, 0x0A);
  uint16_t mv = obj_get(s, o, OBJ_MOVE) & 0x3FFF;
  if (y12 < ty) mv |= 0x8000;
  else if ((uint16_t)(y12 - 0x0024) >= ty) mv |= 0x4000;
  obj_set(s, o, OBJ_MOVE, mv);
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
