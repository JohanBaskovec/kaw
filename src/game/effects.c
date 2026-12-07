/*
 * Small object state handlers (bank 0E), as plain C. The object loop
 * (0E:875F) jumps to a handler with X = the object; a handler leaves by
 * jumping to CODE_NEXT_OBJECT, where A, X, Y and the flags are dead (no
 * handler reads them before writing them, and 0E:875F's callers don't read
 * what the last one leaves: tools/analysis/liveness.py, docs/TRANSLATION.md
 * "Clean subsystems"). So only memory, and what the routines they call
 * read, is set as the original does.
 */
#include "kaw_util.h"

static uint16_t spawn_moving(Snes *s, uint16_t t);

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
  uint16_t y;
  if (!nat_r16(s, db | (uint16_t)(W_TILE_ATTR + tile2))) {
    y = (uint16_t)(obj_get(s, o, OBJ_Y) + 7);
    obj_set(s, o, OBJ_Y, y);
  } else {
    obj_set(s, o, OBJ_PARTS, 0x18EB);                       /* the splash */
    obj_set(s, o, OBJ_DRAW, 0);
    y = (uint16_t)(((obj_get(s, o, OBJ_Y) + 12) & 0xFFF8) - 2);
    obj_set(s, o, OBJ_Y, y);
    obj_set(s, o, OBJ_HANDLER, 0x9A56);
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:9A56: the splash: when its animation has ended (part list pointer 0),
 * the object is freed (0E:8FF9, Y = its list index). */
void kaw_drop_splash(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  if (!obj_get(s, o, OBJ_PARTS)) {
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
 */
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
    obj_set(s, o, OBJ_STATE, same ? 1 : 3);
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
    break;
  }
  case 2: {
    obj_set(s, o, OBJ_STATE, 3);
    uint16_t x = at;
    for (;;) {
      dp_set(s, 0x0E, n);
      uint16_t v = nat_r16(s, 0x7E0000 + W_MAP_COPY + x);
      nat_w16(s, 0x7E0000 + W_LEVEL_MAP + x, v);
      x = (uint16_t)(x + step_by);
      n = (uint16_t)(n - 1);
      dp_set(s, 0x0E, n);
      if (n & 0x8000) break;
    }
    break;
  }
  default: {
    uint16_t t = (uint16_t)(obj_get(s, o, OBJ_ANIM_STEP) + 1);
    obj_set(s, o, OBJ_ANIM_STEP, t);
    dp_set(s, 0x08, t);
    uint16_t wait = obj_get(s, o, OBJ_GOAL_X);
    if (wait == t) { obj_set(s, o, OBJ_ANIM_STEP, 0); obj_set(s, o, OBJ_STATE, 0); }
    break;
  }
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

void kaw_tile_run_anim(Snes *s) { tile_run(s, false); }
void kaw_tile_column_anim(Snes *s) { tile_run(s, true); }

/* an object freed once its part list is done (OBJ_PARTS = 0; 0E:8FF9),
 * then the next object */
static void free_when_done(Snes *s, bool load_y) {
  Cpu *c = &s->cpu;
  if (!obj_get(s, c->x, OBJ_PARTS)) {
    if (load_y) c->y = nat_r16(s, ((uint32_t)c->db << 16) | 0x0114);
    nat_call_near(s, 0x8FF9);
  }
  jump_to(s, 0x0E877D);
}
/* 0E:95E3: with Y = DB:$0114 for the free; 0E:9698: Y as it is */
void kaw_free_when_done(Snes *s) { free_when_done(s, true); }
void kaw_free_when_done2(Snes *s) { free_when_done(s, false); }

/* 0E:9638 (state handler, X = an object): while its countdown (OBJ_COUNTER)
 * lasts, each frame a spark (template $05C4) somewhere in the box of size
 * (OBJ_GOAL_X, OBJ_GOAL_Y) centred on it: x + (random & w) - w / 2, with the
 * original's carries (adc with the random routine's carry, sbc after lsr). Then the
 * object is freed. Next object after. */
void kaw_sparks(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (n & 0x8000) { nat_call_near(s, 0x8FF9); jump_to(s, 0x0E877D); return; }
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
  dp_set(s, 0x0C, obj_get(s, o, OBJ_GOAL_X));
  dp_set(s, 0x0E, obj_get(s, o, OBJ_GOAL_Y));
  c->x = 0x05C4;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  if (p == 0xFFFF) { jump_to(s, 0x0E877D); return; }
  for (int axis = 0; axis < 2; axis++) {
    uint8_t pos = axis ? 0x0A : 0x08, size = axis ? 0x0E : 0x0C;
    nat_call_near(s, CODE_RANDOM & 0xFFFF);                /* (its adc leaves the carry used here) */
    uint16_t v = nat_adc16(s, (uint16_t)(c->a & dp_get(s, size)), dp_get(s, pos), c->p & FLAG_C);
    dp_set(s, pos, v);
    uint16_t w = dp_get(s, size);
    dp_set(s, size, nat_adc16(s, v, (uint16_t)~(w >> 1), true));       /* lsr ; sec ; sbc */
  }
  obj_set(s, p, OBJ_X, dp_get(s, 0x0C));
  obj_set(s, p, OBJ_Y, dp_get(s, 0x0E));
  jump_to(s, 0x0E877D);
}

/* 0E:BB2F (state handler, X = a rolling object): moves by its velocity over
 * the terrain (0E:AC25, 0E:AC73; DB $011C = the slope found, $FFFF none).
 * On a tile with attribute bit 1 under either side (dp $BE, $C2) it breaks
 * (0E:BBDD: sound $9C, a puff (0E:95F3), three pieces (0E:8EDF), handler
 * 0E:8CBA). On a slope it speeds up by $1388 / 65536 a frame; it faces its
 * direction (OBJ_ATTR bit 14 set while moving right) and its animation speed
 * follows its speed (table 00:875C). Breaking, slopes the other way and
 * moving left weren't seen in play (checked forced). Next object after. */
void kaw_roll(Snes *s) {                                     /* (clean C: registers dead at 877D) */
  uint16_t o = s->cpu.x;
  uint32_t db = (uint32_t)s->cpu.db << 16;
  nat_w16(s, db | 0x011C, 0xFFFF);
  obj_set(s, o, OBJ_MOVE, (uint16_t)(obj_get(s, o, OBJ_MOVE) & 0xDFFD));
  nat_call_near(s, 0xAC25);
  nat_call_near(s, 0xAC73);
  for (int side = 0; side < 2; side++) {
    uint16_t tile = dp_get(s, side ? 0xC2 : 0xBE);
    if (nat_r16(s, db | (uint16_t)(W_TILE_ATTR + ((tile & 0x03FF) << 1))) & 0x0002) {
      /* 0E:BBDD: it breaks (never seen in play); the callees read X and keep it */
      s->cpu.x = o;
      s->cpu.a = 0x009C;
      nat_call_near(s, 0xC005);
      dp_set(s, 0x08, 0x001F);
      dp_set(s, 0x0A, 0x001F);
      nat_call_near(s, 0x95F3);
      for (int i = 0; i < 3; i++) nat_call_near(s, 0x8EDF);
      obj_set(s, o, OBJ_HANDLER, 0x8CBA);
      jump_to(s, 0x0E877D);
      return;
    }
  }
  if (nat_r16(s, db | 0x011C) != 0xFFFF) {                    /* on a slope: speeds up */
    uint32_t f;
    if (dp_get(s, 0xBC) & 0x4000) {
      f = (uint32_t)obj_get(s, o, OBJ_VX_FRAC) + 0x1388;
      obj_set(s, o, OBJ_VX, (uint16_t)(obj_get(s, o, OBJ_VX) + (f >> 16)));
    } else {                                                  /* 0E:BB86: the other way (never seen in play) */
      f = (uint32_t)obj_get(s, o, OBJ_VX_FRAC) - 0x1388;       /* (borrow in bit 16 and up) */
      obj_set(s, o, OBJ_VX, (uint16_t)(obj_get(s, o, OBJ_VX) - ((f >> 16) & 1)));
    }
    obj_set(s, o, OBJ_VX_FRAC, (uint16_t)f);
  }
  /* 0E:BB95: facing and animation speed by the velocity */
  uint16_t vx = obj_get(s, o, OBJ_VX), fr = obj_get(s, o, OBJ_VX_FRAC);
  if (vx & 0x8000) {                                          /* 0E:BBA3: moving left (never seen in play) */
    obj_set(s, o, OBJ_ATTR, (uint16_t)(obj_get(s, o, OBJ_ATTR) & 0xBFFF));
  } else if (vx || fr) obj_set(s, o, OBJ_ATTR, (uint16_t)((obj_get(s, o, OBJ_ATTR) & 0xBFFF) | 0x4000));
  uint16_t step = 0;                                          /* standing: no animation */
  if (vx || fr) step = nat_r16(s, 0x00875C + ((((vx & 0x8000) ? (uint16_t)~vx : vx) << 1) & 0x001E));
  obj_set(s, o, OBJ_ANIM_STEP, step);
  jump_to(s, 0x0E877D);
}

/* 0E:B948 (state handler, X = an object): while it has parts, it moves
 * (0E:8D29) and its y velocity drops by $1388 / 65536 a frame (sbc without
 * sec: the carry 0E:8D29 leaves counts); once its parts are done it is freed
 * (Y = DB $0114). Next object after. */
void kaw_rise(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  if (!obj_get(s, o, OBJ_PARTS)) {
    c->y = nat_r16(s, ((uint32_t)c->db << 16) | 0x0114);
    nat_call_near(s, 0x8FF9);
    jump_to(s, 0x0E877D);
    return;
  }
  nat_call_near(s, 0x8D29);
  o = c->x;
  obj_set(s, o, OBJ_VY_FRAC, nat_adc16(s, obj_get(s, o, OBJ_VY_FRAC), (uint16_t)~0x1388, c->p & FLAG_C));
  obj_set(s, o, OBJ_VY, nat_adc16(s, obj_get(s, o, OBJ_VY), 0xFFFF, c->p & FLAG_C));
  jump_to(s, 0x0E877D);
}

/* a spark (template $05C4) at the object's position (dp $08, $0A) moved by
 * (random & 7) - 3 and (random & 7) - 4, with the original's carries (adc
 * after the random routine, sbc after the adc) */
static void spark_near(Snes *s) {
  Cpu *c = &s->cpu;
  c->x = 0x05C4;
  nat_nz16(s, c->x);
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  nat_setp(s, FLAG_C, p == 0xFFFF); nat_nz16(s, (uint16_t)(p + 1));   /* cpx #$ffff */
  if (p == 0xFFFF) return;
  for (int axis = 0; axis < 2; axis++) {
    nat_call_near(s, CODE_RANDOM & 0xFFFF);
    uint16_t v = nat_adc16(s, (uint16_t)(dp_get(s, DP_RANDOM) & 7), dp_get(s, axis ? 0x0A : 0x08), c->p & FLAG_C);
    v = nat_adc16(s, v, (uint16_t)~(axis ? 4 : 3), c->p & FLAG_C);
    dp_set(s, axis ? 0x0E : 0x0C, v);
  }
  obj_set(s, p, OBJ_X, dp_get(s, 0x0C));
  c->a = dp_get(s, 0x0E);
  obj_set(s, p, OBJ_Y, c->a);
}

/* 0E:8F3A (state handler, X = an object): a spark near it, then it falls
 * (0E:890B) */
void kaw_spark_fall(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  c->a = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x0A, c->a);
  spark_near(s);
  c->x = o;
  nat_nz16(s, o);                                          /* plx */
  jump_to(s, 0x0E890B);
}

/* 0E:8EF0 (state handler): the same, a spark every other frame (OBJ_COUNTER
 * bit 0 toggles) */
void kaw_spark_fall2(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
  uint16_t k = (uint16_t)(obj_get(s, o, OBJ_COUNTER) ^ 1);
  obj_set(s, o, OBJ_COUNTER, k);
  c->a = k & 1;
  nat_nz16(s, c->a);
  if (!c->a) spark_near(s);
  c->x = o;
  nat_nz16(s, o);                                          /* plx */
  jump_to(s, 0x0E890B);
}

/* 0E:9EB1 (in 0E:9E73, at 10): a shot (object $0A44) from in front of it
 * (16 right, or 9 left by bit 14 of $22; 2 up: sbc with the carry clear),
 * moving 5 that way, and a sound ($08). Next object. */
static void recover_shot(Snes *s) {
  uint16_t o = s->cpu.x, x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
  bool right = obj_get(s, o, OBJ_ATTR) & 0x4000;
  dp_set(s, 0x45, right ? 0x0005 : 0xFFFB);
  dp_set(s, 0x08, right ? (uint16_t)(x + 0x10) : (uint16_t)(x - 9));   /* (clc ; sbc #8) */
  dp_set(s, 0x0A, (uint16_t)(y - 2));                        /* (clc ; sbc #1) */
  s->cpu.a = 0x0008;
  nat_call_near(s, 0xC005);                                  /* the sound (keeps X) */
  s->cpu.x = 0x0A44;
  nat_call_near(s, 0xBD56);                                  /* the shot */
  uint16_t n = s->cpu.x;
  if (n != 0xFFFF) {
    obj_set(s, n, OBJ_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
    obj_set(s, n, OBJ_VX_FRAC, 0);
    obj_set(s, n, OBJ_VX, dp_get(s, 0x45));
  }
  jump_to(s, 0x0E877D);
}

/* 0E:9E73 (state handler, X = a unit recovering): OBJ_COUNTER counts down;
 * below 10 part list $0F6A; at 10 a shot (0E:9EB1, above);
 * when it was already negative the unit walks again (handler 0E:A1F0, part
 * list $0E8E, animation 1 / 5, secondary handler 0E:9E42). Next object. */
void kaw_unit_recover(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = obj_get(s, o, OBJ_COUNTER);
  if (n & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_PARTS, 0x0E8E);
    obj_set(s, o, OBJ_DRAW, 0x0030);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 5);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_HANDLER2, 0x9E42);
    jump_to(s, 0x0E877D);
    return;
  }
  obj_set(s, o, OBJ_COUNTER, (uint16_t)(n - 1));
  if (n == 0x0A) { recover_shot(s); return; }
  if (n < 0x0A) obj_set(s, o, OBJ_PARTS, 0x0F6A);
  jump_to(s, 0x0E877D);
}

/* 0E:9E42 (secondary handler): one time in 64 (random & 63 = $1E) the unit
 * stops for a while (animation $0F91, a count of 23, handler 0E:9E73).
 * Next object. */
void kaw_unit_pause_chance(Snes *s) {
  Cpu *c = &s->cpu;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  if ((c->a & 0x003F) == 0x1E) {                                      /* 0E:9E50 */
    uint16_t o = c->x;
    obj_set(s, o, OBJ_PARTS, 0x0F91);
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_ANIM_STEP, 0x0002);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x0001);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_COUNTER, 0x0017);
    obj_set(s, o, OBJ_HANDLER, 0x9E73);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:9E14 (jsr, X = a unit): knocked over: part list $1C11, drawing and
 * collision off, animation 5 / 17 from 0, handler 0E:9E04; for a unit not
 * yet counted (OBJ_STATE bit 0 clear) with $20 not negative, 0E:86BD (dp
 * $59 = it, Y = 7E:0114). */
void kaw_unit_knocked(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  obj_set(s, o, OBJ_PARTS, 0x1C11);
  obj_set(s, o, OBJ_DRAW, 0);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_ANIM_STEP, 5);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0011);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  obj_set(s, o, OBJ_HANDLER, 0x9E04);
  c->a = obj_get(s, o, OBJ_STATE) & 1;
  nat_nz16(s, c->a);
  if (!c->a && !(a_set(s, obj_get(s, o, OBJ_UNIT)) & 0x8000)) {   /* 0E:9E35 */
    dp_set(s, 0x59, o);
    c->y = db_get(s, 0x0114);
    nat_nz16(s, c->y);
    nat_call_near(s, 0x86BD);
  }
  nat_rts(s);
}

/* 0E:9474 (in 0E:946C): the special object (dp $E4) reaches this one (dp
 * $59): it stops 16 pixels left of it ($0A), faces right, becomes the
 * leader (dp $FC) with handler 0E:C8C7, kind 2, collision type 0, bit 13 of
 * $12; this one's $10 + 2 and no secondary handler. */
static void special_arrives(Snes *s) {
  uint16_t o = dp_get(s, 0x59), sp = dp_get(s, 0xE4);
  obj_set(s, sp, OBJ_GOAL_X, (uint16_t)(obj_get(s, o, OBJ_X) - 0x0010));
  obj_set(s, sp, OBJ_ATTR, obj_get(s, sp, OBJ_ATTR) & 0xBFFF);
  obj_set(s, sp, OBJ_TILE, obj_get(s, sp, OBJ_TILE) & 0xFFDF);
  dp_set(s, DP_LEADER, sp);
  obj_set(s, sp, OBJ_HANDLER, 0xC8C7);
  obj_set(s, sp, OBJ_KIND, 0x0002);
  obj_set(s, sp, OBJ_COLLIDE, 0);
  obj_set(s, sp, OBJ_STATE, obj_get(s, sp, OBJ_STATE) | 0x2000);
  obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) + 2));
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  jump_to(s, 0x0E877D);
}

/* 0E:946C (state handler): waits for the special object (dp $E4) to come
 * near (0E:94B1); then 0E:9474 (above). */
void kaw_special_meets(Snes *s) {
  nat_call_near(s, 0x94B1);                                   /* (X = this object; A = 1 when near) */
  if (s->cpu.a == 0) { jump_to(s, 0x0E877D); return; }
  special_arrives(s);
}

/* 0E:94F9 (state handler): waits for the special object to come near
 * (0E:94B1). Then (never seen in play), with the panel idle ($21 = 0) and
 * the follow camera (7F:646F = 1): this object goes (handler 0E:8CBA, $38
 * = 0), its $0A is ORed into 7F:6559 (0D:EF9C), and the panel changes to
 * the special object's type (graphics 7F:647B / 649F by its group, as
 * 0E:8342; $21 = 2). Next object. */
void kaw_special_waits(Snes *s) {
  nat_call_near(s, 0x94B1);                                   /* (X = this object; A = 1 when near) */
  if (s->cpu.a != 0 && dp_get(s, DP_PANEL_STATE) == 0 && nat_r16(s, 0x7F646F) == 0x0001) {   /* 0E:9501 */
    uint16_t o = dp_get(s, 0x59);
    obj_set(s, o, OBJ_HANDLER, 0x8CBA);
    obj_set(s, o, OBJ_COLLIDE, 0);
    uint16_t bits = obj_get(s, o, OBJ_GOAL_X);
    dp_set(s, 0x08, bits);
    nat_w16(s, 0x7F6559, nat_r16(s, 0x7F6559) | bits);
    nat_call_long(s, 0x0DEF9C);
    uint16_t sp = dp_get(s, 0xE4);
    uint32_t db = (uint32_t)s->cpu.db << 16;
    uint16_t k = (uint16_t)(nat_r16(s, (db + 0x0721 + (obj_get(s, sp, OBJ_UNIT) & 0x00FF)) & 0xFFFFFF) << 1);
    s->mdr = 0x7F; dp_set(s, 0x1D, nat_r16(s, (0x7F647Bu + k) & 0xFFFFFF));   /* (past bank $7F: open bus) */
    s->mdr = 0x7F; dp_set(s, 0x1F, nat_r16(s, (0x7F649Fu + k) & 0xFFFFFF));
    dp_set(s, DP_PANEL_STATE, 0x0002);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:C358 (state handler): when its countdown (OBJ_COUNTER) runs out, part
 * list $0FDD, drawing flags $30, the handler done. Next object after. */
void kaw_countdown_parts(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (n & 0x8000) {
    obj_set(s, o, OBJ_PARTS, 0x0FDD);
    obj_set(s, o, OBJ_DRAW, 0x0030);
    obj_set(s, o, OBJ_HANDLER, 0x877D);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:B856 (jsr, X = an object index, dp $59 = the object): dp $0C / $0E =
 * the velocity for its OBJ_VX step (00:938B, 4 bytes per step), $08 / $0A =
 * its position + (8, 4); X = the object */
void kaw_drip_setup(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t k = (uint16_t)(obj_get(s, c->x, OBJ_VX) << 2);
  dp_set(s, 0x0C, nat_r16(s, 0x00938B + k));
  dp_set(s, 0x0E, nat_r16(s, 0x00938D + k));
  c->x = dp_get(s, DP_CUR_OBJ);
  dp_set(s, 0x08, nat_adc16(s, obj_get(s, c->x, OBJ_X), 8, false));
  c->a = nat_adc16(s, obj_get(s, c->x, OBJ_Y), 4, false);
  dp_set(s, 0x0A, c->a);
  nat_rts(s);
}

/* 0E:B87A (jsr): a drop (template $0644) at (dp $08, $0A) moving ($0C, $0E) */
void kaw_drip_spawn(Snes *s) {
  spawn_moving(s, 0x0644);
  nat_rts(s);
}

/* 0E:B81A (state handler, X = a dripping object): every OBJ_GOAL_X frames
 * its step (OBJ_VX, 0-9) moves on; steps 0-4 drop a drop when OBJ_GOAL_Y bit
 * 0 is set, steps 5-9 when bit 1 is (0E:B856, 0E:B87A). Next object after. */
void kaw_drip(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (!(n & 0x8000)) { jump_to(s, 0x0E877D); return; }
  obj_set(s, o, OBJ_COUNTER, obj_get(s, o, OBJ_GOAL_X));
  uint16_t step = (uint16_t)(obj_get(s, o, OBJ_VX) + 1);
  if (step >= 0x0A) step = 0;
  obj_set(s, o, OBJ_VX, step);
  bool late = step >= 5;
  if (obj_get(s, o, OBJ_GOAL_Y) & (late ? 2 : 1)) { nat_call_near(s, 0xB856); nat_call_near(s, 0xB87A); }
  jump_to(s, 0x0E877D);
}

/* 0E:D435 (state handler, X = a unit): one time in 128 (random & 127 =
 * $3C) it throws: template $1038 at y - 19 and x + 5 moving 2 right (facing
 * right) or x - 17 moving 2 left, 2 up. Next object after (X as the spawn
 * leaves it). */
void kaw_unit_throw(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 0x007F;
  if (c->a != 0x003C) { jump_to(s, 0x0E877D); return; }
  dp_set(s, 0x2B, obj_get(s, o, OBJ_X));
  dp_set(s, 0x2F, nat_adc16(s, obj_get(s, o, OBJ_Y), (uint16_t)~0x0013, true));
  if (!(obj_get(s, o, OBJ_ATTR) & 0x4000)) {
    dp_set(s, 0x2B, nat_adc16(s, dp_get(s, 0x2B), 5, false));
    dp_set(s, 0x08, 0x0002);
  } else {
    dp_set(s, 0x2B, nat_adc16(s, dp_get(s, 0x2B), (uint16_t)~0x0011, true));
    dp_set(s, 0x08, 0xFFFE);
  }
  c->a = dp_get(s, 0x08);
  nat_nz16(s, c->a);
  c->x = 0x1038;
  nat_nz16(s, c->x);
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  if (p != 0xFFFF) {
    obj_set(s, p, OBJ_X, dp_get(s, 0x2B));
    obj_set(s, p, OBJ_Y, dp_get(s, 0x2F));
    obj_set(s, p, OBJ_VX, dp_get(s, 0x08));
    c->a = 0xFFFE;
    obj_set(s, p, OBJ_VY, 0xFFFE);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:91A1 (state handler, X = an object watching a map tile): first time
 * (OBJ_LAYER = 0) it notes the map offset 24 pixels below it (OBJ_GRID_CELL)
 * and the tile there (OBJ_GOAL_X). Then every 50 frames (OBJ_COUNTER), while
 * the tile is unchanged, a puff (0E:B92A) at its position; a changed tile
 * frees the object (0E:8FF9). Next object after. */
void kaw_tile_watch(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint32_t db = (uint32_t)c->db << 16;
  c->a = obj_get(s, o, OBJ_LAYER);
  if (!c->a) {
    nat_w16(s, db | 0x1C7D, 0);
    nat_w16(s, db | 0x1C7E, (uint16_t)(((uint16_t)(obj_get(s, o, OBJ_Y) + 0x18) >> 2) & 0x00FE));
    uint16_t at = (uint16_t)(((obj_get(s, o, OBJ_X) >> 2) & 0x01FE) | nat_r16(s, db | 0x1C7D));
    obj_set(s, o, OBJ_GRID_CELL, at);
    dp_set(s, DP_CUR_OBJ, o);
    obj_set(s, o, OBJ_GOAL_X, wram_get(s, (uint32_t)(W_LEVEL_MAP + at) & 0x1FFFF));
    c->a = 1;
    obj_set(s, o, OBJ_LAYER, 1);
    jump_to(s, 0x0E877D);
    return;
  }
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (!(n & 0x8000)) { jump_to(s, 0x0E877D); return; }
  dp_set(s, 0x08, obj_get(s, o, OBJ_GOAL_X));
  dp_set(s, DP_CUR_OBJ, o);
  c->x = obj_get(s, o, OBJ_GRID_CELL);
  c->a = wram_get(s, (uint32_t)(W_LEVEL_MAP + c->x) & 0x1FFFF);
  uint16_t want = dp_get(s, 0x08);
  nat_setp(s, FLAG_C, c->a >= want); nat_nz16(s, (uint16_t)(c->a - want));
  if (c->a != want) {                                      /* 91D6: the tile changed: freed */
    c->y = nat_r16(s, db | 0x0114);
    c->x = dp_get(s, DP_CUR_OBJ);
    nat_call_near(s, 0x8FF9);
    jump_to(s, 0x0E877D);
    return;
  }
  c->x = o;
  obj_set(s, o, OBJ_COUNTER, 0x0032);
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0E, 0);
  c->a = obj_get(s, o, OBJ_Y);
  nat_nz16(s, c->a);
  nat_call_near(s, 0xB92A);
  jump_to(s, 0x0E877D);
}

/* 0E:B637 (state handler): drifts sideways by its velocity (16.16) for
 * OBJ_GOAL_Y frames, then handler 0E:B6D8 for 120 frames, part list $0E8B */
void kaw_drift(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = (uint16_t)(obj_get(s, o, OBJ_GOAL_Y) - 1);
  obj_set(s, o, OBJ_GOAL_Y, n);
  if (n & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xB6D8);
    obj_set(s, o, OBJ_PARTS, 0x0E8B);
    obj_set(s, o, OBJ_GOAL_Y, 0x0078);
  } else {
    uint32_t v = ((uint32_t)obj_get(s, o, OBJ_X) << 16 | obj_get(s, o, OBJ_X_FRAC)) +
                 ((uint32_t)obj_get(s, o, OBJ_VX) << 16 | obj_get(s, o, OBJ_VX_FRAC));
    obj_set(s, o, OBJ_X_FRAC, (uint16_t)v);
    obj_set(s, o, OBJ_X, (uint16_t)(v >> 16));
  }
  jump_to(s, 0x0E877D);
}

/* 0E:B673 (the rest of 0E:B65D, X = the unit that landed): unless its $1E
 * is 1, when the 2 x 2 tiles 5 pixels above it are free (0E:B764), there
 * are fewer of the things it makes (7F:6417) than allowed (7F:6419) and it
 * has some left ($08): one fewer, $1E = 1, and a new one (template $04C4,
 * 0E:B7E5) there, counted, still, falling ($18 = -2). Next object. */
static void landed_make(Snes *s) {
  uint16_t o = s->cpu.x, k = obj_get(s, o, OBJ_COUNTER);
  if (k == 1) { jump_to(s, 0x0E877D); return; }
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, (uint16_t)(obj_get(s, o, OBJ_Y) - (k ? 5 : 6)));   /* (sbc with the cmp's carry) */
  nat_call_near(s, 0xB764);                                  /* N: not free (reads dp, keeps X) */
  bool free_ = !(s->cpu.p & FLAG_N);
  uint16_t max = nat_r16(s, 0x7F6419);
  if (free_) dp_set(s, 0x2B, max);
  uint16_t left = obj_get(s, o, OBJ_TARGET);
  if (free_ && nat_r16(s, 0x7F6417) < max && left) {
    obj_set(s, o, OBJ_TARGET, (uint16_t)(left - 1));
    obj_set(s, o, OBJ_COUNTER, 0x0001);
    s->cpu.x = 0x04C4;
    nat_call_near(s, 0xB7E5);                                /* the new one */
    uint16_t n = s->cpu.x;
    if (n != 0xFFFF) {
      nat_w16(s, 0x7F6417, (uint16_t)(nat_r16(s, 0x7F6417) + 1));
      obj_set(s, n, OBJ_X, dp_get(s, 0x08));
      obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
      obj_set(s, n, OBJ_VX, 0);
      obj_set(s, n, OBJ_VX_FRAC, 0);
      obj_set(s, n, OBJ_GOAL_X, 0);
      obj_set(s, n, OBJ_GOAL_Y, 0);
      obj_set(s, n, OBJ_VY, 0xFFFE);
    }
  }
  jump_to(s, 0x0E877D);
}

/* 0E:B65D (where 0E:B3EC's landing goes on): OBJ_GOAL_X = OBJ_ATTR, OBJ_ATTR
 * = OBJ_GOAL_Y (the landing pose's facing); then one time in 64 (random &
 * 63 = $19) 0E:B673 (above). Next object after. */
void kaw_landed(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  obj_set(s, o, OBJ_GOAL_X, obj_get(s, o, OBJ_ATTR));
  obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_GOAL_Y));
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 0x003F;
  nat_setp(s, FLAG_C, c->a >= 0x19); nat_nz16(s, (uint16_t)(c->a - 0x19));
  if (c->a == 0x19) { landed_make(s); return; }
  jump_to(s, 0x0E877D);
}

/* 0E:B6D8 (state handler): a unit maker waiting: its timer (OBJ_GOAL_Y,
 * $0C) counts down; then the next of 16 spawn slots (7F:6553, cycling).
 * When the slot's kind (7F:6523) is set, the object becomes a unit there:
 * handler 0E:B3EC, position from 7F:64C3 / 64F3 (15 higher), health 20,
 * animation $15E6 (with $1E clear, which happens one time in four) or
 * $1682; it walks left ($14 = -3, $0A = 0), or right with kind 2 ($14 = 3,
 * $0A = $4000, no y speed). */
void kaw_respawn_wait(Snes *s) {                             /* (clean C: registers dead at 877D) */
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_GOAL_Y) - 1);
  obj_set(s, o, OBJ_GOAL_Y, t);
  if (t & 0x8000) {
    uint16_t n = (uint16_t)((nat_r16(s, 0x7F6553) + 1) & 0x000F);
    nat_w16(s, 0x7F6553, n);
    uint16_t k = (uint16_t)(n << 1);
    dp_set(s, 0x08, k);
    uint16_t kind = nat_r16(s, 0x7F6523 + k);
    dp_set(s, 0x0E, kind);
    if (kind) {
      obj_set(s, o, OBJ_HANDLER, 0xB3EC);
      obj_set(s, o, OBJ_X, nat_r16(s, 0x7F64C3 + k));
      obj_set(s, o, OBJ_Y, (uint16_t)(nat_r16(s, 0x7F64F3 + k) - 0x000F));
      obj_set(s, o, OBJ_COUNTDOWN, 0x0014);
      nat_call_near(s, 0x9379);                               /* random (reads nothing, keeps X) */
      if ((s->cpu.a & 3) == 1) obj_set(s, o, OBJ_COUNTER, 0);
      obj_set(s, o, OBJ_PARTS, obj_get(s, o, OBJ_COUNTER) == 0 ? 0x15E6 : 0x1682);
      if (kind != 2) {
        obj_set(s, o, OBJ_VX, 0xFFFD);
        obj_set(s, o, OBJ_GOAL_X, 0);
      } else {
        obj_set(s, o, OBJ_VX, 0x0003);
        obj_set(s, o, OBJ_GOAL_X, 0x4000);
        obj_set(s, o, OBJ_VY, 0);
        obj_set(s, o, OBJ_VY_FRAC, 0);
      }
    }
  }
  jump_to(s, 0x0E877D);
}

/* 0E:B01E (in 0E:AFFD): it drops something (0E:B286; timer 50, animation
 * $20, handler 0E:B2F0) */
static void wander_drop(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_COUNTER, 0x0032);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  nat_call_near(s, 0xB286);                                  /* it drops something (keeps X) */
  obj_set(s, o, OBJ_HANDLER, 0xB2F0);
  jump_to(s, 0x0E877D);
}

/* 0E:B033 (in 0E:AFFD): it turns round; unless 0D:F66E says no (-1), it
 * attacks (animation $1310 / $10 / 3 / 6, handler 0E:B070, strength 8,
 * collision type $0C, $0A = 0) */
static void wander_turn(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) ^ 0x4000);
  nat_call_long(s, 0x0DF66E);                                /* (reads X, keeps it) */
  if (s->cpu.a != 0xFFFF) {
    obj_set(s, o, OBJ_PARTS, 0x1310);
    obj_set(s, o, OBJ_HANDLER, 0xB070);
    obj_set(s, o, OBJ_RECOVER, 0x0008);
    obj_set(s, o, OBJ_DRAW, 0x0010);
    obj_set(s, o, OBJ_COLLIDE, 0x000C);
    obj_set(s, o, OBJ_ANIM_STEP, 0x0003);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x0006);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_GOAL_X, 0);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:AFFD (state handler, X = a unit): while OBJ_COUNTER runs it waits;
 * then each frame one time in 256 (random byte = $66) it starts an action,
 * else one time in 32 (random & 31 = $19) it turns round (above). */
void kaw_unit_wander(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = obj_get(s, o, OBJ_COUNTER);
  c->a = n;
  if (n) { obj_set(s, o, OBJ_COUNTER, (uint16_t)(n - 1)); jump_to(s, 0x0E877D); return; }
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 0x00FF;
  nat_setp(s, FLAG_C, c->a >= 0x66); nat_nz16(s, (uint16_t)(c->a - 0x66));
  if (c->a == 0x66) { wander_drop(s); return; }
  c->a = dp_get(s, DP_RANDOM) & 0x001F;
  nat_setp(s, FLAG_C, c->a >= 0x19); nat_nz16(s, (uint16_t)(c->a - 0x19));
  if (c->a == 0x19) { wander_turn(s); return; }
  jump_to(s, 0x0E877D);
}

/* 0E:99C3 (state handler): one frame in two (random bit 0) an object
 * (template $0C78) appears at y = 10, x = camera x + a random byte (the
 * original also computes camera y - 100 and drops it). Next object after. */
void kaw_maybe_appear(Snes *s) {
  Cpu *c = &s->cpu;
  dp_set(s, DP_CUR_OBJ, c->x);
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 0x0001;
  nat_nz16(s, c->a);
  if (!c->a) { jump_to(s, 0x0E877D); return; }
  nat_call_near(s, CODE_RANDOM & 0xFFFF);                  /* x: camera x + random byte */
  c->x = dp_get(s, DP_CUR_OBJ);
  dp_set(s, 0x08, nat_adc16(s, dp_get(s, DP_CAMERA_X), (uint16_t)(c->a & 0x00FF), false));
  nat_adc16(s, dp_get(s, DP_CAMERA_Y), (uint16_t)~0x0064, c->p & FLAG_C);   /* (result unused) */
  c->a = 0x000A;
  dp_set(s, 0x0A, c->a);
  c->x = 0x0C78;
  nat_nz16(s, c->x);
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  if (c->x != 0xFFFF) {
    obj_set(s, c->x, OBJ_X, dp_get(s, 0x08));
    c->a = dp_get(s, 0x0A);
    obj_set(s, c->x, OBJ_Y, c->a);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:BB03 (state handler): start bobbing: OBJ_COUNTER = OBJ_GOAL_X,
 * handler 0E:BB0F */
void kaw_bob_start(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  obj_set(s, o, OBJ_COUNTER, obj_get(s, o, OBJ_GOAL_X));
  c->a = 0xBB0F;
  obj_set(s, o, OBJ_HANDLER, 0xBB0F);
  jump_to(s, 0x0E877D);
}

/* 0E:BB0F (state handler): bobbing: y = OBJ_GOAL_Y + the offset at 03:F58C
 * [OBJ_COUNTER], which steps by 2 and starts again at the table's 0 */
void kaw_bob(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, v;
  dp_set(s, DP_CUR_OBJ, o);
  while (!(v = nat_r16(s, 0x03F58C + obj_get(s, o, OBJ_COUNTER)))) obj_set(s, o, OBJ_COUNTER, 0);
  c->a = (uint16_t)(v + obj_get(s, o, OBJ_GOAL_Y));
  obj_set(s, o, OBJ_Y, c->a);
  obj_set(s, o, OBJ_COUNTER, (uint16_t)(obj_get(s, o, OBJ_COUNTER) + 2));
  jump_to(s, 0x0E877D);
}

/* 0E:D3B4 (in 0E:D39F): a spit (object $0B04) from its mouth (13 right
 * when facing right), 2 pixels down, moving 2 that way, y speed random
 * (the random number's low bits - 1, then the whole number as fraction),
 * then it moves (0E:8D29) */
static void idle_spit(Snes *s) {
  uint16_t o = s->cpu.x, rnd = random16(s);
  dp_set(s, 0x49, rnd);
  dp_set(s, 0x0E, sbc_carry(s, rnd & 0x0003, 0x0001));     /* (with the random's carry) */
  bool right = obj_get(s, o, OBJ_ATTR) & 0x4000;
  dp_set(s, 0x2B, (uint16_t)(obj_get(s, o, OBJ_X) + (right ? 0x0D : 0)));
  dp_set(s, 0x2F, (uint16_t)(obj_get(s, o, OBJ_Y) + 2));
  dp_set(s, 0x0C, right ? 0x0002 : 0xFFFE);
  s->cpu.x = 0x0B04;
  nat_call_near(s, 0xBD56);                                  /* the spit */
  uint16_t n = s->cpu.x;
  if (n != 0xFFFF) {
    obj_set(s, n, OBJ_X, dp_get(s, 0x2B));
    obj_set(s, n, OBJ_Y, dp_get(s, 0x2F));
    obj_set(s, n, OBJ_VX, dp_get(s, 0x0C));
    obj_set(s, n, OBJ_VY, dp_get(s, 0x0E));
    obj_set(s, n, OBJ_VY_FRAC, dp_get(s, 0x49));
    nat_call_near(s, 0x8D29);                                /* it moves (X = it) */
  }
  jump_to(s, 0x0E877D);
}

/* 0E:D39F (secondary handler of an idle unit's animation): when its parts
 * are done, it stops turning and its secondary handler goes back to
 * 0E:D359 (0E:D40D); else one time in 8 (random & 7 = 5) it spits
 * (0E:D3B4, above). Next object. */
void kaw_idle_anim(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = obj_get(s, c->x, OBJ_PARTS);
  nat_nz16(s, c->a);
  if (!c->a) {
    c->a = nat_r16(s, (uint16_t)(c->d + c->x + 0x0E)) & 0xFFFD;   /* D40D */
    nat_w16(s, (uint16_t)(c->d + c->x + 0x0E), c->a);
    c->a = 0xD359; nat_nz16(s, c->a);
    nat_w16(s, (uint16_t)(c->d + c->x + 0x1C), c->a);
    jump_to(s, 0x0E877D);
    return;
  }
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 7;
  nat_setp(s, FLAG_C, c->a >= 5); nat_nz16(s, (uint16_t)(c->a - 5));
  if (c->a == 5) { idle_spit(s); return; }
  jump_to(s, 0x0E877D);
}

/* 0E:B070 (state handler): OBJ_GOAL_X counts frames; when its parts are
 * done the unit goes back to wandering (handler 0E:AFFD, OBJ_GOAL_X = $FFFF,
 * part list $12FA, animation 1 / 20, collision type 3). Next object. */
void kaw_unit_action_end(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  obj_set(s, o, OBJ_GOAL_X, (uint16_t)(obj_get(s, o, OBJ_GOAL_X) + 1));
  c->a = obj_get(s, o, OBJ_PARTS);
  if (!c->a) {
    obj_set(s, o, OBJ_GOAL_X, 0xFFFF);
    obj_set(s, o, OBJ_RECOVER, 0);
    obj_set(s, o, OBJ_HANDLER, 0xAFFD);
    obj_set(s, o, OBJ_COLLIDE, 3);
    obj_set(s, o, OBJ_PARTS, 0x12FA);
    obj_set(s, o, OBJ_DRAW, 0x0030);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x0014);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    c->a = 0x0014;
  }
  jump_to(s, 0x0E877D);
}

/* 0E:B1E2 (the rest of 0E:B199): the tile one to the right must have
 * attribute bit 0 too (and not be the tile at DB $07DB), the tiles above
 * the spot and above-left none of bits 0-2 and 15; then the object goes
 * there (x rounded down to 8, y rounded down to 8 and 16 higher), handler
 * 0E:B257, timer ($1E) 50, and 0E:B286. Next object. */
static uint16_t spot_attr(Snes *s, uint16_t tile) { return dbx_get(s, W_TILE_ATTR, ((tile & 0x03FF) << 1)); }
static void random_spot_place(Snes *s) {
  uint16_t o = s->cpu.x, at = dp_get(s, 0x0C);
  uint16_t right = db_get(s, (uint16_t)(at + 2));          /* (iny ; iny ; lda $0000,y: no carry) */
  if (right == db_get(s, 0x07DB) || !(spot_attr(s, right) & 0x0001)) { jump_to(s, 0x0E877D); return; }
  at = (uint16_t)(at - 0x0200);                              /* the row above */
  dp_set(s, 0x0C, at);
  if ((spot_attr(s, db_get(s, at)) & 0x8007) || (spot_attr(s, db_get(s, (uint16_t)(at - 2))) & 0x8007)) {
    jump_to(s, 0x0E877D);
    return;
  }
  obj_set(s, o, OBJ_X, dp_get(s, 0x08) & 0xFFF8);
  obj_set(s, o, OBJ_Y, (uint16_t)((dp_get(s, 0x0A) & 0xFFF8) - 0x0010));
  obj_set(s, o, OBJ_HANDLER, 0xB257);
  obj_set(s, o, OBJ_COUNTER, 0x0032);
  nat_call_near(s, 0xB286);                                  /* (X = it) */
  jump_to(s, 0x0E877D);
}

/* 0E:B199 (state handler): each frame a random map spot (x < $800, y <
 * $200; dp $08, $0A, its address in dp $0C); when the tile there has
 * attribute bit 0 (and isn't the tile at DB $07DB), 0E:B1E2 (above).
 * Next object. */
void kaw_random_spot(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x08, c->a & 0x07FF);
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  dp_set(s, 0x0A, c->a & 0x01FF);
  nat_w16(s, db | 0x1C7D, 0);
  nat_w16(s, db | 0x1C7E, (uint16_t)((dp_get(s, 0x0A) >> 2) & 0x00FE));
  uint16_t at = (uint16_t)((((dp_get(s, 0x08) >> 2) & 0x01FE) | nat_r16(s, db | 0x1C7D)) + 0x2000);
  c->y = at;
  dp_set(s, 0x0C, at);
  uint16_t tile = nat_r16(s, db | at), keep = nat_r16(s, db | 0x07DB);
  nat_setp(s, FLAG_C, tile >= keep); nat_nz16(s, (uint16_t)(tile - keep));
  c->a = tile;
  if (tile == keep) { jump_to(s, 0x0E877D); return; }
  c->y = (uint16_t)((tile & 0x03FF) << 1);
  c->a = nat_r16(s, db | (uint16_t)(W_TILE_ATTR + c->y)) & 1;
  nat_nz16(s, c->a);
  if (c->a) { random_spot_place(s); return; }
  jump_to(s, 0x0E877D);
}

/* 0E:87F5 (state handler, X = a unit on a ladder): 0E:A549 (marker
 * checks; non-zero: done this frame), 0E:AFCD (state effects); OBJ_MOVE bits
 * 15 / 14 set the climbing direction (OBJ_VY 1 down / -1 up). The map tiles
 * around it (0E:E213's address: dp $BE, $C0, $C2, the row below in $BC);
 * while a ladder tile (attribute bit 6) is under (climbing down) or at / under
 * it (climbing up) it climbs (y += velocity, 16.16). Off the ladder
 * (0E:889C) it stops climbing (one pixel lower going up) and walks again
 * (handler 0E:A1F0). */
void kaw_climb(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  nat_call_near(s, 0xA549);
  if (!(c->p & FLAG_Z)) { jump_to(s, 0x0E877D); return; }
  nat_call_near(s, 0xAFCD);
  uint16_t o = c->x, mv = obj_get(s, o, OBJ_MOVE) & 0xC000;
  if (mv) obj_set(s, o, OBJ_VY, (mv & 0x8000) ? 0x0001 : 0xFFFF);
  nat_w16(s, db | 0x1C7D, 0);                              /* 0E:E213's address, inline */
  nat_w16(s, db | 0x1C7E, (uint16_t)((obj_get(s, o, OBJ_Y) >> 2) & 0x00FE));
  uint16_t at = (uint16_t)(((((obj_get(s, o, OBJ_X) >> 2) - 1) & 0x01FE) | nat_r16(s, db | 0x1C7D)) + 0x2200);
  c->y = at;
  dp_set(s, 0xBE, nat_r16(s, db | at));
  dp_set(s, 0xC0, nat_r16(s, db | (uint16_t)(at + 2)));
  dp_set(s, 0xC2, nat_r16(s, db | (uint16_t)(at + 4)));
  dp_set(s, 0xBC, nat_r16(s, db | (uint16_t)(at + 0x200)));
  bool up = obj_get(s, o, OBJ_VY) & 0x8000, ladder;
  #define LADDER(t) ((c->y = (uint16_t)(((t) & 0x03FF) << 1)), (c->a = nat_r16(s, db | (uint16_t)(W_TILE_ATTR + c->y)) & 0x0040) != 0)
  if (!up) ladder = LADDER(nat_r16(s, db | (uint16_t)(at + 0x200)));
  else ladder = LADDER(nat_r16(s, db | at)) || LADDER(dp_get(s, 0xBC));
  #undef LADDER
  nat_nz16(s, c->a);
  if (!ladder) {                                           /* 0E:889C: off the ladder */
    if (obj_get(s, o, OBJ_VY) == 0xFFFF) obj_set(s, o, OBJ_Y, (uint16_t)(obj_get(s, o, OBJ_Y) + 1));
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
    obj_set(s, o, OBJ_PARTS, 0);
    c->a = obj_get(s, o, OBJ_MOVE) & 0x3FFF;
    obj_set(s, o, OBJ_MOVE, c->a);
    obj_set(s, o, OBJ_VY, 0);
    obj_set(s, o, OBJ_VY_FRAC, 0);
    jump_to(s, 0x0E877D);
    return;
  }
  uint32_t v = ((uint32_t)obj_get(s, o, OBJ_Y) << 16 | obj_get(s, o, OBJ_Y_FRAC)) +
               ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC));
  obj_set(s, o, OBJ_Y_FRAC, (uint16_t)v);
  c->a = (uint16_t)(v >> 16);
  obj_set(s, o, OBJ_Y, c->a);
  jump_to(s, 0x0E877D);
}

/* ---- 0E:8AFE: fire ---- */

static uint16_t map_word(Snes *s, uint16_t a) { return nat_r16(s, ((uint32_t)s->cpu.db << 16) | a); }
static uint16_t tile_attr(Snes *s, uint16_t tile) {
  s->cpu.y = (uint16_t)((tile & 0x03FF) << 1);
  return map_word(s, (uint16_t)(W_TILE_ATTR + s->cpu.y));
}

/* 0E:8C48 (jsr, X = a fire, Y = a map offset, dp $2B / $2F = a position):
 * when the tile there burns (attribute bit 11) and isn't burning yet
 * (W_MAP_COPY bit 13), a new fire (template $0144) starts there, burning
 * 16-23 frames (OBJ_COUNTER), its map offset in OBJ_TARGET. dp $49 = 1 when
 * the tile doesn't burn or burns now (not when the spawn failed). X kept. */
void kaw_fire_spread(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, at = c->y;
  dp_set(s, DP_CUR_OBJ, o);
  dp_set(s, 0x31, at);
  c->y = nat_adc16(s, at, 0x2000, false);                  /* (V of this add stays) */
  uint16_t attr = tile_attr(s, map_word(s, c->y)) & 0x0800;
  nat_setp(s, FLAG_C, false);                              /* (asl) */
  c->x = o;
  bool spread = attr && !(wram_get(s, (W_MAP_COPY + at) & 0x1FFFF) & 0x2000);
  if (spread) {
    c->a = 0;                                              /* (and #$2000) */
    c->x = 0x0144;
    nat_nz16(s, c->x);
    nat_call_near(s, CODE_SPAWN & 0xFFFF);
    uint16_t f = c->x;
    if (f == 0xFFFF) {                                     /* 0E:8CB7 */
      nat_setp(s, FLAG_C, true);
      c->x = dp_get(s, DP_CUR_OBJ);
      nat_nz16(s, c->x);
      nat_rts(s);
      return;
    }
    wram_set(s, (W_MAP_COPY + at) & 0x1FFFF, (uint16_t)(wram_get(s, (W_MAP_COPY + at) & 0x1FFFF) | 0x2000));
    c->x = f;
    nat_call_near(s, CODE_RANDOM & 0xFFFF);
    obj_set(s, f, OBJ_COUNTER, nat_adc16(s, (uint16_t)(c->a & 7), 0x0010, false));
    obj_set(s, f, OBJ_X, dp_get(s, 0x2B));
    obj_set(s, f, OBJ_Y, dp_get(s, 0x2F));
    obj_set(s, f, OBJ_TARGET, dp_get(s, 0x31));
    obj_set(s, f, OBJ_ATTR, 0);
  }
  c->a = 1;                                                /* 0E:8CAF */
  dp_set(s, 0x49, 1);
  c->x = dp_get(s, DP_CUR_OBJ);
  nat_nz16(s, c->x);
  nat_rts(s);
}

/* 0E:8AFE (state handler, X = a fire): OBJ_COUNTER counts down; at 14 the
 * fire tries to spread to the tiles above, below, right and left of its
 * map offset (OBJ_TARGET; 0E:8C48), noting in OBJ_LAYER bits 1-4 the sides
 * done; below 2 it tries again (every 5 frames, up to 90 times) until all
 * four are done, then the tile burns out: the copy of the map loses the
 * burning bit and the tile becomes its burnt version (7E:E900 by tile
 * attribute), and the fire is freed; a burnt tile that burns again
 * (never seen in play) starts the fire over (counter $14, no sides done).
 * Next object after. */
void kaw_fire(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x, n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, n);
  c->a = n;
  nat_setp(s, FLAG_C, n >= 0x0E); nat_nz16(s, (uint16_t)(n - 0x0E));
  if (n != 0x0E) {
    nat_setp(s, FLAG_C, n >= 2); nat_nz16(s, (uint16_t)(n - 2));
    if (n >= 2) { jump_to(s, 0x0E877D); return; }
    /* 0E:8B9F: all four sides done, or 90 tries: burn out */
    c->a = obj_get(s, o, OBJ_LAYER) & 0x001E;
    bool out = c->a == 0x001E;
    if (!out) {
      obj_set(s, o, OBJ_COUNTER, 5);
      uint16_t k = (uint16_t)(obj_get(s, o, OBJ_ATTR) + 1);
      obj_set(s, o, OBJ_ATTR, k);
      out = k == 0x005A;
    }
    if (out) {
      obj_set(s, o, OBJ_ATTR, 0);                          /* 0E:8BBA */
      uint16_t at = obj_get(s, o, OBJ_TARGET);
      nat_push8(s, (uint8_t)(o >> 8)); nat_push8(s, (uint8_t)o);   /* phx */
      c->x = at;
      uint16_t cp = (uint16_t)(wram_get(s, (W_MAP_COPY + at) & 0x1FFFF) & 0xDFFF);
      wram_set(s, (W_MAP_COPY + at) & 0x1FFFF, cp);
      dp_set(s, 0x0C, cp);
      uint16_t y = nat_adc16(s, at, 0x2000, false);
      uint16_t tile = map_word(s, y);
      nat_push8(s, (uint8_t)(y >> 8)); nat_push8(s, (uint8_t)y);   /* phy */
      c->a = tile_attr(s, tile) & 0x1000;
      nat_nz16(s, c->a);
      if (!c->a) {                                         /* 0E:8C16: the copy's word back */
        nat_pull8(s); nat_pull8(s);                        /* ply */
        c->y = y;
        c->a = dp_get(s, 0x0C);
        nat_w16(s, ((uint32_t)c->db << 16) | y, c->a);
      } else {
        uint16_t burnt = wram_get(s, (uint32_t)(0xE900 + c->y));
        dp_set(s, 0x0C, burnt);
        nat_pull8(s); nat_pull8(s);                        /* ply */
        c->y = y;
        uint16_t keep = (burnt & 0x1C00) ? 0xC000 : 0xDC00;
        c->a = (uint16_t)((map_word(s, y) & keep) | burnt);
        nat_w16(s, ((uint32_t)c->db << 16) | y, c->a);
        wram_set(s, (W_MAP_COPY + at) & 0x1FFFF, c->a);
      }
      c->a = tile_attr(s, map_word(s, y)) & 0x0800;        /* 0E:8C1E */
      nat_nz16(s, c->a);
      if (c->a) {                                         /* 0E:8C2E: it burns again (never seen in play) */
        nat_pull8(s); nat_pull8(s);                        /* plx */
        c->x = o;
        c->y = (uint16_t)((map_word(s, y) & 0x03FF) << 1);
        obj_set(s, o, OBJ_COUNTER, 0x0014);
        c->a = (uint16_t)(obj_get(s, o, OBJ_LAYER) & 0xFFE1);   /* (and #$ffe1, then stz) */
        nat_nz16(s, c->a);
        obj_set(s, o, OBJ_LAYER, 0);
        jump_to(s, 0x0E877D);
        return;
      }
      nat_pull8(s); nat_pull8(s);                          /* plx */
      c->x = o;
      c->y = map_word(s, 0x0114);
      nat_call_near(s, 0x8FF9);
      jump_to(s, 0x0E877D);
      return;
    }
  }
  /* 0E:8B12: spread up, down, right, left */
  static const int16_t dx[4] = { 0, 0, 8, -8 }, dy[4] = { -8, 8, 0, 0 }, dm[4] = { -0x200, 0x200, 2, -2 };
  for (int side = 0; side < 4; side++) {
    dp_set(s, 0x49, 0);
    o = c->x;
    dp_set(s, 0x2B, (uint16_t)(obj_get(s, o, OBJ_X) + dx[side]));
    dp_set(s, 0x2F, (uint16_t)(obj_get(s, o, OBJ_Y) + dy[side]));
    c->y = (uint16_t)(obj_get(s, o, OBJ_TARGET) + dm[side]);
    nat_call_near(s, 0x8C48);
    c->a = 0;                                              /* lda $49 ; beq / lda ; ora ; sta */
    if (dp_get(s, 0x49)) { c->a = (uint16_t)(obj_get(s, c->x, OBJ_LAYER) | (2 << side)); obj_set(s, c->x, OBJ_LAYER, c->a); }
  }
  dp_set(s, 0x49, 0);
  jump_to(s, 0x0E877D);
}

/* 0E:BA31 (state handler): the grid walker (0D:F2A8), next object */
void kaw_grid_walk_handler(Snes *s) {
  nat_call_long(s, 0x0DF2A8);
  jump_to(s, 0x0E877D);
}

/* 0E:9211 (state handler): blinking map tiles (0D:F547), next object */
void kaw_blink_handler(Snes *s) {
  nat_call_long(s, 0x0DF547);
  jump_to(s, 0x0E877D);
}

/* 0E:D491 (secondary handler): three chances of a sparkle (0E:9843) moving
 * up 4 pixels a frame, then on to the object's handler (0E:8778) */
void kaw_triple_sparkle(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = 0xFFFC;
  nat_nz16(s, c->a);
  dp_set(s, 0x0C, 0xFFFC);
  dp_set(s, 0x0E, 0);
  for (int i = 0; i < 3; i++) nat_call_near(s, 0x9843);
  jump_to(s, 0x0E8778);
}

/* spawn template t and give it position (dp $08, $0A) and velocity ($0C,
 * $0E), read after the spawn as the original does; the object or $FFFF.
 * Flags as cpx #$FFFF leaves them (C = Z = failed). */
static uint16_t spawn_moving(Snes *s, uint16_t t) {
  Cpu *c = &s->cpu;
  c->x = t;
  nat_nz16(s, t);                                          /* ldx #t */
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t p = c->x;
  nat_setp(s, FLAG_C, p == 0xFFFF); nat_nz16(s, (uint16_t)(p + 1));
  if (p == 0xFFFF) return p;
  obj_set(s, p, OBJ_X, dp_get(s, 0x08));
  obj_set(s, p, OBJ_Y, dp_get(s, 0x0A));
  obj_set(s, p, OBJ_VX, dp_get(s, 0x0C));
  c->a = dp_get(s, 0x0E);
  obj_set(s, p, OBJ_VY, c->a);
  return p;
}

/* 0E:B92A (jsr): a puff of smoke (template $0404) at (dp $08, $0A) moving
 * ($0C, $0E). X kept; C = the spawn failed. */
void kaw_spawn_puff(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  spawn_moving(s, 0x0404);
  c->x = o;
  nat_nz16(s, o);                                          /* plx */
  nat_rts(s);
}

/* 0E:B896 (state handler of firing units, X = the unit): one time in 128
 * (random & 127 = 10) the unit fires: a puff at its front (x + 11 or x - 4
 * by facing, y - 2), then a shot (template $0584) at x - 6 / x + 16 (+1 when
 * the puff failed: the original's adc follows the puff's cpx), y + 7, moving
 * 4 pixels a frame forward. Then on to 0E:B309; registers and flags as the
 * original. */
void kaw_unit_fire(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  dp_set(s, 0x45, o);
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t r = c->a & 0x007F;
  c->a = r;
  nat_setp(s, FLAG_C, r >= 0x0A); nat_nz16(s, (uint16_t)(r - 0x0A));   /* cmp #$000a */
  if (r != 0x0A) { jump_to(s, 0x0EB309); return; }
  bool flip = obj_get(s, o, OBJ_ATTR) & 0x4000;
  uint16_t x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x08, flip ? nat_adc16(s, x, (uint16_t)~4, true) : nat_adc16(s, x, 11, false));
  dp_set(s, 0x0A, nat_adc16(s, y, (uint16_t)~2, true));
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0E, 0);
  c->x = o;
  nat_call_near(s, 0xB92A);
  bool carry = c->p & FLAG_C;
  x = obj_get(s, o, OBJ_X); y = obj_get(s, o, OBJ_Y);
  dp_set(s, 0x08, flip ? nat_adc16(s, x, 0x10, carry) : nat_adc16(s, x, (uint16_t)~6, true));
  dp_set(s, 0x0A, nat_adc16(s, y, 7, false));
  c->a = flip ? 0x0004 : 0xFFFC;
  dp_set(s, 0x0C, c->a);
  nat_nz16(s, c->a);
  dp_set(s, 0x0E, 0);
  spawn_moving(s, 0x0584);
  c->x = dp_get(s, 0x45);
  nat_nz16(s, c->x);
  jump_to(s, 0x0EB309);
}

/* 0E:9F07 (secondary handler of shooting units, X = the unit): on the
 * ground (OBJ_VY = 0), one time in 32 (random & 31 = 13), a walking unit
 * (handler 0E:A1F0) stops (waiting flags) and gets ready to shoot: secondary
 * handler 0E:9F54, part list $0A09, drawing flags $30, animation 1 / 5 from
 * 0, countdown 50. Then on to the next object (0E:877D); A as the original. */
void kaw_unit_ready_shoot(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  c->a = obj_get(s, o, OBJ_VY);
  if (c->a) { jump_to(s, 0x0E877D); return; }
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  c->a &= 0x001F;
  if (c->a != 0x000D) { jump_to(s, 0x0E877D); return; }
  c->a = obj_get(s, o, OBJ_HANDLER);
  if (c->a == 0xA1F0) {
    obj_set(s, o, OBJ_MOVE, (uint16_t)(obj_get(s, o, OBJ_MOVE) | MOVE_STOPPED));
    obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) | TILE_WAITING));
    obj_set(s, o, OBJ_HANDLER2, 0x9F54);
    obj_set(s, o, OBJ_PARTS, 0x0A09);
    obj_set(s, o, OBJ_DRAW, 0x0030);
    obj_set(s, o, OBJ_ANIM_STEP, 1);
    obj_set(s, o, OBJ_ANIM_PERIOD, 5);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_COUNTER, 0x0032);
    c->a = 0x0032;
  }
  jump_to(s, 0x0E877D);
}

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

/* ---- 0E:B3EC: a unit falling to the ground ---- */

static uint16_t tile_attr_of(Snes *s, uint16_t word, uint16_t *y) {   /* lda (w & $3ff) * 2 ; tay ; lda $e100,y */
  *y = (uint16_t)((word & 0x03FF) << 1);
  return nat_r16(s, ((uint32_t)s->cpu.db << 16) + W_TILE_ATTR + *y);
}

/* 0E:B5FD: the landing pose on a slope: OBJ_PARTS from 0E:BC00 (or 0E:BC0E
 * when OBJ_COUNTER is set) by the slope (DB $011C / 4), and OBJ_GOAL_Y (the
 * next OBJ_ATTR) = facing by the slope's direction (dp $BC bit 14) */
static void slope_pose(Snes *s, uint16_t o) {
  uint32_t db = (uint32_t)s->cpu.db << 16;
  uint16_t k = (uint16_t)(nat_r16(s, db | 0x011C) >> 2);
  dp_set(s, 0x45, k);
  obj_set(s, o, OBJ_PARTS, nat_r16(s, (obj_get(s, o, OBJ_COUNTER) ? 0x0EBC0E : 0x0EBC00) + k));
  obj_set(s, o, OBJ_GOAL_Y, (dp_get(s, 0xBC) & 0x4000) ? 0x2600 : 0x6600);
}

/* 0E:B3EC: moves (0E:8D29), then looks at the map tiles around the unit
 * (dp $BE, $C2, $BC: three rows, the column ahead in its x direction):
 * walls push it up 8 pixels (and look again); with nothing solid below it
 * falls faster (vy += 1/4 pixel a frame); flat ground lands it (tile row,
 * landing pose); slopes (tile attribute bits 4-6, heights at 7E:F100 /
 * F180) put it on the slope's height. Special tiles ($1C9, $1CA, or bit 0
 * of the attribute while OBJ_COUNTDOWN is 0) switch it to 0E:B637. Then
 * the common part at 0E:B65D (original). Fields used their own way here:
 * OBJ_GOAL_X = the next OBJ_ATTR, OBJ_GOAL_Y = the facing to take. */
void kaw_fall_to_ground(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint32_t db = (uint32_t)c->db << 16;
  obj_set(s, o, OBJ_DRAW, 0x0030);
  obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_GOAL_X));
  if (obj_get(s, o, OBJ_COUNTDOWN)) obj_set(s, o, OBJ_COUNTDOWN, (uint16_t)(obj_get(s, o, OBJ_COUNTDOWN) - 1));
  nat_call_near(s, 0x8D29);                               /* move */
  c->x = o;
  uint16_t y_reg, a, be, c2, bc;
  for (;;) {                                              /* 0E:B3FE */
    uint16_t x = obj_get(s, o, OBJ_X), y = obj_get(s, o, OBJ_Y);
    uint16_t tx = (uint16_t)((((x >> 2) + ((obj_get(s, o, OBJ_VX) & 0x8000) ? -1 : 1))) & 0x01FE);
    nat_w16(s, db | 0x1C7D, 0);
    nat_w16(s, db | 0x1C7E, (uint16_t)((y >> 2) & 0x00FE));
    y_reg = (uint16_t)((tx | nat_r16(s, db | 0x1C7D)) + 0x2000);
    be = nat_r16(s, db + 0x0002u + y_reg); dp_set(s, 0xBE, be);
    c2 = nat_r16(s, db + 0x0202u + y_reg); dp_set(s, 0xC2, c2);
    bc = nat_r16(s, db + 0x0402u + y_reg); dp_set(s, 0xBC, bc);
    if (!obj_get(s, o, OBJ_COUNTDOWN)) {
      bool special = tile_attr_of(s, bc, &y_reg) & 1;
      if (special) {                                      /* 0E:B4E6 */
        dp_set(s, 0x08, 0x1F); dp_set(s, 0x0A, 0x1F);
        c->a = 0x1F; c->y = y_reg;
        nat_call_near(s, 0x95F3);
        c->x = o;
        goto to_b637;
      }
      uint16_t t = c2 & 0x03FF, u = bc & 0x03FF;
      if (t == 0x01C9 || t == 0x01CA || u == 0x01C9 || u == 0x01CA) { c->y = y_reg; goto to_b637; }
    }
    if (tile_attr_of(s, be, &y_reg) & 0x8008) {           /* a wall: up 8 and look again */
      obj_set(s, o, OBJ_Y, (uint16_t)(y - 8));
      continue;
    }
    break;
  }
  uint16_t below = tile_attr_of(s, bc, &y_reg);           /* 0E:B4AD */
  dp_set(s, 0x45, below);
  if (!(below & 0x8009)) goto fall;
  uint16_t ahead = tile_attr_of(s, c2, &y_reg);           /* 0E:B4C1 */
  if (ahead & 0x8008) {
    if (!(ahead & 0x0078)) {                             /* 0E:B4DB: a wall ahead: up 8 (never seen in play) */
      a = nat_adc16(s, obj_get(s, o, OBJ_Y), (uint16_t)~0x0008, true);   /* sec ; sbc #8 */
      obj_set(s, o, OBJ_Y, a);
      goto tail;
    }
    /* 0E:B56C: a slope ahead */
    uint16_t k = (uint16_t)((ahead & 0x0070) >> 1);
    dp_set(s, 0x45, k);
    bool facing = obj_get(s, o, OBJ_ATTR) & 0x4000, slope = c2 & 0x4000;
    if (facing == slope) { a = (uint16_t)(c2 & 0x4000); goto stop; }
    nat_w16(s, db | 0x011C, k);
    y_reg = (uint16_t)((((obj_get(s, o, OBJ_X) & 7) + k)) << 1);
    uint16_t h = nat_r16(s, db + (slope ? 0xF180u : 0xF100u) + y_reg);
    a = (uint16_t)(((obj_get(s, o, OBJ_Y) - 8) & 0xFFF8) | h);
    obj_set(s, o, OBJ_Y, a);
    goto stop;
  }
  /* 0E:B50E: the ground below */
  if (!(below & 0x0078)) {                                /* flat: land on the tile row */
    obj_set(s, o, OBJ_Y, (uint16_t)(obj_get(s, o, OBJ_Y) & 0xFFF8));
    a = obj_get(s, o, OBJ_COUNTER) ? 0x1682 : 0x15E6;
    obj_set(s, o, OBJ_PARTS, a);
    goto stop;
  }
  {                                                       /* a slope below */
    uint16_t k = (uint16_t)((below & 0x0070) >> 1);
    nat_w16(s, db | 0x011C, k);
    slope_pose(s, o);
    y_reg = (uint16_t)(((obj_get(s, o, OBJ_X) & 7) | nat_r16(s, db | 0x011C)) << 1);
    uint16_t h = nat_r16(s, db + ((bc & 0x4000) ? 0xF180u : 0xF100u) + y_reg);
    uint16_t yy = obj_get(s, o, OBJ_Y);
    if (((uint16_t)((yy & 7) - h)) & 0x8000) goto fall;   /* above the slope's height: still falling */
    a = (uint16_t)((yy & 0xFFF8) | h);
    obj_set(s, o, OBJ_Y, a);
    goto tail;
  }
stop:                                                     /* 0E:B5E1: no vertical speed */
  obj_set(s, o, OBJ_VY, 0);
  obj_set(s, o, OBJ_VY_FRAC, 0);
  goto tail;
fall: {                                                   /* 0E:B5EB: gravity */
    uint32_t v = ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC)) + 0x4000;
    obj_set(s, o, OBJ_VY_FRAC, (uint16_t)v);
    a = (uint16_t)(v >> 16);
    obj_set(s, o, OBJ_VY, a);
  }
tail:
  c->a = a; c->x = o; c->y = y_reg;
  c->pc = 0xB65D;                                         /* the common part (original) */
  return;
to_b637:                                                  /* 0E:B4F0 */
  obj_set(s, o, OBJ_GOAL_Y, (obj_get(s, o, OBJ_VX) & 0x8000) ? 4 : 6);
  obj_set(s, o, OBJ_HANDLER, 0xB637);
  c->a = 0xB637; c->x = o;
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:C005 (jsr, A = a sound, X = the object making it): the sound (masked by
 * 7F:65E9, dp $C6) is played when the object is near the view: dx = camera
 * x + 128 - x, dy = camera y + 70 - y (one's complement when negative); when
 * |dx| < $F0 and |dy| / 16 < 15, an entry of the table at 00:8FC1 (left of
 * centre: 00:90C1) by (|dx| & $F0) | |dy| / 16 goes with it to the sound CPU
 * (0E:BFDC: port 2 = the entry, port 1 = the sound, +1 every other call by
 * the toggle at dp $10). X, Y and P kept; A as the original leaves it. */
static uint8_t sound_send(Snes *s, uint8_t snd, uint8_t entry) {
  uint8_t t = (uint8_t)(nat_r8(s, 0x000010) ^ 1);
  nat_w8(s, 0x000010, t);
  nat_w8(s, 0x002142, entry);
  uint8_t port1 = (uint8_t)(snd + (t & 1));
  nat_w8(s, 0x002141, port1);
  return port1;
}
void kaw_sound_at(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t o = c->x;
  uint16_t snd = (uint16_t)(c->a & wram_get(s, W7F(0x65E9)));
  dp_set(s, 0xC6, snd);
  dp_set(s, 0xC4, 0);
  uint16_t dx = (uint16_t)(dp_get(s, DP_CAMERA_X) + 0x80 - obj_get(s, o, OBJ_X));
  bool right = dx & 0x8000;
  if (right) dx ^= 0xFFFF;
  c->a = dx;
  if (dx >= 0x00F0) goto out;
  dp_set(s, 0xC8, dx & 0x00F0);
  uint16_t dy = (uint16_t)(dp_get(s, DP_CAMERA_Y) + 0x46 - obj_get(s, o, OBJ_Y));
  if (dy & 0x8000) dy ^= 0xFFFF;
  uint16_t v = (uint16_t)((dy >> 4) + dp_get(s, 0xC4));
  c->a = v;
  if (v >= 0x000F) goto out;
  uint16_t idx = (uint16_t)((v & 0x000F) | dp_get(s, 0xC8));
  uint8_t entry = nat_r8(s, (right ? 0x0090C1u : 0x008FC1u) + idx);   /* sep #$20 ; lda ; tay (B = 0) */
  c->a = sound_send(s, (uint8_t)snd, entry);               /* 0E:BFDC */
out:
  nat_rts(s);
}

/* 0E:BFDC (jsr, 8-bit A; X = the sound, Y = the entry): a sound effect to
 * the sound CPU: port 2 = Y, port 1 = X, + 1 every other call (the toggle,
 * bit 0 of 00:0010) so that the same sound twice is seen as new. A (low
 * byte) = port 1, N Z from it; X, Y, C, V kept. 0E:C09E: the same, jsl. */
static bool sound_effect_checkable(Snes *s) { return (s->cpu.p & FLAG_M) != 0; }
static void sound_effect(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t v = sound_send(s, (uint8_t)c->x, (uint8_t)c->y);
  c->a = (uint16_t)((c->a & 0xFF00) | v);
  nat_nz8(s, v);
}
void kaw_sound_effect(Snes *s) { sound_effect(s); nat_rts(s); }
void kaw_sound_effect_long(Snes *s) { sound_effect(s); nat_rtl(s); }
bool kaw_sound_effect_checkable(Snes *s) { return sound_effect_checkable(s); }

/* 0E:9375 (jsl): the random number routine (jsr $9379 ; rtl) */
void kaw_random_long(Snes *s) {
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  nat_rtl(s);
}

/* ---- 0E:C0A4: the sound CPU's program uploaded (0E:BF8F, at boot) ----
 *
 * The SPC700 boot ROM's transfer protocol: wait for $BBAA on ports 0-1, then
 * blocks from [$14],y (a length, then the address, on ports 2-3; port 1 = 1
 * while there's data), each byte sent with a counter on port 0 that the
 * sound CPU echoes back. Every step waits for that echo, so these natives
 * start at the waits (0E:C0AD, C0C5, C0D5, C0FE; the routine's php / setup
 * and its plp / rts stay original) and let emulated time pass while they
 * poll, so the sound CPU runs and answers. In normal play one call goes on
 * through the bytes until the end of the current scanline, then leaves at
 * the wait it's at, so line events and frames happen as they would; under
 * verify it does one step, as far as the original goes before reaching a
 * wait again. The polls read the port when the original's cmp does (its
 * opcode and operand fetched from slow ROM first: 24 master cycles, then 6
 * for the I/O read), so the echo is seen on the same poll; the other times
 * charged are approximate (time isn't compared). */
enum { UPLOAD_READ = 30, UPLOAD_BNE = 22, UPLOAD_STEP = 120 };   /* master cycles */

static uint8_t upload_byte(Snes *s) {                        /* lda [$14],y (8-bit) ; iny */
  Cpu *c = &s->cpu;
  uint32_t a = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x16)) << 16 | nat_dp16(s, 0x14)) + c->y;
  c->y++;
  return nat_r8(s, a & 0xFFFFFF);
}
static uint16_t upload_word(Snes *s) {                       /* lda [$14],y (16-bit) ; iny ; iny */
  Cpu *c = &s->cpu;
  uint32_t a = ((uint32_t)nat_r8(s, (uint16_t)(c->d + 0x16)) << 16 | nat_dp16(s, 0x14)) + c->y;
  c->y += 2;
  return nat_r16(s, a & 0xFFFFFF);
}
static void upload_set_lo(Snes *s, uint8_t v) { s->cpu.a = (uint16_t)((s->cpu.a & 0xFF00) | v); }
static void upload_xba(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = (uint16_t)((c->a << 8) | (c->a >> 8));
  nat_nz8(s, (uint8_t)c->a);
}
static void upload_adc8(Snes *s, uint8_t b) {                /* adc #b (8-bit, binary) */
  Cpu *c = &s->cpu;
  uint8_t a = (uint8_t)c->a;
  unsigned r = a + b + ((c->p & FLAG_C) ? 1 : 0);
  nat_setp(s, FLAG_C, r > 0xFF);
  nat_setp(s, FLAG_V, (~(a ^ b) & (a ^ r) & 0x80) != 0);
  upload_set_lo(s, (uint8_t)r); nat_nz8(s, (uint8_t)r);
}

/* 0E:C0DE: a block's header (from the start or after a block's end):
 * pha ; its length to X, its address to ports 2-3, port 1 = 1 if the length
 * is not 0 (V = the same), pla to port 0; then the wait at 0E:C0FE */
static uint16_t upload_header(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w8(s, c->s, (uint8_t)c->a); c->s--;                    /* pha (8-bit) */
  c->p &= (uint8_t)~FLAG_M;
  c->x = upload_word(s);
  c->a = upload_word(s);
  nat_w16(s, 0x002142, c->a);
  c->p |= FLAG_M;
  bool more = c->x >= 1;                                     /* cpx #$0001 */
  upload_set_lo(s, more ? 1 : 0);                            /* lda #0 ; rol */
  nat_setp(s, FLAG_C, false);
  nat_w8(s, 0x002141, (uint8_t)c->a);
  upload_adc8(s, 0x7F);                                      /* V = more */
  c->s++; upload_set_lo(s, nat_r8(s, c->s));                 /* pla */
  nat_nz8(s, (uint8_t)c->a);
  nat_w8(s, 0x002140, (uint8_t)c->a);
  return 0xC0FE;
}
/* 0E:C0CB: a byte out (counter on port 0, data on port 1); dex; the next
 * byte read (0E:C0C0) and its wait, or the block's end and its wait */
static uint16_t upload_send(Snes *s) {
  Cpu *c = &s->cpu;
  nat_w16(s, 0x002140, c->a);                                /* rep #$20 ; sta $2140 ; sep #$20 */
  c->x--; nat_nz16(s, c->x);
  if (!c->x) return 0xC0D5;
  upload_xba(s);
  upload_set_lo(s, upload_byte(s)); nat_nz8(s, (uint8_t)c->a);
  upload_xba(s);
  return 0xC0C5;
}

/* one step from a wait whose echo has come: up to the next wait (or 0E:C105) */
static uint16_t upload_step(Snes *s, uint16_t at) {
  Cpu *c = &s->cpu;
  switch (at) {
  case 0xC0AD:                                               /* sep #$20 ; lda #$cc */
    c->p |= FLAG_M;
    upload_set_lo(s, 0xCC); nat_nz8(s, 0xCC);
    return upload_header(s);
  case 0xC0C5:                                               /* inc a */
    upload_set_lo(s, (uint8_t)(c->a + 1)); nat_nz8(s, (uint8_t)c->a);
    return upload_send(s);
  case 0xC0D5:                                               /* adc #3 until not 0 */
    do upload_adc8(s, 3); while (!(uint8_t)c->a);
    return upload_header(s);
  default:                                                   /* 0E:C0FE: bvs */
    if (!(c->p & FLAG_V)) return 0xC105;
    upload_set_lo(s, upload_byte(s)); nat_nz8(s, (uint8_t)c->a);   /* 0E:C0B8 */
    upload_xba(s);
    upload_set_lo(s, 0); nat_nz8(s, 0);
    return upload_send(s);
  }
}

void kaw_sound_upload(Snes *s) {
  Cpu *c = &s->cpu;
  bool once = s->native_mode == SNES_NATIVE_VERIFY;
  uint64_t deadline = s->line_start + MASTER_PER_LINE;
  uint16_t at = c->pc;
  for (;;) {
    bool wide = at == 0xC0AD;                                /* cmp $2140 (16-bit there) */
    uint16_t want = wide ? c->a : (uint8_t)c->a;
    nat_charge(s, UPLOAD_READ);                              /* the reads at the original's times */
    uint16_t v = nat_r8(s, 0x002140);
    if (wide) { nat_charge(s, 6); v |= (uint16_t)(nat_r8(s, 0x002141) << 8); }
    uint16_t d = (uint16_t)(want - v);
    nat_setp(s, FLAG_C, want >= v);
    if (wide) nat_nz16(s, d); else nat_nz8(s, (uint8_t)d);
    nat_charge(s, UPLOAD_BNE);
    if (v == want) {
      at = upload_step(s, at);
      nat_charge(s, UPLOAD_STEP);
      if (at == 0xC105 || once) break;
    } else if (once || s->master >= deadline) break;
  }
  c->pc = at;
}

/* The guard on the waits: the native only when the echo has already come
 * (else the original's poll, one cmp / bne). The echo stays until the next
 * write, so the original sees it too; verify then checks the steps, not the
 * hundreds of thousands of polls in between (and only one byte in 16 of
 * them: an unguarded run verified every step). Normal play always takes
 * the native, which polls by itself. */
bool kaw_sound_upload_ready(Snes *s) {
  Cpu *c = &s->cpu;
  if (s->native_mode != SNES_NATIVE_VERIFY) return true;     /* normal play: always the native */
  if (c->pc == 0xC0AD) return nat_r16(s, 0x002140) == c->a;
  /* under verify, one byte in 16 (each verified step snapshots the whole
   * machine, and every verify run boots) */
  if (c->pc == 0xC0C5 && s->native_mode == SNES_NATIVE_VERIFY && (c->y & 15)) return false;
  return nat_r8(s, 0x002140) == (uint8_t)c->a;
}

/* 0E:B15A (jsr, X = the object): for 30 frames ($1E) it plays animation
 * $12FA (step $20, $2A = 10) under handler 0E:B176, which each frame makes
 * effect $0AC4 (0E:8F74) at its position + (6, 6), then removes it
 * (0E:8FF9) */
void kaw_trail_start(Snes *s) {                              /* 0E:B15A */
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_PARTS, 0x12FA);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_ANIM_STEP, 0x000A);
  obj_set(s, o, OBJ_COUNTER, 0x001E);
  obj_set(s, o, OBJ_HANDLER, 0xB176);
  a_set(s, 0xB176);                                          /* (A, N/Z as the original leaves them) */
  nat_rts(s);
}
void kaw_trail(Snes *s) {                                    /* 0E:B176 */
  uint16_t o = s->cpu.x, t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) nat_call_near(s, 0x8FF9);                   /* removed (X = it, Y as entered) */
  else {
    dp_set(s, 0x0A, (uint16_t)(obj_get(s, o, OBJ_X) + 6));
    dp_set(s, 0x0C, (uint16_t)(obj_get(s, o, OBJ_Y) + 6));
    s->cpu.a = 0x0AC4;
    nat_call_near(s, 0x8F74);                                 /* the effect (reads A only) */
  }
  jump_to(s, 0x0E877D);
}

/* 0E:A02D (jsr, X = the object; dp $08 / $0A the burst's size): a burst
 * (0E:95F3) and three pieces (0E:8EDF), then the object done (handler
 * 0E:8CBA, bit 13 of $12), and unless $20 is negative 0E:86BD (dp $59 =
 * it, Y = 7E:0114) */
void kaw_burst_pieces(Snes *s) {
  uint16_t o = s->cpu.x;
  nat_call_near(s, 0x95F3);                                  /* the burst (keeps X) */
  for (int i = 0; i < 3; i++) nat_call_near(s, 0x8EDF);      /* a piece (keeps X) */
  s->cpu.x = o;
  obj_set(s, o, OBJ_HANDLER, 0x8CBA);
  obj_or(s, o, OBJ_STATE, 0x2000);
  uint16_t unit = a_set(s, obj_get(s, o, OBJ_UNIT));
  if (!(unit & 0x8000)) {
    dp_set(s, 0x59, o);
    s->cpu.y = db_get(s, 0x0114);
    nat_nz16(s, s->cpu.y);
    nat_call_near(s, 0x86BD);
  }
  nat_rts(s);
}

/* 0E:A09D (jsr, X = the object): something (0E:A0D1, object kind $12B8)
 * at its position + a random offset, each of x and y (0E:9379 & 31) - 15
 * (sbc with the carry as it is) */
void kaw_random_near(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x08, sbc_carry(s, random16(s) & 0x001F, 0x000F));
  s->cpu.a = dp_get(s, 0x08);
  dp_set(s, 0x0A, sbc_carry(s, random16(s) & 0x001F, 0x000F));
  dp_set(s, 0x08, nat_adc16(s, obj_get(s, o, OBJ_X), dp_get(s, 0x08), false));
  s->cpu.a = nat_adc16(s, obj_get(s, o, OBJ_Y), dp_get(s, 0x0A), false);
  dp_set(s, 0x0A, s->cpu.a);
  nat_call_near(s, 0xA0D1);                                  /* (X = it) */
  nat_rts(s);
}

/* 0E:8F74 (jsr, A = the object kind): a piece (0E:BD56) at dp $0A, $0C
 * thrown at a random speed: up 3..0 ((0E:9379 & 3) - 3), across -3..4
 * ((& 7) - 3), sbc with the carry as it is. No free slot (never seen in
 * play): none. */
void kaw_piece(Snes *s) {
  s->cpu.x = s->cpu.a;                                       /* tax */
  nat_nz16(s, s->cpu.x);
  nat_call_near(s, 0xBD56);
  uint16_t n = s->cpu.x;
  cmp_flags(s, n, 0xFFFF);
  if (n == 0xFFFF) { nat_rts(s); return; }                   /* (8F7D: none) */
  obj_set(s, n, OBJ_VY, a_set(s, sbc_carry(s, random16(s) & 0x0003, 0x0003)));
  obj_set(s, n, OBJ_VX, a_set(s, sbc_carry(s, random16(s) & 0x0007, 0x0003)));
  obj_set(s, n, OBJ_X, dp_get(s, 0x0A));
  obj_set(s, n, OBJ_Y, a_set(s, dp_get(s, 0x0C)));
  nat_rts(s);
}

/* 0E:9417 (jsl): a new object of type $1438 (0E:BD56) at $1F40, $1F40 */
void kaw_new_1438(Snes *s) {
  s->cpu.x = 0x1438;
  nat_nz16(s, 0x1438);
  nat_call_near(s, 0xBD56);
  uint16_t n = s->cpu.x;                                     /* (no test for a free slot) */
  obj_set(s, n, OBJ_X, 0x1F40);
  obj_set(s, n, OBJ_Y, a_set(s, 0x1F40));
  nat_rtl(s);
}

/* 0E:A0D1 (jsr): an object of kind $12B8 (0E:BD56) at dp $08, $0A (none
 * without a free slot); X kept */
void kaw_new_12b8(Snes *s) {
  uint16_t o = s->cpu.x;
  s->cpu.x = 0x12B8;
  nat_nz16(s, 0x12B8);
  nat_call_near(s, 0xBD56);
  uint16_t n = s->cpu.x;
  nat_setp(s, FLAG_C, n == 0xFFFF);
  if (n != 0xFFFF) {
    obj_set(s, n, OBJ_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_Y, s->cpu.a = dp_get(s, 0x0A));
  }
  s->cpu.x = o;                                              /* (plx: N/Z from it) */
  nat_nz16(s, o);
  nat_rts(s);
}

/* 0E:C857 (jsr, A = count - 1, X = the object): pieces (kind $0CF8) at
 * its position flying off at random (x speed -1 or 0 + a random fraction,
 * y speed -1..-4 + a fraction, a life of $B4 + 0..$7F), until there's no
 * free slot; X kept. (Only seen with no free slot; pieces checked forced.) */
void kaw_pieces_c857(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x0E, s->cpu.a);
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, a_set(s, obj_get(s, o, OBJ_Y)));
  for (;;) {                                                 /* C862 */
    s->cpu.x = 0x0CF8;
    nat_nz16(s, 0x0CF8);
    nat_call_near(s, 0xBD56);
    uint16_t n = s->cpu.x;
    cmp_flags(s, n, 0xFFFF);
    if (n == 0xFFFF) break;
    /* C86D: a piece (never seen in play) */
    obj_set(s, n, OBJ_X, dp_get(s, 0x08));
    obj_set(s, n, OBJ_Y, a_set(s, dp_get(s, 0x0A)));
    obj_set(s, n, OBJ_VX, a_set(s, (uint16_t)((random16(s) & 0x0001) - 1)));
    obj_set(s, n, OBJ_VX_FRAC, random16(s));
    obj_set(s, n, OBJ_VY, a_set(s, (random16(s) & 0x0003) ^ 0xFFFF));
    obj_set(s, n, OBJ_VY_FRAC, random16(s));
    obj_set(s, n, OBJ_COUNTER, s->cpu.a = adc_carry(s, random16(s) & 0x007F, 0x00B4));
    uint16_t c = (uint16_t)(dp_get(s, 0x0E) - 1);            /* dec $0e */
    dp_set(s, 0x0E, c);
    nat_nz16(s, c);
    if (c & 0x8000) break;
  }
  s->cpu.x = o;                                              /* (plx: N/Z from it) */
  nat_nz16(s, o);
  nat_rts(s);
}

/* ---- the real world's creatures (0E:8CC3, a unit type's death 0E:9C94) ---- */

/* 0E:8CC3 (handler): something falling (0E:8D29 moves it) for as long as
 * its counter lasts, then freed; it falls faster (+$2800 / 65536 a frame,
 * up to 7 pixels a frame) and stops dead on a tile with attribute bits
 * $0105 at its feet (map word at y + 8, x + 4). Next object. */
void kaw_fall_stop(Snes *s) {
  uint16_t o = s->cpu.x;
  nat_call_near(s, 0x8D29);                                   /* (X = it, kept) */
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  if (t & 0x8000) {
    s->cpu.y = db_get(s, 0x0114);                             /* its list index */
    nat_call_near(s, 0x8FF9);
    jump_to(s, CODE_NEXT_OBJECT);
    return;
  }
  obj_set(s, o, OBJ_COUNTER, t);
  uint32_t f = (uint32_t)obj_get(s, o, OBJ_VY_FRAC) + 0x2800;
  obj_set(s, o, OBJ_VY_FRAC, (uint16_t)f);
  uint16_t vy = (uint16_t)(obj_get(s, o, OBJ_VY) + (f >> 16));
  if (vy != 0x0008) obj_set(s, o, OBJ_VY, vy);
  uint32_t db = (uint32_t)s->cpu.db << 16;
  nat_w16(s, db | 0x1C7D, 0);                                 /* stz $1c7d */
  nat_w16(s, db | 0x1C7E, (uint16_t)(((obj_get(s, o, OBJ_Y) + 8) >> 2) & 0x00FE));
  uint16_t off = (uint16_t)(((((obj_get(s, o, OBJ_X) >> 2) + 1) & 0x01FE) | nat_r16(s, db | 0x1C7D)) + 0x2000);
  uint16_t tile = nat_r16(s, (db + off) & 0xFFFFFF) & 0x03FF;
  if (nat_r16(s, (db + (uint16_t)(W_TILE_ATTR + (tile << 1))) & 0xFFFFFF) & 0x0105) {
    obj_set(s, o, OBJ_VY, 0); obj_set(s, o, OBJ_VX, 0);
    obj_set(s, o, OBJ_VY_FRAC, 0); obj_set(s, o, OBJ_VX_FRAC, 0);
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:9C94 (a unit type's own death routine, run by 0E:9D32's jmp ($0008),
 * X = the unit): parts $0E8B, drawing $20, 11 pieces (0E:C857), then
 * handler 0E:9CAA. Returns from 0E:9D32: A = $9CAA, X kept. */
void kaw_burst_death(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_PARTS, 0x0E8B);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  s->cpu.a = 0x000A;
  nat_call_near(s, 0xC857);                                   /* (keeps X) */
  obj_set(s, o, OBJ_HANDLER, 0x9CAA);
  s->cpu.a = 0x9CAA; nat_nz16(s, 0x9CAA);
  nat_rts(s);
}

/* 0E:9CAA (handler): the unit is freed (0E:8FF9, Y as the object loop
 * has it) and 8 pieces (template $0AC4) fly out from its place (x, y -
 * 16), each with its offset, speed and tile from the tables at 03:F85E,
 * F86E (x, y), F88E, F89E (speeds), F87E (tile), sparkling (secondary
 * handler 0E:9D1A). Next object. */
void kaw_burst_pieces8(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, (uint16_t)(obj_get(s, o, OBJ_Y) - 0x0010));
  nat_call_near(s, 0x8FF9);                                   /* (X = it, Y as at entry) */
  for (uint16_t i = 0; i < 8; i++) {
    s->cpu.y = i;
    dp_set(s, 0x0C, long_get(s, 0x03F85E, (uint16_t)(i << 1)));
    dp_set(s, 0x0E, long_get(s, 0x03F86E, (uint16_t)(i << 1)));
    dp_set(s, 0x49, long_get(s, 0x03F87E, (uint16_t)(i << 1)));
    dp_set(s, 0x2B, long_get(s, 0x03F88E, (uint16_t)(i << 1)));
    dp_set(s, 0x2F, long_get(s, 0x03F89E, (uint16_t)(i << 1)));
    s->cpu.x = 0x0AC4; nat_call_near(s, CODE_SPAWN & 0xFFFF);
    uint16_t n = s->cpu.x;
    if (n == 0xFFFF) continue;
    obj_set(s, n, OBJ_X, (uint16_t)(dp_get(s, 0x08) + dp_get(s, 0x0C)));
    obj_set(s, n, OBJ_Y, (uint16_t)(dp_get(s, 0x0A) + dp_get(s, 0x0E)));
    obj_set(s, n, OBJ_VX, dp_get(s, 0x2B));
    obj_set(s, n, OBJ_VY, dp_get(s, 0x2F));
    obj_set(s, n, OBJ_ATTR, 0x2000);
    obj_set(s, n, OBJ_TILE, dp_get(s, 0x49));
    obj_set(s, n, OBJ_HANDLER2, 0x9D1A);
  }
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:9D1A (secondary handler of those pieces): four chances of a sparkle
 * (0E:9843) moving up-left 4 pixels a frame (each call goes on from the
 * object the last one left in X: the sparkle it made). Next object. */
void kaw_piece_sparkles(Snes *s) {
  dp_set(s, 0x0C, 0xFFFC);
  dp_set(s, 0x0E, 0xFFFC);
  for (int i = 0; i < 4; i++) nat_call_near(s, 0x9843);
  jump_to(s, CODE_NEXT_OBJECT);
}
