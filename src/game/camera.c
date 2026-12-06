/*
 * Camera (bank 0F). The camera position is dp $9E (x) / $A2 (y), the top-left
 * of the 256x224 view in map pixels. Widescreen will need to change the
 * centring offsets here ($72, $6A: half the view minus half a unit) and the
 * limits ($55/$57 for x; -$10..$14C for y).
 */
#include "kaw_util.h"

#define STATE 0x7F646F   /* camera mode: 1 = follow the leader, 6/7 = hold (7: for $7F6471 frames), 3/4 = ... */

/* camera x += (target - (camera + $72)) / 8 towards the target in dp $08,
 * at least one pixel; dp $45 = the step. (The original's eor #$FFFE for a
 * negative difference is kept: it's one less than the distance, and 0 for
 * -2.) */
static void ease_x(Snes *s) {
  uint16_t cam = dp_get(s, DP_CAMERA_X), d = (uint16_t)(cam + 0x0072 - dp_get(s, 0x08));
  bool right = d & 0x8000;                                     /* EC18: the target is to the right */
  uint16_t e = right ? (uint16_t)(d ^ 0xFFFE) : d, q = e >> 3;
  if (e && !q) { dp_set(s, DP_CAMERA_X, (uint16_t)(cam + (right ? 1 : -1))); return; }
  dp_set(s, 0x45, q);                                          /* EC0D */
  dp_set(s, DP_CAMERA_X, (uint16_t)(right ? cam + q : cam - q));
}
/* camera y likewise towards dp $0A (centre $6A), without the minimum */
static void ease_y(Snes *s) {
  uint16_t cam = dp_get(s, DP_CAMERA_Y), d = (uint16_t)(cam + 0x006A - dp_get(s, 0x0A));
  bool down = d & 0x8000;
  uint16_t q = (uint16_t)((down ? (uint16_t)(d ^ 0xFFFE) : d) >> 3);
  dp_set(s, 0x45, q);
  dp_set(s, DP_CAMERA_Y, (uint16_t)(down ? cam + q : cam - q));
}

/* 0F:EB37  Per frame: put the leader marker on the leader and move the
 * camera towards it (or towards the marked spot), within the level limits.
 * Clean C: its caller 0F:EB33 is native and 0E:FCB1, next, reads no
 * register, so A, X, Y and the flags are dead (SNES_NATIVE_AXY_DEAD). */
void kaw_camera_follow(Snes *s) {
  uint16_t leader = dp_get(s, DP_LEADER);
  if (leader == 0xFFFF) {                                      /* EB3E: no leader (never seen in play) */
    obj_set(s, s->cpu.x, OBJ_PARTS, 0x0E8B);
    goto marker;
  }
  /* EB46: the leader marker (object $0102) sits on the leader ($FC) */
  obj_set(s, db_get(s, 0x0126), OBJ_PARTS, nat_r16(s, 0x7F646D));
  uint16_t m = db_get(s, 0x0102);
  db_set(s, (uint16_t)(m + OBJ_X), db_get(s, (uint16_t)(leader + OBJ_X)));
  db_set(s, (uint16_t)(m + OBJ_Y), db_get(s, (uint16_t)(leader + OBJ_Y)));
  db_set(s, (uint16_t)(m + OBJ_ANIM_STEP), 0);
  obj_set(s, m, OBJ_ANIM_TIME, 0);
  obj_set(s, m, OBJ_ANIM_PERIOD, 0x0014);
  db_set(s, (uint16_t)(m + 0x2E), nat_r16(s, 0x7F646B));
  dp_set(s, 0x08, obj_get(s, m, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, m, OBJ_Y));
  uint16_t st = nat_r16(s, STATE);
  if (st == 7) {                                               /* EBAB: hold, count down */
    uint16_t n = (uint16_t)(nat_r16(s, 0x7F6471) - 1);
    if (n & 0x8000) nat_w16(s, STATE, 0x0001);
    else nat_w16(s, 0x7F6471, n);
    nat_rts(s);
    return;
  }
  if (st == 6) nat_w16(s, STATE, 0x0001);                      /* EBC3 */
  else {
    if (st == 4) {                                             /* EBCD: count down, then state 1 */
      uint16_t n = (uint16_t)(nat_r16(s, 0x7F6471) - 1);
      nat_w16(s, 0x7F6471, n);
      if (n == 1) nat_w16(s, STATE, 0x0001);
      nat_rts(s);
      return;
    }
    if (st == 3) {                                             /* EBE8: look at the object in 7F:6475 (never seen in play) */
      uint16_t o = nat_r16(s, 0x7F6475);
      dp_set(s, 0x08, obj_get(s, o, OBJ_X));
      dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
    } else if (st != 1) {                                      /* look at the marked spot instead */
      obj_set(s, db_get(s, 0x0126), OBJ_PARTS, 0x0017);
      dp_set(s, 0x08, dp_get(s, DP_FOCUS_X));
      dp_set(s, 0x0A, dp_get(s, DP_FOCUS_Y));
    }
    ease_x(s);                                                 /* EBF5 */
    ease_y(s);                                                 /* EC31 */
  }
  /* EC5A: keep x within $55..$57 (at or below the minimum as a signed or
   * unsigned compare: the minimum) */
  uint16_t cx = dp_get(s, DP_CAMERA_X), lo = dp_get(s, DP_LEVEL_MIN_X), hi = dp_get(s, DP_LEVEL_MAX_X);
  if (((uint16_t)(cx - lo) & 0x8000) || cx <= lo) dp_set(s, DP_CAMERA_X, lo);
  else if (cx >= hi) dp_set(s, DP_CAMERA_X, hi);
  /* EC76: y within -16..$14C */
  uint16_t cy = dp_get(s, DP_CAMERA_Y);
  if (cy & 0x8000) { if (cy < 0xFFF0) dp_set(s, DP_CAMERA_Y, 0xFFF0); }
  else if (cy >= 0x014C) dp_set(s, DP_CAMERA_Y, 0x014C);
marker:                                                        /* EC98: the marker's graphics */
  nat_w16(s, 0x7F646B, 0x1855);
  nat_w16(s, 0x7F646D, 0x003E);
  nat_rts(s);
}
