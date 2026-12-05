/*
 * Object state handlers (bank 0E). The dispatcher (0E:875F, dispatch.c)
 * jumps to an object's handler with X = object, Y = list index; a handler
 * leaves by jumping to 0E:8778 (run the secondary handler at field $1C, then
 * the next object) or 0E:878A (object done for this frame: 0E:9D32 then the
 * next object). Registered with snes_set_native_jump.
 *
 * Handlers and their helpers run with DB = $7E, M=0, X=0. The helpers are
 * translated instruction by instruction with exact flags (op_* in
 * kaw_util.h), because the handler branches on the flags they return and
 * passes them on to the next routine. dp $59 = current object.
 *
 * Exceptions, in plain C on the object's fields (docs/TRANSLATION.md, "Clean
 * subsystems"): the pipe handlers (kaw_pipe_wait, kaw_pipe_enter,
 * kaw_pipe_leave, kaw_snake_wait, kaw_snake_ride), the walking unit (kaw_unit_walk), the turn at a ledge (kaw_turn_at_edge),
 * flying and falling objects (kaw_fly, kaw_fall), which end at 0E:877D or
 * 0E:8778 where A, X, Y and the flags are dead; a call sets only what the
 * callee reads (liveness.py: X = the object, A for the sound 0E:C005, Y for
 * 0E:8FF9).
 *
 * Object fields used here (from these routines; meanings partly guessed):
 *   $00/$04 x / y         $08 target object (or $8000 / $FFFF / $FEFE markers)
 *   $0A/$0C waypoint (A257) or target position   $0E/$10 movement flags
 *   $12 state flags       $14/$16 velocity       $1C secondary handler
 *   $20 unit type (low byte) / group (high byte)   $22 bit 14 = facing
 *   $24 state handler     $2E part table (multi-part objects)
 */
#include "kaw_util.h"

#define NEXT_VIA_1C 0x8778
#define DONE        0x878A
#define TURN        0xB38E   /* 0E:B38E: turn around */
#define TILE_ADDR   0xAFB0   /* 0E:AFB0: Y = map address under the object (native) */

static uint16_t obj(Regs *r) { return rd_dp(r, DP_CUR_OBJ); }
static void ldx_obj(Regs *r) { op_ldx(r, obj(r)); }
/* lda $nn,x / sta $nn,x / stz $nn,x */
static uint16_t lda_f(Regs *r, uint16_t off) { return op_lda(r, rd_f(r, r->x, off)); }
static void sta_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, r->a); }
static void stz_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, 0); }
/* lda $nn,x ; and #m ; sta $nn,x */
static void and_f(Regs *r, uint16_t off, uint16_t m) { lda_f(r, off); op_and(r, m); sta_f(r, off); }

/* 0E:A549  Target is a marker ($8000/$FFFF in $08): when the unit is at the
 * marked spot ($E6/$E8), or off screen, it leaves (counted per type, 0E:A5C2
 * frees it). Returns A = 1 (gone) or 0. */
static void exit_at_marker(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_TARGET);
  op_cmp(r, 0x8000);
  if (!f_z(r)) {
    op_cmp(r, 0xFFFF);
    if (!f_z(r)) { op_lda(r, 0); return; }
  }
  lda_f(r, OBJ_X); op_cmp(r, rd_dp(r, DP_FOCUS_X));
  if (f_z(r)) { lda_f(r, OBJ_Y); op_cmp(r, rd_dp(r, DP_FOCUS_Y)); }
  if (!f_z(r)) {
    /* A59E: still on screen (with a 16-pixel margin)? then nothing yet */
    lda_f(r, OBJ_X); op_sec(r); op_sbc(r, rd_dp(r, DP_CAMERA_X)); op_clc(r); op_adc(r, 0x0010);
    if (!f_n(r)) {
      op_cmp(r, 0x0110);
      if (!f_c(r)) {
        lda_f(r, OBJ_Y); op_sec(r); op_sbc(r, rd_dp(r, DP_CAMERA_Y)); op_clc(r); op_adc(r, 0x0010);
        if (!f_n(r)) {
          op_cmp(r, 0x00B0);
          if (!f_c(r)) { op_lda(r, 0); return; }
        }
      }
    }
  }
  /* A563: count the exit in the type's tent count (7F:FF0D, through
   * 7E:F340 and 04:9EA8); the first one back refreshes the panel boxes
   * (0D:EF4B; $21 = 7 becomes 5). Then the unit leaves and is freed (A5C2). */
  lda_f(r, OBJ_UNIT); op_and(r, 0x00FF);
  op_push16(r, r->x);
  op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x)); op_tax(r);
  op_lda(r, rd_long(r, 0x049EA8, r->x)); op_tax(r);
  op_lda(r, rd_long(r, 0x7FFF0D, r->x)); op_inc(r);
  nat_w16(r->s, (0x7FFF0D + r->x) & 0xFFFFFF, r->a);
  op_cmp(r, 0x0001);
  if (f_z(r)) {
    jsl_keep(r, 0x0DEF4B);
    op_lda(r, rd_dp(r, 0x21)); op_cmp(r, 0x0007);
    if (f_z(r)) { op_lda(r, 0x0005); wr_dp(r, 0x21, r->a); }
  }
  op_ldx(r, op_pull16(r));
  ldx_obj(r);                                                   /* A5C2 */
  jsr_keep(r, 0x8D67);                                          /* unit_leave */
  jsr_keep(r, 0x8D44);
  ldx_obj(r);
  op_ldy(r, rd_abs(r, 0x0114, 0));
  jsr_keep(r, 0x8FF9);                                          /* obj_free */
  op_lda(r, 0x0001);
}

/* 0E:A549 as a native (the climbing handler, 0E:87F5, calls it) */
void kaw_exit_at_marker(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  exit_at_marker(r);
  regs_leave(r);
  nat_rts(s);
}

/* The walking unit (0E:A1F0) and its helpers, in plain C on the object's
 * fields: the handler ends at 0E:8778 or 877D (registers dead) or at 878A,
 * which reads only X (the unit, as here). The routines they call get what
 * they read (liveness.py): X = the unit for 0E:AFCD, A549, A257, B38E,
 * AFB0, and A = 2 too for 0E:C271; 0E:AC25, AC73 and AE6D read nothing. */
static uint16_t cur(Snes *s) { return dp_get(s, DP_CUR_OBJ); }
static uint16_t at_db(Snes *s, uint16_t a, uint16_t idx) { return nat_r16(s, (((uint32_t)s->cpu.db << 16) + a + idx) & 0xFFFFFF); }
static void obj_and(Snes *s, uint16_t o, uint16_t f, uint16_t m) { obj_set(s, o, f, obj_get(s, o, f) & m); }
static void obj_or(Snes *s, uint16_t o, uint16_t f, uint16_t m) { obj_set(s, o, f, obj_get(s, o, f) | m); }
/* waiting: bit 1 of $0E and bit 5 of $10 */
static void wait_off(Snes *s, uint16_t o) { obj_and(s, o, OBJ_MOVE, 0xFFFD); obj_and(s, o, OBJ_TILE, 0xFFDF); }
static void wait_on(Snes *s, uint16_t o) { obj_or(s, o, OBJ_MOVE, 0x0002); obj_or(s, o, OBJ_TILE, 0x0020); }
/* 0E:AFB0: the map address under the object */
static uint16_t tile_under(Snes *s, uint16_t o) { s->cpu.x = o; nat_call_near(s, TILE_ADDR); return s->cpu.y; }
/* a map tile's attributes (DB:$E100) */
static uint16_t attr_of_tile(Snes *s, uint16_t tile) { return at_db(s, 0xE100, (uint16_t)(tile << 1)); }

/* 0E:A4BA  Target ($08) has reached its marker ($8000 in its $08): forget
 * it; if the target was the unit in $FC, $FC becomes this unit. */
static void drop_finished_target(Snes *s) {
  uint16_t o = cur(s), t = obj_get(s, o, OBJ_TARGET);
  if (!t || (t & 0x8000) || obj_get(s, t, OBJ_TARGET) != 0x8000) return;
  bool leader = t == dp_get(s, 0xFC);                           /* A4CA */
  o = cur(s);
  obj_set(s, o, OBJ_TARGET, 0);
  wait_off(s, o);
  if (leader) dp_set(s, 0xFC, o);
}

/* 0E:A516  Waiting for a target that no longer waits: stop waiting
 * (true: the state changed). */
static bool stop_waiting(Snes *s) {
  uint16_t o = cur(s);
  if (!(obj_get(s, o, OBJ_MOVE) & 0x0002)) return false;
  uint16_t t = obj_get(s, o, OBJ_TARGET);
  if (!t || (t & 0x8000) || (obj_get(s, t, OBJ_MOVE) & 0x0002)) return false;
  wait_off(s, o);
  obj_set(s, o, OBJ_PARTS, 0);
  return true;
}

/* 0E:A3F9  Pick the point to walk to ($45/$47) from the target in $08 (an
 * object, or a marker: $8000/$FFFF = the spot at $E6/$E8, $FEFE = the
 * position in $0A/$0C); dp $08 = 1 when there is one. */
static void target_point(Snes *s) {
  uint16_t o = cur(s);
  dp_set(s, 0x08, 0);
  if (!obj_get(s, o, OBJ_GOAL_X)) {
    uint16_t t = obj_get(s, o, OBJ_TARGET);
    if (!t) return;
    if (t == 0x8000 || t == 0xFFFF) {                          /* A41D: the marked spot */
      dp_set(s, 0x45, dp_get(s, 0xE6));
      dp_set(s, 0x47, dp_get(s, 0xE8));
      if (!dp_get(s, 0xDC)) dp_set(s, 0x08, 1);
      return;
    }
    if (t != 0xFEFE) {                                         /* A432: an object */
      dp_set(s, 0x45, obj_get(s, t, OBJ_X));
      dp_set(s, 0x47, obj_get(s, t, OBJ_Y));
      if (dp_get(s, 0xDC) & 0x0001) {                          /* A484: arrived when level with it */
        o = cur(s);
        if (obj_get(s, o, OBJ_X) == dp_get(s, 0x45)) wait_on(s, o);
        return;
      }
      if (!(obj_get(s, t, OBJ_MOVE) & 0x0002)) {
        dp_set(s, 0x0C, t);
        bool climbing = (obj_get(s, t, OBJ_MOVE) & 0xC000) && obj_get(s, t, OBJ_HANDLER) == 0x87F5;
        if (!climbing) {                                       /* A45F: 16 pixels in front of it */
          if (obj_get(s, t, OBJ_ATTR) & 0x4000) {
            dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) - 0x10));
            dp_set(s, 0x08, 1);
            return;
          }
          dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) + 0x10));
        }
      }
      dp_set(s, 0x08, 1);                                      /* A470 */
      return;
    }
  }
  o = cur(s);                                                  /* A49B: a fixed position */
  uint16_t gx = obj_get(s, o, OBJ_GOAL_X);
  if (!gx) return;
  dp_set(s, 0x45, gx);
  dp_set(s, 0x47, obj_get(s, o, OBJ_GOAL_Y));
  if (obj_get(s, o, OBJ_TARGET) == 0xFEFE && dp_get(s, 0xDC)) return;
  dp_set(s, 0x08, 1);
}

/* 0E:A3B6  Vertical direction to the target point: $0E bit 15 = it's below
 * (by more than $12), bit 14 = above, neither when level. */
static void vertical_direction(Snes *s) {
  uint16_t o = cur(s);
  if (!obj_get(s, o, OBJ_TARGET)) return;
  uint16_t y = (uint16_t)(obj_get(s, o, OBJ_Y) + 0x12), py = dp_get(s, 0x47);
  uint16_t mv = obj_get(s, o, OBJ_MOVE) & 0x3FFF;
  if (y < py) mv |= 0x8000;
  else if ((uint16_t)(y - 0x24) >= py) mv |= 0x4000;
  obj_set(s, o, OBJ_MOVE, mv);
}

/* 0E:A37B  Face the target point; wait when at its x. */
static void face_target(Snes *s) {
  uint16_t o = cur(s);
  if (!dp_get(s, 0x08)) return;
  uint16_t x = obj_get(s, o, OBJ_X), px = dp_get(s, 0x45);
  if (x == px) { wait_on(s, o); return; }
  if (!(obj_get(s, o, OBJ_VX_FRAC) | obj_get(s, o, OBJ_VX))) return;
  bool facing = obj_get(s, o, OBJ_ATTR) & 0x4000;
  if (x >= px ? facing : !facing) { s->cpu.x = o; nat_call_near(s, TURN); }
}

/* 0E:AAF6  Ladders: a unit moving up or down (bits 14/15 of $0E) over ladder
 * tiles (attribute bits 6/7 at $E100: the row at `row`, and `row2` too going
 * up) switches to the climbing state 0E:87F5 (true: no longer walking). */
static bool ladder_at(Snes *s, uint16_t row) {
  uint16_t at = dp_get(s, 0x35);
  return (attr_of_tile(s, at_db(s, row, at) & 0x03FF) & 0x0040)
      && (attr_of_tile(s, at_db(s, (uint16_t)(row + 2), at) & 0x03FF) & 0x0080);
}
static void start_climb(Snes *s, uint16_t o, uint16_t row, uint16_t row2, uint16_t dir) {
  if (!ladder_at(s, row) || (row2 && !ladder_at(s, row2))) return;
  if (obj_get(s, o, OBJ_PARTS)) return;
  obj_set(s, o, OBJ_X, (uint16_t)((obj_get(s, o, OBJ_X) & 0xFFF8) + 4));
  obj_set(s, o, OBJ_HANDLER, 0x87F5);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  obj_set(s, o, OBJ_VY_FRAC, 0);
  obj_set(s, o, OBJ_VY, dir);
  obj_set(s, o, OBJ_PARTS, nat_r16(s, 0x7EF250 + (obj_get(s, o, OBJ_UNIT) & 0x00FF)));   /* the type's climbing pictures */
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_ANIM_STEP, 0x0020);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0080);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
}
static bool ladders(Snes *s) {
  uint16_t o = cur(s), mv = obj_get(s, o, OBJ_MOVE);
  if (!(mv & 0x3000) && (mv & 0xC000) && obj_get(s, o, OBJ_HANDLER2) == 0x877D) {
    dp_set(s, 0x35, tile_under(s, o));
    if (!(obj_get(s, o, OBJ_MOVE) & 0x8000)) start_climb(s, o, 0x0000, 0x0200, 0xFFFF);   /* up */
    else                                     start_climb(s, o, 0x0400, 0, 0x0001);        /* down */
  }
  return obj_get(s, o, OBJ_HANDLER) != 0xA1F0;                  /* AC1F */
}

/* 0E:D5AC  entry `i` of the unit's group list: [$0739 + $0731[type] + i] */
static uint16_t group_member(Snes *s, uint16_t x, uint16_t i) {
  uint16_t type = obj_get(s, x, OBJ_UNIT) & 0x00FF;
  return at_db(s, 0x0739, (uint16_t)(i + at_db(s, 0x0731, type)));
}
/* 0E:A9F3 / 0E:A6DA  Does a unit of the group (6 entries, index in dp $08)
 * have a secondary handler in the set, or the state handler h24? The type
 * is read from the last unit looked at, as the original does. */
static bool group_has(Snes *s, uint16_t x, const uint16_t *h1c, int n1c, uint16_t h24) {
  dp_set(s, 0x08, 0);
  do {
    uint16_t m = group_member(s, x, dp_get(s, 0x08));
    if (!(m & 0x8000)) {
      x = m;
      uint16_t h = obj_get(s, x, OBJ_HANDLER2);
      for (int i = 0; i < n1c; i++) if (h == h1c[i]) return true;
      if (h24 && obj_get(s, x, OBJ_HANDLER) == h24) return true;
    }
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 2));
  } while (dp_get(s, 0x08) != 0x000C);
  return false;
}
/* both map tiles under the unit (at `at`) have attribute bit 9, and are $294
 * or $295 (`snake`: a snake pipe's mouth); with `dp`, the tiles go there */
static bool pair_bit9(Snes *s, uint16_t at, bool snake, uint16_t dp) {
  for (uint16_t i = 0; i < 4; i += 2) {
    uint16_t t = at_db(s, i, at) & 0x03FF;
    if (snake && t != 0x0294 && t != 0x0295) return false;
    if (dp) dp_set(s, (uint16_t)(dp + i), t);
    if (!(attr_of_tile(s, t) & 0x0200)) return false;
  }
  return true;
}

/* 0E:A8EE  Pipes: a unit going up or down at a pipe's mouth (a tile pair
 * listed in the level's table, 03:F9CA + 7F:6605) goes in: it waits for its
 * troop there (secondary handler A993, kaw_pipe_wait below). */
static void enter_pipe(Snes *s) {
  uint16_t o = cur(s);
  if ((obj_get(s, o, OBJ_STATE) & 0x0001) || !(obj_get(s, o, OBJ_MOVE) & 0xC000)) return;
  uint16_t t = obj_get(s, o, OBJ_TARGET);
  if (t) { if (obj_get(s, t, OBJ_HANDLER2) != 0xA993) return; }
  else {
    static const uint16_t busy[] = { 0xA993, 0xAA7F, 0xAADB };
    if (group_has(s, o, busy, 3, 0)) return;
  }
  o = cur(s);                                                  /* A918 */
  if ((obj_get(s, o, OBJ_X) & 0x0007) != 0x0004) return;
  if (!pair_bit9(s, tile_under(s, o), false, 0x08)) return;    /* the pair in dp $08, $0A */
  /* look the pair up in the level's list of pushable spots (6-byte records) */
  for (uint16_t i = nat_r16(s, 0x7F6605);; i += 6) {
    uint16_t a = nat_r16(s, 0x03F9CA + i);
    if (!a) return;
    if (a == dp_get(s, 0x08) && nat_r16(s, 0x03F9CC + i) == dp_get(s, 0x0A)) break;
  }
  o = cur(s);
  obj_set(s, o, OBJ_MOVE, (obj_get(s, o, OBJ_MOVE) & 0x3FFF) | 0x0082);
  obj_or(s, o, OBJ_TILE, 0x0020);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_HANDLER2, 0xA993);
  obj_set(s, o, OBJ_PARTS, 0);
  obj_set(s, o, OBJ_COUNTER, 0x0120);
}

/* 0E:A5DE  (levels $0B-$15, Cloud World) A walking unit at a snake pipe's
 * mouth (both map tiles $294/$295) goes in: secondary handler A703, state
 * 8778 (kaw_snake_wait below). A unit that follows a target only does so
 * when the target is going in too. */
static void snake_pipes(Snes *s) {
  uint16_t level = dp_get(s, DP_LEVEL);
  if (level >= 0x0016 || level < 0x000B) return;
  uint16_t o = cur(s);
  if (obj_get(s, o, OBJ_HANDLER) != 0xA1F0 || obj_get(s, o, OBJ_HANDLER2) == 0xD6C7) return;
  if (obj_get(s, o, OBJ_STATE) & 0x0001) return;
  uint16_t t = obj_get(s, o, OBJ_TARGET);
  if (t) { if (obj_get(s, t, OBJ_HANDLER2) != 0xA703) return; }
  else {
    static const uint16_t in_pipe[] = { 0xA703 };
    if (group_has(s, o, in_pipe, 1, 0xA786)) return;
  }
  o = cur(s);                                                  /* A62A */
  t = obj_get(s, o, OBJ_TARGET);
  /* x at the tile's edge: 0 facing right (bit 14 of $22, that of the
   * target if any), 7 facing left */
  bool right = obj_get(s, t ? t : o, OBJ_ATTR) & 0x4000;
  o = cur(s);
  if ((obj_get(s, o, OBJ_X) & 0x0007) != (right ? 0x0000 : 0x0007)) return;
  if (!pair_bit9(s, tile_under(s, o), true, 0)) return;        /* A659, A66C */
  uint16_t h2 = obj_get(s, o, OBJ_HANDLER2);                   /* A694: not when pushed back */
  if (h2 == 0x8E15 || h2 == 0x8E43) return;
  t = obj_get(s, o, OBJ_TARGET);
  if (t) {                                                     /* facing as its target */
    dp_set(s, 0x08, obj_get(s, t, OBJ_ATTR) & 0x4000);
    obj_set(s, o, OBJ_ATTR, (obj_get(s, o, OBJ_ATTR) & 0xBFFF) | dp_get(s, 0x08));
  }
  obj_or(s, o, OBJ_MOVE, 0x0802);                              /* A6B7 */
  obj_or(s, o, OBJ_TILE, 0x0020);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_HANDLER2, 0xA703);
  obj_set(s, o, OBJ_HANDLER, 0x8778);
  obj_set(s, o, OBJ_COUNTER, 0x0120);
}

/* 0E:A1F0  Walking unit: animation, decisions, path following, movement,
 * terrain. */
void kaw_unit_walk(Snes *s) {                                 /* (clean C: registers dead but X at 878A) */
  nat_call_near(s, 0xAFCD);                                    /* state effects (X = the unit, as entered) */
  s->cpu.x = cur(s);
  nat_call_near(s, 0xA549);                                    /* gone at its marker? */
  if (s->cpu.a) { jump_to(s, 0x0E0000 | NEXT_VIA_1C); return; }
  drop_finished_target(s);
  if (stop_waiting(s)) { jump_to(s, 0x0E0000 | NEXT_VIA_1C); return; }
  uint16_t o = cur(s);
  if (obj_get(s, o, OBJ_STATE) & 0x0001) {
    s->cpu.x = o;
    nat_call_near(s, 0xA257);                                  /* follow the waypoint path */
  } else {
    target_point(s);
    vertical_direction(s);
    face_target(s);
  }
  if (ladders(s)) { jump_to(s, 0x0E0000 | NEXT_VIA_1C); return; }
  enter_pipe(s);
  snake_pipes(s);
  nat_call_near(s, 0xAC25);                                    /* velocity */
  nat_call_near(s, 0xAC73);                                    /* terrain */
  nat_call_near(s, 0xAE6D);                                    /* edges and walls */
  o = cur(s);
  s->cpu.x = o;                                                /* (878A reads it) */
  if (obj_get(s, o, OBJ_HANDLER) != 0xA1F0) { jump_to(s, 0x0E0000 | NEXT_VIA_1C); return; }
  if (dp_get(s, 0x45) & 0x0100) { jump_to(s, 0x0E0000 | DONE); return; }
  if (!(dp_get(s, 0x47) & 0x0100)) { jump_to(s, 0x0E0000 | NEXT_VIA_1C); return; }
  s->cpu.a = 0x0002;                                           /* A249 */
  nat_call_near(s, 0xC271);                                    /* (keeps X) */
  jump_to(s, 0x0E0000 | ((s->cpu.p & FLAG_N) ? DONE : NEXT_VIA_1C));
}

/* the map cell of a position: (y / 4 & $FE) * $100 + (x / 4 & $1FE), the
 * row byte first written to 7E:1C7E (with 7E:1C7D = 0) as the original does */
static uint16_t map_cell(Snes *s, uint16_t x, uint16_t y) {
  uint16_t row = y & 0x00FE;
  wram_set(s, 0x1C7D, 0);
  wram_set(s, 0x1C7E, row);
  return (uint16_t)(row << 8 | (x & 0x01FE));
}
/* a tile's attributes (7E:E100) from a map word */
static uint16_t attr_of(Snes *s, uint16_t map_word) {
  return wram_get(s, W_TILE_ATTR + (map_word & 0x03FF) * 2);
}
/* 0E:8D29 on the object: position += velocity, 16.16 fixed point, y first */
static void move_obj(Snes *s, uint16_t o) {
  uint32_t y = ((uint32_t)obj_get(s, o, OBJ_Y) << 16 | obj_get(s, o, OBJ_Y_FRAC))
             + ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC));
  obj_set(s, o, OBJ_Y_FRAC, (uint16_t)y);
  obj_set(s, o, OBJ_Y, (uint16_t)(y >> 16));
  uint32_t x = ((uint32_t)obj_get(s, o, OBJ_X) << 16 | obj_get(s, o, OBJ_X_FRAC))
             + ((uint32_t)obj_get(s, o, OBJ_VX) << 16 | obj_get(s, o, OBJ_VX_FRAC));
  obj_set(s, o, OBJ_X_FRAC, (uint16_t)x);
  obj_set(s, o, OBJ_X, (uint16_t)(x >> 16));
}
/* 0E:8FF9: the object is freed (X = it, Y = its list index, DB $0114) */
static void free_obj(Snes *s, uint16_t o) {
  s->cpu.y = nat_r16(s, ((uint32_t)s->cpu.db << 16) | 0x0114);
  s->cpu.x = o;
  nat_call_near(s, 0x8FF9);
}
static void call_with(Snes *s, uint16_t addr, uint16_t x, uint16_t a) {
  s->cpu.x = x; s->cpu.a = a;
  nat_call_near(s, addr);
}

/* 0E:B309  Shared tail of several handlers: a unit standing still ($1A = 0,
 * $18 = 0) looks at the map tile ahead of it (left: dp $BE, right: dp $C0,
 * the map word pair at 7E:2400 + its cell); it turns around (0E:B38E, reads
 * X) unless that tile is solid ground it can walk on (attribute nonzero,
 * bit 8 clear, bit 0 or 2 set). Leaves to 0E:877D (clean C: A, X, Y and the
 * flags are dead there). */
void kaw_turn_at_edge(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_VY_FRAC) == 0 && obj_get(s, o, OBJ_VY) == 0) {
    uint16_t cell = map_cell(s, obj_get(s, o, OBJ_X) >> 2, obj_get(s, o, OBJ_Y) >> 2);
    uint16_t at = (uint16_t)(cell + 0x23FE);                   /* (lda $0002,y can cross into 7F) */
    dp_set(s, 0xBE, wram_get(s, (uint32_t)at + 2));
    dp_set(s, 0xC0, wram_get(s, (uint32_t)at + 4));
    bool right = obj_get(s, o, OBJ_ATTR) & 0x4000;
    uint16_t a = attr_of(s, dp_get(s, right ? 0xC0 : 0xBE));  /* the tile it faces */
    if (a == 0 || (a & 0x0100) || !(a & 0x0005)) call_with(s, TURN, o, 0);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:8D29  Position += velocity, 16.16 fixed point: y ($04:$06) += ($18:$1A),
 * then x ($00:$02) += ($14:$16). Flags from the last adc. */
static void move(Regs *r) {
  lda_f(r, OBJ_Y_FRAC); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VY_FRAC)); sta_f(r, OBJ_Y_FRAC);
  lda_f(r, OBJ_Y); op_adc(r, rd_f(r, r->x, OBJ_VY)); sta_f(r, OBJ_Y);
  lda_f(r, OBJ_X_FRAC); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VX_FRAC)); sta_f(r, OBJ_X_FRAC);
  lda_f(r, OBJ_X); op_adc(r, rd_f(r, r->x, OBJ_VX)); sta_f(r, OBJ_X);
}
void kaw_move(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  move(r);
  regs_leave(r);
  nat_rts(s);
}

/* 0E:88BA  Flying object (state handler): move; freed (0E:8FF9) once outside
 * the map ($800 x $200 pixels) or inside a solid tile (attribute bits 0-2 of
 * the map word at 7E:2000 + its cell, rounded to the nearer one). dp $0E =
 * the cell. Leaves to 877D (clean C, registers dead there). */
void kaw_fly(Snes *s) {
  uint16_t o = s->cpu.x;
  move_obj(s, o);
  uint16_t x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
  bool gone = true;
  if (x < 0x0800 && y < 0x0200) {
    uint16_t cell = map_cell(s, (uint16_t)((x >> 2) + 1), (uint16_t)((y >> 2) + 1));
    dp_set(s, 0x0E, cell);
    gone = attr_of(s, wram_get(s, W_LEVEL_MAP + cell)) & 0x0007;
  }
  if (gone) free_obj(s, o);
  jump_to(s, 0x0E877D);
}

/* 0E:8A48 (in 0E:890B): it lands on a special tile (attribute bit 11) not
 * yet taken (bit 13 of 7F:670B[cell], then set): 0E:8ACE; it sticks
 * there ($08 = the cell, timer 15, animation $09CB / $30 / 10 / 20,
 * handler 0E:8AFE), on the tile's grid (x to 8 + 4, y to 8), $0E = 2.
 * The x adc has no clc: its carry is 0E:8ACE's (from its cmp / cpx), so x
 * can end at 8 + 5. */
static void fall_stick(Snes *s, uint16_t o) {
  call_with(s, 0x8ACE, o, 0);
  uint16_t carry = s->cpu.p & 1;
  uint16_t cell = dp_get(s, 0x0E);
  uint32_t taken = (0x7F670Bu + cell) & 0xFFFFFF;
  nat_w16(s, taken, nat_r16(s, taken) | 0x2000);
  obj_set(s, o, OBJ_TARGET, cell);
  obj_set(s, o, OBJ_COUNTER, 0x000F);
  obj_set(s, o, OBJ_PARTS, 0x09CB);
  obj_set(s, o, OBJ_DRAW, 0x0030);
  obj_set(s, o, OBJ_ANIM_STEP, 0x000A);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0014);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  obj_set(s, o, OBJ_HANDLER, 0x8AFE);
  obj_set(s, o, OBJ_X, (uint16_t)((obj_get(s, o, OBJ_X) & 0xFFF8) + 4 + carry));
  obj_set(s, o, OBJ_Y, obj_get(s, o, OBJ_Y) & 0xFFF8);
  obj_set(s, o, OBJ_MOVE, 0x0002);
  obj_set(s, o, OBJ_ATTR, 0);
}

/* a burst of size 31 (0E:95F3, dp $08 / $0A = the size) */
static void burst(Snes *s, uint16_t o) {
  dp_set(s, 0x08, 0x001F);
  dp_set(s, 0x0A, 0x001F);
  call_with(s, 0x95F3, o, 0);
}

/* 0E:8A99 (in 0E:890B): it hit something solid: freed, or with bit 9 of
 * its $0E first 0E:8ACE, a sound ($9C), a burst and three pieces (0E:8EDF) */
static void fall_hit(Snes *s, uint16_t o) {
  if (obj_get(s, o, OBJ_MOVE) & 0x0200) {
    call_with(s, 0x8ACE, o, 0);
    call_with(s, 0xC005, o, 0x009C);
    burst(s, o);
    for (int i = 0; i < 3; i++) call_with(s, 0x8EDF, o, 0);
  }
  free_obj(s, o);
}

/* 0E:890B  Falling / thrown object (state handler): move; $0E bit 7 = a
 * lifetime in $1E (freed when it runs out); gravity ($18:$1A += $0.28; a
 * speed that would reach $10 px/frame isn't stored, only its fraction)
 * unless bit 3; then the map tile it's in decides: solid (attributes 0-2)
 * stops it (bit 0/2: freed, or a burst first when bit 9), else it falls on
 * (bit 4) or picks its sprite ($10 = $E0-$E5) from its speed (the falling
 * cases and the bit 9 break never seen in play, forced). With bit 6 it
 * sticks to special tiles or breaks on solid ones. dp $0E = the cell, dp
 * $0C = its map address. Leaves to 0E:877D or 0E:8778 (clean C, registers
 * dead at both). */
void kaw_fall(Snes *s) {
  uint16_t o = s->cpu.x;
  move_obj(s, o);
  uint16_t mv = obj_get(s, o, OBJ_MOVE);
  if (mv & 0x0080) {
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
    if (t & 0x8000) { free_obj(s, o); goto next; }
    obj_set(s, o, OBJ_COUNTER, t);
  }
  if (!(mv & 0x0008)) {                                        /* 8925 */
    uint32_t v = ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC)) + 0x2800;
    obj_set(s, o, OBJ_VY_FRAC, (uint16_t)v);
    if ((uint16_t)(v >> 16) != 0x0010) obj_set(s, o, OBJ_VY, (uint16_t)(v >> 16));
  }
  if (mv & 0x0400) goto next;                                  /* 8940 */
  uint16_t cell = map_cell(s, obj_get(s, o, OBJ_X) >> 2, obj_get(s, o, OBJ_Y) >> 2);
  dp_set(s, 0x0E, cell);
  uint16_t at = (uint16_t)(cell + 0x2000);
  dp_set(s, 0x0C, at);
  uint16_t a = attr_of(s, wram_get(s, at));
  if (mv & 0x0040) {                                           /* 8A23 */
    if ((a & 0x0800) && !(nat_r16(s, (0x7F670Bu + cell) & 0xFFFFFF) & 0x2000)) {
      fall_stick(s, o);                                        /* a special tile not taken */
      goto next;
    }
    if (a & 0x000F) fall_hit(s, o);                            /* 8AF0: solid: it breaks or goes */
    goto next;
  }
  if (a & 0x0007) {                                            /* 897C */
    if (!(a & 0x0005)) {                                       /* step back out of it and stop */
      uint32_t x = ((uint32_t)obj_get(s, o, OBJ_X) << 16 | obj_get(s, o, OBJ_X_FRAC))
                 - ((uint32_t)obj_get(s, o, OBJ_VX) << 16 | obj_get(s, o, OBJ_VX_FRAC));
      obj_set(s, o, OBJ_X_FRAC, (uint16_t)x);
      obj_set(s, o, OBJ_X, (uint16_t)(x >> 16));
      obj_set(s, o, OBJ_VX, 0);
      obj_set(s, o, OBJ_VX_FRAC, 0);
      if (obj_get(s, o, OBJ_VY) & 0x8000) {
        obj_set(s, o, OBJ_VY, 0);
        obj_set(s, o, OBJ_VY_FRAC, 0);
      }
      goto next_via_1c;
    }
    if (mv & 0x0200) burst(s, o);                              /* 89B8 (never seen in play) */
    free_obj(s, o);
    goto next;
  }
  if (mv & 0x0010) goto next_via_1c;                           /* 89CB */
  uint16_t vy = obj_get(s, o, OBJ_VY), tile;
  if (obj_get(s, o, OBJ_VX) == 0) tile = 0x00E5;               /* 8A1B */
  else if ((uint16_t)(vy + 1) < 2) tile = 0x00E2;              /* 89E4: vy 0 or -1 */
  else if (!(vy & 0x8000)) tile = vy == 1 ? 0x00E3 : 0x00E4;   /* 8A06: falling (never seen in play) */
  else tile = vy == 0xFFFE ? 0x00E1 : 0x00E0;                  /* 89FE / rising fast */
  obj_set(s, o, OBJ_TILE, tile);
next_via_1c:
  jump_to(s, 0x0E8778);
  return;
next:
  jump_to(s, 0x0E877D);
}

/* 0E:BD56  Spawn an object from a template: X = template offset into
 * 04:9EA6 (24 words). Allocates a slot (0E:8FCF) and copies the template to
 * fields $0E-$2E, $32-$3C and $08. Returns X = the new object, or $FFFF
 * when the pool is full. */
void kaw_spawn(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldy(r, r->x);                                             /* txy */
  op_push16(r, r->y);                                          /* phy */
  jsr_keep(r, 0x8FCF);                                         /* allocate */
  r->y = op_pull16(r);                                         /* ply */
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, r->x);                                           /* txa ; tyx ; tay */
    op_ldx(r, r->y);
    op_ldy(r, r->a);
    static const uint8_t field[24] = {
      0x0E, 0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E, 0x20, 0x22, 0x24,
      0x26, 0x28, 0x2A, 0x2C, 0x2E, 0x32, 0x34, 0x36, 0x38, 0x3A, 0x3C, 0x08 };
    for (int i = 0; i < 24; i++) {
      r->a = rd_long(r, 0x049EA6 + 2 * i, r->x);
      wr_abs(r, field[i], r->y, r->a);
    }
    nat_nz16(s, r->a);                                         /* (flags of the last lda) */
    op_ldx(r, r->y);                                           /* tyx */
  }
  regs_leave(r);
  nat_rts(s);
}

/* 0D:F2A8  Grid walker (jsl'd from handler 0E:BA29): counts $3A up to 0 and
 * $36 down (at 0: $32 = $30); then steps 2 pixels a frame towards the
 * target ($0A/$0C, aligned to 8), x first, facing the way it goes ($22,
 * direction 1-4 in $1E). Arrived: the original takes over (0D:F2C7). */
/* ---- the grid walker's arrival (0D:F2C7-F546), as plain C ---- */

/* 0D:F532: a tile number in $30F-$32D (a path tile) gives 0, others 1 */
static bool off_path(uint16_t tile) { tile &= 0x03FF; return tile < 0x030F || tile >= 0x032E; }

/* 0D:F4B7 / F4D3 / F4EF / F50B: if the map word at DB:(base + Y) is a path
 * tile, the next goal is 8 pixels that way (right, left, down, up): true */
static bool try_dir(Snes *s, uint16_t o, int dir) {
  static const uint16_t base[4] = { 0x0202, 0x01FE, 0x0400, 0x0000 };
  static const int dx[4] = { 8, -8, 0, 0 }, dy[4] = { 0, 0, 8, -8 };
  uint32_t db = (uint32_t)s->cpu.db << 16;
  if (off_path(nat_r16(s, db + base[dir] + s->cpu.y))) return false;
  obj_set(s, o, OBJ_GOAL_Y, (uint16_t)(obj_get(s, o, OBJ_Y) + dy[dir]));
  obj_set(s, o, OBJ_GOAL_X, (uint16_t)(obj_get(s, o, OBJ_X) + dx[dir]));
  return true;
}

/* 0D:F527: false one time in 4 (random & 3 = 2) */
static bool coin(Snes *s) { nat_call_long(s, 0x0E9375); return (s->cpu.a & 3) != 2; }

/* 0D:F42F (random: each direction may be skipped) / 0D:F47D: try the
 * directions in the mask (bits 1, 2, 4, 8 = right, left, down, up), in that
 * order; true when one was open */
static bool try_dirs(Snes *s, uint16_t o, uint16_t mask, bool random) {
  dp_set(s, 0x45, mask);
  for (int d = 0; d < 4; d++) {
    if (random && !coin(s)) continue;
    if ((mask & (1 << d)) && try_dir(s, o, d)) return true;
  }
  return false;
}

/* 0D:F2C7: the walker reached its goal (X = it). Every 8th frame a sound.
 * On a path tile (under the walker, row below its position) it looks for
 * the next step: two direction masks by its direction (OBJ_COUNTER: 1 right,
 * 2 left, 3 down, else up), the first tried in random order, then both in
 * order; if one is open the walk goes on (true: 0D:F2DD) with OBJ_LAYER bit
 * 1 set. Otherwise it steps a pixel down (y and goal y + 1), or, when bit 1
 * was already set, stops (OBJ_COUNTDOWN = $14, the goal where it is) and
 * runs 0D:F5DF. */
static bool grid_arrive(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  if (!(wram_get(s, W7F(0x655D)) & 0x0008)) { c->a = 0x00A6; nat_call_long(s, 0x0EC001); }
  c->x = o;
  uint16_t x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x08, x);
  dp_set(s, 0x0A, y);
  uint32_t db = (uint32_t)c->db << 16;
  nat_w16(s, db | 0x1C7D, 0);
  nat_w16(s, db | 0x1C7E, (uint16_t)((y >> 2) & 0x00FE));
  c->y = (uint16_t)((((x >> 2) & 0x01FE) | nat_r16(s, db | 0x1C7D)) + 0x1E00);
  if (!off_path(nat_r16(s, db + 0x0200u + c->y))) {
    obj_set(s, o, OBJ_GOAL_X, 0);
    obj_set(s, o, OBJ_GOAL_Y, 0);
    static const uint16_t masks[5][2] = { { 0x0B, 0x04 }, { 0x0D, 0x02 }, { 0x0E, 0x01 }, { 0x07, 0x08 }, { 0x0B, 0x04 } };
    uint16_t dir = obj_get(s, o, OBJ_COUNTER);
    const uint16_t *m = masks[dir >= 1 && dir <= 3 ? dir : 0];
    dp_set(s, 0x08, m[0]);
    dp_set(s, 0x0A, m[1]);
    if (try_dirs(s, o, m[0], true) || try_dirs(s, o, dp_get(s, 0x08), false) || try_dirs(s, o, dp_get(s, 0x0A), false)) {
      obj_set(s, o, OBJ_LAYER, (uint16_t)(obj_get(s, o, OBJ_LAYER) | 0x0002));
      c->x = o;
      return true;
    }
  }
  c->x = o;
  c->a = obj_get(s, o, OBJ_LAYER) & 0x0002;
  if (c->a) {                                       /* 0D:F413 (never seen in play): it stops */
    obj_set(s, o, OBJ_COUNTDOWN, 0x0014);            /* (20 frames) where it is, and 0D:F5DF */
    obj_set(s, o, OBJ_GOAL_X, obj_get(s, o, OBJ_X));
    c->a = obj_get(s, o, OBJ_Y);
    obj_set(s, o, OBJ_GOAL_Y, c->a);
    nat_nz16(s, c->a);
    nat_call_long(s, 0x0DF5DF);
    nat_rtl(s);
    return false;
  }
  obj_set(s, o, OBJ_Y, (uint16_t)(obj_get(s, o, OBJ_Y) + 1));
  obj_set(s, o, OBJ_GOAL_Y, (uint16_t)(obj_get(s, o, OBJ_GOAL_Y) + 1));
  nat_rtl(s);
  return false;
}

void kaw_grid_walk(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  lda_f(r, OBJ_RECOVER);
  if (f_n(r)) { uint16_t v = (uint16_t)(rd_f(r, r->x, OBJ_RECOVER) + 1); wr_f(r, r->x, OBJ_RECOVER, v); nat_nz16(s, v); }
  lda_f(r, OBJ_COUNTDOWN);
  if (!f_z(r)) {
    uint16_t v = (uint16_t)(rd_f(r, r->x, OBJ_COUNTDOWN) - 1); wr_f(r, r->x, OBJ_COUNTDOWN, v); nat_nz16(s, v);
    if (f_z(r)) { op_lda(r, 0x0030); sta_f(r, OBJ_DRAW); }
  }
  lda_f(r, OBJ_GOAL_X); op_cmp(r, rd_f(r, r->x, OBJ_X));               /* F2BB */
  if (f_z(r)) {
    lda_f(r, OBJ_GOAL_Y); op_cmp(r, rd_f(r, r->x, OBJ_Y));
    if (f_z(r)) {                                                     /* arrived */
      regs_leave(r);
      if (!grid_arrive(s)) return;                                    /* (it returned) */
      rr = regs_enter(s);
    }
  }
  and_f(r, OBJ_GOAL_X, 0xFFF8);                                       /* F2DD */
  and_f(r, OBJ_GOAL_Y, 0xFFF8);
  stz_f(r, OBJ_VX_FRAC); stz_f(r, OBJ_VY_FRAC);
  /* (axis, speed field, other speed field, snap field, facing, direction) */
  uint16_t speed = 0, other = 0, snap = 0, face = 0, dir = 0, v = 0;
  lda_f(r, OBJ_GOAL_X); op_cmp(r, rd_f(r, r->x, OBJ_X));
  if (!f_z(r)) {
    bool right = f_c(r);
    speed = 0x14; other = 0x18; snap = 0x04;
    v = right ? 0x0002 : 0xFFFE; face = right ? 0x6A00 : 0x2A00; dir = right ? 1 : 2;
  } else {
    lda_f(r, OBJ_GOAL_Y); op_cmp(r, rd_f(r, r->x, OBJ_Y));              /* F32B */
    if (!f_z(r)) {
      bool down = f_c(r);
      speed = 0x18; other = 0x14; snap = 0x00;
      v = down ? 0x0002 : 0xFFFE; face = down ? 0x6A00 : 0x2A00; dir = down ? 3 : 4;
    }
  }
  if (speed) {
    /* the stores in the original's order (x: speed, other, face, snap;
     * y: speed, other, then face/snap swapped for down) */
    op_lda(r, v); sta_f(r, speed);
    stz_f(r, other);
    if (speed == 0x18 && dir == 3) { and_f(r, snap, 0xFFF8); op_lda(r, face); sta_f(r, OBJ_ATTR); }
    else { op_lda(r, face); sta_f(r, OBJ_ATTR); and_f(r, snap, 0xFFF8); }
    op_lda(r, dir); sta_f(r, OBJ_COUNTER);
  }
  move(r);                                                      /* F365 */
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:A993 (secondary handler, X = the unit; set by enter_pipe above): a
 * unit at a snake pipe's mouth waits, halted, for its troop: when its unit
 * type has one unit left (W $0729), or the troop's next unit stands at its
 * place, walking (0E:AA1F: dp $0A = it), or its $1E runs out, it goes in
 * (0E:AA7F); that next unit then waits the same way ($120 frames). */
void kaw_pipe_wait(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0082);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | TILE_WAITING);
  uint16_t unit = obj_get(s, o, OBJ_UNIT);
  dp_set(s, 0x0A, 0);
  bool go = nat_r16(s, 0x7E0000u + W_TROOP_COUNT + (unit & 0xFF)) == 1;   /* its type's last unit */
  if (!go) {
    dp_set(s, 0x08, unit >> 8);                                /* the group */
    s->cpu.x = o;
    nat_call_near(s, 0xAA1F);                                  /* the next unit at its place: dp $0A */
    go = s->cpu.a != 0;
  }
  if (!go) {
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
    obj_set(s, o, OBJ_COUNTER, t);
    go = t & 0x8000;
  }
  if (go) {
    obj_set(s, o, OBJ_HANDLER2, 0xAA7F);                       /* in it goes */
    uint16_t next = dp_get(s, 0x0A);
    if (next) {                                                /* and the next one waits */
      obj_set(s, next, OBJ_HANDLER2, 0xA993);
      obj_set(s, next, OBJ_MOVE, obj_get(s, next, OBJ_MOVE) | 0x0082);
      obj_set(s, next, OBJ_COLLIDE, 0);
      obj_set(s, next, OBJ_TILE, obj_get(s, next, OBJ_TILE) | TILE_WAITING);
      obj_set(s, next, OBJ_COUNTER, 0x0120);
    }
  }
  jump_to(s, 0x0E877D);
}

/* 0E:AA7F (secondary handler, X = the unit): into the pipe: the mouth at
 * (x - 4, y) is looked up among the level's pipes (0E:AAA8: 7F:6609 / 6649
 * the mouths, 7F:6689 / 66C9 where they lead, 7F:655B of them) and the unit
 * is put at that end, x + 4, fractions cleared; then 0E:AADB */
void kaw_pipe_enter(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t mx = (uint16_t)(obj_get(s, o, OBJ_X) - 4), my = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x45, mx);
  dp_set(s, 0x47, my);
  uint16_t pipes = nat_r16(s, 0x7F655B);
  for (uint16_t i = 0, at = 0;;) {                             /* 0E:AAA8: dp $08 = i */
    dp_set(s, 0x08, i);
    if (nat_r16(s, 0x7F6609u + at) == mx && nat_r16(s, 0x7F6649u + at) == my) {
      dp_set(s, 0x45, nat_r16(s, 0x7F6689u + at));             /* where it leads */
      dp_set(s, 0x47, nat_r16(s, 0x7F66C9u + at));
      break;
    }
    at = (uint16_t)(at + 2);
    if (++i == pipes) { dp_set(s, 0x08, i); break; }
  }
  o = dp_get(s, DP_CUR_OBJ);
  obj_set(s, o, OBJ_X, (uint16_t)(dp_get(s, 0x45) + 4));
  obj_set(s, o, OBJ_Y, nat_r16(s, 0x000047));                  /* (lda $000047: bank 0) */
  obj_set(s, o, OBJ_X + 2, 0);
  obj_set(s, o, OBJ_Y + 2, 0);
  obj_set(s, o, OBJ_HANDLER2, 0xAADB);
  jump_to(s, 0x0E877D);
}

/* 0E:AADB (secondary handler, X = the unit): out of the pipe: walking again
 * (bits of $0E, $10 cleared), $38 = 1, no secondary handler */
void kaw_pipe_leave(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0x3F7D);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & ~TILE_WAITING);
  obj_set(s, o, OBJ_COLLIDE, 1);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);                         /* (none) */
  jump_to(s, 0x0E877D);
}

/* 0E:A703 (secondary handler, X = the unit; set by snake_pipes() above): a
 * unit at a snake pipe's mouth waits, halted, for its troop, as at a pipe
 * (kaw_pipe_wait): then
 * it rides (state handler 0E:A786, x on the tile's edge, its direction
 * from its facing, 0E:A8DB: $0A = 2 (right) facing right, else 3 (left)) and the troop's
 * next unit, if one stands at its place, waits the same way, facing as it */
void kaw_snake_wait(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0802);
  dp_set(s, 0x0A, 0);
  uint16_t unit = obj_get(s, o, OBJ_UNIT);
  bool go = nat_r16(s, 0x7E0000u + W_TROOP_COUNT + (unit & 0xFF)) == 1;   /* its type's last unit */
  if (!go) {
    dp_set(s, 0x08, unit >> 8);                                /* the group */
    s->cpu.x = o;
    nat_call_near(s, 0xAA1F);                                  /* the next unit at its place: dp $0A */
    go = s->cpu.a != 0;
  }
  if (!go) {
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
    obj_set(s, o, OBJ_COUNTER, t);
    if (!(t & 0x8000)) { jump_to(s, 0x0E877D); return; }
  }
  obj_set(s, o, OBJ_HANDLER, 0xA786);                          /* it climbs */
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  obj_set(s, o, OBJ_X, obj_get(s, o, OBJ_X) & 0xFFF8);
  obj_set(s, o, OBJ_PARTS, 0x0E8B);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  uint16_t facing = obj_get(s, o, OBJ_ATTR) & 0x4000;
  dp_set(s, 0x08, facing);
  obj_set(s, o, OBJ_GOAL_X, facing ? 2 : 3);                   /* 0E:A8DB: its direction */
  uint16_t next = dp_get(s, 0x0A);
  if (next) {                                                  /* the next one waits, facing as it */
    obj_set(s, next, OBJ_HANDLER2, 0xA703);
    obj_set(s, next, OBJ_HANDLER, 0x8778);
    obj_set(s, next, OBJ_DRAW, 0x0020);
    obj_set(s, next, OBJ_MOVE, obj_get(s, next, OBJ_MOVE) | 0x0802);
    obj_set(s, next, OBJ_ATTR, (obj_get(s, next, OBJ_ATTR) & 0xBFFF) | facing);
    obj_set(s, next, OBJ_COUNTER, 0x0120);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:A82E (X = the unit, on a tile corner): a pipe's corner tile under it
 * ($2B8, $2BD to its right, $304 below, $307 below right) turns it: its new
 * direction ($0A) from 0E:A889 by the corner and its old direction */
static void snake_turn(Snes *s, uint16_t o) {
  s->cpu.x = o;
  nat_call_near(s, TILE_ADDR);                                /* Y = the map address under it (keeps X) */
  uint16_t at = s->cpu.y;
  static const struct { uint16_t off, tile, idx; } c[4] = {
    { 0x0000, 0x02B8, 0x00 }, { 0x0002, 0x02BD, 0x08 }, { 0x0200, 0x0304, 0x10 }, { 0x0202, 0x0307, 0x18 },
  };
  int i;
  for (i = 0; i < 4 && (at_db(s, c[i].off, at) & 0x43FF) != c[i].tile; i++) {}
  if (i == 4) return;
  uint16_t dir = obj_get(s, o, OBJ_GOAL_X);                   /* A876: clc ; adc $0a,x ; adc $0a,x */
  uint32_t k = (uint32_t)c[i].idx + dir;
  k = (uint16_t)k + dir + (k >> 16);
  s->mdr = 0x0E;
  dp_set(s, 0x08, nat_r16(s, (0x0EA889u + (uint16_t)k) & 0xFFFFFF));
  obj_set(s, dp_get(s, DP_CUR_OBJ), OBJ_GOAL_X, dp_get(s, 0x08));
}

/* 0E:A7A0: the pipe's exit: tiles $296 / $295 (with bits $4000) under it ->
 * walking again (0E:A1F0) facing left (bit 14 of $22 clear), x speed -1 +
 * $6E2B (fraction), not waiting, $32 = $30, no secondary handler, $0A and
 * $2E cleared; tiles $295 / $296 (0E:A7EE) -> the same facing right, x
 * speed 0 + $91D5 */
static void snake_out(Snes *s, uint16_t o, bool right) {
  obj_set(s, o, OBJ_HANDLER, 0xA1F0);
  uint16_t a = obj_get(s, o, OBJ_ATTR);
  obj_set(s, o, OBJ_ATTR, right ? (a | 0x4000) : (a & 0xBFFF));
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0xF7FD);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & 0xFFDF);
  obj_set(s, o, OBJ_DRAW, 0x0030);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  obj_set(s, o, OBJ_VX_FRAC, right ? 0x91D5 : 0x6E2B);
  obj_set(s, o, OBJ_VX, right ? 0 : 0xFFFF);
  obj_set(s, o, OBJ_GOAL_X, 0);
  obj_set(s, o, OBJ_PARTS, 0);
}
static void snake_end(Snes *s) {
  uint16_t o = dp_get(s, DP_CUR_OBJ);
  s->cpu.x = o;
  nat_call_near(s, TILE_ADDR);
  uint16_t at = s->cpu.y;
  uint16_t a = at_db(s, 0x0000, at) & 0x43FF;
  bool left = false;
  if (a == 0x4296) { a = at_db(s, 0x0002, at) & 0x43FF; left = a == 0x4295; }
  if (left) { snake_out(s, o, false); return; }
  if (a != 0x0295) return;                                    /* A7EE (a as left by the test above) */
  if ((at_db(s, 0x0002, at) & 0x43FF) != 0x0296) return;
  snake_out(s, o, true);
}

/* 0E:A786 (state handler, X = the unit): riding a snake pipe: 4 pixels a frame
 * in its direction ($0A, 0E:A8A9: up, down, right, left from 0E:A8CB); on a
 * tile corner, the corner tiles turn it (snake_turn) and the exit tiles
 * let it walk out (snake_end) */
void kaw_snake_ride(Snes *s) {                                /* (clean C: registers dead at 877D) */
  uint16_t k = (uint16_t)(obj_get(s, s->cpu.x, OBJ_GOAL_X) << 2);   /* A8A9 */
  s->mdr = 0x0E; dp_set(s, 0x45, nat_r16(s, (0x0EA8CBu + k) & 0xFFFFFF));
  s->mdr = 0x0E; dp_set(s, 0x47, nat_r16(s, (0x0EA8CDu + k) & 0xFFFFFF));
  uint16_t o = dp_get(s, DP_CUR_OBJ);
  obj_set(s, o, OBJ_X, (uint16_t)(obj_get(s, o, OBJ_X) + dp_get(s, 0x45)));
  obj_set(s, o, OBJ_Y, (uint16_t)(obj_get(s, o, OBJ_Y) + dp_get(s, 0x47)));
  if (!(obj_get(s, o, OBJ_X) & 7) && !(obj_get(s, o, OBJ_Y) & 7)) {
    snake_turn(s, o);
    snake_end(s);
  }
  jump_to(s, 0x0E877D);
}
