/*
 * Small object state handlers (bank 0E), as plain C. The object loop
 * (0E:875F) jumps to a handler with X = the object; a handler leaves by
 * jumping to CODE_NEXT_OBJECT. Registers there are dead except A and X of
 * the last object of the frame, which 0E:875F hands back to its caller, so
 * those are set as the original leaves them (flags are dead).
 */
#include "kaw_game.h"

/* the map word under a point: 0E:AFB0-style address (y / 4 + 1 rounded to a
 * tile row in the high byte of DB:$1C7D, x / 4 + 1 in the low part), read one
 * row down (DB:$0200 + $2000 + offset). Writes DB:$1C7E as the original. */
static uint16_t tile_below(Snes *s, uint16_t x, uint16_t y) {
  uint32_t db = (uint32_t)s->cpu.db << 16;
  nat_w16(s, db | 0x1C7E, (uint16_t)(((y >> 2) + 1) & 0x00FE));
  uint16_t off = (uint16_t)(((((x >> 2) + 1) & 0x01FE) | nat_r16(s, db | 0x1C7D)) + 0x2000);
  return nat_r16(s, (db | 0x0200) + off);
}

/* 0E:9A05: a falling drop: 7 pixels a frame down until the tile below it is
 * solid (non-zero tile attribute), then a splash (part list $18EB) on the
 * tile's top edge, and on to 0E:9A56. */
void kaw_drop_fall(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t tile2 = (uint16_t)((tile_below(s, obj_get(s, o, OBJ_X), obj_get(s, o, OBJ_Y)) & 0x03FF) << 1);
  c->y = tile2;
  uint16_t y;
  if (!nat_r16(s, db | (uint16_t)(W_TILE_ATTR + tile2))) {
    y = (uint16_t)(obj_get(s, o, OBJ_Y) + 7);
    obj_set(s, o, OBJ_Y, y);
    c->a = y;
  } else {
    obj_set(s, o, OBJ_PARTS, 0x18EB);                       /* the splash */
    obj_set(s, o, OBJ_DRAW, 0);
    y = (uint16_t)(((obj_get(s, o, OBJ_Y) + 12) & 0xFFF8) - 2);
    obj_set(s, o, OBJ_Y, y);
    obj_set(s, o, OBJ_HANDLER, 0x9A56);
    c->a = 0x9A56;
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:9A56: the splash: when its animation has ended (part list pointer 0),
 * the object is freed (0E:8FF9, Y = its list index). */
void kaw_drop_splash(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint16_t parts = obj_get(s, o, OBJ_PARTS);
  c->a = parts;
  if (!parts) {
    c->y = nat_r16(s, ((uint32_t)c->db << 16) | 0x0114);    /* the object's list index */
    nat_call_near(s, 0x8FF9);
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:D1F7 (a row of tiles) and 0E:D124 (a column): an object that animates
 * a run of map tiles. Its fields, used in their own way: OBJ_STATE = state,
 * OBJ_KIND = map offset of the run, OBJ_VX = its length in tiles,
 * OBJ_ANIM_STEP = frame counter, OBJ_GOAL_X / OBJ_GOAL_Y = how long states
 * 3 / 1 last, OBJ_ANIM_PERIOD = position in the 4-entry tile cycle (rows:
 * 00:8F35, columns: 00:8F2D; steps of 2). The level map is at 7E:2000 (a row
 * is $200 bytes); its copy as loaded is at 7F:670B.
 *   state 0: if the run is as loaded, go to state 1, else to state 3
 *   state 1: each frame fill the run with the next tile of the cycle; after
 *            OBJ_GOAL_Y frames go to state 2
 *   state 2: put the loaded tiles back, go to state 3
 *   state 3: wait OBJ_GOAL_X frames, back to state 0
 * (The column version steps its index with txa / tya ; adc, so A ends as the
 * index there; the exit registers follow each version.) */
static void tile_run(Snes *s, bool column) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint16_t step_by = column ? 0x0200 : 2;
  uint16_t state = obj_get(s, o, OBJ_STATE), at = obj_get(s, o, OBJ_KIND);
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_VX) - 1);       /* tiles - 1, counted down in dp $0E */
  switch (state) {
  case 0: {
    dp_set(s, DP_CUR_OBJ, o);
    uint16_t x = at;
    bool same = true;
    for (;;) {
      dp_set(s, 0x0E, n);
      if (nat_r16(s, 0x7E0000 + W_MAP_COPY + x) != nat_r16(s, 0x7E0000 + W_LEVEL_MAP + x)) { same = false; break; }
      x = (uint16_t)(x + step_by);
      n = (uint16_t)(n - 1);
      dp_set(s, 0x0E, n);
      if (n & 0x8000) break;
    }
    obj_set(s, o, OBJ_ANIM_STEP, 0);
    c->a = same ? 1 : 3;
    obj_set(s, o, OBJ_STATE, c->a);
    c->x = o;
    break;
  }
  case 1: {
    dp_set(s, DP_CUR_OBJ, o);
    uint16_t len = obj_get(s, o, OBJ_GOAL_Y);
    dp_set(s, 0x08, len);
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_ANIM_STEP) + 1);
    obj_set(s, o, OBJ_ANIM_STEP, t);
    if (t == len) {
      obj_set(s, o, OBJ_STATE, 2);
      obj_set(s, o, OBJ_ANIM_STEP, 0);
      c->a = 2; c->x = o;
      break;
    }
    uint16_t step = obj_get(s, o, OBJ_ANIM_PERIOD);
    dp_set(s, 0x0A, step);
    uint16_t tile = nat_r16(s, (column ? 0x008F2D : 0x008F35) + step);
    dp_set(s, 0x08, tile);
    uint16_t next = (uint16_t)(step + 2);
    obj_set(s, o, OBJ_ANIM_PERIOD, next == 8 ? 0 : next);
    uint32_t y = (uint16_t)(at + 0x2000);
    uint32_t db = (uint32_t)c->db << 16;
    for (;;) {
      dp_set(s, 0x0E, n);
      nat_w16(s, db + y, tile);
      y = (uint16_t)(y + step_by);
      n = (uint16_t)(n - 1);
      dp_set(s, 0x0E, n);
      if (n & 0x8000) break;
    }
    c->a = column ? (uint16_t)y : tile; c->x = o; c->y = (uint16_t)y;
    break;
  }
  case 2: {
    obj_set(s, o, OBJ_STATE, 3);
    uint16_t x = at, v = 3;
    for (;;) {
      dp_set(s, 0x0E, n);
      v = nat_r16(s, 0x7E0000 + W_MAP_COPY + x);
      nat_w16(s, 0x7E0000 + W_LEVEL_MAP + x, v);
      x = (uint16_t)(x + step_by);
      n = (uint16_t)(n - 1);
      dp_set(s, 0x0E, n);
      if (n & 0x8000) break;
    }
    c->a = column ? x : v; c->x = x;
    break;
  }
  default: {
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_ANIM_STEP) + 1);
    obj_set(s, o, OBJ_ANIM_STEP, t);
    dp_set(s, 0x08, t);
    uint16_t wait = obj_get(s, o, OBJ_GOAL_X);
    if (wait == t) { obj_set(s, o, OBJ_ANIM_STEP, 0); obj_set(s, o, OBJ_STATE, 0); }
    c->a = wait; c->x = o;
    break;
  }
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

void kaw_tile_run_anim(Snes *s) { tile_run(s, false); }
void kaw_tile_column_anim(Snes *s) { tile_run(s, true); }

/* 0E:9F54: a unit about to shoot: when its countdown (OBJ_COUNTER) passes 10
 * the animation speed is set; when it runs out, its secondary handler
 * becomes 0E:9F07, it stops waiting, and a projectile (template $0A84) is
 * spawned in front of it (x + 13 / x - 4 by facing, y - 9) moving 4 pixels a
 * frame that way and 1 up. */
void kaw_unit_shoot(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint16_t t = obj_get(s, o, OBJ_COUNTER);
  c->a = t;
  if (t == 0x000A) {
    obj_set(s, o, OBJ_COUNTER, 9);
    obj_set(s, o, OBJ_ANIM_STEP, 3);
    c->a = 3;
    jump_to(s, CODE_NEXT_OBJECT);
    return;
  }
  t = (uint16_t)(t - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (!(t & 0x8000)) { jump_to(s, CODE_NEXT_OBJECT); return; }
  obj_set(s, o, OBJ_PARTS, 0);
  obj_set(s, o, OBJ_DRAW, 0);
  obj_set(s, o, OBJ_HANDLER2, 0x9F07);
  obj_set(s, o, OBJ_MOVE, (uint16_t)(obj_get(s, o, OBJ_MOVE) & ~MOVE_STOPPED));
  obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) & ~TILE_WAITING));
  uint16_t x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
  bool right = obj_get(s, o, OBJ_ATTR) & ATTR_PART_TABLE;
  uint16_t vx = right ? 0x0004 : 0xFFFC;
  dp_set(s, 0x45, vx);
  dp_set(s, 0x08, (uint16_t)(right ? x + 13 : x - 4));
  dp_set(s, 0x0A, (uint16_t)(y - 9));
  c->a = (uint16_t)(y - 9);
  c->x = 0x0A84;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  if (p != 0xFFFF) {
    obj_set(s, p, OBJ_X, dp_get(s, 0x08));
    obj_set(s, p, OBJ_Y, dp_get(s, 0x0A));
    obj_set(s, p, OBJ_VX_FRAC, 0);
    obj_set(s, p, OBJ_VX, dp_get(s, 0x45));
    obj_set(s, p, OBJ_VY, 0xFFFF);
    c->a = 0xFFFF;
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* sbc with carry set, as the 65816 sets C and V (N and Z by the caller) */
static uint16_t sub_flags(Snes *s, uint16_t a, uint16_t m) {
  uint16_t r = (uint16_t)(a - m);
  nat_setp(s, FLAG_C, a >= m);
  nat_setp(s, FLAG_V, (a ^ m) & (a ^ r) & 0x8000);
  return r;
}

/* 0E:94B1 (jsr, X = an object): A = 1 if the special object (dp $E4) is
 * near it: its x and y both within -15..6 of the object's (object + 6 -
 * special in 0..21), else 0. Leaves X = the special object, dp $59 = the
 * object, positions in dp $2D/$31 (object) and $2B/$2F (special), and the
 * flags as the original (callers test Z; C and V from its last subtract /
 * compare). */
void kaw_near_special(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, sp = dp_get(s, DP_SPECIAL_OBJ);
  dp_set(s, DP_CUR_OBJ, o);
  uint16_t ox = obj_get(s, o, OBJ_X), oy = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x2D, ox); dp_set(s, 0x31, oy);
  uint16_t sx = obj_get(s, sp, OBJ_X), sy = obj_get(s, sp, OBJ_Y);
  dp_set(s, 0x2B, sx); dp_set(s, 0x2F, sy);
  c->x = sp;
  bool near = false;
  uint16_t d = sub_flags(s, (uint16_t)(ox + 6), sx);
  if (!(d & 0x8000)) {
    nat_setp(s, FLAG_C, d >= 0x16);                         /* cmp #$0016 */
    if (d < 0x16) {
      d = sub_flags(s, (uint16_t)(oy + 6), sy);
      if (!(d & 0x8000)) {
        nat_setp(s, FLAG_C, d >= 0x16);
        near = d < 0x16;
      }
    }
  }
  c->a = near ? 1 : 0;
  nat_nz16(s, c->a);
  nat_rts(s);
}

/* 0E:D359: a unit standing still: clears its waiting flags, and once in a
 * while (random byte = $64) starts an idle animation (part list $24E0, the
 * secondary handler 0E:D39F for 50 frames, waiting); then on to 0E:B309
 * (turn at edges). */
void kaw_unit_idle(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  obj_set(s, o, OBJ_MOVE, (uint16_t)(obj_get(s, o, OBJ_MOVE) & ~MOVE_STOPPED));
  obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) & ~TILE_WAITING));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t r = (uint16_t)(c->a & 0x00FF);
  uint16_t d = (uint16_t)(r - 0x64);                                  /* cmp #$0064 */
  nat_setp(s, FLAG_C, r >= 0x64); nat_nz16(s, d);
  c->a = r;
  c->x = o;
  if (r == 0x64) {
    obj_set(s, o, OBJ_HANDLER2, 0xD39F);
    obj_set(s, o, OBJ_COUNTER, 0x0032);
    obj_set(s, o, OBJ_MOVE, (uint16_t)(obj_get(s, o, OBJ_MOVE) | MOVE_STOPPED));
    obj_set(s, o, OBJ_DRAW, 0x0010);
    obj_set(s, o, OBJ_PARTS, 0x24E0);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x000F);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    c->a = 0x000F;
    nat_nz16(s, 0x000F);
  }
  jump_to(s, 0x0EB309);
}

/* 0E:9843 (jsr, X = an object): one time in 16 (random & 15 = 6), a sparkle
 * (template $11F8) near the object: at its position + (dp $0C, $0E), moved by
 * -2..13 on each axis at random. Registers and flags as the original. */
void kaw_maybe_sparkle(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t r = c->a & 0x000F;
  c->a = r;
  nat_setp(s, FLAG_C, r >= 6); nat_nz16(s, (uint16_t)(r - 6));   /* cmp #$0006 */
  if (r != 6) { nat_rts(s); return; }
  for (int axis = 0; axis < 2; axis++) {          /* clc ; adc: C and V go on into the spawn */
    uint16_t pos = obj_get(s, o, axis ? OBJ_Y : OBJ_X), add = dp_get(s, axis ? 0x0E : 0x0C);
    uint32_t sum = (uint32_t)pos + add;
    nat_setp(s, FLAG_C, sum > 0xFFFF);
    nat_setp(s, FLAG_V, ~(pos ^ add) & (pos ^ (uint16_t)sum) & 0x8000);
    dp_set(s, axis ? 0x0A : 0x08, (uint16_t)sum);
  }
  c->a = dp_get(s, 0x0A);
  c->x = 0x11F8;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  if (p == 0xFFFF) {
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);
    nat_rts(s);
    return;
  }
  for (int axis = 0; axis < 2; axis++) {          /* x then y: (random & 15) - 2 + position */
    c->x = p;
    nat_call_near(s, CODE_RANDOM & 0xFFFF);
    uint16_t j = (uint16_t)((c->a & 0x000F) - 2);
    uint16_t at = axis ? 0x0A : 0x08, pos = dp_get(s, at);
    uint32_t sum = (uint32_t)j + pos;
    nat_setp(s, FLAG_C, sum > 0xFFFF);
    nat_setp(s, FLAG_V, ~(j ^ pos) & (j ^ (uint16_t)sum) & 0x8000);
    dp_set(s, at, (uint16_t)sum);
  }
  c->x = p;
  obj_set(s, p, OBJ_X, dp_get(s, 0x08));
  obj_set(s, p, OBJ_Y, dp_get(s, 0x0A));
  obj_set(s, p, OBJ_DRAW, 0);
  c->a = dp_get(s, 0x0A);
  nat_nz16(s, c->a);
  nat_rts(s);
}

/* 0E:8778: run the object's secondary handler: X = the current object (dp
 * $59), jmp ($001C,x) (the pointer read through bank 0E, i.e. the object's
 * field in WRAM). Verified by instruction count (snes_set_native_steps). */
void kaw_run_handler2(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = dp_get(s, DP_CUR_OBJ);
  c->x = o;
  nat_nz16(s, o);
  c->pc = nat_r16(s, 0x0E0000 + (uint16_t)(0x001C + o));
}

/* 0E:878A: an object done for this frame: 7F:6709 = $9DF6, 0E:9D32, next
 * object. */
void kaw_object_done(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0x9DF6;
  nat_nz16(s, c->a);
  wram_set(s, W7F(0x6709), 0x9DF6);
  nat_call_near(s, 0x9D32);
  jump_to(s, CODE_NEXT_OBJECT);
}
