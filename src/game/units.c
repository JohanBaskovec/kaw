/*
 * Unit tables (bank 04), as plain C.
 */
#include "kaw_editor.h"
#include "kaw_util.h"

/* 04:C595 (jsr, Y = an index): look through up to 6 entries: entry i (0, 2,
 * .. 10) of list Y gives, through DB:$0731[Y] + i, an index into DB:$0739; a
 * non-negative value there names a direct-page flag ($08 + it). Returns A =
 * 1 at the first such flag that is 0, else A = 0 (also when DB:$0721[Y] is
 * negative, which ends the search at once). Leaves dp $08 = 2 x entries
 * looked at, $0A = Y, and X, Y and the flags as the original. */
void kaw_find_free_entry(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  uint16_t list = c->y;
  dp_set(s, 0x0A, list);
  dp_set(s, 0x08, 0);
  uint16_t found = 0;
  for (uint16_t i = 0;;) {
    c->y = list;
    s->mdr = 0x07;                                                     /* (open bus: the operands' high byte) */
    uint16_t head = nat_r16(s, db + 0x0721u + list);
    if (head & 0x8000) { nat_setp(s, FLAG_N, true); break; }          /* (N from the load) */
    s->mdr = 0x07;
    uint16_t base = nat_r16(s, db + 0x0731u + list);
    uint32_t sum = (uint32_t)i + base;                                 /* clc ; adc */
    nat_setp(s, FLAG_C, sum > 0xFFFF);
    nat_setp(s, FLAG_V, ~(i ^ base) & (i ^ (uint16_t)sum) & 0x8000);
    c->y = (uint16_t)sum;
    s->mdr = 0x07;
    uint16_t v = nat_r16(s, db + 0x0739u + c->y);
    if (!(v & 0x8000)) {
      c->x = v;
      s->mdr = 0x08;                                                   /* (lda $08,x) */
      uint16_t flag = nat_r16(s, (uint16_t)(c->d + 0x08 + v));
      nat_setp(s, FLAG_C, true);                                       /* cmp #$0000 */
      if (flag == 0) { found = 1; break; }
    }
    i = (uint16_t)(i + 2);
    dp_set(s, 0x08, i);
    nat_setp(s, FLAG_C, i >= 0x0C);                                    /* cmp #$000c */
    if (i == 0x0C) break;
  }
  c->a = found;
  nat_nz16(s, found);
  nat_rts(s);
}

/* 04:C564 (jsl): for each of the 4 lists 0, 2, 4, 6 with a free entry
 * (04:C595), 0E:932E. */
void kaw_check_lists(Snes *s) {
  Cpu *c = &s->cpu;
  for (uint16_t y = 0; y < 8; y += 2) {
    c->y = y;
    nat_call_near(s, 0xC595);
    if (c->a) nat_call_long(s, 0x0E932E);
  }
  nat_rtl(s);
}


/* 0E:9014 (jsr, once per gameplay frame): maybe bring out a unit at a spawn
 * point. Nothing when there are no spawn points, W_SPAWNED >= W_SPAWNED_MAX
 * or (random & W_SPAWN_MASK) >= W_SPAWN_CHANCE. Else each spawn point scores
 * a random 0-255 plus its distance (|dx| + |dy|, with the original's carry
 * quirks) to each unit in the first 24 group-list slots whose OBJ_TARGET is
 * 0; the lowest score among points with units left wins. If the map there
 * still holds the point's two tiles, the wave entry W_WAVE_INDEX spawns its
 * template (when it has units left; 0E:B7E5) at the point, one pixel up,
 * and the entry index steps on (wrapping after W_WAVE_LAST). php/phb ...
 * plb/plp: flags and DB as on entry; A, X, Y as the original leaves them. */
void kaw_spawn_units(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p, db0 = c->db;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                    /* rep #$30 */
  c->db = 0x7E;
  uint16_t count = wram_get(s, W_SPAWN_COUNT);
  if (kaw_editor_frozen()) count = 0;                     /* (the level editor: no enemies come out) */
  if (!count) { c->a = 0; goto out; }
  uint16_t max = wram_get(s, W_SPAWNED_MAX);
  dp_set(s, 0x0C, max);
  if (wram_get(s, W_SPAWNED) >= max) { c->a = wram_get(s, W_SPAWNED); goto out; }
  uint16_t r = (uint16_t)(random16(s) & wram_get(s, W_SPAWN_MASK));
  if (r >= wram_get(s, W_SPAWN_CHANCE)) { c->a = r; goto out; }

  wram_set(s, 0x1C7D, 0);
  dp_set(s, 0x0E, count);
  for (uint16_t i = 0; i != count; i += 2)                /* the first call has C = 1, then 0 (cpx) */
    wram_set(s, W_SPAWN_SCORE + i, (uint16_t)(random16(s) & 0x00FF));
  bool v = c->p & FLAG_V;                                 /* V of the last add, here random's */
  for (int y = 0x2E; y >= 0; y -= 2) {
    wram_set(s, 0x0114, (uint16_t)y);
    uint16_t o = wram_get(s, W_UNIT_GROUPS + y);
    if (o & 0x8000) continue;
    dp_set(s, DP_CUR_OBJ, o);
    if (obj_get(s, o, OBJ_TARGET)) continue;
    uint16_t ux = obj_get(s, o, OBJ_X), uy = obj_get(s, o, OBJ_Y);
    dp_set(s, 0x08, ux);
    dp_set(s, 0x0A, uy);
    for (uint16_t i = 0; i != count; i += 2) {
      bool carry = i == 0;                                /* sbc without sec: C of the last cpx */
      uint32_t d = (uint32_t)wram_get(s, W_SPAWN_X + i) - ux - !carry;
      carry = !(d & 0x10000);
      uint16_t dx = (uint16_t)d; if (dx & 0x8000) dx ^= 0xFFFF;
      d = (uint32_t)wram_get(s, W_SPAWN_Y + i) - uy - !carry;  /* and C of the x one */
      uint16_t dy = (uint16_t)d; if (dy & 0x8000) dy ^= 0xFFFF;
      uint16_t dist = (uint16_t)(dx + dy);
      dp_set(s, 0x45, dist);
      uint16_t sc = wram_get(s, W_SPAWN_SCORE + i), sum = (uint16_t)(sc + dist);
      v = ~(sc ^ dist) & (sc ^ sum) & 0x8000;
      wram_set(s, W_SPAWN_SCORE + i, sum);
    }
  }
  c->y = 0xFFFE;
  uint16_t best = 0x8000, at = 0xFFFF, a = 0;
  dp_set(s, 0x08, best);
  for (uint16_t i = 0; i != count; i += 2) {
    a = wram_get(s, W_SPAWN_LEFT + i);
    if (!a) continue;
    a = wram_get(s, W_SPAWN_SCORE + i);
    if (a < best) { best = a; at = i; }
  }
  dp_set(s, 0x08, best);
  dp_set(s, 0x0C, at);
  if (at == 0xFFFF) {                                     /* no point with units left (never seen */
    c->a = a; c->x = at;                                  /* in play, forced): nothing (0E:919E) */
    goto out;
  }

  dp_set(s, 0x08, wram_get(s, W_SPAWN_X + at));
  dp_set(s, 0x0A, wram_get(s, W_SPAWN_Y + at));
  dp_set(s, 0x45, wram_get(s, W_SPAWN_GOAL + at));
  dp_set(s, 0x5B, at);
  uint16_t pos = wram_get(s, W_SPAWN_MAP_POS + at);
  c->x = at;
  c->a = wram_get(s, (W_LEVEL_MAP + pos) & 0xFFFF) & 0x03FF;
  nat_setp(s, FLAG_V, v);
  if (c->a != wram_get(s, W_SPAWN_TILE_A + at)) {          /* the point's tiles gone (never seen in */
    goto out;                                             /* play, forced): nothing (0E:919E) */
  }
  c->a = wram_get(s, (W_LEVEL_MAP + pos + 2) & 0xFFFF) & 0x03FF;
  if (c->a != wram_get(s, W_SPAWN_TILE_B + at)) {
    goto out;
  }

  uint16_t wave = wram_get(s, W_WAVE_INDEX), left = wram_get(s, W_WAVE_LEFT + wave);
  c->x = wave;
  if (left) {                                             /* (none left: only the index steps on, 9136) */
    wram_set(s, W_WAVE_LEFT + wave, (uint16_t)(left - 1));
    uint16_t t = wram_get(s, W_WAVE_TEMPLATE + wave);
    c->a = c->x = t;
    nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_V, v); nat_nz16(s, t);
    nat_call_near(s, 0xB7E5);
    uint16_t u = c->x;
    if (u == 0xFFFF) goto out;
    wram_set(s, W_SPAWNED, (uint16_t)(wram_get(s, W_SPAWNED) + 1));
    uint16_t pt = dp_get(s, 0x5B), l = wram_get(s, W_SPAWN_LEFT + pt);
    if (l != 0xFFFF) wram_set(s, W_SPAWN_LEFT + pt, (uint16_t)(l - 1));
    obj_set(s, u, OBJ_X, dp_get(s, 0x08));
    obj_set(s, u, OBJ_Y, (uint16_t)(dp_get(s, 0x0A) - 1));
    obj_set(s, u, OBJ_VX, 0);
    obj_set(s, u, OBJ_VX_FRAC, 0);
    obj_set(s, u, OBJ_GOAL_X, dp_get(s, 0x45));
    obj_set(s, u, OBJ_GOAL_Y, 0);
    if (dp_get(s, DP_RANDOM) & 1) obj_set(s, u, OBJ_ATTR, obj_get(s, u, OBJ_ATTR) ^ 0x4000);  /* flipped */
    obj_set(s, u, OBJ_VY, 0);
  }
  wave = wram_get(s, W_WAVE_INDEX);
  c->a = wave == wram_get(s, W_WAVE_LAST) ? 0 : (uint16_t)(wave + 2);
  wram_set(s, W_WAVE_INDEX, c->a);
out:
  c->db = db0;
  c->p = p0;
  nat_rts(s);
}

/* 0E:84E4 (jsr): the pointer object (DB $0126) to the status bar box
 * chosen (W_BOX): its x from the table at 00:F5A8. X = the pointer
 * object, flags from it (ldx). */
void kaw_pointer_to_box(Snes *s) {
  uint16_t box = db_get(s, W_BOX);
  nat_setp(s, FLAG_C, box & 0x8000);                          /* asl */
  uint16_t x = s->cpu.a = long_get(s, 0x00F5A8, (uint16_t)(box << 1));
  obj_set(s, x_set(s, db_get(s, 0x0126)), 0, x);
  nat_rts(s);
}

/* 0E:E2B0 (jsr, from 0E:E258 while units are being made): one new unit at
 * the focus point (DP_FOCUS_X / Y): an object (0E:8FCF; none free: nothing),
 * chained to the previous new unit (OBJ_TARGET = dp $CC; the first becomes
 * the leader), walking (handler 0E:E38A), its type and group from dp $D4 /
 * $CE / $D8, a countdown from dp $D0 (then $D0 += $1D), its group's count
 * (DB $0729) up, its slot in the group list (DB $0739), its type's values
 * (04:9ECC / 9ED0 by 7E:F340); dp $CE steps on and at dp $DA making stops
 * (dp $D2 = 0). Registers and flags as the original. */
void kaw_make_unit(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  nat_call_near(s, 0x8FCF);
  uint16_t o = c->x;
  nat_setp(s, FLAG_C, o == 0xFFFF); nat_nz16(s, (uint16_t)(o + 1));
  if (o == 0xFFFF) { nat_rts(s); return; }
  uint16_t prev = dp_get(s, 0xCC);
  obj_set(s, o, OBJ_TARGET, prev);
  if (!prev) dp_set(s, DP_LEADER, o);
  dp_set(s, 0xCC, o);
  obj_set(s, o, OBJ_X, dp_get(s, DP_FOCUS_X));
  obj_set(s, o, OBJ_Y, dp_get(s, DP_FOCUS_Y));
  static const uint8_t zero[] = { OBJ_GOAL_X, OBJ_GOAL_Y, OBJ_X_FRAC, OBJ_Y_FRAC, OBJ_VX, OBJ_VX_FRAC, OBJ_VY };
  for (unsigned i = 0; i < sizeof zero; i++) obj_set(s, o, zero[i], 0);
  obj_set(s, o, OBJ_VY_FRAC, 0x3E80);
  obj_set(s, o, OBJ_STATE, 0);
  obj_set(s, o, OBJ_KIND, 1);
  obj_set(s, o, OBJ_ANIM_TIME, 0);
  obj_set(s, o, OBJ_ANIM_STEP, 0x0130);
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x4000);
  obj_set(s, o, OBJ_COUNTER, dp_get(s, 0xD0));
  dp_set(s, 0xD0, nat_adc16(s, dp_get(s, 0xD0), 0x001D, false));
  obj_set(s, o, OBJ_TILE, dp_get(s, 0xD8));
  obj_set(s, o, OBJ_MOVE, 0);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_PARTS, 0x0E8B);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_HANDLER, 0xE38A);
  obj_set(s, o, OBJ_ATTR, 0x2600);
  obj_set(s, o, OBJ_LAYER, 1);
  uint16_t ce = (uint16_t)(dp_get(s, 0xCE) << 1);
  dp_set(s, 0x08, (uint16_t)((ce >> 8) | (ce << 8)));    /* asl ; xba */
  uint16_t unit = nat_adc16(s, dp_get(s, 0xD4), dp_get(s, 0x08), false);
  obj_set(s, o, OBJ_UNIT, unit);
  c->y = unit & 0x00FF;
  nat_w16(s, db | (uint16_t)(0x0729 + c->y), (uint16_t)(nat_r16(s, db | (uint16_t)(0x0729 + c->y)) + 1));
  obj_set(s, o, OBJ_GRID_CELL, 0xA000);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  c->x = o;
  nat_call_near(s, 0xD59F);
  c->y = obj_get(s, o, OBJ_UNIT) & 0x00FF;
  dp_set(s, 0x08, nat_r16(s, db | (uint16_t)(0x0731 + c->y)));
  c->y = nat_adc16(s, (uint16_t)(dp_get(s, 0xCE) << 1), dp_get(s, 0x08), false);
  nat_w16(s, db | (uint16_t)(W_UNIT_GROUPS + c->y), o);
  obj_set(s, o, OBJ_GRID_PARTS, obj_get(s, o, OBJ_PARTS));
  uint16_t t = wram_get(s, (uint32_t)(0xF340 + (obj_get(s, o, OBJ_UNIT) & 0x00FF)));
  dp_set(s, 0x08, nat_r16(s, 0x049ECCu + t));
  obj_set(s, o, OBJ_RECOVER, nat_r16(s, 0x049ED0u + t));
  obj_set(s, o, OBJ_COUNTDOWN, dp_get(s, 0x08));
  c->x = o;
  uint16_t n = (uint16_t)(dp_get(s, 0xCE) + 1), da = dp_get(s, 0xDA);
  nat_setp(s, FLAG_C, n >= da); nat_nz16(s, (uint16_t)(n - da));
  if (n == da) { c->a = 0; nat_nz16(s, 0); dp_set(s, 0xD2, 0); }
  else { c->a = n; dp_set(s, 0xCE, n); }
  nat_rts(s);
}

/* 04:C6C3 (the tail of 04:C636, and jsr'd by 04:C658): units of the type
 * taken out (0E:935C), the type's records set up (below) */

static void type_send(Snes *s) {
  dp_set(s, DP_PANEL_STATE, 0);                               /* C6C3 */
  nat_call_long(s, 0x0E935C);
  cmp_flags(s, s->cpu.a, 0xFFFF);
  if (s->cpu.a == 0xFFFF) {                                   /* C6D1: no unit: the count back */
    x_set(s, dp_get(s, 0x0C));
    nat_w16(s, (0x7FFF0D + s->cpu.x) & 0xFFFFFF, a_set(s, dp_get(s, 0x0E)));
    nat_call_long(s, 0x0DEF4B);
    nat_w16(s, 0x7F646F, a_set(s, 0x0001));                   /* C7AB */
    return;
  }
  nat_call_long(s, 0x04C87A);                                 /* C6E0 */
  uint16_t rec = long_get(s, 0x00F31E, dp_get(s, 0xD8));
  uint16_t type = dp_get(s, 0xD4);
  dp_set(s, 0x08, type);
  nat_w16(s, (0x7EF340 + type) & 0xFFFFFF, rec);
  dp_set(s, 0x0C, rec);
  nat_setp(s, FLAG_C, (uint16_t)(type << 2) & 0x8000);        /* (asl x 3) */
  uint16_t i8 = (uint16_t)(type << 3);
  dp_set(s, 0x49, i8);
  static const uint16_t tab[5] = { 0xF228, 0xF250, 0xF278, 0xF2A0, 0xF2C8 };
  for (int i = 0; i < 5; i++) nat_w16(s, (0x7E0000 + tab[i] + type) & 0xFFFFFF, long_get(s, 0x009273 + 2 * i, i8));
  for (int i = 0; i < 5; i++) {
    uint16_t v = long_get(s, 0x049ED6 + 2 * i, rec);
    if (!(v & 0x8000)) nat_w16(s, (0x7E0000 + tab[i] + type) & 0xFFFFFF, v);
  }
  nat_w16(s, (0x7EF2F0 + type) & 0xFFFFFF, long_get(s, 0x049EE0, rec));
  nat_w16(s, (0x7EF318 + type) & 0xFFFFFF, long_get(s, 0x049EE2, rec));
  s->cpu.x = type;
  dp_set(s, 0xD8, dp_get(s, 0xD4));
  dp_set(s, 0x04, a_set(s, 0x0001));
}

/* 04:C636 (jsr, from 04:C5E9: B while picking a unit in camera mode 2; and
 * from the mouse handler): give the picked unit the unit type chosen in the
 * status bar (DB $011A). Nothing while dp $04 / $06 or 7F:65E3 are set.
 * Holds B (dp $F8 bit 15). With the panel at state 7 ($21): the type's slot
 * (7F:FF35[type]) becomes the choice; one is taken from the type's count
 * (7F:FF0D); the panel is reset ($21 = 0) and 0E:935C asked for a unit;
 * then the unit's picture (04:C87A), its type record (00:F31E) into
 * 7E:F340, the type's animations from 00:9273 + 8 x type (7E:F228 / F250 /
 * F278 / F2A0 / F2C8, then any override from 04:9ED6.., not negative), and
 * 7E:F2F0 / F318 from 04:9EE0 / 9EE2; dp $D8 = the type, $04 = 1. A count
 * of 0 ends picking (camera mode 1); taking the last ones sets the count
 * to 0 (0D:EF4B redraws); when 0E:935C finds no unit (A = $FFFF) the count
 * goes back and picking ends. Panel state $0A skips the slot step; a
 * choice of 0 there (C692; never seen in play) ends picking too. */

void kaw_assign_unit_type(Snes *s) {
  uint16_t v = a_set(s, dp_get(s, 0x04));
  if (!v) v = a_set(s, dp_get(s, 0x06));
  if (!v) v = a_set(s, nat_r16(s, 0x7F65E3));
  if (v) { nat_rts(s); return; }
  dp_set(s, DP_JOY_HELD, a_set(s, dp_get(s, DP_JOY_HELD) | 0x8000));
  uint16_t state = a_set(s, dp_get(s, DP_PANEL_STATE));
  cmp_flags(s, state, 0x0007);
  if (state == 0x0007) {
    uint16_t box = db_get(s, 0x011A);                         /* C66D */
    nat_setp(s, FLAG_C, box & 0x8000);
    dp_set(s, 0xD8, x_set(s, (uint16_t)(box << 1)));
    dp_set(s, 0xD4, db_get(s, 0x011A));
    db_set(s, 0x011A, 0);
    uint16_t slot = a_set(s, long_get(s, 0x7FFF35, s->cpu.x));
    if (!slot) { nat_rts(s); return; }                        /* (jmp $c4da: an rts) */
    db_set(s, 0x011A, slot);
  } else {
    cmp_flags(s, state, 0x000A);                              /* C652 */
    if (state != 0x000A) { nat_rts(s); return; }
  }
  dp_set(s, 0xDA, db_get(s, 0x011A));                         /* C688 */
  if (!a_set(s, db_get(s, 0x011A))) {                         /* C692: no choice: picking ends (C7AB) */
    nat_w16(s, 0x7F646F, a_set(s, 0x0001));
    nat_rts(s); return;
  }
  uint16_t x = x_set(s, a_set(s, dp_get(s, 0xD8)));
  dp_set(s, 0x0C, x);
  dp_set(s, 0x0E, long_get(s, 0x7FFF0D, x));
  uint16_t left = s->cpu.a = nat_adc16(s, dp_get(s, 0x0E), (uint16_t)~dp_get(s, 0xDA), true);   /* sec ; sbc */
  if (left && !(left & 0x8000)) {
    nat_w16(s, (0x7FFF0D + x) & 0xFFFFFF, left);
  } else {
    uint16_t n = a_set(s, long_get(s, 0x7FFF0D, x));          /* C6AD */
    dp_set(s, 0xDA, n);
    if (!n) {                                                 /* C7B3: none left */
      dp_set(s, DP_PANEL_STATE, 0);
      nat_w16(s, 0x7F646F, a_set(s, 0x0001));
      nat_rts(s); return;
    }
    nat_w16(s, (0x7FFF0D + x) & 0xFFFFFF, a_set(s, 0x0000));  /* C6B8: the last ones */
    nat_call_long(s, 0x0DEF4B);
  }
  type_send(s);
  nat_rts(s);
}

/* 04:C658 (jsl, from the input script's 0E:E6CF, X = the leader): the
 * box (DB $011A) is the type (dp $D8 = it * 2, $D4 = it), the count to send
 * is dp $08 (into $011A), then 04:C6C3 as above (jsr) */

void kaw_send_type(Snes *s) {
  uint16_t box = db_get(s, 0x011A);
  nat_setp(s, FLAG_C, box & 0x8000);
  dp_set(s, 0xD8, x_set(s, (uint16_t)(box << 1)));
  dp_set(s, 0xD4, db_get(s, 0x011A));
  db_set(s, 0x011A, a_set(s, dp_get(s, 0x08)));
  nat_push8(s, 0xC6); nat_push8(s, 0x6B);                     /* (jsr $c6c3) */
  type_send(s);
  nat_pull8(s); nat_pull8(s);
  nat_rtl(s);
}

/* 04:C055 / 04:C09E (X = a unit): turn it to face right / left. Already
 * turning (bit 1 of $0E): bit 5 of $10 cleared; else when it faces the
 * other way, bits 1 of $0E and 5 of $10 set. Either way its speed ($14 /
 * $16) becomes $91D5 that way and bit 14 of $22 follows, and when it
 * already faced that way (not turning) or was turning, bit 1 of $0E is
 * cleared. */

static void negate_speed(Snes *s, uint16_t o) {               /* the 32-bit $14:$16 negated */
  obj_set(s, o, OBJ_VX_FRAC, nat_adc16(s, (uint16_t)~obj_get(s, o, OBJ_VX_FRAC), 0x0001, false));
  obj_set(s, o, OBJ_VX, adc_carry(s, (uint16_t)~obj_get(s, o, OBJ_VX), 0x0000));
}
static void turn(Snes *s, bool left) {
  uint16_t o = s->cpu.x;
  bool turning = obj_get(s, o, OBJ_MOVE) & 0x0002;
  if (!turning) {
    uint16_t facing = a_set(s, obj_get(s, o, OBJ_ATTR) & 0x4000);
    if (left ? !facing : facing) goto done;                   /* (already facing that way) */
    obj_or(s, o, OBJ_MOVE, 0x0002);
    obj_or(s, o, OBJ_TILE, 0x0020);
  } else {
    obj_and(s, o, OBJ_TILE, 0xFFDF);
  }
  obj_set(s, o, OBJ_VX_FRAC, 0x91D5);
  obj_set(s, o, OBJ_VX, 0);
  if (left) negate_speed(s, o);
  uint16_t at = obj_get(s, o, OBJ_ATTR);
  obj_set(s, o, OBJ_ATTR, a_set(s, left ? (at & 0xBFFF) : (at | 0x4000)));
  if (!turning) return;                                       /* (bra to the rts) */
done:
  obj_set(s, o, OBJ_MOVE, a_set(s, obj_get(s, o, OBJ_MOVE) & 0xFFFD));
}
void kaw_turn_right(Snes *s) { turn(s, false); nat_rts(s); }
void kaw_turn_left(Snes *s) { turn(s, true); nat_rts(s); }

/* 04:C029 / 04:C034 (from the joypad routine: right / left, X = the
 * leader): turn it, unless bit 7 or 11 of $0E is set */

static void joypad_turn(Snes *s, bool left) {
  if (!a_set(s, obj_get(s, s->cpu.x, OBJ_MOVE) & 0x0880)) {
    uint16_t ret = left ? 0xC03D : 0xC032;                    /* (the jsr's return address) */
    nat_push8(s, (uint8_t)(ret >> 8)); nat_push8(s, (uint8_t)ret);
    turn(s, left);
    s->cpu.s += 2;                                            /* (its rts) */
  }
}
void kaw_joypad_right(Snes *s) { joypad_turn(s, false); nat_rts(s); }
void kaw_joypad_left(Snes *s) { joypad_turn(s, true); nat_rts(s); }

/* 04:C005 / 04:C017 (up / down, X = the leader): unless bit 11 of $0E is
 * set, its climbing intent (bits 15 / 14 of $0E) becomes up ($4000) /
 * down ($8000) */

static void joypad_intent(Snes *s, uint16_t bit) {
  uint16_t o = s->cpu.x;
  if (a_set(s, obj_get(s, o, OBJ_MOVE) & 0x0800)) return;
  obj_set(s, o, OBJ_MOVE, a_set(s, (obj_get(s, o, OBJ_MOVE) & 0x3FFF) | bit));
}
void kaw_joypad_up(Snes *s) { joypad_intent(s, 0x4000); nat_rts(s); }
void kaw_joypad_down(Snes *s) { joypad_intent(s, 0x8000); nat_rts(s); }

/* 04:BFD9 .. 04:C004 (jsl): the same from other banks: one or two of them
 * (C005 up, C017 down, C029 right, C034 left), then rtl. 04:BFC1 (jsl):
 * unless bit 7 or 11 of the leader's $0E, it stops (bit 5 of $10, bit 1
 * of $0E). */

static void joypad_call(Snes *s, uint16_t to, uint16_t ret) {
  nat_push8(s, (uint8_t)(ret >> 8)); nat_push8(s, (uint8_t)ret);   /* (the jsr's return address) */
  if (to == 0xC005 || to == 0xC017) joypad_intent(s, to == 0xC005 ? 0x4000 : 0x8000);
  else joypad_turn(s, to == 0xC034);
  s->cpu.s += 2;                                              /* (its rts) */
}
static void joypad_pair(Snes *s, uint16_t at, uint16_t a, uint16_t b) {
  joypad_call(s, a, (uint16_t)(at + 2));
  if (b) joypad_call(s, b, (uint16_t)(at + 5));
  nat_rtl(s);
}
void kaw_jl_left(Snes *s) { joypad_pair(s, 0xBFD9, 0xC034, 0); }
void kaw_jl_right(Snes *s) { joypad_pair(s, 0xBFDD, 0xC029, 0); }
void kaw_jl_up(Snes *s) { joypad_pair(s, 0xBFE1, 0xC005, 0); }
void kaw_jl_down(Snes *s) { joypad_pair(s, 0xBFE5, 0xC017, 0); }
void kaw_jl_up_left(Snes *s) { joypad_pair(s, 0xBFE9, 0xC005, 0xC034); }
void kaw_jl_up_right(Snes *s) { joypad_pair(s, 0xBFF0, 0xC005, 0xC029); }
void kaw_jl_down_left(Snes *s) { joypad_pair(s, 0xBFF7, 0xC017, 0xC034); }
void kaw_jl_down_right(Snes *s) { joypad_pair(s, 0xBFFE, 0xC017, 0xC029); }
void kaw_leader_stop(Snes *s) {
  uint16_t o = x_set(s, dp_get(s, 0xFC));
  if (!a_set(s, obj_get(s, o, OBJ_MOVE) & 0x0880)) {
    obj_or(s, o, OBJ_TILE, 0x0020);
    obj_set(s, o, OBJ_MOVE, a_set(s, obj_get(s, o, OBJ_MOVE) | 0x0002));
  }
  nat_rtl(s);
}

/* 0E:BCF1 (jsr, once per level, from 0E:939A): King Arthur. Unit type 10
 * (dp $D4) gets its slot (0E:E272 from X = 6), then the unit (object
 * template $0304) 22 pixels right of dp $E6, at dp $E8, flags $26; its
 * type's count 1, state 7, slot list entry; it's the leader (dp $FC, $E4,
 * 7F:6475), and its health and strength go to the type's tables (7E:F2F0,
 * 7E:F318). */

void kaw_make_king(Snes *s) {
  dp_set(s, 0xD4, a_set(s, 0x000A));
  x_set(s, 0x0006); nat_call_near(s, 0xE272);
  x_set(s, 0x0304); nat_call_near(s, 0xBD56);
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_TILE, 0x0026);
  obj_set(s, o, OBJ_X, nat_adc16(s, dp_get(s, 0xE6), 0x0016, false));   /* (C, V of this adc) */
  obj_set(s, o, OBJ_Y, dp_get(s, 0xE8));
  obj_set(s, o, OBJ_GOAL_X, 0); obj_set(s, o, OBJ_GOAL_Y, 0); obj_set(s, o, OBJ_TARGET, 0);
  uint16_t type = dp_get(s, 0xD4);
  obj_set(s, o, OBJ_UNIT, type);
  db_set(s, (uint16_t)(0x0729 + type), 0x0001);
  db_set(s, (uint16_t)(0x0721 + type), 0x0007);
  uint16_t slot = db_get(s, (uint16_t)(0x0731 + type));
  db_set(s, (uint16_t)(0x0739 + slot), o);
  dp_set(s, DP_LEADER, o); dp_set(s, 0xE4, o);
  nat_w16(s, 0x7F6475, o);
  dp_set(s, 0x08, obj_get(s, o, OBJ_HEALTH));
  dp_set(s, 0x0C, obj_get(s, o, OBJ_STRENGTH));
  uint16_t x = s->cpu.x = obj_get(s, o, OBJ_UNIT) & 0x00FF;
  nat_w16(s, (0x7EF2F0 + x) & 0xFFFFFF, dp_get(s, 0x08));
  nat_w16(s, (0x7EF318 + x) & 0xFFFFFF, a_set(s, dp_get(s, 0x0C)));
  s->cpu.y = slot;
  nat_rts(s);
}

/* 0E:B764 (jsr): whether the 2 x 2 map tiles at map pixel dp $08 - 4,
 * $0A (the map at 7E:2200 from that row: 7E:2000 + 1 row) are free: the
 * four tile words into dp $BE, $C0 (row), $C2, $BC (row below); A = 0 when
 * none has attribute bits 0-1 (7E:E100), else -1. */

void kaw_tiles_free(Snes *s) {
  db_set(s, 0x1C7D, 0);
  db_set(s, 0x1C7E, (dp_get(s, 0x0A) >> 2) & 0x00FE);
  uint16_t col = (uint16_t)((uint16_t)((dp_get(s, 0x08) >> 2) - 1) & 0x01FE);
  uint16_t at = nat_adc16(s, col | db_get(s, 0x1C7D), 0x2200, false);   /* (V of this adc) */
  dp_set(s, 0xBE, db_get(s, at));
  dp_set(s, 0xC0, db_get(s, (uint16_t)(at + 0x0002)));
  dp_set(s, 0xC2, db_get(s, (uint16_t)(at + 0x0200)));
  dp_set(s, 0xBC, db_get(s, (uint16_t)(at + 0x0202)));
  nat_setp(s, FLAG_C, false);                                 /* (asl of a 10-bit tile) */
  static const uint8_t tile[4] = { 0xBE, 0xC0, 0xC2, 0xBC };
  for (int i = 0; i < 4; i++) {
    uint16_t y = s->cpu.y = (uint16_t)((dp_get(s, tile[i]) & 0x03FF) << 1);
    if (db_get(s, (uint16_t)(W_TILE_ATTR + y)) & 0x0003) { a_set(s, 0xFFFF); nat_rts(s); return; }
  }
  a_set(s, 0x0000);
  nat_rts(s);
}

/* 0E:B7E5 (jsr, X = an object template whose unit type is wanted): the
 * object (0E:BD56); then the unit type (8, 10 .. 18) whose record (7E:F340)
 * is that template becomes its type ($20), $12 = 1. None: X = -1. */

void kaw_spawn_typed(Snes *s) {
  dp_set(s, 0x0E, s->cpu.x);
  nat_call_near(s, 0xBD56);
  uint16_t o = s->cpu.x;
  cmp_flags(s, o, 0xFFFF);
  if (o == 0xFFFF) { nat_rts(s); return; }
  dp_set(s, 0x59, o);
  for (uint16_t x = 0x0008;; ) {
    dp_set(s, 0x0C, x);
    uint16_t rec = a_set(s, long_get(s, 0x7EF340, x));
    cmp_flags(s, rec, dp_get(s, 0x0E));
    if (rec == dp_get(s, 0x0E)) break;
    x = (uint16_t)(x + 2);
    cmp_flags(s, x, 0x0014);
    if (x == 0x0014) { x_set(s, 0xFFFF); nat_rts(s); return; }
  }
  s->cpu.x = o;
  obj_set(s, o, OBJ_UNIT, dp_get(s, 0x0C));
  obj_set(s, o, OBJ_STATE, a_set(s, 0x0001));
  nat_rts(s);
}

/* 0E:8D67 (jsr, X = a unit leaving): the unit following it in its type's
 * group (slots DB $0739 + the type's base $0731, from 10 down) that has
 * this one as its target ($08) gets this one's target instead (dp $0C =
 * it); then the unit's own slot is cleared, the type's count (DB $0729)
 * goes down, and when it reaches 0 the type's state (DB $0721) is -1, the
 * type goes onto the free list (7F:645F, count 7F:645D), dp $06 = 1 and
 * 7F:65E3 + $41. When the unit's own target is $8000 or -1 (it was
 * leaving), the follower gets the leaving flag (bit 7 of $0E). */

void kaw_unit_leave(Snes *s) {
  uint16_t o = s->cpu.x;
  if ((obj_get(s, o, OBJ_UNIT) >> 8) == 0xFF) {               /* a ghost (home.c): in no troop, nothing to leave */
    dp_set(s, 0x0C, 0);
    nat_rts(s);
    return;
  }
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0A, obj_get(s, o, OBJ_TARGET));
  dp_set(s, 0x0E, o);
  dp_set(s, 0x08, 0x000A);
  uint16_t x = o;                                             /* (X: the last unit looked at) */
  for (;;) {
    s->cpu.y = obj_get(s, x, OBJ_UNIT) & 0x00FF;
    uint16_t y = s->cpu.y = nat_adc16(s, dp_get(s, 0x08), db_get(s, (uint16_t)(0x0731 + s->cpu.y)), false);
    uint16_t u = db_get(s, (uint16_t)(0x0739 + y));
    if (!(u & 0x8000)) {
      x = u;
      if (obj_get(s, u, OBJ_TARGET) == dp_get(s, 0x0E)) {
        obj_set(s, u, OBJ_TARGET, dp_get(s, 0x0A));
        dp_set(s, 0x0C, u);
        x = dp_get(s, 0x0E);
        uint16_t t = obj_get(s, x, OBJ_TARGET);
        if (t == 0x8000 || t == 0xFFFF) {                     /* 8DA2: the follower is leaving too */
          x = dp_get(s, 0x0C);
          obj_or(s, x, OBJ_MOVE, 0x0080);
        }
        break;
      }
    }
    uint16_t n = (uint16_t)(dp_get(s, 0x08) - 2);
    dp_set(s, 0x08, n);
    if (n & 0x8000) break;
  }
  s->cpu.x = o;                                               /* 8DB6 */
  uint16_t unit = obj_get(s, o, OBJ_UNIT);
  dp_set(s, 0x08, unit);
  uint16_t y = nat_adc16(s, unit >> 8, db_get(s, (uint16_t)(0x0731 + (unit & 0x00FF))), false);
  db_set(s, (uint16_t)(0x0739 + y), 0xFFFF);
  uint16_t type = s->cpu.y = unit & 0x00FF;
  uint16_t n = a_set(s, (uint16_t)(db_get(s, (uint16_t)(0x0729 + type)) - 1));
  db_set(s, (uint16_t)(0x0729 + type), n);
  if (n) { nat_rts(s); return; }
  db_set(s, (uint16_t)(0x0721 + type), 0xFFFF);               /* 8DDF: the type's last unit */
  dp_set(s, 0x2B, obj_get(s, o, OBJ_UNIT) & 0x00FF);
  nat_w16(s, (0x7F645F + nat_r16(s, 0x7F645D)) & 0xFFFFFF, dp_get(s, 0x2B));
  nat_w16(s, 0x7F645D, (uint16_t)(nat_r16(s, 0x7F645D) + 2));
  dp_set(s, 0x06, 0x0001);
  nat_w16(s, 0x7F65E3, s->cpu.a = nat_adc16(s, nat_r16(s, 0x7F65E3), 0x0041, false));
  nat_rts(s);
}

/* 0E:B38E (jsr, X = a unit): it turns round: speed ($14:$16) negated,
 * facing (bit 14 of $22) flipped; a unit with a weapon (secondary handler
 * 0E:B969) also turns for 23 frames (bit 1 of $0E, handler 0E:B3CF,
 * animation $1767 / 4) */

void kaw_turn_round(Snes *s) {
  uint16_t o = s->cpu.x;
  negate_speed(s, o);
  obj_set(s, o, OBJ_ATTR, a_set(s, obj_get(s, o, OBJ_ATTR) ^ 0x4000));
  uint16_t h = a_set(s, obj_get(s, o, OBJ_HANDLER2));
  cmp_flags(s, h, 0xB969);
  if (h == 0xB969) {
    obj_or(s, o, OBJ_MOVE, 0x0002);
    obj_set(s, o, OBJ_COUNTER, 0x0017);
    obj_set(s, o, OBJ_HANDLER2, 0xB3CF);
    obj_set(s, o, OBJ_PARTS, 0x1767);
    obj_set(s, o, OBJ_ANIM_PERIOD, a_set(s, 0x0004));
    obj_set(s, o, OBJ_ANIM_TIME, 0);
  }
  nat_rts(s);
}

/* 0E:B3CF (secondary handler): the turn's 23 frames ($1E); then back to
 * 0E:B969, not turning, animation $1724 / 3. Next object. */
void kaw_turning(Snes *s) {                                   /* (clean C: registers dead at 877D) */
  uint16_t o = s->cpu.x;
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_HANDLER2, 0xB969);
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0xFFFD);
    obj_set(s, o, OBJ_PARTS, 0x1724);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x0003);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:E272 (jsr, X = the first group slot to try, 0..6): the first free
 * group (DB $0721 negative) gets unit type dp $D4 (dp $D6 = the type, $D4 =
 * the group): count and $0719 cleared, its six unit slots (DB $0739 + the
 * group's base $0731) -1; A = 0. Taken ones are skipped; none free: A = 1. */

void kaw_group_alloc(Snes *s) {
  uint16_t x = s->cpu.x;
  while (!(a_set(s, db_get(s, (uint16_t)(0x0721 + x))) & 0x8000)) {
    x = s->cpu.x = (uint16_t)(x + 2);                         /* E2A5: the next group */
    cmp_flags(s, x, 0x0008);
    if (x == 0x0008) { a_set(s, 0x0001); nat_rts(s); return; }   /* none free: A = 1 */
  }
  uint16_t type = dp_get(s, 0xD4);
  dp_set(s, 0xD6, type);
  db_set(s, (uint16_t)(0x0721 + x), type);
  db_set(s, (uint16_t)(0x0729 + x), 0);
  db_set(s, (uint16_t)(0x0719 + x), 0);
  dp_set(s, 0xD4, x);
  uint16_t base = s->cpu.y = db_get(s, (uint16_t)(0x0731 + x));
  for (int i = 0; i < 12; i += 2) db_set(s, (uint16_t)(0x0739 + i + base), 0xFFFF);
  a_set(s, 0x0000);
  nat_rts(s);
}

/* ---- the unit type change's uploads (04:CBC1's states 1-5) ----
 * Each waits for the VBlank job dp $90 to be idle ($802E), then queues an
 * upload for the type in dp $D6 to the slot of dp $D8: source dp $25, size
 * $27, VRAM address $29; job $8347; the next state in dp $04. The last
 * one ends unit picking (camera mode 1, state 0). They leave through
 * 04:CCD8 (rtl). */

static uint16_t xba(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
static void type_upload(Snes *s, bool by_table, uint16_t src, uint16_t size, uint16_t dst, int shifts, uint16_t next) {
  uint16_t job = a_set(s, dp_get(s, DP_VBLANK_JOB));
  cmp_flags(s, job, 0x802E);
  if (job == 0x802E) {
    uint16_t d6 = dp_get(s, 0xD6), a;
    if (by_table) a = db_get(s, (uint16_t)(0x85B6 + x_set(s, (uint16_t)(d6 << 1))));
    else a = (uint16_t)(xba(d6) << 2);
    dp_set(s, 0x25, nat_adc16(s, a, src, false));
    dp_set(s, 0x27, size);
    uint16_t d8 = dp_get(s, 0xD8);
    if (shifts == 0) a = (uint16_t)(xba((uint16_t)(d8 >> 1)) << 1);   /* lsr ; xba ; asl */
    else a = (uint16_t)(db_get(s, (uint16_t)(0x85B6 + x_set(s, d8))) >> shifts);
    dp_set(s, 0x29, nat_adc16(s, a, dst, false));             /* (C, V of this adc) */
    dp_set(s, DP_VBLANK_JOB, a_set(s, 0x8347));
    if (next) dp_set(s, 0x04, a_set(s, next));
    else { dp_set(s, 0x04, 0); nat_w16(s, 0x7F646F, a_set(s, 0x0001)); }
  }
  jump_to(s, 0x04CCD8);
}
void kaw_type_upload1(Snes *s) { type_upload(s, false, 0xB4AC, 0x0400, 0x0400, 0, 2); }
void kaw_type_upload2(Snes *s) { type_upload(s, true, 0xD0AC, 0x0080, 0x0C00, 1, 3); }
void kaw_type_upload3(Snes *s) { type_upload(s, true, 0xD2AC, 0x0080, 0x0D00, 1, 4); }
void kaw_type_upload4(Snes *s) { type_upload(s, false, 0x9A2C, 0x0040, 0x0200, 2, 5); }
void kaw_type_upload5(Snes *s) { type_upload(s, false, 0x9C2C, 0x0040, 0x0300, 2, 0); }

/* 04:BF5B (jsr, A = a unit type): dp $45 = the last unit of that type in the
 * list (DB $0739, from slot $2E down) that isn't the leader, has no target
 * ($08 = 0) and isn't busy (bit 11 of $0E); -1 when none. */

void kaw_find_unit_of_type(Snes *s) {
  uint16_t type = a_set(s, s->cpu.a & 0x00FF);
  dp_set(s, 0x08, type);
  dp_set(s, 0x45, a_set(s, 0xFFFF));
  uint16_t y = 0x002E;
  do {
    uint16_t u = a_set(s, db_get(s, (uint16_t)(0x0739 + y)));
    if (!(u & 0x8000)) {
      s->cpu.x = u;
      if (!a_set(s, obj_get(s, u, OBJ_TARGET))) {
        cmp_flags(s, u, dp_get(s, DP_LEADER));
        if (u != dp_get(s, DP_LEADER)) {
          uint16_t t = a_set(s, obj_get(s, u, OBJ_UNIT) & 0x00FF);
          cmp_flags(s, t, type);
          if (t == type && !a_set(s, obj_get(s, u, OBJ_MOVE) & 0x0800)) dp_set(s, 0x45, u);
        }
      }
    }
    y = (uint16_t)(y - 2);
  } while (!(y & 0x8000));
  s->cpu.y = y; nat_nz16(s, y);
  nat_rts(s);
}

/* 04:CCE5 / 04:CD23 (dp $06's table, states 3 and 2): while the VBlank job
 * dp $90 is idle ($802E), queue an upload of $40 bytes from $9A6C to VRAM
 * by the last entry of the list 7F:645F (count 7F:645D, by twos; its
 * slot's 00:85B6 / 4, + $200 or + $300); job $8347. State 3 goes on to 2;
 * state 2 drops the entry and stays (or ends, state 0, when the list is
 * empty). Else nothing. */

static bool list_upload(Snes *s, uint16_t dst) {
  uint16_t job = a_set(s, dp_get(s, DP_VBLANK_JOB));
  cmp_flags(s, job, 0x802E);
  if (job != 0x802E) return false;
  dp_set(s, 0x25, 0x9A6C);
  dp_set(s, 0x27, 0x0040);
  uint16_t n = (uint16_t)(wram_get(s, W7F(0x645D)) - 2);
  uint16_t slot = x_set(s, wram_get(s, (uint32_t)(W7F(0x645F) + n)));
  dp_set(s, 0x29, nat_adc16(s, db_get(s, (uint16_t)(0x85B6 + slot)) >> 2, dst, false));   /* (C, V of this adc) */
  dp_set(s, DP_VBLANK_JOB, a_set(s, 0x8347));
  return true;
}
void kaw_list_upload_3(Snes *s) {                            /* 04:CCE5 */
  if (list_upload(s, 0x0200)) dp_set(s, 0x06, a_set(s, 0x0002));
  nat_rtl(s);
}
void kaw_list_upload_2(Snes *s) {                            /* 04:CD23 */
  if (list_upload(s, 0x0300)) {
    dp_set(s, 0x06, 0x0001);
    uint16_t n = a_set(s, (uint16_t)(wram_get(s, W7F(0x645D)) - 2));
    wram_set(s, W7F(0x645D), n);
    if (!n) dp_set(s, 0x06, 0);
  }
  nat_rtl(s);
}

/* 0E:A013 (an object's handler): the camera follows it (dp $FC = it,
 * 7F:646F = 1) while its count ($1E) runs down; past 0, 7F:6465 = 1 (the
 * level is left) */
void kaw_followed_countdown(Snes *s) {                       /* (clean C: registers dead at 877D) */
  uint16_t o = s->cpu.x;
  dp_set(s, 0xFC, o);
  nat_w16(s, 0x7F646F, 0x0001);
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) nat_w16(s, 0x7F6465, 0x0001);
  jump_to(s, 0x0E877D);
}

/* 04:BE8C (jsr, from the mouse code at 04:BBE3): the unit nearest the
 * point (object 7E:1FC2's position + the camera, dp $9E / $A2) among the
 * unit slots (7E:0739, 24 of them) other than the leader, |dx| + |dy| below
 * 18 (dp $45 = it, or -1). Found (04:BEE2): the marker on it and, when
 * clicked, it picked; none, clicked (04:BF1F): the leader's box action
 * (0E:9302). Both never seen in play, forced. */

static uint16_t abs_diff(Snes *s, uint16_t a, uint16_t b) {  /* sec ; sbc ; bpl ; eor #$ffff (C, V of the sbc) */
  uint16_t d = nat_adc16(s, a, (uint16_t)~b, true);
  return (d & 0x8000) ? (uint16_t)(d ^ 0xFFFF) : d;
}
void kaw_mouse_pick(Snes *s) {
  uint16_t p = x_set(s, db_get(s, 0x1FC2));
  dp_set(s, 0x2B, nat_adc16(s, obj_get(s, p, OBJ_X), dp_get(s, 0x9E), false));
  dp_set(s, 0x2F, nat_adc16(s, obj_get(s, p, OBJ_Y), dp_get(s, 0xA2), false));
  dp_set(s, 0x45, 0xFFFF);
  dp_set(s, 0x0A, 0x0012);
  uint16_t y = 0x002E;
  for (;;) {
    uint16_t u = a_set(s, db_get(s, (uint16_t)(0x0739 + y)));
    if (!(u & 0x8000)) {
      s->cpu.x = u;
      cmp_flags(s, u, dp_get(s, 0xFC));
      if (u != dp_get(s, 0xFC)) {
        dp_set(s, 0x08, abs_diff(s, obj_get(s, u, OBJ_X), dp_get(s, 0x2B)));
        uint16_t d = abs_diff(s, obj_get(s, u, OBJ_Y), dp_get(s, 0x2F));
        d = a_set(s, nat_adc16(s, d, dp_get(s, 0x08), false));
        cmp_flags(s, d, dp_get(s, 0x0A));
        if (d < dp_get(s, 0x0A)) { dp_set(s, 0x0A, d); dp_set(s, 0x45, u); }
      }
    }
    y = (uint16_t)(y - 2);
    if (y & 0x8000) break;
  }
  s->cpu.y = y;
  uint16_t f = x_set(s, dp_get(s, 0x45));
  cmp_flags(s, f, 0xFFFF);
  if (f != 0xFFFF) {                                          /* 04:BEE2: found */
    dp_set(s, 0x08, obj_get(s, f, OBJ_X));
    dp_set(s, 0x0A, obj_get(s, f, OBJ_Y));
    uint16_t m = x_set(s, db_get(s, 0x1FC4));                 /* the marker on it */
    obj_set(s, m, OBJ_PARTS, 0x182E);
    obj_set(s, m, OBJ_X, dp_get(s, 0x08));
    obj_set(s, m, OBJ_Y, dp_get(s, 0x0A));
    if (a_set(s, db_get(s, 0x1FBB) & 0x0001)) {               /* clicked: it leads */
      uint16_t u = x_set(s, dp_get(s, 0x45));
      if (a_set(s, obj_get(s, u, OBJ_TARGET))) { a_set(s, obj_get(s, u, OBJ_UNIT)); nat_call_near(s, 0xBF5B); }   /* (04:BF59) */
      u = x_set(s, dp_get(s, 0x45));
      cmp_flags(s, u, 0xFFFF);
      if (u != 0xFFFF) dp_set(s, 0xFC, u);
    }
    nat_rts(s); return;
  }
  if (a_set(s, db_get(s, 0x1FBB) & 0x0001) && !a_set(s, dp_get(s, 0x21))) {   /* 04:BF1F: clicked on nothing */
    uint16_t l = x_set(s, dp_get(s, 0xFC));
    cmp_flags(s, l, 0xFFFF);
    if (l != 0xFFFF && a_set(s, obj_get(s, l, OBJ_KIND) & 0x0001)) nat_call_long(s, 0x0E9302);   /* the leader's action */
  }
  nat_rts(s);
}

/* 04:BF8D (jsr, the mouse code at 04:BE3D): while the panel is changing
 * (0E:830B's state 7, 8 or $0A), a right click (bit 1 of 7E:1FBB) makes
 * it the follow camera (7F:646F = 1) and ends the change ($21 = 0); a left
 * button held (bit 0 of 7E:1FBA; never seen in play, forced) picks a unit
 * (04:C7DA). */

void kaw_mouse_panel_click(Snes *s) {
  uint16_t st = a_set(s, dp_get(s, 0x21));
  cmp_flags(s, st, 0x0007);
  if (st != 0x0007) cmp_flags(s, st, 0x0008);
  if (st != 0x0007 && st != 0x0008) cmp_flags(s, st, 0x000A);
  if (st == 0x0007 || st == 0x0008 || st == 0x000A) {
    if (a_set(s, db_get(s, 0x1FBB) & 0x0002)) {
      nat_w16(s, 0x7F646F, a_set(s, 0x0001));                 /* 04:BFB7 */
      dp_set(s, 0x21, 0);
    } else if (a_set(s, db_get(s, 0x1FBA) & 0x0001)) nat_call_long(s, 0x04C7DA);   /* (04:BFB2) */
  }
  nat_rts(s);
}

/* the direction tests of 04:C7DE (entered by its jmp ($000e), back to its
 * loop at 04:C816): the distance along the direction (dp $47 - x or dp $2F
 * - y, negated for right / down) kept in dp $45 with the unit in dp $08 when
 * it's the nearest so far; left takes 0 and ties, up and down neither, right
 * ties not. False for a test address not known. */

static void unit_step_take(Snes *s, uint16_t d) { dp_set(s, 0x45, d); dp_set(s, 0x08, s->cpu.x); }
static bool unit_step_test(Snes *s) {
  uint16_t u = s->cpu.x, d;
  switch (dp_get(s, 0x0E)) {
    case 0xC824:                                             /* left */
      d = s->cpu.a = nat_adc16(s, dp_get(s, 0x47), (uint16_t)~obj_get(s, u, OBJ_X), true);
      if (d & 0x8000) return true;
      cmp_flags(s, d, dp_get(s, 0x45));
      if (d <= dp_get(s, 0x45)) unit_step_take(s, d);
      return true;
    case 0xC838:                                             /* right */
      d = s->cpu.a = nat_adc16(s, dp_get(s, 0x47), (uint16_t)~obj_get(s, u, OBJ_X), true);
      if (!(d & 0x8000)) return true;
      d = a_set(s, d ^ 0xFFFF);
      cmp_flags(s, d, dp_get(s, 0x45));
      if (d < dp_get(s, 0x45)) unit_step_take(s, d);
      return true;
    case 0xC84D:                                             /* up */
      d = s->cpu.a = nat_adc16(s, dp_get(s, 0x2F), (uint16_t)~obj_get(s, u, OBJ_Y), true);
      if (!d || (d & 0x8000)) return true;
      cmp_flags(s, d, dp_get(s, 0x45));
      if (d < dp_get(s, 0x45)) unit_step_take(s, d);
      return true;
    case 0xC863:                                             /* down */
      d = s->cpu.a = nat_adc16(s, dp_get(s, 0x2F), (uint16_t)~obj_get(s, u, OBJ_Y), true);
      if (!(d & 0x8000)) return true;
      d = a_set(s, d ^ 0xFFFF);
      cmp_flags(s, d, dp_get(s, 0x45));
      if (d < dp_get(s, 0x45)) unit_step_take(s, d);
      return true;
  }
  return false;
}

/* 04:C7DE (jsl, from the joypad's unit stepping): the unit nearest the
 * leader in a direction: dp $47 / $2F = the leader's position, dp $08 / $45
 * = -1, then over the unit slots (7E:0739, 24) each free unit ($08 0, $FEFE
 * or $FFFF) other than the leader and not bit 11 of $0E goes to the
 * direction's test (jmp ($000e): 04:C824 left, C838, C84D up, C863 down),
 * the nearest becoming the leader. */

void kaw_unit_step(Snes *s) {
  uint16_t l = x_set(s, dp_get(s, 0xFC));
  dp_set(s, 0x47, obj_get(s, l, OBJ_X));
  dp_set(s, 0x2F, obj_get(s, l, OBJ_Y));
  dp_set(s, 0x08, a_set(s, 0xFFFF)); dp_set(s, 0x45, 0xFFFF);
  uint16_t y = 0x002E;
  do {
    uint16_t u = a_set(s, db_get(s, (uint16_t)(0x0739 + y)));
    if (!(u & 0x8000)) {
      s->cpu.x = u;
      uint16_t t = a_set(s, obj_get(s, u, OBJ_TARGET));
      bool free_unit = !t;
      if (!free_unit) { cmp_flags(s, t, 0xFEFE); free_unit = t == 0xFEFE; }
      if (!free_unit) { cmp_flags(s, t, 0xFFFF); free_unit = t == 0xFFFF; }
      if (free_unit) {
        cmp_flags(s, u, dp_get(s, 0xFC));
        if (u != dp_get(s, 0xFC) && !a_set(s, obj_get(s, u, OBJ_MOVE) & 0x0800) && !unit_step_test(s)) {
          s->cpu.y = y; s->cpu.pc = 0xC813; return;           /* (another test: original) */
        }
      }
    }
    y = (uint16_t)(y - 2);
  } while (!(y & 0x8000));
  s->cpu.y = y;
  uint16_t f = x_set(s, dp_get(s, 0x08));
  cmp_flags(s, f, 0xFFFF);
  if (f != 0xFFFF) dp_set(s, 0xFC, f);
  nat_rtl(s);
}

/* 0E:8D44 (jsr, X = a unit going): when it was the leader, the leader
 * passes to dp $0C (its replacement), or with none (or the unit's $08
 * $8000) to the nearest unit (04:D255); X = dp $59 on the first way out */

void kaw_leader_handover(Snes *s) {
  uint16_t t = a_set(s, obj_get(s, s->cpu.x, OBJ_TARGET));
  cmp_flags(s, t, 0x8000);
  if (t == 0x8000 || !a_set(s, dp_get(s, 0x0C))) {
    uint16_t l = a_set(s, dp_get(s, 0xFC));
    cmp_flags(s, l, dp_get(s, 0x59));
    if (l == dp_get(s, 0x59)) nat_call_long(s, 0x04D255);
    nat_rts(s); return;
  }
  uint16_t me = a_set(s, dp_get(s, 0x59));
  cmp_flags(s, me, dp_get(s, 0xFC));
  if (me == dp_get(s, 0xFC)) dp_set(s, 0xFC, a_set(s, dp_get(s, 0x0C)));
  x_set(s, dp_get(s, 0x59));
  nat_rts(s);
}

/* 0E:E231 (jsr, from the troop actions): a new group (0E:E26F) for the
 * unit type in dp $D4, and the troop state: dp $D0 = 2, $CE = $CC = 0, $D2
 * = 1, the frame timer (7E:0110) 4; A = 0. Already a troop (dp $D2) or no
 * free group (both never seen in play): A = -1 (0E:E254). */

void kaw_troop_new(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  if (a_set(s, dp_get(s, 0xD2))) { a_set(s, 0xFFFF); nat_rts(s); return; }   /* (E254) */
  nat_call_near(s, 0xE26F);
  if (!(s->cpu.p & FLAG_Z)) { a_set(s, 0xFFFF); nat_rts(s); return; }       /* (E254) */
  dp_set(s, 0xD0, 0x0002);
  dp_set(s, 0xCE, 0); dp_set(s, 0xCC, 0);
  dp_set(s, 0xD2, 0x0001);
  db_set(s, 0x0110, 0x0004);
  a_set(s, 0x0000);
  nat_rts(s);
}

/* 0D:F65A (jsl, X = a unit): unless it's leaving ($08 = $8000) or free
 * ($FFFF), bit 7 of its $0E cleared */

void kaw_clear_move_bit7(Snes *s) {
  uint16_t o = s->cpu.x, t = a_set(s, obj_get(s, o, OBJ_TARGET));
  cmp_flags(s, t, 0x8000);
  if (t != 0x8000) cmp_flags(s, t, 0xFFFF);
  if (t != 0x8000 && t != 0xFFFF) obj_set(s, o, OBJ_MOVE, a_set(s, obj_get(s, o, OBJ_MOVE) & 0xFF7F));
  nat_rtl(s);
}
