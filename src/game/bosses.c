/*
 * The bosses' levels (bank 0E, 0E:F05A..0E:FFC0), translated: what all the
 * bosses share (their parts placed, their scripts), level 4's boss and its
 * critters (unit type $0A, kind 3, a dozen or more roaming the ground),
 * level 11's Steam Hammer, level 21's boss.
 *
 * Both bosses are chains of objects (the first at 7E:095B, each part's $08
 * the one before); 7E:0773..0785 hold their parts (absolute words in bank
 * 7E), 7E:078F their state bits. Handlers run with X = the object (dp $59),
 * DB = $7E, M=0 X=0, and leave by 0E:877D (next object) or 0E:8778 (the
 * secondary handler first); registered with snes_set_native_jump. The
 * handlers are plain C on the objects' fields (A, X, Y and the flags are
 * dead where they leave); the routines called with jsr, whose callers may
 * read the registers they leave, are translated literally (kaw_util.h).
 */
#include "kaw_util.h"

#define NEXT        0x877D
#define NEXT_VIA_1C 0x8778

static void leave_to(Regs *r, uint16_t pc) { regs_leave(r); jump_to(r->s, 0x0E0000 | pc); }

/* dec $off,x (N, Z from the result) */
static uint16_t dec_f(Regs *r, uint16_t off) {
  uint16_t v = (uint16_t)(rd_f(r, r->x, off) - 1);
  wr_f(r, r->x, off, v);
  nat_nz16(r->s, v);
  return v;
}
static uint16_t part(Regs *r, uint16_t slot) { return op_ldx(r, rd_abs(r, slot, 0)); }   /* ldx $07xx */

/* 0E:F30B: the current object ($59) to the position of object X (subpixels
 * 0); A = y, X = $59 */
static void to_position_of(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a); wr_f(r, r->x, 0x02, 0);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a); wr_f(r, r->x, 0x06, 0);
}
void kaw_to_position_of(Snes *s) { Regs rr = regs_enter(s), *r = &rr; to_position_of(r); regs_leave(r); nat_rts(s); }

static void inc_f(Regs *r, uint16_t off) {                   /* inc $off,x */
  uint16_t v = (uint16_t)(rd_f(r, r->x, off) + 1);
  wr_f(r, r->x, off, v); nat_nz16(r->s, v);
}

/* ---- clean C (docs/TRANSLATION.md, "Clean subsystems"): the handlers end
 * at 0E:877D or 0E:8778, where A, X, Y and the flags are dead
 * (SNES_NATIVE_AXY_DEAD); a call sets only what the callee reads
 * (liveness.py: X = the object for 0E:F05A, 8D29, E213, F2F3, F58C, F625,
 * FF43, A too for the sound 0E:C005, Y too for 0E:8FF9; 0E:AC25, AC73,
 * AE6D, F158, FECE, FB47, F7F0 and the random 0E:9379 read none). ---- */
static uint16_t ram(Snes *s, uint16_t a) { return nat_r16(s, ((uint32_t)s->cpu.db << 16) | a); }
static void ram_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, ((uint32_t)s->cpu.db << 16) | a, v); }
static void next(Snes *s) { jump_to(s, 0x0E877D); }
static void next_via_1c(Snes *s) { jump_to(s, 0x0E8778); }
static void call(Snes *s, uint16_t addr, uint16_t x) { s->cpu.x = x; nat_call_near(s, addr); }
static void sound(Snes *s, uint16_t x, uint16_t id) { s->cpu.a = id; call(s, 0xC005, x); }
static uint16_t random16(Snes *s) { nat_call_near(s, 0x9379); return s->cpu.a; }
/* dec $1E,x: the object's timer, the new value */
static uint16_t count_down(Snes *s, uint16_t o) {
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  return t;
}
/* jsr $ac25 ; jsr $ac73 ; jsr $ae6d: move (speed, terrain, edges) */
static void move_obj(Snes *s) { nat_call_near(s, 0xAC25); nat_call_near(s, 0xAC73); nat_call_near(s, 0xAE6D); }
/* 0E:F30B on memory: the current object (dp $59) to the position of
 * object `of` (subpixels 0; dp $08 / $0A = it); returns the current object */
static uint16_t follow(Snes *s, uint16_t of) {
  dp_set(s, 0x08, obj_get(s, of, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, of, OBJ_Y));
  uint16_t me = dp_get(s, 0x59);
  obj_set(s, me, OBJ_X, dp_get(s, 0x08)); obj_set(s, me, OBJ_X_FRAC, 0);
  obj_set(s, me, OBJ_Y, dp_get(s, 0x0A)); obj_set(s, me, OBJ_Y_FRAC, 0);
  return me;
}
/* the object freed (0E:8FF9; Y = its list index, DB $0114) */
static void free_obj(Snes *s, uint16_t o) { s->cpu.y = ram(s, 0x0114); call(s, 0x8FF9, o); }

/* ---- all the bosses ---- */

/* 0E:FC6C (handler of the bosses' controller object): every part (the list
 * at 7E:0771, its length 7E:078D) at the head's position (the first) plus
 * its offset ($0A, $0C), facing the way the part before it ($08) faces */
void kaw_boss_parts(Snes *s) {
  uint16_t head = ram(s, 0x0771);
  dp_set(s, 0x45, obj_get(s, head, OBJ_X));
  dp_set(s, 0x47, obj_get(s, head, OBJ_Y));
  uint16_t y = 2;
  do {
    uint16_t p = ram(s, (uint16_t)(0x0771 + y));
    obj_set(s, p, OBJ_X, (uint16_t)(obj_get(s, p, OBJ_GOAL_X) + dp_get(s, 0x45)));
    obj_set(s, p, OBJ_Y, (uint16_t)(obj_get(s, p, OBJ_GOAL_Y) + dp_get(s, 0x47)));
    uint16_t before = obj_get(s, p, OBJ_TARGET);
    if (before != 0 && !(before & 0x8000)) {
      dp_set(s, 0x08, obj_get(s, before, OBJ_ATTR) & 0x4000);
      obj_set(s, p, OBJ_ATTR, (obj_get(s, p, OBJ_ATTR) & 0xBFFF) | dp_get(s, 0x08));
    }
    y += 2;
  } while (y != ram(s, 0x078D));
  next_via_1c(s);
}

/* 0E:F05A (jsr, X = a boss's head): its script. When the head's timer
 * ($1E) runs out, the next step (7E:0791 += 7E:0795; table 0E:F0D9; a 0
 * entry: back to 7E:0793) through the boss's step reader (7E:0797: 0E:F086
 * / F09B: a time and an action; 0E:F0B0: also an offset for $0A, $0C); the
 * action runs and returns for it (0E:F141: none). */
void kaw_boss_script(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (!(dec_f(r, 0x1E) & 0x8000)) { op_ldx(r, rd_dp(r, 0x59)); regs_leave(r); nat_rts(s); return; }
  op_lda(r, rd_abs(r, 0x0791, 0)); op_clc(r); op_adc(r, rd_abs(r, 0x0795, 0)); wr_abs(r, 0x0791, 0, r->a);
  op_tax(r);
  op_lda(r, rd_long(r, 0x0EF0D9, r->x));
  if (f_z(r)) { op_lda(r, rd_abs(r, 0x0793, 0)); wr_abs(r, 0x0791, 0, r->a); op_tax(r); }
  op_lda(r, rd_abs(r, 0x0797, 0)); wr_dp(r, 0xE0, r->a);
  uint16_t reader = r->a;
  if (reader != 0xF086 && reader != 0xF09B && reader != 0xF0B0) { leave_to(r, reader); return; }
  op_lda(r, rd_long(r, 0x0EF0D9, r->x)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_long(r, 0x0EF0DB, r->x)); wr_dp(r, 0xE0, r->a);
  if (reader == 0xF0B0) {
    op_lda(r, rd_long(r, 0x0EF0DD, r->x)); wr_dp(r, 0x0C, r->a);
    op_lda(r, rd_long(r, 0x0EF0DF, r->x)); wr_dp(r, 0x0E, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_COUNTER, r->a);
  if (reader == 0xF0B0) {
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_GOAL_X, r->a);
    op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));                                 /* F07E */
  uint16_t action = rd_dp(r, 0xE0);
  if (action == 0xF141) { op_ldx(r, rd_dp(r, 0x59)); regs_leave(r); nat_rts(s); return; }   /* jmp $f083 */
  leave_to(r, action);
}

/* 0E:F16B (jsr, X = a part): its sprite attributes: palette 6 */
static void part_palette(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); op_ora(r, 0x0C00); wr_f(r, r->x, OBJ_ATTR, r->a);
}
void kaw_part_palette(Snes *s) { Regs rr = regs_enter(s), *r = &rr; part_palette(r); regs_leave(r); nat_rts(s); }
static void parts_palette(Snes *s, const uint16_t *slots, int n) {
  Regs rr = regs_enter(s), *r = &rr;
  for (int i = 0; i < n; i++) { part(r, slots[i]); part_palette(r); }
  regs_leave(r); nat_rts(s);
}
/* 0E:F158 / 0E:FECE: that for level 4's three parts / level 21's seven */
void kaw_boss4_palette(Snes *s) { static const uint16_t p[] = { 0x0775, 0x0779, 0x077B }; parts_palette(s, p, 3); }
void kaw_boss21_palette(Snes *s) {
  static const uint16_t p[] = { 0x0775, 0x0777, 0x0779, 0x077B, 0x077D, 0x077F, 0x0781 };
  parts_palette(s, p, 7);
}

/* ---- level 4: the boss ---- */

/* 0E:F176: past x $258 the script loops from its start (7E:0793 = 0;
 * past $39C from $56: never seen) */
static void boss4_bounds(Snes *s) {
  uint16_t x = obj_get(s, dp_get(s, 0x59), OBJ_X);
  if (x >= 0x039C) ram_set(s, 0x0793, 0x0056);
  else if (x < 0x0258) ram_set(s, 0x0793, 0);
}

/* 0E:F144: level 4's boss head each frame: its script, its parts' palette,
 * it moves (0E:AC25, 0E:AC73), the script's bounds */
void kaw_boss4(Snes *s) {
  call(s, 0xF05A, s->cpu.x);
  nat_call_near(s, 0xF158);
  nat_call_near(s, 0xAC25); nat_call_near(s, 0xAC73);
  boss4_bounds(s);
  next(s);
}

/* ---- level 4: the critters ---- */

/* 0E:F481: a critter roams: when its timer ($1E) runs out, one of four moves
 * at random (table 0E:F4A6): sit (0E:F4AE, parts $1D16), run left
 * (0E:F4C7) or right (0E:F4F1), or stand (0E:F518); then it moves. */
void kaw_critter_roam(Snes *s) {
  if (count_down(s, s->cpu.x) & 0x8000) {
    random16(s);
    s->mdr = 0x0E;
    uint16_t act = nat_r16(s, 0x0EF4A6 + ((dp_get(s, 0xAC) & 3) << 1));
    dp_set(s, 0xE0, act);
    uint16_t o = dp_get(s, 0x59);
    switch (act) {
      case 0xF4AE:                                            /* sit */
        obj_set(s, o, OBJ_COUNTER, 0x0030);
        obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0002);
        obj_set(s, o, OBJ_PARTS, 0x1D16);
        obj_set(s, o, OBJ_ANIM_STEP, 0x0002);
        break;
      case 0xF4C7:                                            /* run left */
      case 0xF4F1:                                            /* run right */
        obj_set(s, o, OBJ_COUNTER, 0x0028);
        obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0xFFFD);
        if (act == 0xF4C7) {
          obj_set(s, o, OBJ_VX_FRAC, 0x6E2B);
          obj_set(s, o, OBJ_VX, 0xFFFF);
          obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) & 0xBFFF);
        } else {
          obj_set(s, o, OBJ_VX_FRAC, 0x91D5);
          obj_set(s, o, OBJ_VX, 0);
          obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) | 0x4000);
        }
        obj_set(s, o, OBJ_PARTS, 0x1CB0);
        obj_set(s, o, OBJ_ANIM_STEP, 0x0004);
        break;
      case 0xF518:                                            /* stand */
        obj_set(s, o, OBJ_COUNTER, 0x0018);
        obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0002);
        obj_set(s, o, OBJ_PARTS, 0x1CB0);
        obj_set(s, o, OBJ_ANIM_STEP, 0);
        break;
      default:                                                /* jmp ($00e0) (not in the table) */
        s->cpu.a = act; s->cpu.x = o;
        jump_to(s, 0x0E0000 | act);
        return;
    }
  }
  move_obj(s);                                                /* F49A */
  next(s);
}

/* the troop of unit type `type` (00:0729 + type, DB-relative) has no
 * units left: the leader (dp $FC) becomes the special object (dp $E4) */
static void troop_gone_check(Snes *s, uint16_t type) {
  if (nat_r16(s, (((uint32_t)s->cpu.db << 16) + 0x0729 + type) & 0xFFFFFF) == 0)
    dp_set(s, DP_LEADER, dp_get(s, DP_SPECIAL_OBJ));
}

/* 0E:F37B: a unit level 4's boss part has hold of ($08 = the part, pair
 * 0E:CE34) follows it (0E:F30B); when the part's parts list is $1F11 the
 * unit is carried off (handler 0E:F3B3, $38 frames, $08 = the part at
 * $0775). If its troop ($0729 + its whole $20) is empty, the leader goes
 * (0E:F3AC) */
void kaw_boss4_held(Snes *s) {
  uint16_t holder = obj_get(s, s->cpu.x, OBJ_TARGET);
  if (obj_get(s, holder, OBJ_PARTS) == 0x1F11) {             /* F398: carried off */
    uint16_t o = dp_get(s, 0x59);
    obj_set(s, o, OBJ_HANDLER, 0xF3B3);
    obj_set(s, o, OBJ_COUNTER, 0x0038);
    obj_set(s, o, OBJ_TARGET, ram(s, 0x0775));
    next(s);
    return;
  }
  uint16_t o = follow(s, holder);
  troop_gone_check(s, obj_get(s, o, OBJ_UNIT));
  next(s);
}

/* 0E:F3B3: a unit carried by level 4's boss: its type's picture (7E:F2A0),
 * 8 pixels below its carrier ($08) for its timer, its troop checked as
 * above; then (0E:F3E4) eaten: type 6 dies (0E:9FD8), any other is freed */
void kaw_boss4_carried(Snes *s) {
  uint16_t o = s->cpu.x;
  if (count_down(s, o) & 0x8000) {                            /* F3E4 */
    o = dp_get(s, 0x59);
    if ((obj_get(s, o, OBJ_UNIT) & 0x00FF) == 0x0006) call(s, 0x9FD8, o);
    else free_obj(s, o);
    next(s);
    return;
  }
  obj_set(s, o, OBJ_PARTS, long_get(s, 0x7EF2A0, obj_get(s, o, OBJ_UNIT) & 0x00FF));
  obj_set(s, o, OBJ_ANIM_STEP, 0);
  uint16_t me = follow(s, obj_get(s, o, OBJ_TARGET));
  obj_set(s, me, OBJ_Y, (uint16_t)(dp_get(s, 0x0A) + 8));
  troop_gone_check(s, obj_get(s, me, OBJ_UNIT) & 0x00FF);
  next(s);
}

/* 0E:F406: a critter a boss part has hold of ($08 = the part, pair 0E:CE6F)
 * follows it; when the part's parts list is $1F11 the critter is carried
 * off (handler 0E:F440, $38 frames, $08 = the part at $0775); else it
 * moves to the part (0E:F30B, which leaves X = the critter), and when the
 * critter's own parts list is $1EA2 (0E:F41D, never seen in play, forced)
 * its handler becomes 0E:F481, counter 0. */
void kaw_critter_held(Snes *s) {
  uint16_t holder = obj_get(s, s->cpu.x, OBJ_TARGET);
  if (obj_get(s, holder, OBJ_PARTS) == 0x1F11) {             /* F42C: carried off */
    uint16_t o = dp_get(s, 0x59);
    obj_set(s, o, OBJ_HANDLER, 0xF440);
    obj_set(s, o, OBJ_COUNTER, 0x0038);
    obj_set(s, o, OBJ_TARGET, ram(s, 0x0775));
    next(s);
    return;
  }
  uint16_t o = follow(s, holder);
  if (obj_get(s, o, OBJ_PARTS) == 0x1EA2) {                   /* F41D (never seen in play, forced) */
    obj_set(s, o, OBJ_HANDLER, 0xF481);
    obj_set(s, o, OBJ_COUNTER, 0);
  }
  next(s);
}

/* 0E:F440: a critter carried: 8 pixels below its carrier ($08) for its
 * timer (parts $0E8B at 16 left), then dropped: speed 2 right, -1 up,
 * parts $1D60, handler 0E:F52E */
void kaw_critter_carried(Snes *s) {
  uint16_t o = s->cpu.x, t = count_down(s, o);
  if (!(t & 0x8000)) {
    if (t == 0x0010) obj_set(s, o, OBJ_PARTS, 0x0E8B);
    uint16_t me = follow(s, obj_get(s, o, OBJ_TARGET));        /* F450 */
    obj_set(s, me, OBJ_Y, (uint16_t)(dp_get(s, 0x0A) + 8));
    next(s);
    return;
  }
  o = dp_get(s, 0x59);                                        /* F45F: dropped */
  obj_set(s, o, OBJ_VX, 0x0002); obj_set(s, o, OBJ_VX_FRAC, 0);
  obj_set(s, o, OBJ_VY, 0xFFFF); obj_set(s, o, OBJ_VY_FRAC, 0);
  obj_set(s, o, OBJ_PARTS, 0x1D60);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_HANDLER, 0xF52E);
  next(s);
}

/* 0E:F52E: a dropped critter falls (0E:8D29, gravity $2800 a frame up to
 * 16) until the tile under it has an attribute in bits 0-2: then it's gone
 * (0E:8FF9) */
void kaw_critter_fall(Snes *s) {
  uint16_t o = s->cpu.x;
  call(s, 0x8D29, o);                                         /* (keeps X) */
  uint32_t v = ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC)) + 0x2800;
  obj_set(s, o, OBJ_VY_FRAC, (uint16_t)v);
  if ((uint16_t)(v >> 16) != 0x0010) obj_set(s, o, OBJ_VY, (uint16_t)(v >> 16));
  nat_call_near(s, 0xE213);                                   /* F545: Y = the map address under it */
  uint16_t tile = ram(s, s->cpu.y) & 0x03FF;
  if (ram(s, (uint16_t)(W_TILE_ATTR + tile * 2)) & 0x0007) free_obj(s, dp_get(s, 0x59));
  next(s);
}

/* 0E:F58C: a critter is hit (pair 0E:CEC8, 0E:F563): handler 0E:F5A7,
 * parts $1D54, drawing $20, animation stopped, $14 frames */
void kaw_critter_hit(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0xF5A7); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x1D54); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  wr_f(r, r->x, OBJ_ANIM_STEP, 0); wr_f(r, r->x, OBJ_ANIM_PERIOD, 0); wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, 0x0014); wr_f(r, r->x, OBJ_COUNTER, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:F563: a critter knocked down (pair 0E:CF02) moves for its timer; then
 * a puff (0E:F2F3 at 3, 4), it's hit (0E:F58C) and a sound ($24) */
void kaw_critter_knocked(Snes *s) {
  uint16_t o = s->cpu.x;
  if (!(count_down(s, o) & 0x8000)) {
    move_obj(s);                                              /* F580 */
    next(s);
    return;
  }
  dp_set(s, 0x08, 0x0003);
  dp_set(s, 0x0A, 0x0004);
  call(s, 0xF2F3, o);                                         /* a puff (keeps X) */
  call(s, 0xF58C, o);                                         /* it's hit */
  sound(s, o, 0x0024);
  next(s);
}

/* 0E:F5A7: a hit critter is gone (0E:8FF9) when its timer runs out */
void kaw_critter_gone(Snes *s) {
  uint16_t o = s->cpu.x;
  if (count_down(s, o) & 0x8000) free_obj(s, o);
  next(s);
}

/* 0E:F5B4: the boss part that caught a critter (pair 0E:CE6F), when its
 * timer runs out: the part at $077B gets parts $1F11 (the held critter is
 * carried off, 0E:F406) and stops, $0779 parts $1ED2, $0775 animates
 * (step $20) with handler 0E:F5E2 for $40 frames */
void kaw_boss4_catch(Snes *s) {
  if (count_down(s, s->cpu.x) & 0x8000) {
    uint16_t p = ram(s, 0x077B);
    obj_set(s, p, OBJ_PARTS, 0x1F11);
    obj_set(s, p, OBJ_HANDLER, 0x877D);
    obj_set(s, ram(s, 0x0779), OBJ_PARTS, 0x1ED2);
    p = ram(s, 0x0775);
    obj_set(s, p, OBJ_ANIM_STEP, 0x0020);
    obj_set(s, p, OBJ_HANDLER, 0xF5E2);
    obj_set(s, p, OBJ_COUNTER, 0x0040);
  }
  next(s);
}

/* 0E:F5E2: the part at $0775 eats: at 8 frames left a puff (0E:F625) and a
 * sound ($22); at the end it stops (parts $1DF0), and unless $0779's parts
 * are $1EA2 the parts at $0779 and $077B go back ($1E72, $1EE7) */
void kaw_boss4_eat(Snes *s) {
  uint16_t o = s->cpu.x, t = count_down(s, o);
  if (!(t & 0x8000)) {
    if (t == 0x0008) {                                        /* F614 */
      call(s, 0xF625, o);                                     /* a puff and a spark (keeps X) */
      sound(s, o, 0x0022);
    }
    next(s);
    return;
  }
  uint16_t p = ram(s, 0x0775);
  obj_set(s, p, OBJ_HANDLER, 0x877D);
  obj_set(s, p, OBJ_PARTS, 0x1DF0);
  obj_set(s, p, OBJ_ANIM_STEP, 0);
  p = ram(s, 0x0779);
  if (obj_get(s, p, OBJ_PARTS) != 0x1EA2) {
    obj_set(s, p, OBJ_PARTS, 0x1E72);                         /* F604 */
    obj_set(s, ram(s, 0x077B), OBJ_PARTS, 0x1EE7);
  }
  next(s);
}

/* ---- level 11: the Steam Hammer ---- */

/* 0E:F652: the Steam Hammer's head each frame: 0E:F05A, its parts' sprite
 * attributes (0E:F66F: $0800 for $0773, $0775, $0777, $0785; $0C00 for
 * $0779, $077B), 0E:8D29; with none of state bits $043E left (7E:078F), the
 * level is won (7F:6465 = 2) */
void kaw_hammer(Snes *s) {
  call(s, 0xF05A, s->cpu.x);
  static const uint16_t slots[6] = { 0x0773, 0x0775, 0x0777, 0x0785, 0x0779, 0x077B };
  for (int i = 0; i < 6; i++) obj_set(s, ram(s, slots[i]), OBJ_ATTR, i < 4 ? 0x0800 : 0x0C00);
  call(s, 0x8D29, dp_get(s, 0x59));
  if (!(ram(s, 0x078F) & 0x043E)) nat_w16(s, 0x7F6465, 0x0002);
  next_via_1c(s);
}

/* 0E:F75F / 0E:F79A: a Steam Hammer part facing left / right: every $80
 * frames, unless bit 4 of $078F is set (always, in play), it fires a spark
 * (0E:FB47) 12 pixels that way and 4 down, moving 3 (-4) and -1 a frame
 * (0E:F77A / 0E:F7B5, forced) */
static void hammer_side(Snes *s, bool right) {
  uint16_t o = s->cpu.x, a = obj_get(s, o, OBJ_ATTR);
  obj_set(s, o, OBJ_ATTR, right ? (a | 0x4000) : (a & 0xBFFF));
  if (count_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_COUNTER, 0x0080);
    if (!(ram(s, 0x078F) & 0x0010)) {                         /* F77A / F7B5 (never seen in play, forced) */
      uint16_t x = obj_get(s, o, OBJ_X);
      dp_set(s, 0x45, (uint16_t)(right ? x + 12 : x - 12));
      dp_set(s, 0x47, (uint16_t)(obj_get(s, o, OBJ_Y) + 4));
      dp_set(s, 0x08, right ? 0x0003 : 0xFFFC);
      dp_set(s, 0x0A, 0xFFFF);
      nat_call_near(s, 0xFB47);                               /* a spark, that way */
    }
  }
  next(s);
}
void kaw_hammer_left(Snes *s) { hammer_side(s, false); }
void kaw_hammer_right(Snes *s) { hammer_side(s, true); }

/* 0E:F80C / 0E:F834 / 0E:F842: a Steam Hammer part going up and down: up
 * one pixel a frame over 32 frames ($0C = -20 - n), a wait of 32, then down
 * 8 a frame ($0C = -52 + n) */
void kaw_hammer_rise(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t n = (uint16_t)((obj_get(s, o, OBJ_COUNTER) + 1) & 0x001F);
  obj_set(s, o, OBJ_COUNTER, n);
  obj_set(s, o, OBJ_GOAL_Y, (uint16_t)(0xFFEC - n));
  if (n == 0x001F) {
    obj_set(s, o, OBJ_COUNTER, 0x0020);
    obj_set(s, o, OBJ_HANDLER, 0xF834);
  }
  next_via_1c(s);
}
void kaw_hammer_top(Snes *s) {
  uint16_t o = s->cpu.x;
  if (count_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xF842);
    obj_set(s, o, OBJ_COUNTER, 0);
  }
  next_via_1c(s);
}
void kaw_hammer_drop(Snes *s) {
  uint16_t o = s->cpu.x;
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) + 8);
  obj_set(s, o, OBJ_COUNTER, n);
  obj_set(s, o, OBJ_GOAL_Y, (uint16_t)(0xFFCC + n));
  if (n == 0x0020) {
    obj_set(s, o, OBJ_COUNTER, 0);
    obj_set(s, o, OBJ_HANDLER, 0xF80C);
  }
  next_via_1c(s);
}

/* 0E:F866: every 16 frames a puff of steam (0E:F2F3 at 4, -8) and a sound
 * ($22) */
void kaw_hammer_steam(Snes *s) {
  uint16_t o = s->cpu.x;
  if (count_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_COUNTER, 0x0010);
    dp_set(s, 0x08, 0x0004);
    dp_set(s, 0x0A, 0xFFF8);
    call(s, 0xF2F3, o);                                       /* (keeps X) */
    sound(s, o, 0x0022);
  }
  next_via_1c(s);
}

/* 0E:FAEB: every 128 frames (at 12) a spark (0E:FB47 at +32, +6, speed 6,
 * -2..1) */
void kaw_hammer_spark(Snes *s) {
  uint16_t o = s->cpu.x;
  if ((count_down(s, o) & 0x007F) == 0x000C) {
    dp_set(s, 0x45, (uint16_t)(obj_get(s, o, OBJ_X) + 0x20));
    dp_set(s, 0x47, (uint16_t)(obj_get(s, o, OBJ_Y) + 6));
    dp_set(s, 0x08, 0x0006);
    dp_set(s, 0x0A, (uint16_t)((random16(s) & 3) - 2));
    nat_call_near(s, 0xFB47);
  }
  next(s);
}

/* 0E:FB20: a Steam Hammer part that was hit (0E:CEDD gives it this
 * handler, once): a spark (0E:FB47) at -20, -8 moving (4, 2), then it does
 * nothing more (handler 0E:877D) */
void kaw_hammer_hit(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, (uint16_t)(obj_get(s, o, OBJ_X) - 0x14));
  dp_set(s, 0x47, (uint16_t)(obj_get(s, o, OBJ_Y) - 8));
  dp_set(s, 0x08, 0x0004);
  dp_set(s, 0x0A, 0x0002);
  nat_call_near(s, 0xFB47);
  obj_set(s, dp_get(s, 0x59), OBJ_HANDLER, 0x877D);
  next(s);
}

/* 0E:F7D5: every $200 frames, something spawned at the part's position
 * (0E:F7F0) */
void kaw_hammer_spawner(Snes *s) {
  uint16_t o = s->cpu.x;
  if (count_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_COUNTER, 0x0200);
    dp_set(s, 0x08, obj_get(s, o, OBJ_X));
    dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
    dp_set(s, 0x49, 0);
    dp_set(s, 0x0C, 0);
    nat_call_near(s, 0xF7F0);
  }
  next_via_1c(s);
}

/* ---- level 21: the boss ---- */

/* 0E:FE3B: level 21's boss head each frame: its script, its parts'
 * palette, homing in (0E:FF43); with none of state bits $0F left (7E:078F)
 * the level is won (7F:6465 = 2) */
void kaw_boss21(Snes *s) {
  call(s, 0xF05A, s->cpu.x);
  nat_call_near(s, 0xFECE);
  call(s, 0xFF43, dp_get(s, 0x59));
  if (!(ram(s, 0x078F) & 0x000F)) nat_w16(s, 0x7F6465, 0x0002);
  next(s);
}

/* 0E:FEF9: a part that fires: parts $2913 at $38 frames left, $28F5 at 8;
 * every $40 frames a shot (0E:FB47 at +8, +10; speed -4..3, 3) */
void kaw_boss21_gun(Snes *s) {
  uint16_t o = s->cpu.x, t = count_down(s, o);
  if (t == 0x0038) obj_set(s, o, OBJ_PARTS, 0x2913);
  if (t == 0x0008) obj_set(s, o, OBJ_PARTS, 0x28F5);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_COUNTER, 0x0040);
    dp_set(s, 0x45, (uint16_t)(obj_get(s, o, OBJ_X) + 8));
    dp_set(s, 0x47, (uint16_t)(obj_get(s, o, OBJ_Y) + 10));
    dp_set(s, 0x08, (uint16_t)((random16(s) & 7) - 4));
    dp_set(s, 0x0A, 0x0003);
    nat_call_near(s, 0xFB47);
  }
  next(s);
}

/* 0E:FF43 (jsr, X = an object): it homes in on ($0A, $0C): each speed
 * ($14, $18) one nearer that way, within -3..3, and it moves */
void kaw_home_in(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_X)); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_Y)); wr_dp(r, 0x47, r->a);
  static const uint16_t pos[2] = { 0x00, 0x04 }, spd[2] = { 0x14, 0x18 }, to[2] = { 0x45, 0x47 };
  for (int i = 0; i < 2; i++) {
    op_lda(r, rd_f(r, r->x, pos[i])); op_cmp(r, rd_dp(r, to[i]));
    if (!f_c(r)) {
      op_lda(r, rd_f(r, r->x, spd[i])); op_cmp(r, 0x0003);
      if (!f_z(r)) inc_f(r, spd[i]);
    } else {
      op_lda(r, rd_f(r, r->x, spd[i])); op_cmp(r, 0xFFFD);
      if (!f_z(r)) dec_f(r, spd[i]);
    }
  }
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VX)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VY)); wr_f(r, r->x, OBJ_Y, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:FF90: a 16-step cycle ($1E): two values from tables 0E:FFC2 / 0E:FFCA
 * into 7E:079D / 079F each step, 7E:079B = 1 every fourth */
void kaw_boss21_cycle(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                    /* rep #$30 (kept: M and X are compared) */
  uint16_t o = s->cpu.x;
  uint16_t n = (uint16_t)((obj_get(s, o, OBJ_COUNTER) + 1) & 0x000F);
  obj_set(s, o, OBJ_COUNTER, n);
  uint16_t k = (n >> 1) & 0x00FE;
  s->mdr = 0x0E; nat_w16(s, 0x00079D, nat_r16(s, 0x0EFFC2 + k));
  s->mdr = 0x0E; nat_w16(s, 0x00079F, nat_r16(s, 0x0EFFCA + k));
  if (!(obj_get(s, dp_get(s, 0x59), OBJ_COUNTER) & 0x0003)) nat_w16(s, 0x00079B, 0x0001);
  next(s);
}

/* 0E:F192 / 0E:F1DB: two of the bosses' script actions (level 4): the head
 * held (bit 1 of $0E) and the parts at 7E:0771 / 0777 stopped; or the head
 * moving right ($91D5 / 65536 a frame, facing right, bit 1 cleared) with
 * those parts animated (parts $202A / $20D0, step $20). Then ldx $59 : rts
 * (0E:F083) for the script's jsr. */
void kaw_boss_hold(Snes *s) {                                /* 0E:F192 */
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_ldx(r, rd_abs(r, 0x0771, 0)); wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  op_ldx(r, rd_abs(r, 0x0777, 0)); wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
/* 0E:F1A6 / 0E:F1DB: the head moving left ($6E2B / 65536 - 1 a frame,
 * facing left; parts $1F1D / $1FD5) or right ($91D5 / 65536, facing right;
 * parts $202A / $20D0), bit 1 of $0E cleared, the parts animated (step $20) */
static void boss_go(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, right ? 0x91D5 : 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  if (right) wr_f(r, r->x, OBJ_VX, 0); else { op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR));
  if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
  wr_f(r, r->x, OBJ_ATTR, r->a);
  op_ldx(r, rd_abs(r, 0x0771, 0));
  op_lda(r, right ? 0x202A : 0x1F1D); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_ldx(r, rd_abs(r, 0x0777, 0));
  op_lda(r, right ? 0x20D0 : 0x1FD5); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
void kaw_boss_go_left(Snes *s) { boss_go(s, false); }        /* 0E:F1A6 */
void kaw_boss_go_right(Snes *s) { boss_go(s, true); }        /* 0E:F1DB */

/* 0E:F6A0 / 0E:F6EA: script actions: when state bits $0A are set, the head
 * moves left at full speed (VX = -1, facing left) or right (VX = 1, facing
 * right), and the parts in the state's bits $02 / $04 / $08 animate (step
 * $20): 0773 / 0775 / 0777 going left, the same parts for bits $04 / $08 /
 * $02 going right. 0E:F731: the head stopped, those parts too. Then
 * 0E:F083 (ldx $59 : rts) for the script's jsr. */
static bool state_bit(Regs *r, uint16_t bit) {
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, bit); return !f_z(r);
}
static void boss_walk(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t left_bits[3] = { 0x0002, 0x0004, 0x0008 }, right_bits[3] = { 0x0004, 0x0008, 0x0002 };
  static const uint16_t parts[3] = { 0x0773, 0x0775, 0x0777 };
  if (state_bit(r, 0x000A)) {
    if (right) op_lda(r, 0x0001); else { op_lda(r, 0x8000); op_lda(r, 0xFFFF); }
    wr_f(r, r->x, OBJ_VX, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR));
    if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
    wr_f(r, r->x, OBJ_ATTR, r->a);
    for (int i = 0; i < 3; i++)
      if (state_bit(r, right ? right_bits[i] : left_bits[i])) {
        part(r, parts[i]); op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
      }
  }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
void kaw_boss_walk_left(Snes *s) { boss_walk(s, false); }    /* 0E:F6A0 */
void kaw_boss_walk_right(Snes *s) { boss_walk(s, true); }    /* 0E:F6EA */
void kaw_boss_stop(Snes *s) {                                /* 0E:F731 */
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t bits[3] = { 0x0002, 0x0004, 0x0008 }, parts[3] = { 0x0773, 0x0775, 0x0777 };
  wr_f(r, r->x, OBJ_VX, 0); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  for (int i = 0; i < 3; i++)
    if (state_bit(r, bits[i])) { part(r, parts[i]); wr_f(r, r->x, OBJ_ANIM_STEP, 0); }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}

/* 0E:FB47 (jsr): a spark (object kind $0644) at dp $45, $47, moving dp $08,
 * $0A pixels a frame; none when no slot is free. */
void kaw_spark(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x0644); jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) { regs_leave(r); nat_rts(s); return; }   /* (none free: never seen in play, forced) */
  op_lda(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x47)); wr_f(r, r->x, OBJ_Y, r->a);
  wr_f(r, r->x, 0x02, 0); wr_f(r, r->x, 0x06, 0);
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_VX, r->a); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_VY, r->a); wr_f(r, r->x, OBJ_VY_FRAC, 0);
  op_lda(r, 0x8000); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_lda(r, 0x0002); wr_f(r, r->x, OBJ_KIND, r->a);
  wr_f(r, r->x, OBJ_GRID_PARTS, 0); wr_f(r, r->x, OBJ_COUNTER, 0);
  op_lda(r, 0x0250); wr_f(r, r->x, OBJ_MOVE, r->a);
  wr_f(r, r->x, OBJ_LAYER, 0); wr_f(r, r->x, OBJ_STATE, 0);
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_UNIT, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:F2F3 (jsr): a puff (0E:B92A) at the object's position + (dp $08,
 * $0A), not moving; X kept */
void kaw_puff_near(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_dp(r, 0x0A)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  wr_dp(r, 0x0C, 0); wr_dp(r, 0x0E, 0);
  jsr_keep(r, 0xB92A);
  op_ldx(r, op_pull16(r));                                   /* plx */
  regs_leave(r); nat_rts(s);
}

/* 0E:F7F0 (jsr, level 11): an object from template $0444 (0E:B7E5) at dp
 * $08, $0A, not moving (none when there's no free slot) */
void kaw_new_0444(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x0444);
  jsr_keep(r, 0xB7E5);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
    wr_f(r, r->x, OBJ_VY, 0); wr_f(r, r->x, OBJ_VY_FRAC, 0);
    wr_f(r, r->x, OBJ_VX, 0); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  }
  regs_leave(r); nat_rts(s);
}

/* 0E:F625 (jsr, X = the eating part): a puff (0E:F2F3 at 10, 4) and a
 * spark (0E:FB47) at its position + (8, 10), moving (3, 2); X kept */
void kaw_boss4_puff(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_lda(r, 0x000A); wr_dp(r, 0x08, r->a);
  op_lda(r, 0x0004); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xF2F3);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x0008); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x000A); wr_dp(r, 0x47, r->a);
  op_lda(r, 0x0003); wr_dp(r, 0x08, r->a);
  op_lda(r, 0x0002); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xFB47);
  op_ldx(r, op_pull16(r));                                   /* plx */
  regs_leave(r); nat_rts(s);
}
