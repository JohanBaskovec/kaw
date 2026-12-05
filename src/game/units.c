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

/* random number (0E:9379) with the carry the original has at that call: the
 * routine adds without clc */
static uint16_t random_c(Snes *s, bool carry) {
  nat_setp(s, FLAG_C, carry);
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  return s->cpu.a;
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
  uint16_t r = (uint16_t)(random_c(s, true) & wram_get(s, W_SPAWN_MASK));
  if (r >= wram_get(s, W_SPAWN_CHANCE)) { c->a = r; goto out; }

  wram_set(s, 0x1C7D, 0);
  dp_set(s, 0x0E, count);
  for (uint16_t i = 0; i != count; i += 2)                /* the first call has C = 1, then 0 (cpx) */
    wram_set(s, W_SPAWN_SCORE + i, (uint16_t)(random_c(s, i == 0) & 0x00FF));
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
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_abs(r, W_BOX, 0)); op_asl(r); op_tax(r);
  op_lda(r, rd_long(r, 0x00F5A8, r->x));
  op_ldx(r, rd_abs(r, 0x0126, 0));
  wr_dp(r, r->x, r->a);
  regs_leave(r);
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
static void type_send(Regs *r) {
  Snes *s = r->s;
  wr_dp(r, DP_PANEL_STATE, 0);                               /* C6C3 */
  jsl_keep(r, 0x0E935C);
  op_cmp(r, 0xFFFF);
  if (f_z(r)) {                                              /* C6D1: no unit: the count back */
    op_ldx(r, rd_dp(r, 0x0C)); op_lda(r, rd_dp(r, 0x0E));
    nat_w16(s, (0x7FFF0D + r->x) & 0xFFFFFF, r->a);
    jsl_keep(r, 0x0DEF4B);
    op_lda(r, 0x0001); nat_w16(s, 0x7F646F, r->a);           /* C7AB */
    return;
  }
  jsl_keep(r, 0x04C87A);                                     /* C6E0 */
  op_ldx(r, rd_dp(r, 0xD8));
  op_lda(r, rd_long(r, 0x00F31E, r->x));
  op_ldx(r, rd_dp(r, 0xD4)); wr_dp(r, 0x08, r->x);
  nat_w16(s, (0x7EF340 + r->x) & 0xFFFFFF, r->a);
  op_tax(r); wr_dp(r, 0x0C, r->x);
  op_lda(r, rd_dp(r, 0x08)); op_asl(r); op_asl(r); op_asl(r); op_tax(r); wr_dp(r, 0x49, r->x);
  static const uint16_t tab[5] = { 0xF228, 0xF250, 0xF278, 0xF2A0, 0xF2C8 };
  static const uint16_t dead[5] = { 0, 0x0448, 0x04D8, 0x05A0, 0x061C };   /* (lda #imm the next lda replaces) */
  for (int i = 0; i < 5; i++) {
    if (i) { op_lda(r, dead[i]); op_ldx(r, rd_dp(r, 0x49)); }
    op_lda(r, rd_long(r, 0x009273 + 2 * i, r->x));
    op_ldx(r, rd_dp(r, 0x08));
    nat_w16(s, (0x7E0000 + tab[i] + r->x) & 0xFFFFFF, r->a);
  }
  for (int i = 0; i < 5; i++) {
    op_ldx(r, rd_dp(r, 0x0C));
    op_lda(r, rd_long(r, 0x049ED6 + 2 * i, r->x));
    if (f_n(r)) continue;
    op_ldx(r, rd_dp(r, 0x08));
    nat_w16(s, (0x7E0000 + tab[i] + r->x) & 0xFFFFFF, r->a);
  }
  op_ldx(r, rd_dp(r, 0x0C)); op_lda(r, rd_long(r, 0x049EE0, r->x));
  op_ldx(r, rd_dp(r, 0x08)); nat_w16(s, (0x7EF2F0 + r->x) & 0xFFFFFF, r->a);
  op_ldx(r, rd_dp(r, 0x0C)); op_lda(r, rd_long(r, 0x049EE2, r->x));
  op_ldx(r, rd_dp(r, 0x08)); nat_w16(s, (0x7EF318 + r->x) & 0xFFFFFF, r->a);
  op_lda(r, rd_dp(r, 0xD4)); wr_dp(r, 0xD8, r->a);
  op_lda(r, 0x0001); wr_dp(r, 0x04, r->a);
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
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_dp(r, 0x04));
  if (f_z(r)) op_lda(r, rd_dp(r, 0x06));
  if (f_z(r)) op_lda(r, nat_r16(s, 0x7F65E3));
  if (!f_z(r)) { regs_leave(r); nat_rts(s); return; }
  op_lda(r, rd_dp(r, DP_JOY_HELD)); op_ora(r, 0x8000); wr_dp(r, DP_JOY_HELD, r->a);
  op_lda(r, rd_dp(r, DP_PANEL_STATE));
  op_cmp(r, 0x0007);
  if (f_z(r)) {
    op_lda(r, rd_abs(r, 0x011A, 0)); op_asl(r); wr_dp(r, 0xD8, r->a); op_tax(r);   /* C66D */
    op_lda(r, rd_abs(r, 0x011A, 0)); wr_dp(r, 0xD4, r->a);
    wr_abs(r, 0x011A, 0, 0);
    op_lda(r, rd_long(r, 0x7FFF35, r->x));
    if (f_z(r)) { regs_leave(r); nat_rts(s); return; }       /* (jmp $c4da: an rts) */
    wr_abs(r, 0x011A, 0, r->a);
  } else {
    op_cmp(r, 0x000A);                                       /* C652 */
    if (!f_z(r)) { regs_leave(r); nat_rts(s); return; }
  }
  op_lda(r, rd_abs(r, 0x011A, 0)); wr_dp(r, 0xDA, r->a);     /* C688 */
  op_lda(r, rd_abs(r, 0x011A, 0));
  if (f_z(r)) {                                           /* C692: no choice: picking ends (C7AB) */
    op_lda(r, 0x0001); nat_w16(s, 0x7F646F, r->a);
    regs_leave(r); nat_rts(s); return;
  }
  op_lda(r, rd_dp(r, 0xD8)); op_tax(r); wr_dp(r, 0x0C, r->x);
  op_lda(r, rd_long(r, 0x7FFF0D, r->x)); wr_dp(r, 0x0E, r->a);
  op_sec(r); op_sbc(r, rd_dp(r, 0xDA));
  if (!f_z(r) && !f_n(r)) {
    nat_w16(s, (0x7FFF0D + r->x) & 0xFFFFFF, r->a);
  } else {
    op_lda(r, rd_long(r, 0x7FFF0D, r->x)); wr_dp(r, 0xDA, r->a);   /* C6AD */
    if (f_z(r)) {                                            /* C7B3: none left */
      wr_dp(r, DP_PANEL_STATE, 0);
      op_lda(r, 0x0001); nat_w16(s, 0x7F646F, r->a);
      regs_leave(r); nat_rts(s); return;
    }
    op_lda(r, 0x0000); nat_w16(s, (0x7FFF0D + r->x) & 0xFFFFFF, r->a);   /* C6B8: the last ones */
    jsl_keep(r, 0x0DEF4B);
  }
  type_send(r);
  regs_leave(r);
  nat_rts(s);
}

/* 04:C658 (jsl, from the input script's 0E:E6CF, X = the leader): the
 * box (DB $011A) is the type (dp $D8 = it * 2, $D4 = it), the count to send
 * is dp $08 (into $011A), then 04:C6C3 as above (jsr) */
void kaw_send_type(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_abs(r, 0x011A, 0)); op_asl(r); wr_dp(r, 0xD8, r->a); op_tax(r);
  op_lda(r, rd_abs(r, 0x011A, 0)); wr_dp(r, 0xD4, r->a);
  op_lda(r, rd_dp(r, 0x08)); wr_abs(r, 0x011A, 0, r->a);
  op_push16(r, 0xC66B);                                      /* (jsr $c6c3) */
  type_send(r);
  nat_pull8(s); nat_pull8(s);
  regs_leave(r);
  nat_rtl(s);
}

/* 04:C055 / 04:C09E (X = a unit): turn it to face right / left. Already
 * turning (bit 1 of $0E): bit 5 of $10 cleared; else when it faces the
 * other way, bits 1 of $0E and 5 of $10 set. Either way its speed ($14 /
 * $16) becomes $91D5 that way and bit 14 of $22 follows, and when it
 * already faced that way (not turning) or was turning, bit 1 of $0E is
 * cleared. */
static void negate_speed(Regs *r) {                        /* the 32-bit $14:$16 negated */
  op_lda(r, rd_f(r, r->x, OBJ_VX_FRAC)); op_eor(r, 0xFFFF); op_clc(r); op_adc(r, 0x0001); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VX)); op_eor(r, 0xFFFF); op_adc(r, 0x0000); wr_f(r, r->x, OBJ_VX, r->a);
}
static void turn(Regs *r, bool left) {
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0002);
  bool turning = !f_z(r);
  if (!turning) {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    if (left ? f_z(r) : !f_z(r)) goto done;                  /* (already facing that way) */
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
  }
  op_lda(r, 0x91D5); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  wr_f(r, r->x, OBJ_VX, 0);
  if (left) negate_speed(r);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR));
  if (left) op_and(r, 0xBFFF); else op_ora(r, 0x4000);
  wr_f(r, r->x, OBJ_ATTR, r->a);
  if (!turning) return;                                      /* (bra to the rts) */
done:
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
}
void kaw_turn_right(Snes *s) { Regs rr = regs_enter(s), *r = &rr; turn(r, false); regs_leave(r); nat_rts(s); }
void kaw_turn_left(Snes *s) { Regs rr = regs_enter(s), *r = &rr; turn(r, true); regs_leave(r); nat_rts(s); }

/* 04:C029 / 04:C034 (from the joypad routine: right / left, X = the
 * leader): turn it, unless bit 7 or 11 of $0E is set */
static void joypad_turn(Regs *r, bool left) {
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0880);
  if (f_z(r)) {
    op_push16(r, left ? 0xC03D : 0xC032);                    /* (the jsr's return address) */
    turn(r, left);
    r->s->cpu.s += 2;                                        /* (its rts) */
  }
}
void kaw_joypad_right(Snes *s) { Regs rr = regs_enter(s), *r = &rr; joypad_turn(r, false); regs_leave(r); nat_rts(s); }
void kaw_joypad_left(Snes *s) { Regs rr = regs_enter(s), *r = &rr; joypad_turn(r, true); regs_leave(r); nat_rts(s); }

/* 04:C005 / 04:C017 (up / down, X = the leader): unless bit 11 of $0E is
 * set, its climbing intent (bits 15 / 14 of $0E) becomes up ($4000) /
 * down ($8000) */
static void joypad_intent(Regs *r, uint16_t bit) {
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
  if (!f_z(r)) return;
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x3FFF); op_ora(r, bit); wr_f(r, r->x, OBJ_MOVE, r->a);
}
void kaw_joypad_up(Snes *s) { Regs rr = regs_enter(s), *r = &rr; joypad_intent(r, 0x4000); regs_leave(r); nat_rts(s); }
void kaw_joypad_down(Snes *s) { Regs rr = regs_enter(s), *r = &rr; joypad_intent(r, 0x8000); regs_leave(r); nat_rts(s); }

/* 04:BFD9 .. 04:C004 (jsl): the same from other banks: one or two of them
 * (C005 up, C017 down, C029 right, C034 left), then rtl. 04:BFC1 (jsl):
 * unless bit 7 or 11 of the leader's $0E, it stops (bit 5 of $10, bit 1
 * of $0E). */
static void joypad_call(Regs *r, uint16_t to, uint16_t ret) {
  op_push16(r, ret);                                         /* (the jsr's return address) */
  if (to == 0xC005 || to == 0xC017) joypad_intent(r, to == 0xC005 ? 0x4000 : 0x8000);
  else joypad_turn(r, to == 0xC034);
  r->s->cpu.s += 2;                                          /* (its rts) */
}
static void joypad_pair(Snes *s, uint16_t at, uint16_t a, uint16_t b) {
  Regs rr = regs_enter(s), *r = &rr;
  joypad_call(r, a, (uint16_t)(at + 2));
  if (b) joypad_call(r, b, (uint16_t)(at + 5));
  regs_leave(r); nat_rtl(s);
}
void kaw_jl_left(Snes *s) { joypad_pair(s, 0xBFD9, 0xC034, 0); }
void kaw_jl_right(Snes *s) { joypad_pair(s, 0xBFDD, 0xC029, 0); }
void kaw_jl_up(Snes *s) { joypad_pair(s, 0xBFE1, 0xC005, 0); }
void kaw_jl_down(Snes *s) { joypad_pair(s, 0xBFE5, 0xC017, 0); }
void kaw_jl_up_left(Snes *s) { joypad_pair(s, 0xBFE9, 0xC005, 0xC034); }
void kaw_jl_down_left(Snes *s) { joypad_pair(s, 0xBFF7, 0xC017, 0xC034); }
void kaw_jl_down_right(Snes *s) { joypad_pair(s, 0xBFFE, 0xC017, 0xC029); }
void kaw_leader_stop(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, 0xFC));
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0880);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  }
  regs_leave(r); nat_rtl(s);
}

/* 0E:BCF1 (jsr, once per level, from 0E:939A): King Arthur. Unit type 10
 * (dp $D4) gets its slot (0E:E272 from X = 6), then the unit (object
 * template $0304) 22 pixels right of dp $E6, at dp $E8, flags $26; its
 * type's count 1, state 7, slot list entry; it's the leader (dp $FC, $E4,
 * 7F:6475), and its health and strength go to the type's tables (7E:F2F0,
 * 7E:F318). */
static void make_king(Regs *r) {
  op_lda(r, 0x000A); wr_dp(r, 0xD4, r->a);
  op_ldx(r, 0x0006); jsr_keep(r, 0xE272);
  op_ldx(r, 0x0304); jsr_keep(r, 0xBD56);
  op_lda(r, 0x0026); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, rd_dp(r, 0xE6)); op_clc(r); op_adc(r, 0x0016); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0xE8)); wr_f(r, r->x, OBJ_Y, r->a);
  wr_f(r, r->x, OBJ_GOAL_X, 0); wr_f(r, r->x, OBJ_GOAL_Y, 0); wr_f(r, r->x, OBJ_TARGET, 0);
  op_lda(r, rd_dp(r, 0xD4)); wr_f(r, r->x, OBJ_UNIT, r->a);
  op_tay(r);
  op_lda(r, 0x0001); wr_abs(r, 0x0729, r->y, r->a);
  op_lda(r, 0x0007); wr_abs(r, 0x0721, r->y, r->a);
  op_lda(r, rd_abs(r, 0x0731, r->y)); op_tay(r);
  op_txa(r); wr_abs(r, 0x0739, r->y, r->a);
  wr_dp(r, DP_LEADER, r->x); wr_dp(r, 0xE4, r->x);
  op_txa(r); nat_w16(r->s, 0x7F6475, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x0C, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_dp(r, 0x08)); nat_w16(r->s, (0x7EF2F0 + r->x) & 0xFFFFFF, r->a);
  op_lda(r, rd_dp(r, 0x0C)); nat_w16(r->s, (0x7EF318 + r->x) & 0xFFFFFF, r->a);
}
void kaw_make_king(Snes *s) { Regs rr = regs_enter(s), *r = &rr; make_king(r); regs_leave(r); nat_rts(s); }

/* 0E:B764 (jsr): whether the 2 x 2 map tiles at map pixel dp $08 - 4,
 * $0A (the map at 7E:2200 from that row: 7E:2000 + 1 row) are free: the
 * four tile words into dp $BE, $C0 (row), $C2, $BC (row below); A = 0 when
 * none has attribute bits 0-1 (7E:E100), else -1. */
static void tiles_free(Regs *r) {
  wr_abs(r, 0x1C7D, 0, 0);
  op_lda(r, rd_dp(r, 0x0A)); op_lsr(r); op_lsr(r); op_and(r, 0x00FE); wr_abs(r, 0x1C7E, 0, r->a);
  op_lda(r, rd_dp(r, 0x08)); op_lsr(r); op_lsr(r); op_lda(r, (uint16_t)(r->a - 1));
  op_and(r, 0x01FE); op_ora(r, rd_abs(r, 0x1C7D, 0)); op_clc(r); op_adc(r, 0x2200); op_tay(r);
  op_lda(r, rd_abs(r, 0x0000, r->y)); wr_dp(r, 0xBE, r->a);
  op_lda(r, rd_abs(r, 0x0002, r->y)); wr_dp(r, 0xC0, r->a);
  op_lda(r, rd_abs(r, 0x0200, r->y)); wr_dp(r, 0xC2, r->a);
  op_lda(r, rd_abs(r, 0x0202, r->y)); wr_dp(r, 0xBC, r->a);
  static const uint8_t tile[4] = { 0xBE, 0xC0, 0xC2, 0xBC };
  for (int i = 0; i < 4; i++) {
    op_lda(r, rd_dp(r, tile[i])); op_and(r, 0x03FF); op_asl(r); op_tay(r);
    op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0003);
    if (!f_z(r)) { op_lda(r, 0xFFFF); return; }
  }
  op_lda(r, 0x0000);
}
void kaw_tiles_free(Snes *s) { Regs rr = regs_enter(s), *r = &rr; tiles_free(r); regs_leave(r); nat_rts(s); }

/* 0E:B7E5 (jsr, X = an object template whose unit type is wanted): the
 * object (0E:BD56); then the unit type (8, 10 .. 18) whose record (7E:F340)
 * is that template becomes its type ($20), $12 = 1. None: X = -1. */
static void spawn_typed(Regs *r) {
  wr_dp(r, 0x0E, r->x);
  jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) return;
  wr_dp(r, 0x59, r->x);
  op_ldx(r, 0x0008);
  for (;;) {
    wr_dp(r, 0x0C, r->x);
    op_lda(r, rd_long(r, 0x7EF340, r->x)); op_cmp(r, rd_dp(r, 0x0E));
    if (f_z(r)) break;
    op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
    op_cmp_v(r, r->x, 0x0014);
    if (f_z(r)) { op_ldx(r, 0xFFFF); return; }
  }
  op_lda(r, rd_dp(r, 0x0C));
  op_ldx(r, rd_dp(r, 0x59));
  wr_f(r, r->x, OBJ_UNIT, r->a);
  op_lda(r, 0x0001); wr_f(r, r->x, OBJ_STATE, r->a);
}
void kaw_spawn_typed(Snes *s) { Regs rr = regs_enter(s), *r = &rr; spawn_typed(r); regs_leave(r); nat_rts(s); }

/* 0E:8D67 (jsr, X = a unit leaving): the unit following it in its type's
 * group (slots DB $0739 + the type's base $0731, from 10 down) that has
 * this one as its target ($08) gets this one's target instead (dp $0C =
 * it); then the unit's own slot is cleared, the type's count (DB $0729)
 * goes down, and when it reaches 0 the type's state (DB $0721) is -1, the
 * type goes onto the free list (7F:645F, count 7F:645D), dp $06 = 1 and
 * 7F:65E3 + $41. When the unit's own target is $8000 or -1 (it was
 * leaving), the follower gets the leaving flag (bit 7 of $0E). */
static bool unit_leave(Regs *r) {
  op_push16(r, r->x);
  wr_dp(r, 0x0C, 0);
  op_lda(r, rd_f(r, r->x, OBJ_TARGET)); wr_dp(r, 0x0A, r->a);
  wr_dp(r, 0x0E, r->x);
  op_lda(r, 0x000A); wr_dp(r, 0x08, r->a);
  for (;;) {
    op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tay(r);
    op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, rd_abs(r, 0x0731, r->y)); op_tay(r);
    op_lda(r, rd_abs(r, 0x0739, r->y));
    if (!f_n(r)) {
      op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, rd_dp(r, 0x0E));
      if (f_z(r)) {
        op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_TARGET, r->a);
        wr_dp(r, 0x0C, r->x);
        op_ldx(r, rd_dp(r, 0x0E));
        op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, 0x8000);
        if (!f_z(r)) op_cmp(r, 0xFFFF);
        if (f_z(r)) {                                        /* 8DA2: the follower is leaving too */
          op_ldx(r, rd_dp(r, 0x0C));
          op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0080); wr_f(r, r->x, OBJ_MOVE, r->a);
        }
        break;
      }
    }
    op_lda(r, rd_dp(r, 0x08)); op_lda(r, (uint16_t)(r->a - 1)); op_lda(r, (uint16_t)(r->a - 1));
    wr_dp(r, 0x08, r->a);
    if (f_n(r)) break;
  }
  op_ldx(r, op_pull16(r));                                   /* 8DB6 */
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); wr_dp(r, 0x08, r->a);
  op_and(r, 0x00FF); op_tay(r);
  op_lda(r, rd_dp(r, 0x08)); op_lda(r, (uint16_t)((r->a >> 8) | (r->a << 8)));   /* xba */
  op_and(r, 0x00FF); op_clc(r); op_adc(r, rd_abs(r, 0x0731, r->y)); op_tay(r);
  op_lda(r, 0xFFFF); wr_abs(r, 0x0739, r->y, r->a);
  op_lda(r, rd_dp(r, 0x08)); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, (uint16_t)(rd_abs(r, 0x0729, r->y) - 1)); wr_abs(r, 0x0729, r->y, r->a);
  if (!f_z(r)) return true;
  op_lda(r, 0xFFFF); wr_abs(r, 0x0721, r->y, r->a);          /* 8DDF: the type's last unit */
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); wr_dp(r, 0x2B, r->a);
  op_push16(r, r->x);
  op_lda(r, nat_r16(r->s, 0x7F645D)); op_tax(r);
  op_lda(r, rd_dp(r, 0x2B)); nat_w16(r->s, (0x7F645F + r->x) & 0xFFFFFF, r->a);
  op_ldx(r, op_pull16(r));
  op_lda(r, nat_r16(r->s, 0x7F645D)); op_lda(r, (uint16_t)(r->a + 2)); nat_w16(r->s, 0x7F645D, r->a);
  op_lda(r, 0x0001); wr_dp(r, 0x06, r->a);
  op_lda(r, nat_r16(r->s, 0x7F65E3)); op_clc(r); op_adc(r, 0x0041); nat_w16(r->s, 0x7F65E3, r->a);
  return true;
}
void kaw_unit_leave(Snes *s) {
  if ((obj_get(s, s->cpu.x, OBJ_UNIT) >> 8) == 0xFF) {       /* a ghost (home.c): in no troop, nothing to leave */
    dp_set(s, 0x0C, 0);
    nat_rts(s);
    return;
  }
  Regs rr = regs_enter(s), *r = &rr;
  if (unit_leave(r)) { regs_leave(r); nat_rts(s); }
}

/* 0E:B38E (jsr, X = a unit): it turns round: speed ($14:$16) negated,
 * facing (bit 14 of $22) flipped; a unit with a weapon (secondary handler
 * 0E:B969) also turns for 23 frames (bit 1 of $0E, handler 0E:B3CF,
 * animation $1767 / 4) */
static void turn_round(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_VX_FRAC)); op_eor(r, 0xFFFF); op_clc(r); op_adc(r, 0x0001); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VX)); op_eor(r, 0xFFFF); op_adc(r, 0x0000); wr_f(r, r->x, OBJ_VX, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_eor(r, 0x4000); wr_f(r, r->x, OBJ_ATTR, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_HANDLER2)); op_cmp(r, 0xB969);
  if (!f_z(r)) return;
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, 0x0017); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0xB3CF); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  op_lda(r, 0x1767); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0004); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
}
void kaw_turn_round(Snes *s) { Regs rr = regs_enter(s), *r = &rr; turn_round(r); regs_leave(r); nat_rts(s); }

/* 0E:B3CF (secondary handler): the turn's 23 frames ($1E); then back to
 * 0E:B969, not turning, animation $1724 / 3. Next object. */
void kaw_turning(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0xB969); wr_f(r, r->x, OBJ_HANDLER2, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, 0x1724); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0003); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  }
  regs_leave(r);
  jump_to(s, 0x0E877D);
}

/* 0E:E272 (jsr, X = the first group slot to try, 0..6): the first free
 * group (DB $0721 negative) gets unit type dp $D4 (dp $D6 = the type, $D4 =
 * the group): count and $0719 cleared, its six unit slots (DB $0739 + the
 * group's base $0731) -1; A = 0. Taken ones are skipped; none free: A = 1. */
static bool group_alloc(Regs *r) {
  for (;;) {
    op_lda(r, rd_abs(r, 0x0721, r->x));
    if (f_n(r)) break;
    r->x = (uint16_t)(r->x + 2);                                  /* E2A5: the next group */
    op_cmp_v(r, r->x, 0x0008);
    if (f_z(r)) { op_lda(r, 0x0001); return true; }              /* none free: A = 1 */
  }
  op_lda(r, rd_dp(r, 0xD4)); wr_dp(r, 0xD6, r->a);
  wr_abs(r, 0x0721, r->x, r->a);
  wr_abs(r, 0x0729, r->x, 0);
  wr_abs(r, 0x0719, r->x, 0);
  wr_dp(r, 0xD4, r->x);
  op_txa(r); op_tay(r);
  op_lda(r, rd_abs(r, 0x0731, r->y)); op_tay(r);
  op_lda(r, 0xFFFF);
  for (int i = 0; i < 12; i += 2) wr_abs(r, (uint16_t)(0x0739 + i), r->y, r->a);
  op_lda(r, 0x0000);
  return true;
}
void kaw_group_alloc(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (group_alloc(r)) { regs_leave(r); nat_rts(s); }
}

/* ---- the unit type change's uploads (04:CBC1's states 1-5) ----
 * Each waits for the VBlank job dp $90 to be idle ($802E), then queues an
 * upload for the type in dp $D6 to the slot of dp $D8: source dp $25, size
 * $27, VRAM address $29; job $8347; the next state in dp $04. The last
 * one ends unit picking (camera mode 1, state 0). They leave through
 * 04:CCD8 (rtl). */
static void type_upload(Regs *r, bool by_table, uint16_t src, uint16_t size, uint16_t dst, int shifts, uint16_t next) {
  op_lda(r, rd_dp(r, DP_VBLANK_JOB)); op_cmp(r, 0x802E);
  if (f_z(r)) {
    if (by_table) {
      op_lda(r, rd_dp(r, 0xD6)); op_asl(r); op_tax(r);
      op_lda(r, rd_abs(r, 0x85B6, r->x));
    } else {
      op_lda(r, rd_dp(r, 0xD6)); op_lda(r, (uint16_t)((r->a >> 8) | (r->a << 8)));   /* xba */
      op_asl(r); op_asl(r);
    }
    op_clc(r); op_adc(r, src); wr_dp(r, 0x25, r->a);
    op_lda(r, size); wr_dp(r, 0x27, r->a);
    op_lda(r, rd_dp(r, 0xD8));
    if (shifts == 0) {                                       /* lsr ; xba ; asl */
      op_lsr(r); op_lda(r, (uint16_t)((r->a >> 8) | (r->a << 8))); op_asl(r);
    } else {
      op_tax(r); op_lda(r, rd_abs(r, 0x85B6, r->x));
      if (shifts == 2) op_clc(r);
      for (int i = 0; i < shifts; i++) op_lsr(r);
    }
    op_clc(r); op_adc(r, dst); wr_dp(r, 0x29, r->a);
    op_lda(r, 0x8347); wr_dp(r, DP_VBLANK_JOB, r->a);
    if (next) { op_lda(r, next); wr_dp(r, 0x04, r->a); }
    else { wr_dp(r, 0x04, 0); op_lda(r, 0x0001); nat_w16(r->s, 0x7F646F, r->a); }
  }
  regs_leave(r);
  jump_to(r->s, 0x04CCD8);
}
void kaw_type_upload1(Snes *s) { Regs rr = regs_enter(s); type_upload(&rr, false, 0xB4AC, 0x0400, 0x0400, 0, 2); }
void kaw_type_upload2(Snes *s) { Regs rr = regs_enter(s); type_upload(&rr, true, 0xD0AC, 0x0080, 0x0C00, 1, 3); }
void kaw_type_upload3(Snes *s) { Regs rr = regs_enter(s); type_upload(&rr, true, 0xD2AC, 0x0080, 0x0D00, 1, 4); }
void kaw_type_upload4(Snes *s) { Regs rr = regs_enter(s); type_upload(&rr, false, 0x9A2C, 0x0040, 0x0200, 2, 5); }
void kaw_type_upload5(Snes *s) { Regs rr = regs_enter(s); type_upload(&rr, false, 0x9C2C, 0x0040, 0x0300, 2, 0); }

/* 04:BF5B (jsr, A = a unit type): dp $45 = the last unit of that type in the
 * list (DB $0739, from slot $2E down) that isn't the leader, has no target
 * ($08 = 0) and isn't busy (bit 11 of $0E); -1 when none. */
static void find_unit_of_type(Regs *r) {
  op_and(r, 0x00FF); wr_dp(r, 0x08, r->a);
  op_lda(r, 0xFFFF); wr_dp(r, 0x45, r->a);
  op_ldy(r, 0x002E);
  do {
    op_lda(r, rd_abs(r, 0x0739, r->y));
    if (!f_n(r)) {
      op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_TARGET));
      if (f_z(r)) {
        op_cmp_v(r, r->x, rd_dp(r, DP_LEADER));
        if (!f_z(r)) {
          op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, rd_dp(r, 0x08));
          if (f_z(r)) {
            op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
            if (f_z(r)) wr_dp(r, 0x45, r->x);
          }
        }
      }
    }
    op_ldy(r, (uint16_t)(r->y - 1)); op_ldy(r, (uint16_t)(r->y - 1));
  } while (!f_n(r));
}
void kaw_find_unit_of_type(Snes *s) { Regs rr = regs_enter(s), *r = &rr; find_unit_of_type(r); regs_leave(r); nat_rts(s); }

/* 04:CCE5 / 04:CD23 (dp $06's table, states 3 and 2): while the VBlank job
 * dp $90 is idle ($802E), queue an upload of $40 bytes from $9A6C to VRAM
 * by the last entry of the list 7F:645F (count 7F:645D, by twos; its
 * slot's 00:85B6 / 4, + $200 or + $300); job $8347. State 3 goes on to 2;
 * state 2 drops the entry and stays (or ends, state 0, when the list is
 * empty). Else nothing. */
static bool list_upload(Regs *r, uint16_t dst, bool sum) {
  op_lda(r, rd_dp(r, DP_VBLANK_JOB)); op_cmp(r, 0x802E);
  if (!f_z(r)) return false;
  if (sum) { op_lda(r, 0x01C0); op_clc(r); op_adc(r, 0x98AC); }   /* (= $9A6C) */
  wr_dp(r, 0x25, 0x9A6C);
  op_lda(r, 0x0040); wr_dp(r, 0x27, r->a);
  uint16_t n = (uint16_t)(wram_get(r->s, W7F(0x645D)) - 2);
  op_lda(r, wram_get(r->s, (uint32_t)(W7F(0x645F) + n)));
  op_tax(r);
  op_lda(r, rd_abs(r, 0x85B6, r->x));
  op_lsr(r); op_lsr(r);
  op_clc(r); op_adc(r, dst); wr_dp(r, 0x29, r->a);
  op_lda(r, 0x8347); wr_dp(r, DP_VBLANK_JOB, r->a);
  return true;
}
void kaw_list_upload_3(Snes *s) {                            /* 04:CCE5 */
  Regs rr = regs_enter(s), *r = &rr;
  if (list_upload(r, 0x0200, true)) { op_lda(r, 0x0002); wr_dp(r, 0x06, r->a); }
  regs_leave(r); nat_rtl(s);
}
void kaw_list_upload_2(Snes *s) {                            /* 04:CD23 */
  Regs rr = regs_enter(s), *r = &rr;
  if (list_upload(r, 0x0300, false)) {
    op_lda(r, 0x0001); wr_dp(r, 0x06, r->a);
    op_lda(r, (uint16_t)(wram_get(s, W7F(0x645D)) - 2));
    wram_set(s, W7F(0x645D), r->a);
    if (!r->a) wr_dp(r, 0x06, 0);
  }
  regs_leave(r); nat_rtl(s);
}

/* 0E:A013 (an object's handler): the camera follows it (dp $FC = it,
 * 7F:646F = 1) while its count ($1E) runs down; past 0, 7F:6465 = 1 (the
 * level is left) */
void kaw_followed_countdown(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0xFC, r->x);
  op_lda(r, 0x0001); nat_w16(s, 0x7F646F, r->a);
  uint16_t v = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, v); nat_nz16(s, v);
  if (v & 0x8000) { op_lda(r, 0x0001); nat_w16(s, 0x7F6465, r->a); }
  regs_leave(r);
  jump_to(s, 0x0E877D);
}

/* 04:BE8C (jsr, from the mouse code at 04:BBE3): the unit nearest the
 * point (object 7E:1FC2's position + the camera, dp $9E / $A2) among the
 * unit slots (7E:0739, 24 of them) other than the leader, |dx| + |dy| below
 * 18 (dp $45 = it, or -1). Found (04:BEE2): the marker on it and, when
 * clicked, it picked; none, clicked (04:BF1F): the leader's box action
 * (0E:9302). Both never seen in play, forced. */
void kaw_mouse_pick(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_abs(r, 0x1FC2, 0));
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_dp(r, 0x9E)); wr_dp(r, 0x2B, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_dp(r, 0xA2)); wr_dp(r, 0x2F, r->a);
  op_lda(r, 0xFFFF); wr_dp(r, 0x45, r->a);
  op_lda(r, 0x0012); wr_dp(r, 0x0A, r->a);
  op_ldy(r, 0x002E);
  for (;;) {
    op_lda(r, rd_abs(r, 0x0739, r->y));
    if (!f_n(r)) {
      op_tax(r);
      op_cmp_v(r, r->x, rd_dp(r, 0xFC));
      if (!f_z(r)) {
        op_lda(r, rd_f(r, r->x, OBJ_X)); op_sec(r); op_sbc(r, rd_dp(r, 0x2B));
        if (f_n(r)) op_lda(r, r->a ^ 0xFFFF);
        wr_dp(r, 0x08, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_Y)); op_sec(r); op_sbc(r, rd_dp(r, 0x2F));
        if (f_n(r)) op_lda(r, r->a ^ 0xFFFF);
        op_clc(r); op_adc(r, rd_dp(r, 0x08));
        op_cmp(r, rd_dp(r, 0x0A));
        if (!carry(r)) { wr_dp(r, 0x0A, r->a); wr_dp(r, 0x45, r->x); }
      }
    }
    r->y = (uint16_t)(r->y - 2); nat_nz16(s, r->y);
    if (f_n(r)) break;
  }
  op_ldx(r, rd_dp(r, 0x45)); op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {                                           /* 04:BEE2: found */
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
    op_ldx(r, rd_abs(r, 0x1FC4, 0));                        /* the marker on it */
    op_lda(r, 0x182E); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, rd_abs(r, 0x1FBB, 0)); op_and(r, 0x0001);
    if (!f_z(r)) {                                         /* clicked: it leads */
      op_ldx(r, rd_dp(r, 0x45));
      op_lda(r, rd_f(r, r->x, OBJ_TARGET));
      if (!f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_UNIT)); jsr_keep(r, 0xBF5B); }   /* (04:BF59) */
      op_ldx(r, rd_dp(r, 0x45)); op_cmp_v(r, r->x, 0xFFFF);
      if (!f_z(r)) wr_dp(r, 0xFC, r->x);
    }
    regs_leave(r); nat_rts(s); return;
  }
  op_lda(r, rd_abs(r, 0x1FBB, 0)); op_and(r, 0x0001);
  if (!f_z(r)) {                                           /* 04:BF1F: clicked on nothing */
    op_lda(r, rd_dp(r, 0x21));
    if (f_z(r)) {
      op_ldx(r, rd_dp(r, 0xFC)); op_cmp_v(r, r->x, 0xFFFF);
      if (!f_z(r)) {
        op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_and(r, 0x0001);
        if (!f_z(r)) jsl_keep(r, 0x0E9302);                 /* the leader's action */
      }
    }
  }
  regs_leave(r); nat_rts(s);
}

/* 04:BF8D (jsr, the mouse code at 04:BE3D): while the panel is changing
 * (0E:830B's state 7, 8 or $0A), a right click (bit 1 of 7E:1FBB) makes
 * it the follow camera (7F:646F = 1) and ends the change ($21 = 0); a left
 * button held (bit 0 of 7E:1FBA; never seen in play, forced) picks a unit
 * (04:C7DA). */
void kaw_mouse_panel_click(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_dp(r, 0x21));
  op_cmp(r, 0x0007);
  if (!f_z(r)) op_cmp(r, 0x0008);
  if (!f_z(r)) op_cmp(r, 0x000A);
  if (f_z(r)) {
    op_lda(r, rd_abs(r, 0x1FBB, 0)); op_and(r, 0x0002);
    if (!f_z(r)) {
      op_lda(r, 0x0001); nat_w16(s, 0x7F646F, r->a);       /* 04:BFB7 */
      wr_dp(r, 0x21, 0);
    } else {
      op_lda(r, rd_abs(r, 0x1FBA, 0)); op_and(r, 0x0001);
      if (!f_z(r)) { jsl_keep(r, 0x04C7DA); }   /* (04:BFB2) */
    }
  }
  regs_leave(r); nat_rts(s);
}

/* the direction tests of 04:C7DE (entered by its jmp ($000e), back to its
 * loop at 04:C816): the distance along the direction (dp $47 - x or dp $2F
 * - y, negated for right / down) kept in dp $45 with the unit in dp $08 when
 * it's the nearest so far; left takes 0 and ties, up and down neither, right
 * ties not. False for a test address not known. */
static void unit_step_take(Regs *r) { wr_dp(r, 0x45, r->a); wr_dp(r, 0x08, r->x); }
static bool unit_step_test(Regs *r) {
  switch (rd_dp(r, 0x0E)) {
    case 0xC824:                                             /* left */
      op_lda(r, rd_dp(r, 0x47)); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_X));
      if (f_n(r)) return true;
      op_cmp(r, rd_dp(r, 0x45));
      if (f_z(r) || !carry(r)) unit_step_take(r);
      return true;
    case 0xC838:                                             /* right */
      op_lda(r, rd_dp(r, 0x47)); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_X));
      if (!f_n(r)) return true;
      op_lda(r, r->a ^ 0xFFFF); op_cmp(r, rd_dp(r, 0x45));
      if (!carry(r)) unit_step_take(r);
      return true;
    case 0xC84D:                                             /* up */
      op_lda(r, rd_dp(r, 0x2F)); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_Y));
      if (f_z(r) || f_n(r)) return true;
      op_cmp(r, rd_dp(r, 0x45));
      if (!f_z(r) && !carry(r)) unit_step_take(r);
      return true;
    case 0xC863:                                             /* down */
      op_lda(r, rd_dp(r, 0x2F)); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_Y));
      if (!f_n(r)) return true;
      op_lda(r, r->a ^ 0xFFFF); op_cmp(r, rd_dp(r, 0x45));
      if (!f_z(r) && !carry(r)) unit_step_take(r);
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
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, 0xFC));
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x47, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x2F, r->a);
  op_lda(r, 0xFFFF); wr_dp(r, 0x08, r->a); wr_dp(r, 0x45, r->a);
  op_ldy(r, 0x002E);
  do {
    op_lda(r, rd_abs(r, 0x0739, r->y));
    if (!f_n(r)) {
      op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_TARGET));
      bool free_unit = f_z(r);
      if (!free_unit) { op_cmp(r, 0xFEFE); free_unit = f_z(r); }
      if (!free_unit) { op_cmp(r, 0xFFFF); free_unit = f_z(r); }
      if (free_unit) {
        op_cmp_v(r, r->x, rd_dp(r, 0xFC));
        if (!f_z(r)) {
          op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
          if (f_z(r) && !unit_step_test(r)) { regs_leave(r); s->cpu.pc = 0xC813; return; }   /* (another test: original) */
        }
      }
    }
    r->y = (uint16_t)(r->y - 2); nat_nz16(s, r->y);
  } while (!f_n(r));
  op_ldx(r, rd_dp(r, 0x08)); op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) wr_dp(r, 0xFC, r->x);
  regs_leave(r); nat_rtl(s);
}

/* 0E:8D44 (jsr, X = a unit going): when it was the leader, the leader
 * passes to dp $0C (its replacement), or with none (or the unit's $08
 * $8000) to the nearest unit (04:D255); X = dp $59 on the first way out */
void kaw_leader_handover(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, 0x8000);
  bool none = f_z(r);
  if (!none) { op_lda(r, rd_dp(r, 0x0C)); none = f_z(r); }
  if (none) {
    op_lda(r, rd_dp(r, 0xFC)); op_cmp(r, rd_dp(r, 0x59));
    if (f_z(r)) jsl_keep(r, 0x04D255);
    regs_leave(r); nat_rts(s); return;
  }
  op_lda(r, rd_dp(r, 0x59)); op_cmp(r, rd_dp(r, 0xFC));
  if (f_z(r)) { op_lda(r, rd_dp(r, 0x0C)); wr_dp(r, 0xFC, r->a); }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}

/* 0E:E231 (jsr, from the troop actions): a new group (0E:E26F) for the
 * unit type in dp $D4, and the troop state: dp $D0 = 2, $CE = $CC = 0, $D2
 * = 1, the frame timer (7E:0110) 4; A = 0. Already a troop (dp $D2) or no
 * free group (both never seen in play): A = -1 (0E:E254). */
void kaw_troop_new(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  op_lda(r, rd_dp(r, 0xD2));
  if (!f_z(r)) { op_lda(r, 0xFFFF); regs_leave(r); nat_rts(s); return; }   /* (E254) */
  jsr_keep(r, 0xE26F);
  if (!f_z(r)) { op_lda(r, 0xFFFF); regs_leave(r); nat_rts(s); return; }   /* (E254) */
  op_lda(r, 0x0002); wr_dp(r, 0xD0, r->a);
  wr_dp(r, 0xCE, 0); wr_dp(r, 0xCC, 0);
  op_lda(r, 0x0001); wr_dp(r, 0xD2, r->a);
  op_lda(r, 0x0004); wr_abs(r, 0x0110, 0, r->a);
  op_lda(r, 0x0000);
  regs_leave(r); nat_rts(s);
}

/* 0D:F65A (jsl, X = a unit): unless it's leaving ($08 = $8000) or free
 * ($FFFF), bit 7 of its $0E cleared */
void kaw_clear_move_bit7(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, 0x8000);
  if (!f_z(r)) op_cmp(r, 0xFFFF);
  if (!f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFF7F); wr_f(r, r->x, OBJ_MOVE, r->a); }
  regs_leave(r); nat_rtl(s);
}
