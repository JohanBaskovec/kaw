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
 * subsystems"): the pipe and rope handlers (kaw_pipe_wait, kaw_pipe_enter,
 * kaw_pipe_leave, kaw_rope_wait), which end at 0E:877D where A, X, Y and the
 * flags are dead; only what 0E:AA1F reads (X) is set for it.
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

static void leave_to(Regs *r, uint16_t pc) {
  regs_leave(r);
  nat_cpu(r->s)->pc = pc;
}
static uint16_t obj(Regs *r) { return rd_dp(r, DP_CUR_OBJ); }
static void ldx_obj(Regs *r) { op_ldx(r, obj(r)); }
/* lda $nn,x / sta $nn,x / stz $nn,x */
static uint16_t lda_f(Regs *r, uint16_t off) { return op_lda(r, rd_f(r, r->x, off)); }
static void sta_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, r->a); }
static void stz_f(Regs *r, uint16_t off) { wr_f(r, r->x, off, 0); }
/* lda $nn,x ; and #m ; sta $nn,x  (and the ora form) */
static void and_f(Regs *r, uint16_t off, uint16_t m) { lda_f(r, off); op_and(r, m); sta_f(r, off); }
static void ora_f(Regs *r, uint16_t off, uint16_t m) { lda_f(r, off); op_ora(r, m); sta_f(r, off); }
/* map tile attribute: lda $000n,y ; and #$03ff ; (phy) asl ; tay ; lda $e100,y ; (ply) */
static void tile_attr(Regs *r, uint16_t map_off, bool keep_y) {
  op_lda(r, rd_abs(r, map_off, r->y));
  op_and(r, 0x03FF);
  uint16_t y = r->y;
  op_asl(r);
  op_tay(r);
  op_lda(r, rd_abs(r, 0xE100, r->y));
  if (keep_y) { r->y = y; nat_nz16(r->s, y); }                 /* phy ... ply */
}
/* stop: clear the "moving" bits */
static void clear_wait(Regs *r) { and_f(r, OBJ_MOVE, 0xFFFD); and_f(r, OBJ_TILE, 0xFFDF); }
static void set_wait(Regs *r) { ora_f(r, OBJ_MOVE, 0x0002); ora_f(r, OBJ_TILE, 0x0020); }

/* 0E:D5AC  A = entry $08 of the unit's group list: [$0739 + $0731[type] + $08] */
static void group_member(Regs *r) {
  lda_f(r, OBJ_UNIT); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, rd_abs(r, 0x0731, r->y)); op_tay(r);
  op_lda(r, rd_abs(r, 0x0739, r->y));
}

/* 0E:AFCD  Special states: bit 2 of $12 -> 0E:9B87, bit 1 -> 0E:9BB9 (tail jumps). */
static void special_states(Regs *r) {
  lda_f(r, OBJ_STATE); op_and(r, 0x003E);
  if (f_z(r)) return;
  op_and(r, 0x0004);
  if (!f_z(r)) { jsr_keep(r, 0x9B87); return; }
  lda_f(r, OBJ_STATE); op_and(r, 0x0002);
  if (f_z(r)) return;
  jsr_keep(r, 0x9BB9);
}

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

/* 0E:A4BA  Target ($08) has reached its marker ($8000 in its $08): forget
 * it; if the target was the unit in $FC, $FC becomes this unit. */
static void drop_finished_target(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_TARGET);
  if (f_z(r) || f_n(r)) return;
  op_tax(r);
  lda_f(r, OBJ_TARGET); op_cmp(r, 0x8000);
  if (!f_z(r)) return;
  /* A4CA: the unit forgets its target and stops waiting; if the target
   * was the unit in $FC, $FC becomes this unit */
  bool leader = r->x == rd_dp(r, 0xFC);
  op_cmp_v(r, r->x, rd_dp(r, 0xFC));
  ldx_obj(r);
  stz_f(r, OBJ_TARGET);
  clear_wait(r);
  if (leader) wr_dp(r, 0xFC, r->x);
}

/* 0E:A516  Waiting for a target that no longer waits: stop waiting.
 * Returns A = 1 (state changed) or 0. */
static void stop_waiting(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_MOVE); op_and(r, 0x0002);
  if (!f_z(r)) {
    lda_f(r, OBJ_TARGET);
    if (!f_n(r) && !f_z(r)) {
      op_tax(r);
      lda_f(r, OBJ_MOVE); op_and(r, 0x0002);
      if (f_z(r)) {
        ldx_obj(r);
        clear_wait(r);
        stz_f(r, OBJ_PARTS);
        op_lda(r, 0x0001);
        return;
      }
    }
  }
  ldx_obj(r);
  op_lda(r, 0x0000);
}

/* 0E:A3F9  Pick the point to walk to ($45/$47) from the target in $08 (an
 * object, or a marker: $8000/$FFFF = the spot at $E6/$E8, $FEFE = the
 * position in $0A/$0C); dp $08 = 1 when there is one. */
static void target_point(Regs *r) {
  ldx_obj(r);
  wr_dp(r, 0x08, 0);
  lda_f(r, OBJ_GOAL_X);
  if (f_z(r)) {
    lda_f(r, OBJ_TARGET);
    if (f_z(r)) return;
    op_cmp(r, 0x8000);
    if (!f_z(r)) {
      op_cmp(r, 0xFEFE);
      if (f_z(r)) goto position;
      op_cmp(r, 0xFFFF);
      if (!f_z(r)) goto object;
    }
    /* A41D: the marked spot */
    op_lda(r, rd_dp(r, 0xE6)); wr_dp(r, 0x45, r->a);
    op_lda(r, rd_dp(r, 0xE8)); wr_dp(r, 0x47, r->a);
    op_lda(r, rd_dp(r, 0xDC));
    if (f_z(r)) { op_lda(r, 0x0001); wr_dp(r, 0x08, r->a); }
    return;
  object:                                                      /* A432 */
    ldx_obj(r);
    lda_f(r, OBJ_TARGET); op_tax(r);
    lda_f(r, OBJ_X); wr_dp(r, 0x45, r->a);
    lda_f(r, OBJ_Y); wr_dp(r, 0x47, r->a);
    op_lda(r, rd_dp(r, 0xDC)); op_and(r, 0x0001);
    if (!f_z(r)) {
      /* A484: arrived when level with it */
      ldx_obj(r);
      lda_f(r, OBJ_X); op_cmp(r, rd_dp(r, 0x45));
      if (!f_z(r)) return;
      set_wait(r);
      return;
    }
    lda_f(r, OBJ_MOVE); op_and(r, 0x0002);
    if (f_z(r)) {
      wr_dp(r, 0x0C, r->x);
      lda_f(r, OBJ_MOVE); op_and(r, 0xC000);
      bool skip = false;
      if (!f_z(r)) {
        op_ldx(r, rd_dp(r, 0x0C));
        lda_f(r, OBJ_HANDLER); op_cmp(r, 0x87F5);
        skip = f_z(r);
      }
      if (!skip) {
        /* A45F: stand 16 pixels in front of the target */
        op_ldx(r, rd_dp(r, 0x0C));
        lda_f(r, OBJ_ATTR); op_and(r, 0x4000);
        if (!f_z(r)) {
          op_lda(r, rd_dp(r, 0x45)); op_sec(r); op_sbc(r, 0x0010); wr_dp(r, 0x45, r->a);
          op_lda(r, 0x0001); wr_dp(r, 0x08, r->a);
          return;
        }
        op_lda(r, rd_dp(r, 0x45)); op_clc(r); op_adc(r, 0x0010); wr_dp(r, 0x45, r->a);
      }
    }
    op_lda(r, 0x0001); wr_dp(r, 0x08, r->a);                  /* A470 */
    return;
  }
position:                                                      /* A49B: a fixed position */
  ldx_obj(r);
  lda_f(r, OBJ_GOAL_X);
  if (f_z(r)) return;
  wr_dp(r, 0x45, r->a);
  lda_f(r, OBJ_GOAL_Y); wr_dp(r, 0x47, r->a);
  lda_f(r, OBJ_TARGET); op_cmp(r, 0xFEFE);
  if (f_z(r)) { op_lda(r, rd_dp(r, 0xDC)); if (!f_z(r)) return; }
  op_lda(r, 0x0001); wr_dp(r, 0x08, r->a);
}

/* 0E:A3B6  Vertical direction to the target point: $0E bit 15 = it's below
 * (by more than $12), bit 14 = above, neither when level. */
static void vertical_direction(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_TARGET);
  if (!f_z(r)) {
    lda_f(r, OBJ_Y); op_clc(r); op_adc(r, 0x0012); op_cmp(r, rd_dp(r, 0x47));
    if (!f_c(r)) {
      ldx_obj(r); lda_f(r, OBJ_MOVE); op_and(r, 0x3FFF); op_ora(r, 0x8000); sta_f(r, OBJ_MOVE);
    } else {
      op_sec(r); op_sbc(r, 0x0024); op_cmp(r, rd_dp(r, 0x47));
      if (!f_c(r)) {
        ldx_obj(r); lda_f(r, OBJ_MOVE); op_and(r, 0x3FFF); sta_f(r, OBJ_MOVE);
        return;
      }
      ldx_obj(r); lda_f(r, OBJ_MOVE); op_and(r, 0x3FFF); op_ora(r, 0x4000); sta_f(r, OBJ_MOVE);
    }
  }
  ldx_obj(r);
}

/* 0E:A37B  Face the target point; wait when at its x. */
static void face_target(Regs *r) {
  ldx_obj(r);
  op_lda(r, rd_dp(r, 0x08));
  if (f_z(r)) return;
  lda_f(r, OBJ_X); op_cmp(r, rd_dp(r, 0x45));
  if (f_z(r)) { set_wait(r); return; }
  lda_f(r, OBJ_VX_FRAC); op_ora(r, rd_f(r, r->x, OBJ_VX));
  if (f_z(r)) return;
  lda_f(r, OBJ_X); op_cmp(r, rd_dp(r, 0x45));
  bool right_of = f_c(r);
  lda_f(r, OBJ_ATTR); op_and(r, 0x4000);
  if (right_of ? !f_z(r) : f_z(r)) jsr_keep(r, TURN);
}

/* 0E:AAF6  Ladders: a unit moving up or down (bits 14/15 of $0E) over ladder
 * tiles (attribute bits 6/7 at $E100) switches to the climbing state 0E:87F5.
 * Returns with the flags of `cmp #$a1f0` on $24 (Z = still walking). */
static void start_climb(Regs *r, uint16_t row, uint16_t row2, uint16_t dir) {
  op_ldy(r, rd_dp(r, 0x35));
  tile_attr(r, row, false); op_and(r, 0x0040);
  if (f_z(r)) return;
  op_ldy(r, rd_dp(r, 0x35));
  tile_attr(r, (uint16_t)(row + 2), false); op_and(r, 0x0080);
  if (f_z(r)) return;
  if (row2) {
    op_ldy(r, rd_dp(r, 0x35));
    tile_attr(r, row2, false); op_and(r, 0x0040);
    if (f_z(r)) return;
    op_ldy(r, rd_dp(r, 0x35));
    tile_attr(r, (uint16_t)(row2 + 2), false); op_and(r, 0x0080);
    if (f_z(r)) return;
  }
  lda_f(r, OBJ_PARTS);
  if (!f_z(r)) return;
  lda_f(r, OBJ_X); op_and(r, 0xFFF8); op_clc(r); op_adc(r, 0x0004); sta_f(r, OBJ_X);
  op_lda(r, 0x87F5); sta_f(r, OBJ_HANDLER);
  op_lda(r, 0x877D); sta_f(r, OBJ_HANDLER2);
  stz_f(r, OBJ_VY_FRAC);
  op_lda(r, dir); sta_f(r, OBJ_VY);
  lda_f(r, OBJ_UNIT); op_and(r, 0x00FF);
  op_push16(r, r->x);
  op_tax(r);
  op_lda(r, rd_long(r, 0x7EF250, r->x));
  r->x = op_pull16(r);
  sta_f(r, OBJ_PARTS);
  op_lda(r, 0x0020); sta_f(r, OBJ_DRAW);
  op_lda(r, 0x0020); sta_f(r, OBJ_ANIM_STEP);
  op_lda(r, 0x0080); sta_f(r, OBJ_ANIM_PERIOD);
  stz_f(r, OBJ_ANIM_TIME);
}
static void ladders(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_MOVE); op_and(r, 0x3000);
  if (f_z(r)) {
    lda_f(r, OBJ_MOVE); op_and(r, 0xC000);
    if (!f_z(r)) {
      lda_f(r, OBJ_HANDLER2); op_cmp(r, 0x877D);
      if (f_z(r)) {
        jsr_keep(r, TILE_ADDR);
        wr_dp(r, 0x35, r->y);
        lda_f(r, OBJ_MOVE); op_and(r, 0x8000);
        if (f_z(r)) start_climb(r, 0x0000, 0x0200, 0xFFFF);     /* up */
        else        start_climb(r, 0x0400, 0, 0x0001);          /* down */
      }
    }
  }
  lda_f(r, OBJ_HANDLER); op_cmp(r, 0xA1F0);                            /* AC1F */
}

/* 0E:A9F3 / 0E:A6DA  Does any unit of the group (12 entries) have secondary
 * handler / state in the given set? A = 0 yes, 1 no. */
static void group_has(Regs *r, const uint16_t *h1c, int n1c, uint16_t h24) {
  wr_dp(r, 0x08, 0);
  for (;;) {
    group_member(r);
    if (!f_n(r)) {
      op_tax(r);
      lda_f(r, OBJ_HANDLER2);
      for (int i = 0; i < n1c; i++) {
        op_cmp(r, h1c[i]);
        if (f_z(r)) { op_lda(r, 0x0000); return; }
      }
      if (h24) {
        lda_f(r, OBJ_HANDLER); op_cmp(r, h24);
        if (f_z(r)) { op_lda(r, 0x0000); return; }
      }
    }
    op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);
    op_lda(r, rd_dp(r, 0x08)); op_cmp(r, 0x000C);
    if (f_z(r)) break;
  }
  op_lda(r, 0x0001);
}

/* 0E:A8EE  Pushing: a unit going up/down at a tile pair listed in the
 * level's table (03:F9CA + 7F:6605) starts pushing (secondary handler A993). */
static void start_push(Regs *r) {
  ldx_obj(r);
  lda_f(r, OBJ_STATE); op_and(r, 0x0001);
  if (!f_z(r)) return;
  lda_f(r, OBJ_MOVE); op_and(r, 0xC000);
  if (f_z(r)) return;
  lda_f(r, OBJ_TARGET);
  if (!f_z(r)) {
    op_tax(r);
    lda_f(r, OBJ_HANDLER2); op_cmp(r, 0xA993);
    if (!f_z(r)) return;
  } else {
    static const uint16_t busy[] = { 0xA993, 0xAA7F, 0xAADB };
    group_has(r, busy, 3, 0);
    if (f_z(r)) return;
  }
  ldx_obj(r);                                                   /* A918 */
  lda_f(r, OBJ_X); op_and(r, 0x0007); op_cmp(r, 0x0004);
  if (!f_z(r)) return;
  jsr_keep(r, TILE_ADDR);
  /* the two map tiles must both have attribute bit 9 */
  op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); wr_dp(r, 0x08, r->a);
  uint16_t y = r->y; op_asl(r); op_tay(r); op_lda(r, rd_abs(r, 0xE100, r->y)); op_ldy(r, y);
  op_and(r, 0x0200);
  if (f_z(r)) return;
  op_lda(r, rd_abs(r, 0x0002, r->y)); op_and(r, 0x03FF); wr_dp(r, 0x0A, r->a);
  y = r->y; op_asl(r); op_tay(r); op_lda(r, rd_abs(r, 0xE100, r->y)); op_ldy(r, y);
  op_and(r, 0x0200);
  if (f_z(r)) return;
  /* look the pair up in the level's list of pushable spots (6-byte records) */
  op_lda(r, nat_r16(r->s, 0x7F6605)); op_tax(r);
  for (;;) {
    op_lda(r, rd_long(r, 0x03F9CA, r->x));
    if (f_z(r)) { ldx_obj(r); return; }
    op_cmp(r, rd_dp(r, 0x08));
    if (f_z(r)) {
      op_lda(r, rd_long(r, 0x03F9CC, r->x)); op_cmp(r, rd_dp(r, 0x0A));
      if (f_z(r)) break;
    }
    op_txa(r); op_clc(r); op_adc(r, 0x0006); op_tax(r);
  }
  ldx_obj(r);
  lda_f(r, OBJ_MOVE); op_and(r, 0x3FFF); op_ora(r, 0x0082); sta_f(r, OBJ_MOVE);
  ora_f(r, OBJ_TILE, 0x0020);
  stz_f(r, OBJ_COLLIDE);
  op_lda(r, 0xA993); sta_f(r, OBJ_HANDLER2);
  stz_f(r, OBJ_PARTS);
  op_lda(r, 0x0120); sta_f(r, OBJ_COUNTER);
}

/* 0E:A5DE  (levels $0B-$15) A walking unit lined up with a rope (both map
 * tiles $294/$295) grabs it: secondary handler A703, state 8778. A unit that
 * follows a target only does so when the target is on a rope too. */
static void ropes(Regs *r) {
  op_lda(r, rd_dp(r, DP_LEVEL)); op_cmp(r, 0x0016);
  if (f_c(r)) return;
  op_cmp(r, 0x000B);
  if (!f_c(r)) return;
  ldx_obj(r);
  lda_f(r, OBJ_HANDLER); op_cmp(r, 0xA1F0);
  if (!f_z(r)) return;
  lda_f(r, OBJ_HANDLER2); op_cmp(r, 0xD6C7);
  if (f_z(r)) return;
  lda_f(r, OBJ_STATE); op_and(r, 0x0001);
  if (!f_z(r)) return;
  lda_f(r, OBJ_TARGET);
  if (!f_z(r)) {
    op_tax(r);
    lda_f(r, OBJ_HANDLER2); op_cmp(r, 0xA703);
    if (!f_z(r)) return;
  } else {
    static const uint16_t on_rope[] = { 0xA703 };
    group_has(r, on_rope, 1, 0xA786);
    if (f_z(r)) return;
  }
  ldx_obj(r);                                                   /* A62A */
  lda_f(r, OBJ_TARGET);
  if (!f_z(r)) op_tax(r);
  /* x must be at the tile edge it faces (that of the target, if any) */
  lda_f(r, OBJ_ATTR); op_and(r, 0x4000);
  bool left = !f_z(r);
  ldx_obj(r);
  lda_f(r, OBJ_X); op_and(r, 0x0007); op_cmp(r, left ? 0x0000 : 0x0007);
  if (!f_z(r)) return;
  jsr_keep(r, TILE_ADDR);                                       /* A659 */
  op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF);
  op_cmp(r, 0x0294);
  if (!f_z(r)) { op_cmp(r, 0x0295); if (!f_z(r)) return; }
  /* A66C: both tiles a rope (attribute bit 9) -> grab it, unless pushed
   * back (secondary handler 8E15 / 8E43); facing as its target */
  for (int i = 0; i < 2; i++) {
    if (i) {
      op_lda(r, rd_abs(r, 0x0002, r->y)); op_and(r, 0x03FF);
      op_cmp(r, 0x0294);
      if (!f_z(r)) { op_cmp(r, 0x0295); if (!f_z(r)) return; }
    }
    uint16_t y = r->y; op_asl(r); op_tay(r); op_lda(r, rd_abs(r, 0xE100, r->y)); op_ldy(r, y);
    op_and(r, 0x0200);
    if (f_z(r)) return;
  }
  lda_f(r, OBJ_HANDLER2); op_cmp(r, 0x8E15);                    /* A694 */
  if (f_z(r)) return;
  op_cmp(r, 0x8E43);
  if (f_z(r)) return;
  lda_f(r, OBJ_TARGET);
  if (!f_z(r)) {
    op_tax(r);
    lda_f(r, OBJ_ATTR); op_and(r, 0x4000); wr_dp(r, 0x08, r->a);
    ldx_obj(r);
    lda_f(r, OBJ_ATTR); op_and(r, 0xBFFF); op_ora(r, rd_dp(r, 0x08)); sta_f(r, OBJ_ATTR);
  }
  ora_f(r, OBJ_MOVE, 0x0802);                                   /* A6B7 */
  ora_f(r, OBJ_TILE, 0x0020);
  op_lda(r, 0x0020); sta_f(r, 0x32);
  op_lda(r, 0xA703); sta_f(r, OBJ_HANDLER2);
  op_lda(r, 0x8778); sta_f(r, OBJ_HANDLER);
  op_lda(r, 0x0120); sta_f(r, OBJ_COUNTER);
}

/* 0E:A1F0  Walking unit: animation, decisions, path following, movement,
 * terrain. */
void kaw_unit_walk(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  special_states(r);
  exit_at_marker(r);
  if (!f_z(r)) { leave_to(r, NEXT_VIA_1C); return; }
  drop_finished_target(r);
  stop_waiting(r);
  if (!f_z(r)) { leave_to(r, NEXT_VIA_1C); return; }
  lda_f(r, OBJ_STATE); op_and(r, 0x0001);
  if (!f_z(r)) {
    jsr_keep(r, 0xA257);                               /* follow the waypoint path */
  } else {
    target_point(r);
    vertical_direction(r);
    face_target(r);
  }
  ladders(r);
  if (!f_z(r)) { leave_to(r, NEXT_VIA_1C); return; }
  start_push(r);
  ropes(r);
  jsr_keep(r, 0xAC25);                                 /* velocity */
  jsr_keep(r, 0xAC73);                                 /* terrain */
  jsr_keep(r, 0xAE6D);                                 /* edges and walls */
  ldx_obj(r);
  lda_f(r, OBJ_HANDLER); op_cmp(r, 0xA1F0);                   /* still in this state? */
  if (!f_z(r)) { leave_to(r, NEXT_VIA_1C); return; }
  op_lda(r, rd_dp(r, 0x45)); op_and(r, 0x0100);
  if (!f_z(r)) { leave_to(r, DONE); return; }
  op_lda(r, rd_dp(r, 0x47)); op_and(r, 0x0100);
  if (f_z(r)) { leave_to(r, NEXT_VIA_1C); return; }
  op_lda(r, 0x0002);                                   /* A249 */
  jsr_keep(r, 0xC271);
  if (f_n(r)) { leave_to(r, DONE); return; }
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:B309  Shared tail of several handlers: a unit standing still ($1A = 0,
 * $18 = 0) looks at the map tile ahead of it (left: $BE, right: $C0, from
 * the map word pair at 7E:2400 + row/column); it turns around (0E:B38E)
 * unless that tile is solid ground it can walk on (attribute nonzero, bit 8
 * clear, bit 0 or 2 set). Leaves to 0E:877D. */
void kaw_turn_at_edge(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  lda_f(r, OBJ_VY_FRAC);
  if (f_z(r)) {
    lda_f(r, OBJ_VY);
    if (!f_n(r)) {
      lda_f(r, OBJ_VY);
      if (f_z(r)) {
        wr_abs(r, 0x1C7D, 0, 0);                               /* B31E */
        lda_f(r, OBJ_Y); op_lsr(r); op_lsr(r); op_and(r, 0x00FE); wr_abs(r, 0x1C7E, 0, r->a);
        lda_f(r, OBJ_X); op_lsr(r); op_lsr(r); op_and(r, 0x01FE); op_ora(r, rd_abs(r, 0x1C7D, 0));
        op_clc(r); op_adc(r, 0x23FE); op_tay(r);
        op_lda(r, rd_abs(r, 0x0002, r->y)); wr_dp(r, 0xBE, r->a);
        op_lda(r, rd_abs(r, 0x0004, r->y)); wr_dp(r, 0xC0, r->a);
        lda_f(r, OBJ_ATTR); op_and(r, 0x4000);
        op_lda(r, rd_dp(r, f_z(r) ? 0xBE : 0xC0));             /* the tile it faces */
        op_and(r, 0x03FF); op_asl(r); op_tay(r);
        op_lda(r, rd_abs(r, 0xE100, r->y));
        bool turn = f_z(r);
        if (!turn) { op_and(r, 0x0100); turn = !f_z(r); }
        if (!turn) { op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0005); turn = f_z(r); }
        if (turn) jsr_keep(r, TURN);
      }
    }
  }
  leave_to(r, 0x877D);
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
 * the map word at 7E:2000 + cell). dp $0E = the cell offset. Leaves to 877D. */
void kaw_fly(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  move(r);
  bool gone = true;
  lda_f(r, OBJ_X);
  if (!f_n(r)) {
    op_cmp(r, 0x0800);
    if (!f_c(r)) {
      lda_f(r, OBJ_Y);
      if (!f_n(r)) {
        op_cmp(r, 0x0200);
        if (!f_c(r)) {
          wr_abs(r, 0x1C7D, 0, 0);
          lda_f(r, OBJ_Y); op_lsr(r); op_lsr(r); op_lda(r, (uint16_t)(r->a + 1));
          op_and(r, 0x00FE); wr_abs(r, 0x1C7E, 0, r->a);
          lda_f(r, OBJ_X); op_lsr(r); op_lsr(r); op_lda(r, (uint16_t)(r->a + 1));
          op_and(r, 0x01FE); op_ora(r, rd_abs(r, 0x1C7D, 0));
          op_clc(r);
          wr_dp(r, 0x0E, r->a);
          op_adc(r, 0x2000); op_tay(r);
          op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); op_asl(r); op_tay(r);
          op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0007);
          gone = !f_z(r);
        }
      }
    }
  }
  if (gone) {                                                  /* 8902 */
    op_ldy(r, rd_abs(r, 0x0114, 0));
    jsr_keep(r, 0x8FF9);                                       /* free the object */
  }
  leave_to(r, 0x877D);
}

/* 0E:8A48 (in 0E:890B): it lands on a special tile (attribute bit 11) not
 * yet taken (bit 13 of 7F:670B[map offset], then set): 0E:8ACE; it sticks
 * there ($08 = the map offset, timer 15, animation $09CB / $30 / 10 / 20,
 * handler 0E:8AFE), on the tile's grid (x to 8 + 4, y to 8), $0E = 2. */
static void fall_stick(Regs *r) {
  jsr_keep(r, 0x8ACE);
  op_push16(r, r->x); op_ldx(r, rd_dp(r, 0x0E));
  op_lda(r, rd_long(r, 0x7F670B, r->x)); op_ora(r, 0x2000);
  nat_w16(r->s, (0x7F670B + r->x) & 0xFFFFFF, r->a);
  op_ldx(r, op_pull16(r));
  op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_lda(r, 0x000F); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0x09CB); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0030); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x000A); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0014); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, 0x8AFE); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_and(r, 0xFFF8); op_adc(r, 0x0004); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_and(r, 0xFFF8); wr_f(r, r->x, OBJ_Y, r->a);
  op_lda(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  wr_f(r, r->x, OBJ_ATTR, 0);
}

/* 0E:8A99 (in 0E:890B): it hit something solid: freed, or with bit 9 of
 * its $0E first 0E:8ACE, a sound ($9C), a burst (size 31, 0E:95F3) and
 * three pieces (0E:8EDF) */
static void fall_hit(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0200);
  if (!f_z(r)) {
    jsr_keep(r, 0x8ACE);
    op_lda(r, 0x009C); jsr_keep(r, 0xC005);
    op_lda(r, 0x001F); wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->a);
    jsr_keep(r, 0x95F3);
    jsr_keep(r, 0x8EDF); jsr_keep(r, 0x8EDF); jsr_keep(r, 0x8EDF);
  }
  op_ldy(r, rd_abs(r, 0x0114, 0));
  jsr_keep(r, 0x8FF9);
}

/* 0E:890B  Falling / thrown object (state handler): move; $0E bit 7 = a
 * lifetime in $1E (freed when it runs out); gravity ($18:$1A += $0.28, up to
 * $10 px/frame) unless bit 3; then the map tile it's in decides: solid
 * (attributes 0-2) stops it (bit 0/2: freed, or 0E:95F3 first when bit 9),
 * else it falls on (bit 4) or picks its sprite ($10 = $E0-$E5) from its
 * speed (the falling cases and the bit 9 break never seen in play, forced). */
void kaw_fall(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t to = 0x877D;
  move(r);
  lda_f(r, OBJ_MOVE); op_and(r, 0x0080);
  if (!f_z(r)) {
    lda_f(r, OBJ_COUNTER); op_lda(r, (uint16_t)(r->a - 1));            /* dec a */
    if (f_n(r)) {
      op_ldy(r, rd_abs(r, 0x0114, 0));
      jsr_keep(r, 0x8FF9);                                     /* free */
      goto out;
    }
    sta_f(r, OBJ_COUNTER);
  }
  lda_f(r, OBJ_MOVE); op_and(r, 0x0008);                           /* 8925 */
  if (f_z(r)) {
    lda_f(r, OBJ_VY_FRAC); op_clc(r); op_adc(r, 0x2800); sta_f(r, OBJ_VY_FRAC);
    lda_f(r, OBJ_VY); op_adc(r, 0x0000); op_cmp(r, 0x0010);
    if (!f_z(r)) sta_f(r, OBJ_VY);
  }
  lda_f(r, OBJ_MOVE); op_and(r, 0x0400);                           /* 8940 */
  if (!f_z(r)) { to = 0x877D; goto out; }                     /* (8947: jmp $877d) */
  wr_abs(r, 0x1C7D, 0, 0);
  lda_f(r, OBJ_Y); op_lsr(r); op_lsr(r); op_and(r, 0x00FE); wr_abs(r, 0x1C7E, 0, r->a);
  lda_f(r, OBJ_X); op_lsr(r); op_lsr(r); op_and(r, 0x01FE); op_ora(r, rd_abs(r, 0x1C7D, 0));
  op_clc(r); wr_dp(r, 0x0E, r->a); op_adc(r, 0x2000); op_tay(r);
  wr_dp(r, 0x0C, r->y);
  op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); op_asl(r); op_tay(r);
  lda_f(r, OBJ_MOVE); op_and(r, 0x0040);
  if (!f_z(r)) {                                               /* 8A23: dp $0C = the map address */
    op_ldy(r, rd_dp(r, 0x0C));
    op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); op_asl(r); op_tay(r);
    op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0800);
    if (!f_z(r)) {                                             /* 8A38: a special tile */
      op_push16(r, r->x); op_ldx(r, rd_dp(r, 0x0E));
      op_lda(r, rd_long(r, 0x7F670B, r->x)); op_ldx(r, op_pull16(r));
      op_and(r, 0x2000);
      if (f_z(r)) { fall_stick(r); goto out; }
    }
    op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x000F);     /* 8AF0 */
    if (!f_z(r)) fall_hit(r);                                  /* solid: it breaks or goes */
    to = 0x877D; goto out;
  }
  op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0007);       /* 897C */
  if (!f_z(r)) {
    op_and(r, 0x0005);
    if (f_z(r)) {
      /* step back out of it and stop */
      lda_f(r, OBJ_X_FRAC); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_VX_FRAC)); sta_f(r, OBJ_X_FRAC);
      lda_f(r, OBJ_X); op_sbc(r, rd_f(r, r->x, OBJ_VX)); sta_f(r, OBJ_X);
      stz_f(r, OBJ_VX); stz_f(r, OBJ_VX_FRAC);
      lda_f(r, OBJ_VY);
      if (f_n(r)) { stz_f(r, OBJ_VY); stz_f(r, OBJ_VY_FRAC); }
      to = NEXT_VIA_1C; goto out;
    }
    lda_f(r, OBJ_MOVE); op_and(r, 0x0200);                         /* 89A8 */
    if (!f_z(r)) {                                             /* 89B8 (never seen in play) */
      op_lda(r, 0x001F); wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->a);
      jsr_keep(r, 0x95F3);
    }
    op_ldy(r, rd_abs(r, 0x0114, 0));
    jsr_keep(r, 0x8FF9);                                       /* free */
    goto out;
  }
  lda_f(r, OBJ_MOVE); op_and(r, 0x0010);                           /* 89CB */
  if (!f_z(r)) { to = NEXT_VIA_1C; goto out; }
  lda_f(r, OBJ_VX);
  if (f_z(r)) { op_lda(r, 0x00E5); sta_f(r, OBJ_TILE); to = NEXT_VIA_1C; goto out; }   /* 8A1B */
  lda_f(r, OBJ_VY); op_clc(r); op_adc(r, 0x0001); op_cmp(r, 0x0002);
  if (!f_c(r)) { op_lda(r, 0x00E2); sta_f(r, OBJ_TILE); to = NEXT_VIA_1C; goto out; }  /* 89E4 */
  lda_f(r, OBJ_VY);                                              /* 89EC */
  if (!f_n(r)) {                                                 /* 8A06: falling (never seen in play) */
    op_cmp(r, 0x0002);
    op_lda(r, f_n(r) ? 0x00E3 : 0x00E4); sta_f(r, OBJ_TILE);
    to = NEXT_VIA_1C; goto out;
  }
  op_clc(r); op_adc(r, 0x0002);
  if (!f_n(r)) { op_lda(r, 0x00E1); sta_f(r, OBJ_TILE); to = NEXT_VIA_1C; goto out; }  /* 89FE */
  op_lda(r, 0x00E0); sta_f(r, OBJ_TILE);
  to = NEXT_VIA_1C;
out:
  leave_to(r, to);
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

/* 0E:A993 (secondary handler, X = the unit; set by start_push above): a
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

/* 0E:A703 (secondary handler, X = the unit; set by ropes() above): a unit
 * at a rope waits, halted, for its troop, as at a pipe (kaw_pipe_wait): then
 * it climbs (state handler 0E:A786, x on the tile's edge, its direction
 * from its facing, 0E:A8DB: $0A = 2 facing left, else 3) and the troop's
 * next unit, if one stands at its place, waits the same way, facing as it */
void kaw_rope_wait(Snes *s) {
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

/* 0E:A82E (X = the unit, on a tile corner): a rope's corner tile under it
 * ($2B8, $2BD to its right, $304 below, $307 below right) turns it: its new
 * direction ($0A) from 0E:A889 by the corner and its old direction */
static void rope_turn(Regs *r) {
  jsr_keep(r, TILE_ADDR);
  static const struct { uint16_t off, tile, idx; } c[4] = {
    { 0x0000, 0x02B8, 0x00 }, { 0x0002, 0x02BD, 0x08 }, { 0x0200, 0x0304, 0x10 }, { 0x0202, 0x0307, 0x18 },
  };
  int i;
  for (i = 0; i < 4; i++) {
    op_lda(r, rd_abs(r, c[i].off, r->y)); op_and(r, 0x43FF); op_cmp(r, c[i].tile);
    if (f_z(r)) break;
  }
  if (i == 4) return;
  op_lda(r, c[i].idx);                                        /* A876 */
  op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_GOAL_X)); op_adc(r, rd_f(r, r->x, OBJ_GOAL_X));
  op_tax(r);
  op_lda(r, rd_long(r, 0x0EA889, r->x)); wr_dp(r, 0x08, r->a);
  ldx_obj(r);
  op_lda(r, rd_dp(r, 0x08)); sta_f(r, 0x0A);
}

/* 0E:A7A0: a rope's end: tiles $296 / $295 (with bits $4000) under it ->
 * walking again (0E:A1F0) facing right, x speed -1 + $6E2B (fraction), not
 * waiting, $32 = $30, no secondary handler, $0A and $2E cleared; tiles
 * $295 / $296 (0E:A7EE) -> the same facing left, x speed 0 + $91D5 */
static void rope_end(Regs *r) {
  ldx_obj(r);
  jsr_keep(r, TILE_ADDR);
  op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x43FF); op_cmp(r, 0x4296);
  if (f_z(r)) {
    op_lda(r, rd_abs(r, 0x0002, r->y)); op_and(r, 0x43FF); op_cmp(r, 0x4295);
  }
  if (!f_z(r)) {
    op_cmp(r, 0x0295);                                        /* A7EE (A as left by the test above) */
    if (!f_z(r)) return;
    op_lda(r, rd_abs(r, 0x0002, r->y)); op_and(r, 0x43FF); op_cmp(r, 0x0296);
    if (!f_z(r)) return;
    op_lda(r, 0xA1F0); sta_f(r, OBJ_HANDLER);
    ora_f(r, OBJ_ATTR, 0x4000);
    and_f(r, OBJ_MOVE, 0xF7FD);
    and_f(r, OBJ_TILE, 0xFFDF);
    op_lda(r, 0x0030); sta_f(r, OBJ_DRAW);
    op_lda(r, 0x877D); sta_f(r, OBJ_HANDLER2);
    op_lda(r, 0x91D5); sta_f(r, OBJ_VX_FRAC);
    stz_f(r, OBJ_VX);
    stz_f(r, 0x0A);
    stz_f(r, 0x2E);
    return;
  }
  op_lda(r, 0xA1F0); sta_f(r, OBJ_HANDLER);
  and_f(r, OBJ_ATTR, 0xBFFF);
  and_f(r, OBJ_MOVE, 0xF7FD);
  and_f(r, OBJ_TILE, 0xFFDF);
  op_lda(r, 0x0030); sta_f(r, OBJ_DRAW);
  op_lda(r, 0x877D); sta_f(r, OBJ_HANDLER2);
  op_lda(r, 0x6E2B); sta_f(r, OBJ_VX_FRAC);
  op_lda(r, 0xFFFF); sta_f(r, OBJ_VX);
  stz_f(r, 0x0A);
  stz_f(r, 0x2E);
}

/* 0E:A786 (state handler, X = the unit): climbing a rope: 4 pixels a frame
 * in its direction ($0A, 0E:A8A9: up, down, right, left from 0E:A8CB); on a
 * tile corner, the corner tiles turn it (rope_turn) and the rope's end
 * lets it walk off (rope_end) */
void kaw_rope_climb(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  lda_f(r, 0x0A); op_asl(r); op_asl(r); op_tax(r);           /* A8A9 */
  op_lda(r, rd_long(r, 0x0EA8CB, r->x)); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_long(r, 0x0EA8CD, r->x)); wr_dp(r, 0x47, r->a);
  ldx_obj(r);
  lda_f(r, OBJ_X); op_clc(r); op_adc(r, rd_dp(r, 0x45)); sta_f(r, OBJ_X);
  lda_f(r, OBJ_Y); op_clc(r); op_adc(r, rd_dp(r, 0x47)); sta_f(r, OBJ_Y);
  lda_f(r, OBJ_X); op_and(r, 0x0007);
  if (f_z(r)) {
    lda_f(r, OBJ_Y); op_and(r, 0x0007);
    if (f_z(r)) {
      rope_turn(r);
      rope_end(r);
    }
  }
  leave_to(r, 0x877D);
}
