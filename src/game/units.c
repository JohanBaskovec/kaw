/*
 * Unit tables (bank 04), as plain C.
 */
#include "kaw_game.h"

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
    uint16_t head = nat_r16(s, db + 0x0721u + list);
    if (head & 0x8000) { nat_setp(s, FLAG_N, true); break; }          /* (N from the load) */
    uint16_t base = nat_r16(s, db + 0x0731u + list);
    uint32_t sum = (uint32_t)i + base;                                 /* clc ; adc */
    nat_setp(s, FLAG_C, sum > 0xFFFF);
    nat_setp(s, FLAG_V, ~(i ^ base) & (i ^ (uint16_t)sum) & 0x8000);
    c->y = (uint16_t)sum;
    uint16_t v = nat_r16(s, db + 0x0739u + c->y);
    if (!(v & 0x8000)) {
      c->x = v;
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
/* hand the rest of 0E:9014 to the original at `addr` (blocks never seen in
 * play): the stack as the original has it there (php ; phb), registers set */
static void spawn_continue_original(Snes *s, uint8_t p0, uint8_t db0, uint16_t addr) {
  nat_push8(s, p0);
  nat_push8(s, db0);
  s->cpu.pc = addr;
}

void kaw_spawn_units(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p, db0 = c->db;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);                    /* rep #$30 */
  c->db = 0x7E;
  uint16_t count = wram_get(s, W_SPAWN_COUNT);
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
  if (at == 0xFFFF) {                                     /* (never seen: original) */
    c->a = a; c->x = at;
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false); nat_setp(s, FLAG_V, v);
    spawn_continue_original(s, p0, db0, 0x90E6);
    return;
  }

  dp_set(s, 0x08, wram_get(s, W_SPAWN_X + at));
  dp_set(s, 0x0A, wram_get(s, W_SPAWN_Y + at));
  dp_set(s, 0x45, wram_get(s, W_SPAWN_GOAL + at));
  dp_set(s, 0x5B, at);
  uint16_t pos = wram_get(s, W_SPAWN_MAP_POS + at);
  c->x = at;
  c->a = wram_get(s, (W_LEVEL_MAP + pos) & 0xFFFF) & 0x03FF;
  nat_setp(s, FLAG_V, v);
  if (c->a != wram_get(s, W_SPAWN_TILE_A + at)) {          /* (never seen: original) */
    uint16_t d = (uint16_t)(c->a - wram_get(s, W_SPAWN_TILE_A + at));
    nat_setp(s, FLAG_C, c->a >= wram_get(s, W_SPAWN_TILE_A + at)); nat_nz16(s, d);
    spawn_continue_original(s, p0, db0, 0x9111);
    return;
  }
  c->a = wram_get(s, (W_LEVEL_MAP + pos + 2) & 0xFFFF) & 0x03FF;
  if (c->a != wram_get(s, W_SPAWN_TILE_B + at)) {          /* (never seen: original) */
    uint16_t d = (uint16_t)(c->a - wram_get(s, W_SPAWN_TILE_B + at));
    nat_setp(s, FLAG_C, c->a >= wram_get(s, W_SPAWN_TILE_B + at)); nat_nz16(s, d);
    spawn_continue_original(s, p0, db0, 0x9128);
    return;
  }

  uint16_t wave = wram_get(s, W_WAVE_INDEX), left = wram_get(s, W_WAVE_LEFT + wave);
  c->x = wave;
  if (!left) {                                            /* (never seen: original) */
    c->a = 0; nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false); nat_setp(s, FLAG_C, true);
    spawn_continue_original(s, p0, db0, 0x9136);
    return;
  }
  {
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
