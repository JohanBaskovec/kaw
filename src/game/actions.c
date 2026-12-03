/*
 * The units' actions (the status bar's boxes): the dispatch and the
 * builders' five actions, translated (docs/TRANSLATION.md). Literal first:
 * same memory, same final registers; names from kaw_mem.h.
 *
 * Each troop (unit group g = 0, 2, 4; the king's 6) has its class at
 * 7E:0721[g] (1 = builders, 3 = archers, 7 = the king...) and its chosen
 * action at 7E:0719[g] (0 = none, $80 = busy: the ram knocking). The
 * actions are the table at 00:8694, 8 words per class (box 0 = back to the
 * tent, 6 = the pause). The status bar's box runs its action once
 * (0E:9302), and 0E:9332 runs the chosen action each step for the troop's
 * head (the unit that follows no one; 04:C564 finds it).
 *
 * Builders (class 1): 1 catapult, 2 tent, 3 ram, 4 barrels, 5 ladder.
 * Their tests of the map around the head (bank 0B) take the head's map
 * address from 0E:E213: Y = 7E:2200 + its row * 512 + its column * 2, the
 * column one left of its middle's ((x / 4 - 1) & ~1), the row its body's
 * lower half (the ground is the next row, Y + $200). Each sets dp $E2 = 1
 * when the test fails.
 */
#include "kaw_util.h"

#define DB_WRAM 0x7E0000u
static uint16_t rd7e(Snes *s, uint16_t a) { return nat_r16(s, DB_WRAM | a); }
static uint16_t attr_of(Snes *s, uint16_t tile) { return rd7e(s, (uint16_t)(W_TILE_ATTR + ((tile & 0x03FF) << 1))); }

/* ---- 0E:E213 / 0E:E20F: the head's map address ---- */

/* the body of 0E:E213 with X = the object, DB as the caller has it: writes
 * DB:1C7D (0) and 1C7E (the row's byte), returns Y; flags as after its
 * adc / tay */
static uint16_t map_addr(Snes *s, uint16_t x) {
  uint32_t db = (uint32_t)s->cpu.db << 16;
  nat_w16(s, (db + 0x1C7D) & 0xFFFFFF, 0);                         /* stz $1c7d */
  uint16_t row = (uint16_t)((obj_get(s, x, OBJ_Y) >> 2) & 0x00FE);
  nat_w16(s, (db + 0x1C7E) & 0xFFFFFF, row);                       /* sta $1c7e (16-bit: 1C7E, 1C7F) */
  uint16_t col = (uint16_t)(((obj_get(s, x, OBJ_X) >> 2) - 1) & 0x01FE);
  uint16_t v = (uint16_t)(col | nat_r16(s, (db + 0x1C7D) & 0xFFFFFF));   /* ora $1c7d */
  uint16_t y = nat_adc16(s, v, 0x2200, false);                      /* clc ; adc #$2200 */
  nat_nz16(s, y);                                                   /* tay */
  return y;
}
void kaw_map_addr_rts(Snes *s) { s->cpu.y = map_addr(s, s->cpu.x); s->cpu.a = s->cpu.y; nat_rts(s); }
void kaw_map_addr_rtl(Snes *s) { s->cpu.y = map_addr(s, s->cpu.x); s->cpu.a = s->cpu.y; nat_rtl(s); }

/* ---- bank 0B: the builders' tests (php / phb, DB 7E, ... ldx $59, plb, plp, rtl) ---- */

typedef struct { Snes *s; uint16_t a, y; } T;

/* the end of each test: X = dp $59, A and Y as left, P and DB as at entry */
static void test_end(Snes *s, uint8_t p, uint8_t db, const T *t) {
  s->cpu.a = t->a; s->cpu.y = t->y; s->cpu.x = dp_get(s, 0x59);
  s->cpu.p = p; s->cpu.db = db;
  nat_rtl(s);
}
static void fail(T *t) { t->a = 1; dp_set(t->s, 0xE2, 1); }
/* a cell's attribute against a mask (0B:ED7F, ED92, EDF0, EF95): fails when any bit is set */
static void mask_test(T *t, uint16_t cell, uint16_t mask) {
  t->a = attr_of(t->s, rd7e(t->s, cell)) & mask;
  if (t->a) fail(t);
}
static bool test_begin(Snes *s, uint8_t *p, uint8_t *db, T *t) {
  *p = s->cpu.p; *db = s->cpu.db;
  s->cpu.db = 0x7E;
  t->s = s; t->a = 0;
  t->y = map_addr(s, s->cpu.x);
  return true;
}

/* 0B:ED44: no hazard around the head: the body's row (& $34) and the
 * ground's (& $3C), a column either side */
void kaw_test_hazards(Snes *s) {
  uint8_t p, db; T t;
  test_begin(s, &p, &db, &t);
  t.y = (uint16_t)(t.y - 2);
  dp_set(s, 0xE2, 0);
  for (int i = 0; i < 3; i++) mask_test(&t, (uint16_t)(t.y + 0x200 + i * 2), 0x003C);
  for (int i = 0; i < 3; i++) mask_test(&t, (uint16_t)(t.y + i * 2), 0x0034);
  test_end(s, p, db, &t);
}

/* 0B:EDA5: no wall in the body's row, 3 columns left to 4 right (& $2006) */
void kaw_test_walls(Snes *s) {
  uint8_t p, db; T t;
  test_begin(s, &p, &db, &t);
  t.y = (uint16_t)(t.y - 6);
  dp_set(s, 0xE2, 0);
  for (int i = 0; i < 8; i++) mask_test(&t, (uint16_t)(t.y + i * 2), 0x2006);
  test_end(s, p, db, &t);
}

/* 0B:EE03: a door (attribute bits $2008) in the column ahead at the body's
 * row: the next one facing left, 4 ahead facing right; "fails" there */
void kaw_test_door(Snes *s) {
  uint8_t p, db; T t;
  uint16_t o = s->cpu.x;
  test_begin(s, &p, &db, &t);
  t.y = (uint16_t)(t.y - 2);
  dp_set(s, 0xE2, 0);
  if (obj_get(s, o, OBJ_ATTR) & ATTR_PART_TABLE) t.y = (uint16_t)(t.y + 8);
  t.a = attr_of(s, rd7e(s, t.y)) & 0x2008;
  if (t.a == 0x2008) fail(&t);
  test_end(s, p, db, &t);
}

/* 0B:EE89: a ground cell to build a catapult on: solid (bit 0), not bit
 * 14, not a ladder's top (DB $07DB / $07DD), not dp $33's tile; dp $08 =
 * the cell's tile */
static void ground_test(T *t, uint16_t cell) {
  Snes *s = t->s;
  uint16_t tile = rd7e(s, cell), a = attr_of(s, tile);
  dp_set(s, 0x08, tile);
  if (!(a & 0x0001) || (a & 0x4000) || tile == rd7e(s, 0x07DB) || tile == rd7e(s, 0x07DD) || tile == dp_get(s, 0x33)) { fail(t); return; }
  t->a = tile;
}
/* 0B:EE43: 5 cells of ground ahead (to the right facing left; from 3
 * left facing right) */
void kaw_test_ground(Snes *s) {
  uint8_t p, db; T t;
  uint16_t o = s->cpu.x;
  test_begin(s, &p, &db, &t);
  t.y = (uint16_t)(t.y - 0x400);
  if (obj_get(s, o, OBJ_ATTR) & ATTR_PART_TABLE) t.y = (uint16_t)(t.y - 6);
  dp_set(s, 0xE2, 0);
  for (int i = 0; i < 5; i++) ground_test(&t, (uint16_t)(t.y + 0x600 + i * 2));
  test_end(s, p, db, &t);
}

/* 0B:EF0E: an empty cell for a ladder: no priority bit in the tile, not a
 * ladder's top, attribute & $CF clear; dp $08 = the tile */
static void empty_test(T *t, uint16_t cell) {
  Snes *s = t->s;
  uint16_t tile = rd7e(s, cell);
  dp_set(s, 0x08, tile);
  if (tile & 0x2000) { fail(t); return; }
  uint16_t n = tile & 0x03FF;
  if (n == rd7e(s, 0x07DB) || n == rd7e(s, 0x07DD)) { fail(t); return; }
  t->a = attr_of(s, n) & 0x00CF;
  if (t->a) fail(t);
}
/* 0B:EF34: the ground under a ladder: solid, not a ladder's top, not dp
 * $33's tile; dp $08 = the tile, dp $0E = Y */
static void ladder_ground_test(T *t, uint16_t cell) {
  Snes *s = t->s;
  uint16_t tile = rd7e(s, cell);
  dp_set(s, 0x08, tile);
  dp_set(s, 0x0E, t->y);
  if (tile == rd7e(s, 0x07DB) || tile == rd7e(s, 0x07DD) || !(attr_of(s, tile) & 0x0001) || tile == dp_get(s, 0x33)) { fail(t); return; }
  t->a = tile;
}
/* 0B:EEB7: a ladder in the head's two columns: nothing in the way 4 rows
 * up (& $2006), the 3 rows below empty, solid ground under them */
void kaw_test_ladder(Snes *s) {
  uint8_t p, db; T t;
  test_begin(s, &p, &db, &t);
  t.y = (uint16_t)(t.y - 0x600);
  dp_set(s, 0xE2, 0);
  mask_test(&t, t.y, 0x2006);
  mask_test(&t, (uint16_t)(t.y + 2), 0x2006);
  for (int r = 1; r <= 3; r++)
    for (int c = 0; c < 2; c++) empty_test(&t, (uint16_t)(t.y + r * 0x200 + c * 2));
  ladder_ground_test(&t, (uint16_t)(t.y + 0x800));
  ladder_ground_test(&t, (uint16_t)(t.y + 0x802));
  test_end(s, p, db, &t);
}

/* 0B:EF66: the column ahead (right facing right, else left) at the body's
 * row and the ground's: anything there (& $3F) fails (the barrels: a hole
 * ahead is clear) */
void kaw_test_ahead(Snes *s) {
  uint8_t p, db; T t;
  uint16_t o = s->cpu.x;
  test_begin(s, &p, &db, &t);
  dp_set(s, 0xE2, 0);
  t.y = (uint16_t)(t.y + ((obj_get(s, o, OBJ_ATTR) & ATTR_PART_TABLE) ? 2 : -2));
  mask_test(&t, (uint16_t)(t.y + 2), 0x003F);
  mask_test(&t, (uint16_t)(t.y + 0x202), 0x003F);
  test_end(s, p, db, &t);
}
