/*
 * The units' actions (the status bar's boxes): the dispatch and the
 * builders' five actions, translated (docs/TRANSLATION.md): plain C on the
 * names in kaw_mem.h. The handlers (the object loop's, ending at 0E:877D /
 * 8778) keep no registers: A, X, Y and the flags are dead where they end.
 * The routines called with jsr / jsl and the actions (whose callers may
 * read what they leave) end with the original's A, X, Y and flags, set
 * with kaw_util.h's a_set / x_set / cmp_flags / nat_adc16 where the
 * original's last instructions set them.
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
  if (!(a & 0x0001) || (a & 0x4000) || tile == rd7e(s, W_LADDER_TILES) || tile == rd7e(s, W_LADDER_TILES + 2) || tile == dp_get(s, 0x33)) { fail(t); return; }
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
  if (n == rd7e(s, W_LADDER_TILES) || n == rd7e(s, W_LADDER_TILES + 2)) { fail(t); return; }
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
  if (tile == rd7e(s, W_LADDER_TILES) || tile == rd7e(s, W_LADDER_TILES + 2) || !(attr_of(s, tile) & 0x0001) || tile == dp_get(s, 0x33)) { fail(t); return; }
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

/* ---- the dispatch ---- */

/* the action's address for class*16 + 2*index (00:8694 through DB), with
 * Y = the troop: Y, A, dp $E0 = it, dp $59 = X (jmp ($00e0) follows) */
static uint16_t action_entry(Snes *s, uint16_t index) {
  uint16_t c = dbx_get(s, W_TROOP_CLASS, s->cpu.y);            /* lda $0721,y ; asl x 4 */
  nat_setp(s, FLAG_C, (uint16_t)(c << 3) & 0x8000);
  uint16_t i = nat_adc16(s, (uint16_t)(c << 4), index, false);
  i = adc_carry(s, i, index);                                  /* (clc ; adc ; adc) */
  s->cpu.y = i;
  s->mdr = (uint8_t)(W_ACTION_TABLE >> 8);                     /* (an index past the table reads open bus: */
  uint16_t to = a_set(s, dbx_get(s, (W_ACTION_TABLE & 0xFFFF), i));   /* the operand's high byte; seen when forced) */
  dp_set(s, 0xE0, to);
  dp_set(s, 0x59, s->cpu.x);
  return to;
}
static uint16_t troop_of(Snes *s) { return s->cpu.y = obj_get(s, s->cpu.x, OBJ_UNIT) & 0x00FF; }   /* lda $20,x ; and #$ff ; tay */

/* 0E:930F (jsr from 0E:9302, X = the leader): the status bar's box (DB
 * $011A) run as the troop's class's action; it returns to 9302's rtl */

void kaw_box_action(Snes *s) {
  troop_of(s);
  s->cpu.pc = action_entry(s, db_get(s, W_BOX));
}
/* Under verify, a box whose action is the pause (0E:93AA, box 6's; with a
 * bad class, seen when forced, any box can land there) runs as original:
 * the pause waits for frames, which the comparison (NMIs held back) can't. */
bool kaw_box_action_checkable(Snes *s) {
  if (snes_native_mode(s) != SNES_NATIVE_VERIFY) return true;
  uint8_t mdr = s->mdr;                                       /* (a guard leaves the machine as it was) */
  uint16_t y = obj_get(s, s->cpu.x, OBJ_UNIT) & 0x00FF;
  uint16_t i = (uint16_t)((dbx_get(s, W_TROOP_CLASS, y) << 4) + 2 * db_get(s, W_BOX));   /* (action_entry, its carries aside) */
  uint16_t to = dbx_get(s, (W_ACTION_TABLE & 0xFFFF), i);
  s->mdr = mdr;
  return to != 0x93AA;
}

/* 0E:932E (jsl; jsr $9332 ; rtl, X = a troop's head, 04:C564): the
 * troop's chosen action (07:19), unless none (0) or busy ($80), run as
 * the class's action; it returns to the rtl at 9331 */

void kaw_troop_action(Snes *s) {
  uint16_t a = a_set(s, dbx_get(s, W_TROOP_ACTION, troop_of(s)));
  if (!a) { nat_rtl(s); return; }
  cmp_flags(s, a, ACTION_BUSY);
  if (a == ACTION_BUSY) { nat_rtl(s); return; }
  dp_set(s, 0x08, a);
  uint16_t to = action_entry(s, dp_get(s, 0x08));
  nat_push8(s, 0x93); nat_push8(s, 0x30);                   /* (jsr $9332's return: 9330 + 1 = the rtl) */
  s->cpu.pc = to;
}

/* ---- the troop: its units (07:39, from 07:31[g]) ---- */

/* 0E:D5AC body: A = the unit at dp $08 (0, 2 ... $0A) of X's troop, Y its
 * index (C, V of the adc) */
static uint16_t troop_unit(Snes *s) {
  uint16_t g = troop_of(s);
  uint16_t y = s->cpu.y = nat_adc16(s, dp_get(s, 0x08), dbx_get(s, W_TROOP_BASE, g), false);
  return a_set(s, dbx_get(s, W_UNIT_GROUPS, y));
}
void kaw_troop_unit(Snes *s) { troop_unit(s); nat_rts(s); }
/* 0E:D5BD (jsr): 0D:F7A6 (a catapult's start) from bank 0E */
void kaw_catapult_start_near(Snes *s) { nat_call_long(s, 0x0DF7A6); nat_rts(s); }

/* 0E:D59F body: the troop's action back to none */
static void action_clear(Snes *s) {
  dbx_set(s, W_TROOP_ACTION, troop_of(s), 0);
  a_set(s, 0);
}
void kaw_action_clear_rts(Snes *s) { action_clear(s); nat_rts(s); }
void kaw_action_clear_rtl(Snes *s) { action_clear(s); nat_rtl(s); }

/* the loops over the troop's 6 places (dp $08 = 0, 2 ... $0A); each
 * keeps X and Y (phx / phy ... ply / plx: N, Z from X) */
static bool next_place(Snes *s) {                            /* inc $08 ; inc $08 ; lda $08 ; cmp #$000c ; bne */
  uint16_t n = a_set(s, (uint16_t)(dp_get(s, 0x08) + 2));
  dp_set(s, 0x08, n);
  cmp_flags(s, n, 0x000C);
  return n != 0x000C;
}
static void restore_xy(Snes *s, uint16_t x, uint16_t y) { s->cpu.y = y; x_set(s, x); }
static void cmp_with(Snes *s, uint16_t a, uint16_t b) { a_set(s, a); cmp_flags(s, a, b); }   /* lda ; cmp */

/* 0E:A4F6 (jsr, a builder leaving its troop): when the object in dp $59
 * isn't the one in any of its troop's 6 places, a new leader is picked
 * (04:D255); X = dp $59 */

void kaw_leave_troop(Snes *s) {
  dp_set(s, 0x08, 0);
  for (;;) {
    uint16_t u = troop_unit(s);
    if (!(u & 0x8000)) {
      s->cpu.x = u;
      uint16_t v = obj_get(s, u, 0x08);
      cmp_with(s, v, dp_get(s, 0x59));
      if (v == dp_get(s, 0x59)) break;
    }
    if (!next_place(s)) { nat_call_long(s, 0x04D255); break; }
  }
  x_set(s, dp_get(s, 0x59));
  nat_rts(s);
}

/* 0E:E16B (jsl): builders in X's troop that can work: not working a
 * catapult (handler2 0E:D6C7), not leaving ($08 = $8000); A = how many */

void kaw_troop_workers(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x0C, 0); dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t h = obj_get(s, u, OBJ_HANDLER2);
    cmp_with(s, h, H2_CATAPULT_WORKER);
    if (h == H2_CATAPULT_WORKER) continue;
    uint16_t t = obj_get(s, u, OBJ_TARGET);
    cmp_with(s, t, 0x8000);
    if (t == 0x8000) continue;
    dp_set(s, 0x0C, (uint16_t)(dp_get(s, 0x0C) + 1));
  } while (next_place(s));
  restore_xy(s, x0, y0);
  a_set(s, dp_get(s, 0x0C));
  nat_rtl(s);
}

/* 0E:E19B body: units of X's troop at dp $45 / $47, not leaving (A = how
 * many); dp $0E goes down by one for each catapult worker met */

static void troop_gathered(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x0C, 0); dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t h = obj_get(s, u, OBJ_HANDLER2);
    cmp_with(s, h, H2_CATAPULT_WORKER);
    if (h == H2_CATAPULT_WORKER) dp_set(s, 0x0E, (uint16_t)(dp_get(s, 0x0E) - 1));   /* dec $0e */
    uint16_t v = obj_get(s, u, OBJ_X);
    cmp_with(s, v, dp_get(s, 0x45));
    if (v != dp_get(s, 0x45)) continue;
    v = obj_get(s, u, OBJ_Y);
    cmp_with(s, v, dp_get(s, 0x47));
    if (v != dp_get(s, 0x47)) continue;
    v = obj_get(s, u, OBJ_TARGET);
    cmp_with(s, v, 0x8000);
    if (v == 0x8000) continue;
    dp_set(s, 0x0C, (uint16_t)(dp_get(s, 0x0C) + 1));
  } while (next_place(s));
  restore_xy(s, x0, y0);
  a_set(s, dp_get(s, 0x0C));
}
void kaw_troop_gathered_rts(Snes *s) { troop_gathered(s); nat_rts(s); }
void kaw_troop_gathered_rtl(Snes *s) { troop_gathered(s); nat_rtl(s); }

/* 0E:E1D9 body: the first 4 units of X's troop at dp $45 / $47 become busy
 * ($0E bit 7: the tent going up takes them) */

static void troop_take(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x0C, 0); dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t v = obj_get(s, u, OBJ_X);
    cmp_with(s, v, dp_get(s, 0x45));
    if (v != dp_get(s, 0x45)) continue;
    v = obj_get(s, u, OBJ_Y);
    cmp_with(s, v, dp_get(s, 0x47));
    if (v != dp_get(s, 0x47)) continue;
    obj_or(s, u, OBJ_MOVE, 0x0080);
    uint16_t n = (uint16_t)(dp_get(s, 0x0C) + 1);
    dp_set(s, 0x0C, n);
    cmp_with(s, n, 0x0004);
    if (n == 0x0004) break;
  } while (next_place(s));
  restore_xy(s, x0, y0);
}
void kaw_troop_take_rts(Snes *s) { troop_take(s); nat_rts(s); }
void kaw_troop_take_rtl(Snes *s) { troop_take(s); nat_rtl(s); }

/* 0E:E13C (jsr): the unit of X's troop that follows dp $59 walks on (its
 * $0E bit 1 and $10 bit 5 cleared) */

void kaw_troop_release_follower(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t t = obj_get(s, u, OBJ_TARGET);
    cmp_with(s, t, dp_get(s, 0x59));
    if (t != dp_get(s, 0x59)) continue;
    obj_and(s, u, OBJ_MOVE, 0xFFFD);
    obj_set(s, u, OBJ_TILE, a_set(s, obj_get(s, u, OBJ_TILE) & 0xFFDF));
    break;
  } while (next_place(s));
  restore_xy(s, x0, y0);
  nat_rts(s);
}

/* ---- spawning: 0E:BD56 makes an object from template X (X = it, or $FFFF) ---- */

/* the new object from template t (ldx #t ; jsr $bd56 ; cpx #$ffff): it,
 * or $FFFF */
static uint16_t spawn(Snes *s, uint16_t t) {
  x_set(s, t);
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  cmp_flags(s, s->cpu.x, 0xFFFF);
  return s->cpu.x;
}

/* 0E:DA1E / DA24 (jsl): the pole picture (template $13F8) / the tent going
 * up ($1378) at dp $45 / $47 */

static void spawn_at45(Snes *s, uint16_t tmpl) {
  uint16_t o = spawn(s, tmpl);
  if (o == 0xFFFF) return;
  obj_set(s, o, OBJ_X, dp_get(s, 0x45));
  obj_set(s, o, OBJ_Y, a_set(s, dp_get(s, 0x47)));
}
void kaw_spawn_pole(Snes *s) { spawn_at45(s, 0x13F8); nat_rtl(s); }
void kaw_spawn_tent(Snes *s) { spawn_at45(s, 0x1378); nat_rtl(s); }
/* 04:D5FD (jsl, from a table): the tent going up (0E:DA24) at dp $E6 / $E8 */

void kaw_spawn_tent_here(Snes *s) {
  dp_set(s, 0x45, dp_get(s, 0xE6));
  dp_set(s, 0x47, a_set(s, dp_get(s, 0xE8)));
  nat_call_long(s, 0x0EDA24);                                /* (in bank 0E) */
  nat_charge(s, 234);                                        /* (its own time: it runs as a level starts) */
  nat_rtl(s);
}

/* 0E:E08E body: a piece of work (template $1278) at dp $08 - 4, $0A + 8,
 * its counter $1E = dp $0C */

static void spawn_piece(Snes *s) {
  uint16_t o = spawn(s, 0x1278);
  if (o == 0xFFFF) return;
  obj_set(s, o, OBJ_X, nat_adc16(s, dp_get(s, 0x08), (uint16_t)~0x0004, true));
  obj_set(s, o, OBJ_Y, nat_adc16(s, dp_get(s, 0x0A), 0x0008, false));   /* (C, V of this adc) */
  obj_set(s, o, OBJ_COUNTER, a_set(s, dp_get(s, 0x0C)));
}
void kaw_spawn_piece_rts(Snes *s) { spawn_piece(s); nat_rts(s); }
void kaw_spawn_piece_rtl(Snes *s) { spawn_piece(s); nat_rtl(s); }

/* ---- the builders' actions (bank 0D; jsl, X = the troop's head) ---- */

/* the troop's action set to n (unless it is already) */
static void action_set(Snes *s, uint16_t n) {
  uint16_t g = troop_of(s);
  uint16_t a = dbx_get(s, W_TROOP_ACTION, g);
  cmp_with(s, a, n);
  if (a != n) dbx_set(s, W_TROOP_ACTION, g, a_set(s, n));
}
static bool test_fails(Snes *s, uint32_t test) { nat_call_long(s, test); return a_set(s, dp_get(s, 0xE2)) != 0; }
/* the head halts ($0E = move, $10 bit 5), its counter $1E back to 0, handler2 h */
static void halt_into(Snes *s, uint16_t move, uint16_t h) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_MOVE, move);
  obj_or(s, o, OBJ_TILE, 0x0020);
  obj_set(s, o, OBJ_COUNTER, 0);
  obj_set(s, o, OBJ_HANDLER2, a_set(s, h));
}
static uint16_t field_and(Snes *s, int f, uint16_t m) { return a_set(s, obj_get(s, s->cpu.x, f) & m); }   /* lda f,x ; and #m */
static bool call_below(Snes *s, uint32_t fn, uint16_t n) {   /* jsl fn ; cmp #n ; bcc */
  nat_call_long(s, fn);
  cmp_flags(s, s->cpu.a, n);
  return s->cpu.a < n;
}

/* 0D:F7A6 (catapult, from 0E:D5BD; one try: the action is cleared first):
 * the head not busy, no hazard around it, no wall, ground ahead, 3 workers,
 * not making one already (0E:D639): it halts and waits for the troop
 * (0E:D5C2) */

void kaw_catapult_start(Snes *s) {
  nat_call_long(s, 0x0ED59B);
  if (field_and(s, OBJ_MOVE, 0x0080)) goto end;
  if (test_fails(s, 0x0BED44) || test_fails(s, 0x0BEDA5) || test_fails(s, 0x0BEE43)) goto end;
  if (call_below(s, 0x0EE16B, 0x0003)) goto end;
  uint16_t h = obj_get(s, s->cpu.x, OBJ_HANDLER2);
  cmp_with(s, h, H2_CATAPULT_MAKE);
  if (h == H2_CATAPULT_MAKE) goto end;
  halt_into(s, 0x0002, H2_CATAPULT_WAIT);
end:
  nat_rtl(s);
}

/* 0D:F8C9 (jsr): a tent pole at dp $45 / $47 (the list 07:AD / 07:BD,
 * 07:CF bytes): A = 1 and 07:CD = its index, else A = 0; X = dp $59 */

void kaw_pole_here(Snes *s) {
  uint16_t x = x_set(s, 0);
  cmp_flags(s, x, db_get(s, W_POLE_SIZE));
  while (x != db_get(s, W_POLE_SIZE)) {
    uint16_t v = nat_r16(s, (uint32_t)(W_POLE_X + x));
    cmp_with(s, v, dp_get(s, 0x45));
    if (v == dp_get(s, 0x45)) {
      v = nat_r16(s, (uint32_t)(W_POLE_Y + x));
      cmp_with(s, v, dp_get(s, 0x47));
      if (v == dp_get(s, 0x47)) {
        db_set(s, W_POLE_INDEX, x);
        x_set(s, dp_get(s, 0x59));
        a_set(s, 1);
        nat_rts(s); return;
      }
    }
    x = s->cpu.x = (uint16_t)(x + 2);                         /* inx ; inx */
    cmp_flags(s, x, db_get(s, W_POLE_SIZE));
  }
  x_set(s, dp_get(s, 0x59));
  a_set(s, 0);
  nat_rts(s);
}

/* 0D:F7F0 (tent, from 0E:DA19; held): the head idle, 4 workers; on a pole
 * it halts ($0E = $0882) and waits up to $140 steps for 4 of the troop on
 * it (0E:E197), then the tent goes up there (0E:DA24, handler 0E:DC5C),
 * those 4 taken (0E:E1D5), the pole used up; too long or the troop too
 * small: it walks on */

void kaw_tent_action(Snes *s) {
  action_set(s, BUILD_TENT);
  uint16_t h = obj_get(s, s->cpu.x, OBJ_HANDLER2);
  cmp_with(s, h, H2_NONE);
  if (h != H2_NONE) goto end;
  if (call_below(s, 0x0EE16B, 0x0004)) goto end;
  dp_set(s, 0x45, obj_get(s, s->cpu.x, OBJ_X));
  dp_set(s, 0x47, obj_get(s, s->cpu.x, OBJ_Y));
  if (!field_and(s, OBJ_MOVE, 0x0880)) {
    nat_call_near(s, 0xF8C9);
    if (s->cpu.p & FLAG_Z) goto end;
    halt_into(s, 0x0882, obj_get(s, s->cpu.x, OBJ_HANDLER2));   /* (F831: $0E, $10, $1E; the handler stays) */
  }
  uint16_t n = a_set(s, (uint16_t)(obj_get(s, s->cpu.x, OBJ_COUNTER) + 1));   /* lda ; inc a ; sta */
  obj_set(s, s->cpu.x, OBJ_COUNTER, n);
  cmp_flags(s, n, 0x0140);
  if (n == 0x0140) goto give_up;
  n = dbx_get(s, W_TROOP_COUNT, troop_of(s));
  cmp_with(s, n, 0x0004);
  if (n < 0x0004) goto give_up;
  if (call_below(s, 0x0EE197, 0x0004)) goto end;
  nat_call_near(s, 0xF8C9);
  if (s->cpu.p & FLAG_Z) goto end;
  uint16_t o = x_set(s, dp_get(s, 0x59));
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, a_set(s, obj_get(s, o, OBJ_Y)));
  nat_call_long(s, 0x0EDA24);
  cmp_flags(s, s->cpu.x, 0xFFFF);
  if (s->cpu.x == 0xFFFF) goto end;
  o = x_set(s, dp_get(s, 0x59));
  nat_call_long(s, 0x0EE1D5);
  o = s->cpu.x;
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_HANDLER2, H2_TENT_UP);
  obj_set(s, o, OBJ_COUNTER, a_set(s, 0));
  nat_call_long(s, 0x0ED59B);
  uint16_t i = x_set(s, db_get(s, W_POLE_INDEX));
  a_set(s, 0);
  nat_w16(s, (uint32_t)(W_POLE_X + i), 0);
  nat_w16(s, (uint32_t)(W_POLE_Y + i), 0);
  goto end;
give_up:
  o = x_set(s, dp_get(s, 0x59));
  obj_set(s, o, OBJ_MOVE, 0);
  obj_and(s, o, OBJ_TILE, 0xFFDF);
  obj_set(s, o, OBJ_HANDLER2, a_set(s, H2_NONE));
  nat_call_long(s, 0x0ED59B);
end:
  nat_rtl(s);
}

/* 0D:F8F7 (ram, from 0E:DC96; held): 2 workers, the head not busy, a door
 * ahead (0B:EE03), no hazard, its x & 7 = 1: it halts (handler 0E:DC9B
 * gathers the troop), the action busy ($80), dp $F8 bit 15 */

void kaw_ram_action(Snes *s) {
  action_set(s, BUILD_RAM);
  if (call_below(s, 0x0EE16B, 0x0002)) goto end;
  if (field_and(s, OBJ_MOVE, 0x0080)) goto end;
  nat_call_long(s, 0x0BEE03);
  if (!a_set(s, dp_get(s, 0xE2))) goto end;
  if (test_fails(s, 0x0BED44)) goto end;
  uint16_t v = field_and(s, OBJ_X, 0x0007);
  cmp_flags(s, v, 0x0001);
  if (v != 0x0001) goto end;
  obj_set(s, s->cpu.x, OBJ_X_FRAC, 0);
  halt_into(s, 0x0002, H2_RAM_GATHER);
  dbx_set(s, W_TROOP_ACTION, troop_of(s), a_set(s, 0x0080));
  dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
end:
  nat_rtl(s);
}

/* 0D:F964 (barrels, from 0E:DF76; held): the head not busy, not falling
 * ($18 < 1), no hazard, a hole ahead (0B:EF66), x & 3 = 1: it halts and
 * drops a barrel (0E:DF7B) */

void kaw_barrels_action(Snes *s) {
  action_set(s, BUILD_BARRELS);
  if (field_and(s, OBJ_MOVE, 0x0880)) goto end;
  uint16_t vy = obj_get(s, s->cpu.x, OBJ_VY);
  cmp_with(s, vy, 0x0001);
  if (vy >= 0x0001) goto end;
  if (test_fails(s, 0x0BED44) || test_fails(s, 0x0BEF66)) goto end;
  uint16_t v = field_and(s, OBJ_X, 0x0003);
  cmp_flags(s, v, 0x0001);
  if (v != 0x0001) goto end;
  obj_set(s, s->cpu.x, OBJ_MOVE, 0x0082);
  obj_set(s, s->cpu.x, OBJ_HANDLER2, a_set(s, H2_BARREL_DROP));
end:
  nat_rtl(s);
}

/* 0D:F9AB (ladder, from 0E:E078; held): dp $F8 bit 15 when first chosen;
 * the head not busy, no hazard, room for a ladder (0B:EEB7), halted or x
 * & 3 = 0: it halts ($0E = $82), the troop waits (0E:D731), handler2
 * 0E:E0AE builds it after $60 steps ($2C), a piece ($1E = $15) over it */

void kaw_ladder_action(Snes *s) {
  uint16_t g = troop_of(s);
  uint16_t a = dbx_get(s, W_TROOP_ACTION, g);
  cmp_with(s, a, 0x0005);
  if (a != 0x0005) {
    dbx_set(s, W_TROOP_ACTION, g, 0x0005);
    dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
  }
  if (field_and(s, OBJ_MOVE, 0x0880)) goto end;
  if (test_fails(s, 0x0BED44) || test_fails(s, 0x0BEEB7)) goto end;
  if (!field_and(s, OBJ_MOVE, 0x0002)) {
    uint16_t v = field_and(s, OBJ_X, 0x0003);
    cmp_flags(s, v, 0x0000);
    if (v) goto end;
  }
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_MOVE, 0x0082);
  obj_set(s, o, OBJ_TILE, a_set(s, obj_get(s, o, OBJ_TILE) | 0x0020));
  nat_call_long(s, 0x0ED731);
  o = s->cpu.x;
  obj_set(s, o, OBJ_ANIM_PERIOD, 0x0060);
  obj_set(s, o, OBJ_HANDLER2, H2_LADDER_BUILD);
  obj_set(s, o, OBJ_COUNTER, 0x0015);
  dp_set(s, 0x0C, a_set(s, 0x0014));                          /* dec a ; sta $0c */
  dp_set(s, 0x08, obj_get(s, o, OBJ_X) & 0xFFF8);
  if (field_and(s, OBJ_ATTR, 0x4000)) dp_set(s, 0x08, s->cpu.a = nat_adc16(s, dp_get(s, 0x08), 0x0008, false));
  dp_set(s, 0x0A, a_set(s, obj_get(s, o, OBJ_Y)));
  nat_call_long(s, 0x0EE08A);
end:
  nat_rtl(s);
}

/* 0D:FA80 (jsl, X = a new object, from 0E:D65B): it becomes the catapult
 * at dp $45 / $47, worked by dp $59 (handler 0E:D80D, parts $0634, angle
 * -5, its facing from dp $0E) */

void kaw_catapult_init(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_X, dp_get(s, 0x45));
  obj_set(s, o, OBJ_Y, dp_get(s, 0x47));
  obj_set(s, o, OBJ_X_FRAC, 0); obj_set(s, o, OBJ_Y_FRAC, 0); obj_set(s, o, OBJ_VX_FRAC, 0); obj_set(s, o, OBJ_VY_FRAC, 0);
  obj_set(s, o, OBJ_TARGET, dp_get(s, 0x59));
  obj_set(s, o, OBJ_KIND, 0x0003);
  obj_set(s, o, OBJ_PARTS, 0x0634); obj_set(s, o, OBJ_GRID_PARTS, 0x0634);
  obj_set(s, o, OBJ_DRAW, 0x0020);
  obj_set(s, o, OBJ_ANIM_TIME, 0); obj_set(s, o, OBJ_ANIM_STEP, 0); obj_set(s, o, OBJ_ANIM_PERIOD, 0);
  obj_set(s, o, OBJ_COUNTER, 0); obj_set(s, o, OBJ_TILE, 0);
  obj_set(s, o, OBJ_MOVE, 0x0802);
  obj_set(s, o, OBJ_HANDLER, 0xD80D);
  obj_set(s, o, OBJ_GOAL_Y, 0xFFFB);
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  obj_set(s, o, OBJ_GRID_CELL, 0xA000);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_ATTR, 0x2600 | dp_get(s, 0x0E));
  obj_set(s, o, OBJ_LAYER, 0);
  obj_set(s, o, OBJ_UNIT, a_set(s, 0xFFFF));
  nat_rtl(s);
}

/* 0D:FAD9 (jsl, from the tent going up, 0E:DC7C): the tent's place (dp
 * $E6 / $E8) is dp $59's, which goes back into it (target $FFFF, as the
 * first box sends units) */

void kaw_tent_moved(Snes *s) {
  uint16_t o = x_set(s, dp_get(s, 0x59));
  dp_set(s, 0xE6, obj_get(s, o, OBJ_X));
  dp_set(s, 0xE8, obj_get(s, o, OBJ_Y));
  obj_set(s, o, OBJ_GOAL_X, 0); obj_set(s, o, OBJ_GOAL_Y, 0);
  obj_set(s, o, OBJ_TARGET, 0xFFFF);
  obj_set(s, o, OBJ_COUNTER, 0);
  obj_set(s, o, OBJ_MOVE, 0x0080);
  obj_and(s, o, OBJ_TILE, 0xFFDF);
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  obj_set(s, o, OBJ_DRAW, 0x0030);
  obj_set(s, o, OBJ_COLLIDE, 0x0001);
  obj_set(s, o, OBJ_MOVE, a_set(s, obj_get(s, o, OBJ_MOVE) & 0xF7FF));
  nat_rtl(s);
}

/* 0D:FB11 (jsl, X = a new object, from 0E:DFE9): it becomes a barrel
 * falling from dp $45 + 7, $47 + 3 (handler 0E:E019, tile $06F0) until y
 * $47 + 16; dp $59, the builder, leaves the troop ($08 = $8000) */

void kaw_barrel_init(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_X, nat_adc16(s, dp_get(s, 0x45), 0x0007, false));
  obj_set(s, o, OBJ_Y, nat_adc16(s, dp_get(s, 0x47), 0x0003, false));
  obj_set(s, o, OBJ_X_FRAC, 0); obj_set(s, o, OBJ_Y_FRAC, 0); obj_set(s, o, OBJ_VX, 0); obj_set(s, o, OBJ_VX_FRAC, 0); obj_set(s, o, OBJ_VY, 0);
  obj_set(s, o, OBJ_TARGET, nat_adc16(s, dp_get(s, 0x47), 0x0010, false));   /* (C, V of this adc) */
  obj_set(s, o, OBJ_VY_FRAC, 0x3E80);
  obj_set(s, o, OBJ_COLLIDE, 0);
  obj_set(s, o, OBJ_KIND, 0x0005);
  obj_set(s, o, OBJ_ANIM_TIME, 0); obj_set(s, o, OBJ_ANIM_STEP, 0); obj_set(s, o, OBJ_ANIM_PERIOD, 0);
  obj_set(s, o, OBJ_DRAW, 0); obj_set(s, o, OBJ_PARTS, 0);
  obj_set(s, o, OBJ_GRID_PARTS, 0x0005);                      /* (sta: A is still the kind) */
  obj_set(s, o, OBJ_COUNTER, 0);
  obj_set(s, o, OBJ_TILE, 0x06F0);
  obj_set(s, o, OBJ_MOVE, 0);
  obj_set(s, o, OBJ_HANDLER, 0xE019);
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  obj_set(s, o, OBJ_GRID_CELL, 0xA000);
  obj_set(s, o, OBJ_ATTR, 0x6600);
  obj_set(s, o, OBJ_LAYER, 0);
  obj_set(s, o, OBJ_STATE, 0x2001);
  obj_set(s, o, OBJ_UNIT, 0xFFFF);
  o = x_set(s, dp_get(s, 0x59));
  obj_set(s, o, OBJ_TARGET, 0x8000);
  obj_set(s, o, OBJ_COUNTER, 0);
  obj_set(s, o, OBJ_MOVE, 0x0080);
  obj_and(s, o, OBJ_TILE, 0xFFDF);
  obj_set(s, o, OBJ_HANDLER2, a_set(s, H2_NONE));
  obj_set(s, o, OBJ_PARTS, 0);
  nat_rtl(s);
}

/* ---- handlers (run by the object loop; X = the object, end at 0E:877D) ---- */


/* clean C (docs/TRANSLATION.md, "Clean subsystems"): handlers whose exits
 * (0E:877D) have A, X, Y and the flags dead, in plain C on the objects'
 * fields. Calls set only what the callee reads (liveness.py: X; A too for
 * 0E:D542); X is left as a callee leaves it where the next one reads it
 * (0E:8FCF returns the new object, 0D:FB11 and 0E:A4F6 may change it).
 * P is put back as at entry, as the original's exits leave it. */
static uint16_t at7e(Snes *s, uint32_t a) { return nat_r16(s, (DB_WRAM + a) & 0xFFFFFF); }
static void at7e_set(Snes *s, uint32_t a, uint16_t v) { nat_w16(s, (DB_WRAM + a) & 0xFFFFFF, v); }
static void call(Snes *s, uint16_t addr, uint16_t x) { s->cpu.x = x; nat_call_near(s, addr); }
static uint16_t rnd(Snes *s) { nat_call_near(s, CODE_RANDOM & 0xFFFF); return s->cpu.a; }   /* (reads nothing, keeps X) */
/* dec $1e,x: the object's timer, the new value */
static uint16_t timer_down(Snes *s, uint16_t o) {
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  return t;
}
static void next_p(Snes *s, uint8_t p) { s->cpu.p = p; jump_to(s, 0x0E877D); }
/* the head stops: not moving or waiting (MOVE & m, TILE bit 5), no handler2 */
static void head_stops(Snes *s, uint16_t o, uint16_t m) {
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & m);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & 0xFFDF);
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  obj_set(s, o, OBJ_PARTS, 0);
}

/* 0E:DF67 (jsr): the tile in A also into the map's copy (7F:670B + Y -
 * $2000); A, X kept */
/* 0E:DF76 (jsr): jsl $0df964 ; rts (the barrels' action). Charges the
 * jsl and rts's time. */
void kaw_barrels_action_near(Snes *s) {
  nat_call_long(s, 0x0DF964);
  nat_charge(s, 104);
  nat_rts(s);
}

/* 0E:86BD (jsr, X = an object): unless its byte $12 has bit 0, 0E:8D67
 * then 0E:8D44; X kept (phx / plx) */
void kaw_object_step_8d67(Snes *s) {
  uint16_t o = s->cpu.x;
  if (!a_set(s, obj_get(s, o, 0x12) & 1)) { nat_call_near(s, 0x8D67); nat_call_near(s, 0x8D44); }   /* (bit 0 set: never seen in play, forced) */
  x_set(s, o);                                               /* plx */
  nat_rts(s);
}

void kaw_map_copy_put(Snes *s) {
  uint16_t a = s->cpu.a, x = s->cpu.x;
  uint16_t at = nat_adc16(s, s->cpu.y, (uint16_t)~0x2000, true);   /* tya ; sec ; sbc #$2000 ; tax (C, V) */
  nat_w16(s, (0x7F670Bu + at) & 0xFFFFFF, a);
  s->cpu.a = a; x_set(s, x);
  nat_rts(s);
}

/* 0E:D73D / D735 (jsr) and D731 (jsl): a unit's working animation (its
 * type's part list from 7E:F228, timer $20 / $E0), $32 = 0 / $20 */
static void work_anim(Snes *s, uint16_t draw) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_DRAW, draw);
  obj_set(s, o, OBJ_PARTS, nat_r16(s, 0x7EF228u + (obj_get(s, o, OBJ_UNIT) & 0x00FF)));
  obj_set(s, o, OBJ_ANIM_STEP, 0x0020);
  obj_set(s, o, OBJ_ANIM_PERIOD, a_set(s, 0x00E0));
  obj_set(s, o, OBJ_ANIM_TIME, 0);
}
void kaw_work_anim(Snes *s) { work_anim(s, 0); nat_rts(s); }
void kaw_work_anim_drawn(Snes *s) { work_anim(s, 0x0020); nat_rts(s); }
void kaw_work_anim_long(Snes *s) { work_anim(s, 0); nat_rtl(s); }

/* 0E:D5C2 (handler2, the catapult's head waiting): up to $100 steps for 3
 * of the troop on its place (0E:E19B), then three pieces of work (0E:E08E,
 * $1E = $15: 12 left, 4 right, 8 left and 8 up) and 0E:D639 next; too long:
 * it walks on */
void kaw_catapult_wait(Snes *s) {
  uint8_t p = s->cpu.p;
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) + 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (n == 0x0100) {                                          /* too long: it walks on */
    uint16_t me = dp_get(s, 0x59);
    obj_set(s, me, OBJ_MOVE, 0);
    obj_set(s, me, OBJ_TILE, obj_get(s, me, OBJ_TILE) & 0xFFDF);
    obj_set(s, me, OBJ_HANDLER2, H2_NONE);
    next_p(s, p);
    return;
  }
  call(s, 0xE19B, o);                                         /* A = how many there (keeps X) */
  if (s->cpu.a >= 3) {
    dp_set(s, 0x08, (uint16_t)(obj_get(s, o, OBJ_X) - 12));
    dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
    dp_set(s, 0x0C, 0x0015);
    nat_call_near(s, 0xE08E);
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 0x10));
    nat_call_near(s, 0xE08E);
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) - 0x0C));
    dp_set(s, 0x0A, (uint16_t)(dp_get(s, 0x0A) - 8));
    nat_call_near(s, 0xE08E);
    uint16_t me = dp_get(s, 0x59);
    obj_set(s, me, OBJ_HANDLER2, H2_CATAPULT_MAKE);
    obj_set(s, me, OBJ_DRAW, 0x0020);
  }
  next_p(s, p);
}

/* 0E:D75A (jsr, from 0E:D639): the troop at the head's place ($45 / $47)
 * around the new catapult: of the troop's slots (0E:D5AC, dp $08 = 0..10),
 * the first three standing there walk off (0E:D542 towards dp $E6; target
 * $8000, waiting) with handler2 0E:D7E8 and a work position ($1E: $FF, then
 * $24 less each); the next one standing there stops waiting. phx / phy. */
void kaw_catapult_troop(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x0C, 0);
  dp_set(s, 0x0A, 0x00FF);
  dp_set(s, 0x08, 0);
  bool workers = true;
  for (;;) {
    if (workers) {
      cmp_with(s, dp_get(s, 0x0C), 0x0003);
      if (dp_get(s, 0x0C) == 0x0003) workers = false;         /* D7B5 */
    }
    nat_call_near(s, 0xD5AC);
    uint16_t u = s->cpu.a;
    if (!(u & 0x8000)) {
      s->cpu.x = u;
      uint16_t v = obj_get(s, u, OBJ_X);
      cmp_with(s, v, dp_get(s, 0x45));
      bool here = v == dp_get(s, 0x45);
      if (here) { v = obj_get(s, u, OBJ_Y); cmp_with(s, v, dp_get(s, 0x47)); here = v == dp_get(s, 0x47); }
      if (here) {
        if (!workers) {
          obj_set(s, u, OBJ_TARGET, 0);
          obj_and(s, u, OBJ_MOVE, 0xFFFD);
          obj_set(s, u, OBJ_TILE, a_set(s, obj_get(s, u, OBJ_TILE) & 0xFFDF));
          break;
        }
        obj_set(s, u, OBJ_COUNTER, dp_get(s, 0x0A));
        obj_set(s, u, OBJ_HANDLER2, 0xD7E8);
        dp_set(s, 0x0A, nat_adc16(s, dp_get(s, 0x0A), (uint16_t)~0x0024, true));
        a_set(s, dp_get(s, 0xE6));
        nat_call_near(s, 0xD542);
        u = s->cpu.x;
        obj_set(s, u, OBJ_TARGET, 0x8000);
        obj_set(s, u, OBJ_MOVE, 0x0082);
        obj_set(s, u, OBJ_TILE, a_set(s, obj_get(s, u, OBJ_TILE) | 0x0020));
        dp_set(s, 0x0C, (uint16_t)(dp_get(s, 0x0C) + 1));
      }
    }
    if (!next_place(s)) break;
  }
  restore_xy(s, x0, y0);
  nat_rts(s);
}

/* 0E:D639 (handler2, once the pieces are done): the catapult (0E:8FCF, then
 * 0D:FA80) at the head's place, the troop around it (0E:D75A), the head
 * works it (0E:D6C7), walking 24 left / 16 right of it (its facing flips) */
void kaw_catapult_make(Snes *s) {
  uint8_t p = s->cpu.p;
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  dp_set(s, 0x0E, obj_get(s, o, OBJ_ATTR) & 0x4000);
  if (obj_get(s, o, OBJ_PARTS) != 0) { next_p(s, p); return; }
  nat_call_near(s, 0x8FCF);                                   /* X = a free object */
  if (s->cpu.x == 0xFFFF) { next_p(s, p); return; }
  nat_call_long(s, 0x0DFA80);                                 /* the catapult (X = it) */
  uint16_t me = dp_get(s, 0x59);
  call(s, 0xD75A, me);                                        /* the troop around it (keeps X) */
  obj_set(s, me, OBJ_TARGET, 0);
  obj_set(s, me, OBJ_COUNTER, 0);
  obj_set(s, me, OBJ_MOVE, 0x0080);
  obj_set(s, me, OBJ_TILE, obj_get(s, me, OBJ_TILE) & 0xFFDF);
  obj_set(s, me, OBJ_HANDLER2, H2_CATAPULT_WORKER);
  obj_set(s, me, OBJ_DRAW, 0x0030);
  obj_set(s, me, OBJ_PARTS, 0);
  if (dp_get(s, 0x0E) & 0x4000) {                             /* it faced right: it walks left of it */
    dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) - 0x18));
    obj_set(s, me, OBJ_ATTR, obj_get(s, me, OBJ_ATTR) & 0xBFFF);
    obj_set(s, me, OBJ_VX_FRAC, 0x6E2B);
    obj_set(s, me, OBJ_VX, 0xFFFF);
  } else {
    dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) + 0x10));
    obj_set(s, me, OBJ_ATTR, obj_get(s, me, OBJ_ATTR) | 0x4000);
    obj_set(s, me, OBJ_VX_FRAC, 0x91D5);
    obj_set(s, me, OBJ_VX, 0);
  }
  obj_set(s, me, OBJ_GOAL_X, dp_get(s, 0x45));
  obj_set(s, me, OBJ_GOAL_Y, dp_get(s, 0x47));
  next_p(s, p);
}

/* 0E:DC5C (handler2, the tent's head): $80 steps, then the old tent becomes
 * a pole's picture (0E:DA1E at dp $E6 / $E8), the tent's place moves
 * (0D:FAD9) and the head goes in (0E:D542) */
void kaw_tent_up(Snes *s) {
  uint16_t me = dp_get(s, 0x59), n = obj_get(s, me, OBJ_COUNTER);
  if (n != 0x0080) obj_set(s, me, OBJ_COUNTER, (uint16_t)(n + 1));
  else {
    dp_set(s, 0x45, dp_get(s, 0xE6));
    dp_set(s, 0x47, dp_get(s, 0xE8));
    nat_call_long(s, 0x0EDA1E);                               /* the old tent: a pole's picture */
    if (s->cpu.x != 0xFFFF) {
      nat_call_long(s, 0x0DFAD9);                             /* the tent's place moves */
      s->cpu.a = dp_get(s, 0xE6);
      nat_call_near(s, 0xD542);                               /* the head goes in (X as 0D:FAD9 leaves it) */
    }
  }
  jump_to(s, 0x0E877D);
}

/* 0E:DF7B (handler2, the barrels' head at a hole's edge): its x a little
 * ahead (13 left facing left, 7 right facing right; 8 less facing right
 * when the cell ahead is solid); if the cell ahead at the ground's row is
 * empty (& $CF), a barrel (0E:8FCF, 0D:FB11) and the builder leaves
 * (0E:A4F6, B38E); else the action ends and the head walks on */
void kaw_barrel_drop(Snes *s) {
  uint8_t p = s->cpu.p;
  uint16_t o = s->cpu.x;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  if (obj_get(s, o, OBJ_ATTR) & 0x4000) {
    call(s, 0xE213, o);                                       /* Y = its map address (keeps X) */
    if (!(attr_of(s, at7e(s, 0x0202u + s->cpu.y)) & 0x00CF))
      dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) - 8));
  }
  call(s, 0xE213, o);
  uint16_t y = s->cpu.y;
  if (!(obj_get(s, o, OBJ_ATTR) & 0x4000)) {
    y = (uint16_t)(y - 2);
    dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) - 0x0D));
  } else {
    y = (uint16_t)(y + 2);
    dp_set(s, 0x45, (uint16_t)(dp_get(s, 0x45) + 7));
  }
  if (attr_of(s, at7e(s, 0x0202u + y)) & 0x00CF) {          /* not a hole: the action ends */
    uint16_t me = dp_get(s, 0x59);
    call(s, 0xD59F, me);                                      /* (keeps X) */
    head_stops(s, me, 0xF77D);
    next_p(s, p);
    return;
  }
  nat_call_near(s, 0x8FCF);                                   /* X = a free object */
  if (s->cpu.x != 0xFFFF) {
    nat_call_long(s, 0x0DFB11);                               /* the barrel */
    nat_call_near(s, 0xA4F6);                                 /* the builder leaves */
    nat_call_near(s, 0xB38E);                                 /* (X as each leaves it) */
  }
  next_p(s, p);
}

/* 0E:E019 (handler, a barrel falling): y += vy (16.16), vy += 1/4 up to 6;
 * on solid ground (& $010F) the cell above becomes dp $33's tile (unless
 * it has the priority bit, or the barrel is still above y $08), and it's
 * freed */
void kaw_barrel_fall(Snes *s) {
  uint16_t o = s->cpu.x;
  uint32_t y = ((uint32_t)obj_get(s, o, OBJ_Y) << 16 | obj_get(s, o, OBJ_Y_FRAC))
             + ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC));
  obj_set(s, o, OBJ_Y_FRAC, (uint16_t)y);
  obj_set(s, o, OBJ_Y, (uint16_t)(y >> 16));
  uint32_t v = ((uint32_t)obj_get(s, o, OBJ_VY) << 16 | obj_get(s, o, OBJ_VY_FRAC)) + 0x4000;
  obj_set(s, o, OBJ_VY_FRAC, (uint16_t)v);
  if ((uint16_t)((v >> 16) - 6) & 0x8000) obj_set(s, o, OBJ_VY, (uint16_t)(v >> 16));   /* (cmp #6 ; bmi) */
  call(s, 0xE213, o);                                         /* Y = its map address */
  uint16_t at = s->cpu.y;
  if (attr_of(s, at7e(s, 0x0002u + at)) & 0x010F) {           /* on solid ground */
    uint16_t above = (uint16_t)(at - 0x0200);
    if (!(at7e(s, 0x0002u + above) & 0x2000)) {
      uint16_t me = dp_get(s, 0x59);
      if (obj_get(s, me, OBJ_Y) >= obj_get(s, me, OBJ_TARGET)) at7e_set(s, 0x0002u + above, dp_get(s, 0x33));
    }
    s->cpu.y = rd7e(s, 0x0114);
    call(s, 0x8FF9, dp_get(s, 0x59));                         /* freed */
  }
  jump_to(s, 0x0E877D);
}

/* 0E:E0AE (handler2, the ladder's head once its wait is over): if there's
 * still room (0B:EEB7), the ladder's 6 tiles (DB $07DB-07E5) into the map
 * at the head's two columns, 3 rows up; the builder leaves (target $8000,
 * to the tent 0E:D542, 0E:A4F6) and the next walks on (0E:E13C); else the
 * action ends */
void kaw_ladder_build(Snes *s) {
  uint8_t p = s->cpu.p;
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) != 0) { next_p(s, p); return; }
  s->cpu.x = o;
  nat_call_long(s, 0x0BEEB7);                                 /* room for it? (X = dp $59 after) */
  if (dp_get(s, 0xE2) != 0) {                                 /* no: the action ends */
    uint16_t me = dp_get(s, 0x59);
    obj_set(s, me, OBJ_HANDLER2, H2_NONE);
    obj_set(s, me, OBJ_PARTS, 0);
    obj_set(s, me, OBJ_MOVE, obj_get(s, me, OBJ_MOVE) & 0xF77D);
    obj_set(s, me, OBJ_TILE, obj_get(s, me, OBJ_TILE) & 0xFFDF);
    call(s, 0xD59F, me);
    next_p(s, p);
    return;
  }
  nat_call_near(s, 0xE213);                                   /* Y = the head's map address */
  uint16_t top = (uint16_t)(s->cpu.y - 0x0400);
  static const uint16_t at[6] = { 0x0000, 0x0002, 0x0200, 0x0202, 0x0400, 0x0402 };
  for (int i = 0; i < 6; i++) at7e_set(s, (uint32_t)top + at[i], rd7e(s, (uint16_t)(W_LADDER_TILES + i * 2)));
  uint16_t me = dp_get(s, 0x59);
  call(s, 0xD59F, me);                                        /* (keeps X) */
  obj_set(s, me, OBJ_TARGET, 0x8000);
  s->cpu.a = dp_get(s, 0xE6);
  nat_call_near(s, 0xD542);                                   /* to the tent (keeps X) */
  nat_call_near(s, 0xA4F6);                                   /* the builder leaves */
  head_stops(s, s->cpu.x, 0xFFFD);                            /* (the object 0E:A4F6 leaves in X) */
  nat_call_near(s, 0xE13C);                                   /* the next walks on */
  next_p(s, p);
}

/* ---- the ram (the head halted at a door by 0D:F8F7) ---- */

/* 0E:DD12: the troop lines up behind the head carrying the ram: each unit
 * (not a catapult worker) walks to dp $45 + 8 * i (-8 facing right), then
 * handler2 0E:DD7D; dp $0A, $0E used */
/* the troop's unit in slot dp $08 (0E:D5AC: 7E:0739 + dp $08 + the base of
 * x's unit type); negative: none */
static uint16_t troop_member(Snes *s, uint16_t x) {
  uint16_t base = at7e(s, W_TROOP_BASE + (obj_get(s, x, OBJ_UNIT) & 0x00FF));
  return at7e(s, W_UNIT_GROUPS + (uint16_t)(dp_get(s, 0x08) + base));
}
static void ram_line_up(Snes *s, uint16_t head) {
  dp_set(s, 0x0A, 0);
  dp_set(s, 0x0E, (obj_get(s, head, OBJ_ATTR) & 0x4000) ? 0xFFF8 : 0x0008);
  dp_set(s, 0x08, 0);
  uint16_t cur = head;                                        /* (X: the last member found) */
  do {
    uint16_t u = troop_member(s, cur);
    if (!(u & 0x8000)) {
      cur = u;
      if (obj_get(s, u, OBJ_HANDLER2) != H2_CATAPULT_WORKER) {
        obj_set(s, u, OBJ_X_FRAC, 0);
        obj_set(s, u, OBJ_GOAL_X, (uint16_t)(dp_get(s, 0x45) + dp_get(s, 0x0A)));
        obj_set(s, u, OBJ_GOAL_Y, dp_get(s, 0x47));
        dp_set(s, 0x0A, (uint16_t)(dp_get(s, 0x0A) + dp_get(s, 0x0E)));
        obj_set(s, u, OBJ_HANDLER2, H2_RAM_CARRY);
        if (obj_get(s, u, OBJ_GOAL_X) != obj_get(s, u, OBJ_X)) {
          obj_set(s, u, OBJ_MOVE, obj_get(s, u, OBJ_MOVE) & 0xFFFD);
          obj_set(s, u, OBJ_TILE, obj_get(s, u, OBJ_TILE) & 0xFFDF);
          s->cpu.a = obj_get(s, u, OBJ_GOAL_X);
          call(s, 0xD542, u);                                 /* it walks there (keeps X) */
        }
        obj_set(s, u, OBJ_MOVE, obj_get(s, u, OBJ_MOVE) | 0x0080);
      }
    }
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 2));
  } while (dp_get(s, 0x08) != 0x000C);
}

/* 0E:DC9B (handler2, the ram's head): up to $120 steps for the whole troop
 * (07:29, less catapult workers) on its place, then it lines up (0E:DD12)
 * and the head waits (7 - troop) * 8 steps ($1E); too long, or the head not
 * halted: the action ends */
void kaw_ram_gather(Snes *s) {
  uint8_t p = s->cpu.p;
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_TARGET) == 0 && !(obj_get(s, o, OBJ_MOVE) & 0x0002)) goto give_up;
  dp_set(s, 0x45, obj_get(s, o, OBJ_X));
  dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
  uint16_t n = (uint16_t)(obj_get(s, o, OBJ_COUNTER) + 1);
  obj_set(s, o, OBJ_COUNTER, n);
  if (n == 0x0120) goto give_up;
  uint16_t type = obj_get(s, o, OBJ_UNIT) & 0x00FF;
  dp_set(s, 0x0E, at7e(s, W_TROOP_COUNT + type));
  call(s, 0xE19B, o);                                         /* dp $0C = how many there (keeps X) */
  if (dp_get(s, 0x0E) == dp_get(s, 0x0C)) {                   /* 0E:DCF4: all there */
    dp_set(s, 0x45, obj_get(s, o, OBJ_X));
    dp_set(s, 0x47, obj_get(s, o, OBJ_Y));
    ram_line_up(s, o);
    obj_set(s, o, OBJ_COUNTER, (uint16_t)((7 - at7e(s, W_TROOP_COUNT + type)) << 3));
  }
  next_p(s, p);
  return;
give_up:
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0xFF7D);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & 0xFFDF);
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  call(s, 0xD59F, o);
  next_p(s, p);
}

/* 0E:DEA6 (in the ram's handlers): this unit leaves the troop and goes in */
static void ram_drop_out(Snes *s) {
  uint16_t me = dp_get(s, 0x59);
  obj_set(s, me, OBJ_TARGET, 0x8000);
  obj_set(s, me, OBJ_HANDLER2, H2_NONE);
  obj_set(s, me, OBJ_MOVE, obj_get(s, me, OBJ_MOVE) & 0xFFFD);
  obj_set(s, me, OBJ_TILE, obj_get(s, me, OBJ_TILE) & 0xFFDF);
  obj_set(s, me, OBJ_GOAL_X, 0);
  obj_set(s, me, OBJ_GOAL_Y, 0);
  obj_set(s, me, OBJ_PARTS, 0);
  s->cpu.a = dp_get(s, 0xE6);
  call(s, 0xD542, me);
  jump_to(s, 0x0E877D);
}

/* 0E:DD7D (handler2, a unit of the ram's troop): once at its place in the
 * line (and the one ahead there too, facing the same way, on the same y),
 * it carries the ram (0D:FB91 with the part list: the head's $0A6D, the
 * others after the one ahead's); the head, at its place with no hazard,
 * sets the line going (all knock: 0E:DE40 via $1C... from its own place on) */
void kaw_ram_carry(Snes *s) {
  uint16_t cur = s->cpu.x;
  if (!(obj_get(s, cur, OBJ_MOVE) & 0x0002)) {
    uint16_t ahead = obj_get(s, cur, OBJ_TARGET);
    if (ahead != 0 && obj_get(s, ahead, OBJ_GOAL_X) == 0) {  /* the one ahead is at its place */
      dp_set(s, 0x08, obj_get(s, ahead, OBJ_ATTR) & 0x4000);
      uint16_t me = dp_get(s, 0x59);
      if (obj_get(s, ahead, OBJ_Y) != obj_get(s, me, OBJ_Y)) { ram_drop_out(s); return; }
      if ((obj_get(s, me, OBJ_ATTR) & 0x4000) == dp_get(s, 0x08)) {   /* 0E:DE04: from here back, all wait */
        dp_set(s, 0x08, obj_get(s, me, OBJ_UNIT) >> 8);       /* (and #$ff00 ; xba: its slot) */
        uint16_t x = me;
        do {
          uint16_t u = troop_member(s, x);
          if (!(u & 0x8000)) {
            x = u;
            obj_set(s, u, OBJ_HANDLER2, H2_NONE);
            obj_set(s, u, OBJ_GOAL_X, 0);
            obj_set(s, u, OBJ_GOAL_Y, 0);
            obj_set(s, u, OBJ_MOVE, (obj_get(s, u, OBJ_MOVE) & 0xFF7F) | 0x0002);
            obj_set(s, u, OBJ_TILE, obj_get(s, u, OBJ_TILE) | 0x0020);
          }
          dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 2));
        } while (dp_get(s, 0x08) != 0x000C);
        obj_set(s, dp_get(s, 0x59), OBJ_TARGET, 0);
        jump_to(s, 0x0E877D);
        return;
      }
    }
    cur = dp_get(s, 0x59);
    if (obj_get(s, cur, OBJ_X) != obj_get(s, cur, OBJ_GOAL_X)) { jump_to(s, 0x0E877D); return; }
    s->cpu.x = cur;
    nat_call_long(s, 0x0BED44);                               /* no hazard there? (X = dp $59 after) */
    if (dp_get(s, 0xE2) != 0) { ram_drop_out(s); return; }
    cur = s->cpu.x;
  }
  /* it carries the ram: the head part $0A6D, the others after the one ahead's */
  uint16_t ahead = obj_get(s, cur, OBJ_TARGET), part = 0x0A6D;
  if (ahead != 0) {
    uint16_t pp = obj_get(s, ahead, OBJ_PARTS);
    part = (pp == 0x0A80 || pp == 0x0A61) ? 0x0A61 : 0x0A57;
  }
  s->cpu.a = part;
  nat_call_long(s, 0x0DFB91);                                 /* kaw_ram_part */
  jump_to(s, 0x0E877D);
}

/* 0D:FB91 (jsl, A = the ram part, from ram_carry): the unit dp $59 holds
 * its part of the ram: parts A, animation step $20, period $100, drawing
 * $30, timer and goal cleared, handler 0E:DE40 (knocking); OBJ_GOAL_Y = the
 * unit ahead (OBJ_TARGET), whose timer and facing (OBJ_ATTR bit 14) it
 * takes. X = dp $59. */
void kaw_ram_part(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t me = dp_get(s, 0x59);
  c->x = me;
  obj_set(s, me, OBJ_PARTS, c->a);
  obj_set(s, me, OBJ_ANIM_STEP, 0x0020);
  obj_set(s, me, OBJ_ANIM_PERIOD, 0x0100);
  obj_set(s, me, OBJ_DRAW, 0x0030);
  obj_set(s, me, OBJ_ANIM_TIME, 0);
  obj_set(s, me, OBJ_GOAL_X, 0);
  obj_set(s, me, OBJ_HANDLER2, H2_RAM_KNOCK);
  uint16_t ahead = obj_get(s, me, OBJ_TARGET);
  obj_set(s, me, OBJ_GOAL_Y, ahead);
  c->a = ahead;
  if (ahead) {
    dp_set(s, 0x08, obj_get(s, ahead, OBJ_ATTR) & 0x4000);
    obj_set(s, me, OBJ_ANIM_TIME, obj_get(s, ahead, OBJ_ANIM_TIME));
    c->a = (uint16_t)((obj_get(s, me, OBJ_ATTR) & 0xBFFF) | dp_get(s, 0x08));
    obj_set(s, me, OBJ_ATTR, c->a);
  }
  nat_nz16(s, c->a);
  nat_rtl(s);
}

/* 0E:DECE (jsr, X = the ram's head): the door ahead (2 columns, 4 rows up
 * from the body's row) opens: each cell's tile + 2 and + 1 (flipped when
 * facing right), into the map and its copy (0E:DF67) */
static void door_put(Snes *s, uint16_t y, uint16_t a) {   /* sta $0000,y ; jsr $df67 (the copy) */
  dbx_set(s, 0x0000, y, a);
  s->cpu.a = a; s->cpu.y = y;
  nat_call_near(s, 0xDF67);
}
void kaw_door_open(Snes *s) {                                /* (php ... plp: A, X, Y as the original) */
  uint8_t p = s->cpu.p, db = s->cpu.db;
  s->cpu.db = 0x7E;
  uint16_t o = s->cpu.x;
  uint16_t y = (uint16_t)(map_addr(s, o) - 2);
  dp_set(s, 0xE2, 0); dp_set(s, 0x0A, 0);
  bool right = obj_get(s, o, OBJ_ATTR) & 0x4000;
  if (right) { y = (uint16_t)(y + 8); dp_set(s, 0x0A, 0x4000); }
  else y = (uint16_t)(y - 2);
  uint16_t a = 0;
  for (int k = 3; k >= 0; k--) {
    dp_set(s, 0x08, (uint16_t)k);
    uint16_t cell = right ? y : (uint16_t)(y + 2);
    s->cpu.x = (uint16_t)((dbx_get(s, 0x0000, cell) & 0x03FF) << 1);   /* (tax: the tile's attribute index) */
    a = (uint16_t)((uint16_t)(dbx_get(s, 0x0000, cell) + 2) & 0xBFFF);
    if (right) {
      door_put(s, y, (uint16_t)(a | dp_get(s, 0x0A)));
      a = (uint16_t)(s->cpu.a - 1);
      y = (uint16_t)(y + 2);
      door_put(s, y, a);
      y = (uint16_t)(y - 0x0202);
    } else {
      y = (uint16_t)(y + 2);
      door_put(s, y, a);
      a = (uint16_t)(a - 1);
      y = (uint16_t)(y - 2);
      door_put(s, y, a);
      y = (uint16_t)(y - 0x0200);
    }
  }
  s->cpu.a = s->cpu.y = y;                                    /* (tya ; sbc ; tay ends each row) */
  s->cpu.x = dp_get(s, 0x59);
  s->cpu.p = p; s->cpu.db = db;
  nat_rts(s);
}

/* 0E:DE40 (handler2, the ram's units knocking): the head (no target) knocks
 * every 16 frames (dp $DC), $1E times, then the door opens (0E:DECE) and
 * the troop goes home (0E:D4E4: the ram is used up); with the door gone
 * too. The others follow the one ahead while it knocks too, else they drop
 * out */
void kaw_ram_knock(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0082);
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | 0x0020);
  uint16_t ahead = obj_get(s, o, OBJ_TARGET);
  if (ahead == 0 && obj_get(s, o, OBJ_ANIM_TIME) == 0 && obj_get(s, o, OBJ_PARTS) == 0x0A6D) {
    s->cpu.a = 0x0020;
    call(s, 0xC005, o);                                       /* a knock (keeps X) */
  }
  if (ahead == 0) {                                           /* the head */
    s->cpu.x = o;
    nat_call_long(s, 0x0BEE03);                               /* the door still there? (X = dp $59 after) */
    if (dp_get(s, 0xE2) == 0) goto home;
    if (dp_get(s, 0xDC) & 0x000F) goto next;
    uint16_t me = s->cpu.x, n = (uint16_t)(obj_get(s, me, OBJ_COUNTER) - 1);
    obj_set(s, me, OBJ_COUNTER, n);
    if (n != 0) goto next;
    nat_call_near(s, 0xDECE);                                 /* the door opens */
    goto home;
  }
  if (ahead & 0x8000) goto next;
  uint16_t me = dp_get(s, 0x59);
  if (obj_get(s, obj_get(s, o, OBJ_GOAL_Y), OBJ_Y) != obj_get(s, me, OBJ_Y)) { ram_drop_out(s); return; }
  if (obj_get(s, obj_get(s, me, OBJ_GOAL_Y), OBJ_HANDLER2) != H2_RAM_KNOCK) { ram_drop_out(s); return; }
next:
  jump_to(s, 0x0E877D);
  return;
home:
  nat_call_near(s, 0xD4E4);                                   /* the troop goes home (X as left) */
  jump_to(s, 0x0E877D);
}

/* ---- the catapult's units ---- */

/* 0E:D6C7 (handler2, the builder working a catapult): walks to its place
 * beside it ($0A; there it turns round and halts), stays at $0C (pushed
 * off it: it leaves the troop and goes in); its counter ($1E, & $7F) at
 * $70 starts the working animation (0E:D73D). The catapult object
 * (0E:D80D) reads its up / down intent */
void kaw_catapult_worker(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_COUNTER, (uint16_t)((obj_get(s, o, OBJ_COUNTER) + 1) & 0x007F));
  if (obj_get(s, o, OBJ_GOAL_X) != 0) {                      /* walking to its place */
    if (obj_get(s, o, OBJ_X) != obj_get(s, o, OBJ_GOAL_X)) goto anim;
    obj_set(s, o, OBJ_GOAL_X, 0);                             /* there: it turns round and halts */
    obj_set(s, o, OBJ_GOAL_Y, obj_get(s, o, OBJ_X));
    obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) ^ 0x4000);
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) | 0x0002);
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | 0x0020);
  }
  if (obj_get(s, o, OBJ_X) != obj_get(s, o, OBJ_GOAL_Y)) {    /* pushed off: it goes in */
    obj_set(s, o, OBJ_TARGET, 0x8000);
    obj_set(s, o, OBJ_MOVE, (obj_get(s, o, OBJ_MOVE) & 0xFFFD) | 0x0080);
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & 0xFFDF);
    obj_set(s, o, OBJ_HANDLER2, H2_NONE);
    s->cpu.a = dp_get(s, 0xE6);
    call(s, 0xD542, o);
    jump_to(s, 0x0E877D);
    return;
  }
  obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) | 0x0020);
anim:
  if (obj_get(s, o, OBJ_COUNTER) == 0x0070) call(s, 0xD73D, o);
  jump_to(s, 0x0E877D);
}

/* 0E:D7E8 (handler2, the troop's others round a new catapult): 256 steps
 * ($1E & $FF), then they walk on ($1E = $7F) */
void kaw_catapult_helpers(Snes *s) {
  uint16_t o = s->cpu.x, n = (uint16_t)((obj_get(s, o, OBJ_COUNTER) + 1) & 0x00FF);
  obj_set(s, o, OBJ_COUNTER, n);
  if (n == 0) {
    obj_set(s, o, OBJ_MOVE, obj_get(s, o, OBJ_MOVE) & 0xFFFD);
    obj_set(s, o, OBJ_TILE, obj_get(s, o, OBJ_TILE) & 0xFFDF);
    obj_set(s, o, OBJ_HANDLER2, H2_NONE);
    obj_set(s, o, OBJ_COUNTER, 0x007F);
  }
  jump_to(s, 0x0E877D);
}

/* ---- the catapult object (handler, X = the catapult; its builder in $08) ---- */

#define CODE_RUN_HANDLER2 0x0E8778

/* 0E:D9B1 (in 0E:D80D, X = the builder, off the catapult): he leaves the
 * troop and goes in; the catapult waits $5A steps (0E:D9E4) */
static void catapult_abandoned(Snes *s, uint16_t b) {
  obj_set(s, b, OBJ_MOVE, (obj_get(s, b, OBJ_MOVE) & 0xFF7D) | 0x0080);
  obj_set(s, b, OBJ_TILE, obj_get(s, b, OBJ_TILE) & 0xFFDF);
  obj_set(s, b, OBJ_GOAL_X, 0);
  obj_set(s, b, OBJ_GOAL_Y, 0);
  obj_set(s, b, OBJ_TARGET, 0x8000);
  obj_set(s, b, OBJ_HANDLER2, H2_NONE);
  s->cpu.a = dp_get(s, 0xE6);
  call(s, 0xD542, b);
  uint16_t cat = dp_get(s, 0x59);
  obj_set(s, cat, OBJ_HANDLER, 0xD9E4);
  obj_set(s, cat, OBJ_COUNTER, 0x005A);
  jump_to(s, CODE_RUN_HANDLER2);
}

/* 0E:D80D (handler, the catapult): with its builder on it (same y, working
 * it: 0E:D6C7) his up / down intent (his $0E bits 14 / 15, cleared) moves
 * the angle ($0C, -1 to -10, dp $0E); while he's the leader a marker shows
 * where the shot goes (template $1338: 9 right / 25 left of it, higher with
 * the angle); its counter ($1E, & $7F) at $1F the arm back (parts $0634), at
 * 0 it shoots: a rock (template $0684, parts $069A here) 8 ahead, 20 up,
 * speed 5 / -5, vy = the angle, vy fraction random (0 with the joypad's
 * pointer mode 2), kind 2, the camera follows it (mode 3, 7F:6475) when the
 * builder is the leader. No builder: gone once off the screen's sides;
 * builder elsewhere: he goes in, it waits, blinks, and is freed */
void kaw_catapult(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x08, obj_get(s, o, OBJ_Y));
  uint16_t b = obj_get(s, o, OBJ_TARGET);
  if (b & 0x8000) {                                           /* D991: no builder */
    uint16_t v = (uint16_t)(obj_get(s, dp_get(s, 0x59), OBJ_X) - dp_get(s, 0x9E) + 0x20);
    if (!(v & 0x8000) && v < 0x0140) { jump_to(s, CODE_RUN_HANDLER2); return; }   /* on the screen */
    s->cpu.y = rd7e(s, 0x0114);
    call(s, 0x8FF9, dp_get(s, 0x59));                         /* gone */
    jump_to(s, 0x0E877D);
    return;
  }
  if (obj_get(s, b, OBJ_Y) != dp_get(s, 0x08) || obj_get(s, b, OBJ_HANDLER2) != H2_CATAPULT_WORKER) {
    catapult_abandoned(s, b);
    return;
  }
  dp_set(s, 0x08, 0);                                         /* his intent moves the angle */
  dp_set(s, 0x0C, b == dp_get(s, DP_LEADER) ? 0x0001 : 0);
  if (obj_get(s, b, OBJ_MOVE) & 0x4000) dp_set(s, 0x08, 0xFFFF);
  if (obj_get(s, b, OBJ_MOVE) & 0x8000) dp_set(s, 0x08, 0x0001);
  obj_set(s, b, OBJ_MOVE, obj_get(s, b, OBJ_MOVE) & 0x3FFF);
  uint16_t cat = dp_get(s, 0x59), angle = obj_get(s, cat, OBJ_GOAL_Y);
  dp_set(s, 0x0E, angle);
  angle = (uint16_t)(angle + dp_get(s, 0x08));
  if ((angle & 0x8000) && angle >= 0xFFF6) { obj_set(s, cat, OBJ_GOAL_Y, angle); dp_set(s, 0x0E, angle); }
  if (obj_get(s, cat, OBJ_TARGET) == dp_get(s, DP_LEADER)) {  /* the marker where the shot goes */
    uint16_t x = obj_get(s, cat, OBJ_X);
    dp_set(s, 0x08, (obj_get(s, cat, OBJ_ATTR) & 0x4000) ? (uint16_t)(x - 0x19) : (uint16_t)(x + 9));
    dp_set(s, 0x0A, (uint16_t)(~obj_get(s, cat, OBJ_GOAL_Y) << 1));
    dp_set(s, 0x0A, (uint16_t)(obj_get(s, cat, OBJ_Y) - dp_get(s, 0x0A) - 1 - 0x0C));   /* (clc ; sbc) */
    s->cpu.x = 0x1338;
    nat_call_near(s, CODE_SPAWN & 0xFFFF);
    uint16_t m = s->cpu.x;
    if (m != 0xFFFF) {
      obj_set(s, m, OBJ_X, dp_get(s, 0x08));
      obj_set(s, m, OBJ_Y, dp_get(s, 0x0A));
    }
  }
  uint16_t n = (uint16_t)((obj_get(s, cat, OBJ_COUNTER) + 1) & 0x007F);
  obj_set(s, cat, OBJ_COUNTER, n);
  if (n == 0x001F) obj_set(s, cat, OBJ_PARTS, 0x0634);        /* the arm back */
  if (obj_get(s, cat, OBJ_COUNTER) != 0) { jump_to(s, CODE_RUN_HANDLER2); return; }
  obj_set(s, cat, OBJ_PARTS, 0x069A);                         /* it shoots */
  dp_set(s, 0x45, obj_get(s, cat, OBJ_X));
  dp_set(s, 0x47, obj_get(s, cat, OBJ_Y));
  dp_set(s, 0x08, obj_get(s, cat, OBJ_ATTR));
  s->cpu.x = 0x0684;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t rock = s->cpu.x;
  if (rock == 0xFFFF) { jump_to(s, CODE_RUN_HANDLER2); return; }
  obj_set(s, rock, OBJ_X, dp_get(s, 0x45));
  obj_set(s, rock, OBJ_Y, dp_get(s, 0x47));
  obj_set(s, rock, OBJ_X_FRAC, 0);
  obj_set(s, rock, OBJ_Y_FRAC, 0);
  obj_set(s, rock, OBJ_VX_FRAC, 0);
  if (nat_r16(s, 0x0007AB) == 0x0002) obj_set(s, rock, OBJ_VY_FRAC, 0);
  else {
    nat_call_near(s, CODE_RANDOM & 0xFFFF);                   /* (keeps X) */
    obj_set(s, rock, OBJ_VY_FRAC, s->cpu.a);
  }
  if (dp_get(s, 0x08) & 0x4000) {
    obj_set(s, rock, OBJ_VX, 0x0005);
    obj_set(s, rock, OBJ_X, (uint16_t)(obj_get(s, rock, OBJ_X) + 8));
  } else {
    obj_set(s, rock, OBJ_VX, 0xFFFB);
    obj_set(s, rock, OBJ_X, (uint16_t)(obj_get(s, rock, OBJ_X) - 8));
  }
  obj_set(s, rock, OBJ_VY, dp_get(s, 0x0E));
  obj_set(s, rock, OBJ_Y, (uint16_t)(obj_get(s, rock, OBJ_Y) - 0x14));
  obj_set(s, rock, OBJ_TARGET, 0x8000);
  obj_set(s, rock, OBJ_KIND, 0x0002);
  obj_set(s, rock, OBJ_GRID_PARTS, 0);
  obj_set(s, rock, OBJ_COUNTER, 0);
  obj_set(s, rock, OBJ_MOVE, 0x0250);
  obj_set(s, rock, OBJ_LAYER, 0);
  obj_set(s, rock, OBJ_UNIT, 0xFFFF);
  obj_set(s, rock, OBJ_HANDLER2, H2_NONE);
  obj_set(s, rock, OBJ_GRID_CELL, 0xA000);
  if (dp_get(s, 0x0C) == 0x0001 && nat_r16(s, 0x7F646F) != 0x0002 && nat_r16(s, 0x0007AB) != 0x0001) {
    nat_w16(s, 0x7F646F, 0x0003);                             /* the camera follows the rock */
    nat_w16(s, 0x7F6475, rock);
  }
  jump_to(s, CODE_RUN_HANDLER2);
}

/* 0E:D9E4 / D9F8 (handlers, a catapult left alone): $5A steps, then $5A
 * more blinking (parts $0634 / $0E8B), then freed */
void kaw_catapult_left(Snes *s) {
  uint16_t o = s->cpu.x, t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_HANDLER, 0xD9F8);
    obj_set(s, o, OBJ_COUNTER, 0x005A);
  }
  jump_to(s, 0x0E877D);
}
void kaw_catapult_blink(Snes *s) {
  uint16_t o = s->cpu.x, t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) nat_call_near(s, 0x8FF9);                   /* freed (X = it, Y = its list index, as entered) */
  else obj_set(s, o, OBJ_PARTS, (t & 1) ? 0x0634 : 0x0E8B);
  jump_to(s, 0x0E877D);
}

/* ---- walking off ---- */

/* 0E:D542 body (A = an x): the unit faces that way and walks (speed
 * -0.43 / +0.57, its counter $1E = $7F) */
static void walk_towards(Snes *s) {
  uint16_t o = s->cpu.x, to = s->cpu.a;
  cmp_flags(s, to, obj_get(s, o, OBJ_X));
  if (to >= obj_get(s, o, OBJ_X)) {
    obj_or(s, o, OBJ_ATTR, 0x4000);
    obj_set(s, o, OBJ_VX_FRAC, 0x91D5);
    obj_set(s, o, OBJ_VX, 0);
  } else {
    obj_and(s, o, OBJ_ATTR, 0xBFFF);
    obj_set(s, o, OBJ_VX_FRAC, 0x6E2B);
    obj_set(s, o, OBJ_VX, 0xFFFF);
  }
  obj_set(s, o, OBJ_COUNTER, a_set(s, 0x007F));
}
void kaw_walk_towards(Snes *s) { walk_towards(s); nat_rts(s); }

/* 0D:FA5C (jsl): the unit leaves its troop ($08 = $8000, $0E bit 7) and
 * stops what it was doing */
void kaw_unit_drop_out(Snes *s) {
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_HANDLER2, H2_NONE);
  obj_set(s, o, OBJ_MOVE, (obj_get(s, o, OBJ_MOVE) & 0xFFFD) | 0x0080);
  obj_and(s, o, OBJ_TILE, 0xFFDF);
  obj_set(s, o, OBJ_GOAL_X, 0); obj_set(s, o, OBJ_GOAL_Y, 0); obj_set(s, o, OBJ_PARTS, 0); obj_set(s, o, OBJ_DRAW, 0);
  obj_set(s, o, OBJ_TARGET, a_set(s, 0x8000));
  nat_rtl(s);
}

/* 0E:D56E (jsr, from 0E:D4E4 for a troop with the ram): its units carrying
 * or knocking (0E:DD7D / DE40) drop out and go in */
void kaw_ram_troop_home(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t h = a_set(s, obj_get(s, u, OBJ_HANDLER2));
    cmp_flags(s, h, H2_RAM_CARRY);
    if (h != H2_RAM_CARRY) { cmp_flags(s, h, H2_RAM_KNOCK); if (h != H2_RAM_KNOCK) continue; }
    nat_call_long(s, 0x0DFA5C);
    a_set(s, dp_get(s, 0xE6));
    nat_call_near(s, 0xD542);
  } while (next_place(s));
  restore_xy(s, x0, y0);
  nat_rts(s);
}

/* ---- the archers (class 3): boxes 1-3 shoot at three angles ---- */

/* 0E:854C body (X = a unit, dp $0A = the angle bits: $1000 / $4000 /
 * $5000): each archer of the troop that's free (handler2 none; not
 * shooting already 0E:A703 / A993, not leaving) halts and draws (0E:8E15
 * after dp $08 steps: 0, 2 ... a stagger), its $12 with the angle; a unit
 * leaving or busy, or the head in the way ($0E bit 7), stops the round */
static void archers_attack(Snes *s) {
  uint16_t x0 = s->cpu.x, y0 = s->cpu.y;
  dp_set(s, 0x08, 0);
  do {
    uint16_t u = troop_unit(s);
    if (u & 0x8000) continue;
    s->cpu.x = u;
    uint16_t h = a_set(s, obj_get(s, u, OBJ_HANDLER2));
    cmp_flags(s, h, 0xA703); if (h == 0xA703) break;
    cmp_flags(s, h, 0xA993); if (h == 0xA993) break;
    cmp_flags(s, h, H2_NONE); if (h != H2_NONE) continue;
    uint16_t t = a_set(s, obj_get(s, u, OBJ_TARGET));
    if (t & 0x8000) break;
    if (!t) {
      if (a_set(s, obj_get(s, u, OBJ_MOVE) & 0x0800)) continue;
      if (a_set(s, obj_get(s, u, OBJ_MOVE) & 0x0080)) break;
      obj_or(s, u, OBJ_MOVE, 0x0080);
    }
    obj_or(s, u, OBJ_MOVE, 0x0002);
    obj_or(s, u, OBJ_STATE, dp_get(s, 0x0A));
    obj_set(s, u, OBJ_COUNTER, 0);
    obj_set(s, u, OBJ_HANDLER2, 0x8E15);
    obj_set(s, u, OBJ_COUNTER, a_set(s, dp_get(s, 0x08)));
  } while (next_place(s));                                    /* (lda $08 ; inc a ; inc a ; sta $08 ; cmp #$0c) */
  restore_xy(s, x0, y0);
}
void kaw_archers_attack(Snes *s) { archers_attack(s); nat_rts(s); }
/* 0E:852B / 8536 / 8541 (the archers' boxes 1-3): the leader's troop
 * shoots low / middle / high */
static void archers_box(Snes *s, uint16_t angle) {
  x_set(s, dp_get(s, DP_LEADER));
  dp_set(s, 0x0A, a_set(s, angle));
  nat_call_near(s, 0x854C);                                 /* (through the core: home.c's hook sees it) */
  nat_rts(s);
}
void kaw_archers_low(Snes *s) { archers_box(s, 0x1000); }
void kaw_archers_mid(Snes *s) { archers_box(s, 0x4000); }
void kaw_archers_high(Snes *s) { archers_box(s, 0x5000); }

/* 0E:8E15 (handler2, an archer before drawing): its counter, then its
 * type's drawing animation (00:9263, timer 2 / 12), 0E:8E43 */
void kaw_archer_wait(Snes *s) {
  uint16_t o = s->cpu.x, t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  obj_set(s, o, OBJ_COUNTER, t);
  if (t & 0x8000) {
    obj_set(s, o, OBJ_ANIM_STEP, 0x0002);
    obj_set(s, o, OBJ_ANIM_PERIOD, 0x000C);
    obj_set(s, o, OBJ_ANIM_TIME, 0);
    obj_set(s, o, OBJ_PARTS, nat_r16(s, 0x009263u + (obj_get(s, o, OBJ_UNIT) & 0x00FF)));
    obj_set(s, o, OBJ_DRAW, 0x0010);
    obj_set(s, o, OBJ_HANDLER2, 0x8E43);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:8FAC body: an arrow (template $0B44) at dp $08 / $0A, vy dp $49 (and
 * a random fraction), vx dp $0C */
static void spawn_arrow(Snes *s) {
  uint16_t o = spawn(s, 0x0B44);
  if (o == 0xFFFF) return;
  obj_set(s, o, OBJ_X, dp_get(s, 0x08));
  obj_set(s, o, OBJ_Y, dp_get(s, 0x0A));
  obj_set(s, o, OBJ_VY, a_set(s, dp_get(s, 0x49)));
  obj_set(s, o, OBJ_VY_FRAC, rnd(s));
  obj_set(s, o, OBJ_VX, a_set(s, dp_get(s, 0x0C)));
}
void kaw_spawn_arrow(Snes *s) { spawn_arrow(s); nat_rts(s); }

/* 0E:8E43 (handler2, an archer drawing): once its animation is over, an
 * arrow (0E:8FAC, sound $98): vy -2 / -4 / -6 for the angle in $12, vx 4
 * / -4 with its facing, from 10 right / 6 left of it and 5 up (4 facing
 * right); then it's free again, halted */
void kaw_archer_shoot(Snes *s) {
  uint16_t o = s->cpu.x;
  if (obj_get(s, o, OBJ_PARTS) != 0) { jump_to(s, 0x0E877D); return; }
  dp_set(s, 0x08, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
  uint16_t angle = obj_get(s, o, OBJ_STATE) & 0x5000;
  dp_set(s, 0x49, angle == 0x1000 ? 0xFFFE : angle == 0x4000 ? 0xFFFC : 0xFFFA);
  uint16_t right = obj_get(s, o, OBJ_ATTR) & 0x4000;
  dp_set(s, 0x0E, right);
  if (right) {
    dp_set(s, 0x0C, 0x0004);
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 0x0A));
    dp_set(s, 0x0A, (uint16_t)(dp_get(s, 0x0A) + 1));
  } else {
    dp_set(s, 0x0C, 0xFFFC);
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) - 6));
  }
  dp_set(s, 0x0A, (uint16_t)(dp_get(s, 0x0A) - 5));
  s->cpu.a = 0x0098;
  call(s, 0xC005, o);                                         /* the sound */
  nat_call_near(s, 0x8FAC);                                   /* the arrow: X = it, or $FFFF */
  if (s->cpu.x != 0xFFFF) obj_set(s, s->cpu.x, OBJ_ATTR, obj_get(s, s->cpu.x, OBJ_ATTR) | dp_get(s, 0x0E));
  uint16_t me = dp_get(s, 0x59);                              /* free again, halted */
  obj_set(s, me, OBJ_HANDLER2, H2_NONE);
  obj_set(s, me, OBJ_MOVE, (obj_get(s, me, OBJ_MOVE) & 0xFF7F) | 0x0002);
  obj_set(s, me, OBJ_STATE, obj_get(s, me, OBJ_STATE) & 0xAFFF);
  obj_set(s, me, OBJ_TILE, obj_get(s, me, OBJ_TILE) | 0x0020);
  jump_to(s, 0x0E877D);
}

/* ---- the other classes' actions ---- */

/* 0E:850C (the king's box 0): pressed once, dp $F8 bit 15 and a 10-step
 * warning (7F:63B1); again while it lasts, the level is given up (outcome
 * 7F:6465 = 3: back to the main menu) */
void kaw_king_give_up(Snes *s) {
  if (!a_set(s, nat_r16(s, 0x7F63B1))) {
    dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
    nat_w16(s, 0x7F63B1, a_set(s, 0x000A));
  } else {
    nat_w16(s, 0x7F6465, a_set(s, 0x0003));
    s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                  /* rep #$30 */
  }
  nat_rts(s);
}

/* 0E:9218 (class 2's boxes, the king's box 1): dp $F8 bit 15; unless X's
 * $12 bits 1-4 are set already, the leader's $12 bit 1 and $3C bit 2 */
void kaw_guard_action(Snes *s) {
  dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
  if (!field_and(s, OBJ_STATE, 0x001E)) {
    uint16_t l = x_set(s, dp_get(s, DP_LEADER));
    obj_or(s, l, OBJ_STATE, 0x0002);
    obj_set(s, l, OBJ_LAYER, a_set(s, (obj_get(s, l, OBJ_LAYER) & 0x0001) | 0x0004));
  }
  nat_rts(s);
}

/* 0E:923A, 9248, 9256, 9264 (the king's boxes 2-5): a spell he has (bit 0
 * to 3 of 7F:6559) cast where he stands (0E:9273): unless one of the two
 * tiles below him is solid (attribute bit 0), his two map words are looked
 * up in the level's list of spots (03:F954 from 03:FE36 by level, 8 bytes
 * each: the two words, a block, the spell); at his spot, 04:D60A puts the
 * block there if it's the spell for it. (With a solid tile under him the
 * search starts from his object's address instead, as in the original) */
static void king_spell(Snes *s, uint16_t bit, uint16_t spell) {
  if (!a_set(s, nat_r16(s, 0x7F6559) & bit)) { nat_rts(s); return; }
  dp_set(s, 0x2B, a_set(s, spell));
  nat_push8(s, s->cpu.p); nat_push8(s, s->cpu.db);              /* php ; phb */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  s->cpu.a = 0x7E7E; nat_push8(s, 0x7E); nat_push8(s, 0x7E);    /* lda #$7e7e ; pha ; plb ; plb */
  s->cpu.db = nat_pull8(s); s->cpu.db = nat_pull8(s); nat_nz8(s, s->cpu.db);
  x_set(s, dp_get(s, DP_LEADER));
  nat_call_near(s, 0xAFB0);
  dp_set(s, 0x59, s->cpu.x);
  uint16_t y = s->cpu.y;
  bool step = false;
  for (int k = 0; k < 4 && !step; k += 2) {
    uint16_t i = (uint16_t)((dbx_get(s, (uint16_t)(0x0200 + k), y) & 0x03FF) << 1);
    nat_setp(s, FLAG_C, false); s->cpu.x = i;                   /* (asl of a 10-bit tile ; tax) */
    if (a_set(s, long_get(s, 0x7EE100, i) & 0x0001)) step = true;   /* (92F5) */
  }
  x_set(s, dp_get(s, 0x59));
  if (!step) {
    dp_set(s, 0x08, a_set(s, dbx_get(s, 0x0000, y) & 0x03FF));
    dp_set(s, 0x0A, a_set(s, dbx_get(s, 0x0002, y) & 0x03FF));
    dp_set(s, 0x2F, 0);
    uint16_t lv = (uint16_t)(dp_get(s, 0xFE) - 1);
    nat_setp(s, FLAG_C, lv & 0x8000);
    x_set(s, a_set(s, long_get(s, 0x03FE36, (uint16_t)(lv << 1))));
  }
  for (;; step = true) {
    if (step) x_set(s, s->cpu.a = nat_adc16(s, s->cpu.x, 0x0008, false));   /* 92F7: txa ; clc ; adc #8 ; tax */
    uint16_t x = s->cpu.x, w0 = a_set(s, long_get(s, 0x03F954, x));
    cmp_flags(s, w0, 0x0000);
    if (!w0) break;
    dp_set(s, 0x0C, w0);
    dp_set(s, 0x0E, a_set(s, long_get(s, 0x03F956, x)));
    nat_exec_hooks(s, 0x0E92D7);                             /* (forced tests: kaw-headless -e force:0E92D7:..) */
    s->cpu.x = x;
    cmp_with(s, dp_get(s, 0x08), dp_get(s, 0x0C));
    if (dp_get(s, 0x08) != dp_get(s, 0x0C)) continue;
    cmp_with(s, dp_get(s, 0x0A), dp_get(s, 0x0E));
    if (dp_get(s, 0x0A) != dp_get(s, 0x0E)) continue;
    dp_set(s, 0x2F, a_set(s, long_get(s, 0x03F95A, x)));
    x_set(s, a_set(s, long_get(s, 0x03F958, x)));
    nat_call_long(s, 0x04D60A);
    break;
  }
  s->cpu.db = nat_pull8(s); nat_nz8(s, s->cpu.db); s->cpu.p = nat_pull8(s);   /* plb ; plp */
  nat_rts(s);
}
void kaw_king_spell_1(Snes *s) { king_spell(s, 0x0001, 1); }
void kaw_king_spell_2(Snes *s) { king_spell(s, 0x0002, 2); }
void kaw_king_spell_3(Snes *s) { king_spell(s, 0x0004, 3); }
void kaw_king_spell_4(Snes *s) { king_spell(s, 0x0008, 4); }

/* 04:D60A (jsl, DB = $7E, Y = a map address, X = a block in 03:F8F0): when
 * the spell cast ($2B) is the spot's ($2F), the block's 2x3 tiles go into
 * the map from the row above Y, and the map's words there are copied to
 * its copy at 7F:670B */
void kaw_place_block(Snes *s) {
  static const uint16_t at[6] = { 0x0000, 0x0002, 0x0200, 0x0202, 0x0400, 0x0402 };
  cmp_with(s, dp_get(s, 0x2B), dp_get(s, 0x2F));
  if (dp_get(s, 0x2B) == dp_get(s, 0x2F)) {
    uint16_t x = s->cpu.x;
    uint16_t y = s->cpu.y = nat_adc16(s, s->cpu.y, (uint16_t)~0x0200, true);
    for (int i = 0; i < 6; i++) dbx_set(s, at[i], y, s->cpu.a = long_get(s, 0x03F8F0u + 2u * i, x));
    uint16_t m = nat_adc16(s, y, (uint16_t)~0x2000, true);    /* (C, V of this sbc) */
    for (int i = 0; i < 6; i++) nat_w16(s, (0x7F670Bu + at[i] + m) & 0xFFFFFF, s->cpu.a = long_get(s, 0x7E2000u + at[i], m));
    x_set(s, x);                                              /* plx */
  }
  nat_rtl(s);
}

/* 0E:8641 (class 4's box 1): a walking unit (0E:A1F0) that's free (no
 * animation, handler2 none, not shooting, not leaving): the leader halts
 * with collision type $13 and its type's action animation (00:9243, timer
 * 1 / 7), handler2 0E:86A1 */
void kaw_class4_action(Snes *s) {
  uint16_t o = s->cpu.x;
  if (a_set(s, obj_get(s, o, OBJ_PARTS))) goto end;
  dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
  uint16_t h = obj_get(s, o, OBJ_HANDLER);
  cmp_with(s, h, 0xA1F0);
  if (h != 0xA1F0) goto end;
  h = a_set(s, obj_get(s, o, OBJ_HANDLER2));
  cmp_flags(s, h, 0xA703); if (h == 0xA703) goto end;
  cmp_flags(s, h, 0xA993); if (h == 0xA993) goto end;
  cmp_flags(s, h, H2_NONE); if (h != H2_NONE) goto end;
  if (field_and(s, OBJ_MOVE, 0x0080)) goto end;
  uint16_t l = x_set(s, dp_get(s, DP_LEADER));
  obj_set(s, l, OBJ_COLLIDE, 0x0013);
  obj_set(s, l, OBJ_HANDLER2, 0x86A1);
  obj_set(s, l, OBJ_MOVE, (obj_get(s, l, OBJ_MOVE) & 0x3FFF) | 0x0002);
  obj_set(s, l, OBJ_ANIM_STEP, 0x0001);
  obj_set(s, l, OBJ_ANIM_PERIOD, 0x0007);
  obj_set(s, l, OBJ_ANIM_TIME, 0);
  obj_set(s, l, OBJ_PARTS, nat_r16(s, 0x009243u + (obj_get(s, l, OBJ_UNIT) & 0x00FF)));
  obj_set(s, l, OBJ_DRAW, a_set(s, 0x0030));
end:
  nat_rts(s);
}

/* 0E:86A1 (handler2, class 4's unit in its action): once it moves again
 * ($0E bit 1 clear) the action ends: handler2 none, no animation,
 * collision type 1 */
void kaw_class4_acting(Snes *s) {
  uint16_t o = s->cpu.x;
  if (!(obj_get(s, o, OBJ_MOVE) & 0x0002)) {
    obj_set(s, o, OBJ_HANDLER2, H2_NONE);
    obj_set(s, o, OBJ_PARTS, 0);
    obj_set(s, o, OBJ_COLLIDE, 0x0001);
  }
  jump_to(s, 0x0E877D);
}

/* ---- class 6's spreading effect ---- */

/* 0E:96A5 (handler, its source): for $1E steps, one time in 16 (random &
 * $0F = 4) a piece (template $0784) 16 right, 8 down of it, living $19
 * steps; then it's freed */
void kaw_spread_source(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x59, o);
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  if (t & 0x8000) {
    s->cpu.y = rd7e(s, 0x0114);
    call(s, 0x8FF9, o);                                       /* freed */
    jump_to(s, 0x0E877D);
    return;
  }
  obj_set(s, o, OBJ_COUNTER, t);
  if ((rnd(s) & 0x000F) == 0x0004) {
    s->cpu.x = 0x0784;
    nat_call_near(s, CODE_SPAWN & 0xFFFF);                    /* a piece */
    uint16_t n = s->cpu.x;
    if (n != 0xFFFF) {
      dp_set(s, 0x45, n);
      uint16_t me = dp_get(s, 0x59);
      obj_set(s, n, OBJ_X, (uint16_t)(obj_get(s, me, OBJ_X) + 0x10));
      obj_set(s, n, OBJ_Y, (uint16_t)(obj_get(s, me, OBJ_Y) + 8));
      obj_set(s, n, OBJ_MOVE, 0x0019);
    }
  }
  jump_to(s, 0x0E877D);
}

/* 0E:96F1 (handler, a piece of the effect): lives $0E steps (freed after),
 * its palette flickering ($22 ^ $0E00); at its counter's 4 (it counts down
 * from 5) it spreads: a new piece left / right ($0A bit 0, random bit $20)
 * or up ($0A bit 1, random bit $10) or ahead, tiles $0130 / $0131, living
 * as long as it has left; sometimes (random & 7 = 2, the first this step)
 * once more, from the new piece (X is left on it, as in the original) */
void kaw_spread(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x59, o);
  uint16_t life = (uint16_t)(obj_get(s, o, OBJ_MOVE) - 1);   /* (its $0E: the steps it lives) */
  obj_set(s, o, OBJ_MOVE, life);
  if (life & 0x8000) goto free_it;
  dp_set(s, 0x4B, 0);
  obj_set(s, o, OBJ_ATTR, obj_get(s, o, OBJ_ATTR) ^ 0x0E00);   /* (eor #$0600 ; eor #$0800) */
  uint16_t t = (uint16_t)(obj_get(s, o, OBJ_COUNTER) - 1);
  if (t & 0x8000) goto free_it;
  obj_set(s, o, OBJ_COUNTER, t);
  if (t != 0x0004) goto next;
  for (uint16_t cur = o;;) {                                  /* 0E:972C (cur: X, the newest piece) */
    bool side = false, up = false;
    rnd(s);
    if (!(obj_get(s, cur, OBJ_GOAL_X) & 0x0001)) side = dp_get(s, 0xB0) & 0x0020;
    if (!side) {
      rnd(s);
      if (!(obj_get(s, cur, OBJ_GOAL_X) & 0x0002)) up = dp_get(s, 0xB0) & 0x0010;
    }
    uint16_t dx, tile, attr;
    bool facing = obj_get(s, cur, OBJ_ATTR) & 0x4000;
    if (side) {                                               /* 9760 */
      obj_set(s, cur, OBJ_GOAL_X, obj_get(s, cur, OBJ_GOAL_X) | 0x0001);
      dx = (obj_get(s, cur, OBJ_TILE) == 0x0131 || facing) ? 0xFFF8 : 0x0000;
      tile = 0x0130; attr = 0x6600;
    } else if (up) {                                          /* 9790 */
      obj_set(s, cur, OBJ_GOAL_X, obj_get(s, cur, OBJ_GOAL_X) | 0x0002);
      dx = (facing || obj_get(s, cur, OBJ_TILE) == 0x0131) ? 0x0000 : 0x0008;
      tile = 0x0130; attr = 0x2600;
    } else {                                                  /* 97C0 */
      dx = (obj_get(s, cur, OBJ_TILE) == 0x0130 && !facing) ? 0x0008 : 0x0000;
      tile = 0x0131; attr = 0x2600;
    }
    dp_set(s, 0x0A, dx);
    dp_set(s, 0x0C, 0x0008);
    dp_set(s, 0x0E, tile);
    dp_set(s, 0x49, attr);
    dp_set(s, 0x2F, obj_get(s, cur, OBJ_MOVE));               /* 97E6 */
    s->cpu.x = 0x0784;
    nat_call_near(s, CODE_SPAWN & 0xFFFF);
    uint16_t n = s->cpu.x;
    if (n == 0xFFFF) break;
    dp_set(s, 0x45, n);
    uint16_t me = dp_get(s, 0x59);
    obj_set(s, n, OBJ_X, (uint16_t)(obj_get(s, me, OBJ_X) + dp_get(s, 0x0A)));
    obj_set(s, n, OBJ_MOVE, dp_get(s, 0x2F));
    obj_set(s, n, OBJ_Y, (uint16_t)(obj_get(s, me, OBJ_Y) + dp_get(s, 0x0C)));
    obj_set(s, n, OBJ_GOAL_X, 0);
    obj_set(s, n, OBJ_COUNTER, 0x0005);
    obj_set(s, n, OBJ_TILE, dp_get(s, 0x0E));
    obj_set(s, n, OBJ_ATTR, dp_get(s, 0x49));
    dp_set(s, 0x4B, (uint16_t)(dp_get(s, 0x4B) + 1));
    cur = n;
    if ((rnd(s) & 0x0007) != 0x0002 || dp_get(s, 0x4B) != 0x0001) break;
  }
next:
  jump_to(s, 0x0E877D);
  return;
free_it:
  s->cpu.y = rd7e(s, 0x0114);
  call(s, 0x8FF9, o);
  jump_to(s, 0x0E877D);
}

/* ---- class 0: a bomb ---- */

/* 0E:86EF (class 0's box 1): a walking unit (0E:A1F0), not leaving: it drops
 * a bomb (template $0204) at its x + 4 (to the 8 below), leaves the troop
 * and goes in; dp $F8 bit 15. X = the bomb after */
void kaw_drop_bomb(Snes *s) {
  uint16_t me = s->cpu.x, t = obj_get(s, me, OBJ_TARGET), h;
  cmp_with(s, t, 0x8000);
  if (t == 0x8000 || field_and(s, OBJ_MOVE, 0x0080)) { nat_rts(s); return; }
  cmp_with(s, h = obj_get(s, me, OBJ_HANDLER), 0xA1F0);
  if (h != 0xA1F0) { nat_rts(s); return; }
  uint16_t b = spawn(s, 0x0204);
  if (b == 0xFFFF) { nat_rts(s); return; }
  dp_set(s, 0x45, b);
  me = x_set(s, dp_get(s, 0x59));
  obj_set(s, me, OBJ_TARGET, 0x8000);
  obj_set(s, me, OBJ_MOVE, (obj_get(s, me, OBJ_MOVE) & 0xFFFD) | 0x0080);
  obj_and(s, me, OBJ_TILE, 0xFFDF);
  a_set(s, dp_get(s, 0xE6));
  nat_call_near(s, 0xD542);
  nat_call_near(s, 0xA4F6);                                   /* (X = dp $59) */
  dp_set(s, 0xF8, a_set(s, dp_get(s, 0xF8) | 0x8000));
  uint16_t x = nat_adc16(s, obj_get(s, s->cpu.x, OBJ_X), 0x0004, false);
  b = dp_get(s, 0x45);
  obj_set(s, b, OBJ_X, x);
  obj_set(s, b, OBJ_Y, obj_get(s, dp_get(s, 0x59), OBJ_Y));
  x = nat_adc16(s, obj_get(s, b, OBJ_X), 0x0004, false);     /* (C, V of this adc) */
  obj_set(s, b, OBJ_X, a_set(s, x & 0xFFF8));
  s->cpu.x = b;
  nat_rts(s);
}

/* 0E:8EDF (jsr): a piece of debris (0E:8F74 with template $0604) at X's place */
void kaw_debris(Snes *s) {
  uint16_t o = s->cpu.x;
  dp_set(s, 0x0A, obj_get(s, o, OBJ_X));
  dp_set(s, 0x0C, obj_get(s, o, OBJ_Y));
  a_set(s, 0x0604);
  nat_call_near(s, 0x8F74);
  x_set(s, o);
  nat_rts(s);
}

/* 0E:8797 (handler, a bomb): its counter starts at $1E: then a fuse spark
 * (0E:B92A at x + 3); while it counts down it must have ground under it
 * (01:FEF2, attribute & 5); at the end, or with nothing under it, it bursts:
 * a sound ($9C), five pieces of debris (0E:8EDF), handler 0E:8CBA */
void kaw_bomb(Snes *s) {
  uint16_t o = s->cpu.x, c = obj_get(s, o, OBJ_COUNTER);
  if (c == 0x001E) {                                          /* the fuse spark */
    obj_set(s, o, OBJ_COUNTER, (uint16_t)(c - 1));
    dp_set(s, 0x08, (uint16_t)(obj_get(s, o, OBJ_X) + 3));
    dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
    dp_set(s, 0x0C, 0);
    dp_set(s, 0x0E, 0);
    call(s, 0xB92A, o);
    jump_to(s, 0x0E877D);
    return;
  }
  uint16_t t = (uint16_t)(c - 1);
  if (!(t & 0x8000)) {
    obj_set(s, o, OBJ_COUNTER, t);
    s->cpu.x = o;
    nat_call_long(s, 0x01FEF2);                               /* Y = the map address under it (keeps X) */
    if (attr_of(s, at7e(s, 0x0200u + s->cpu.y)) & 0x0005) { jump_to(s, 0x0E877D); return; }
  }
  s->cpu.a = 0x009C;                                          /* it bursts */
  call(s, 0xC005, o);
  for (int i = 0; i < 5; i++) call(s, 0x8EDF, o);             /* debris */
  obj_set(s, o, OBJ_HANDLER, 0x8CBA);
  jump_to(s, 0x0E877D);
}

/* ---- spells (classes 5 and 6): each box casts a spell from the stock ---- */

/* 0E:9550 (jsr, X = the caster): it starts casting: a sparkle unless "off"
 * ($12 bit 0: 0D:EF17), 0E:B286, $3C steps (handler 0E:957B), $0E bit 11,
 * $12 bit 13 */
void kaw_cast_start(Snes *s) {
  uint16_t o = s->cpu.x;
  if (!field_and(s, OBJ_STATE, 0x0001)) { nat_call_long(s, 0x0DEF17); x_set(s, o); }
  nat_call_near(s, 0xB286);
  s->cpu.x = o;
  obj_set(s, o, OBJ_COUNTER, 0x003C);
  obj_or(s, o, OBJ_MOVE, 0x0800);
  obj_or(s, o, OBJ_STATE, 0x2000);
  obj_set(s, o, OBJ_HANDLER, a_set(s, 0x957B));
  nat_rts(s);
}

/* 0E:9A66 (jsr, X = the caster, dp $08 = the spell, 0-18): with room for
 * objects (dp $5D < $A2), one of that spell in stock (7F:FF21 + spell) and
 * the caster not leaving: it leaves ($08 = $8000), the stock goes down
 * (the status bar redrawn when it's out: dp $21 = 2), it starts casting
 * (0E:9550), and the spell's routine (00:8732 + spell) runs, returning to
 * the box's caller */
void kaw_cast(Snes *s) {
  uint16_t me = s->cpu.x;
  dp_set(s, 0x59, me);
  uint16_t n = dp_get(s, 0x5D);
  cmp_with(s, n, 0x00A2);
  if (n >= 0x00A2) { nat_rts(s); return; }                    /* no room for objects */
  s->cpu.y = db_get(s, 0x0114);
  uint16_t sp = x_set(s, dp_get(s, 0x08));
  dp_set(s, 0x45, sp);
  uint32_t stock = 0x7E0000u + W_SPELLS;
  if (!a_set(s, long_get(s, stock, sp))) { nat_rts(s); return; }   /* none in stock */
  me = x_set(s, dp_get(s, 0x59));
  uint16_t t = obj_get(s, me, OBJ_TARGET);
  cmp_with(s, t, 0x8000);
  if (t == 0x8000) { nat_rts(s); return; }                    /* leaving */
  obj_set(s, me, OBJ_TARGET, 0x8000);
  sp = dp_get(s, 0x45);
  uint16_t left = (uint16_t)(long_get(s, stock, sp) - 1);
  if (!left) {                                                /* the last one: the status bar redrawn */
    dp_set(s, 0x21, 0x0002);
    left = (uint16_t)(long_get(s, stock, sp) - 1);
  }
  nat_w16(s, (stock + sp) & 0xFFFFFF, left);
  me = dp_get(s, 0x59);
  call(s, 0x9550, me);
  uint16_t to = dbx_get(s, 0x8732, x_set(s, dp_get(s, 0x45)));
  dp_set(s, 0xE0, to);
  s->cpu.a = to;
  x_set(s, dp_get(s, 0x59));
  s->cpu.pc = to;                                             /* jmp ($00e0) */
}

/* the boxes: dp $08 = the spell (class 5's first also dp $0E = 1) */
static void cast_box(Snes *s, uint16_t spell, bool e) {
  if (e) dp_set(s, 0x0E, 0x0001);
  dp_set(s, 0x08, a_set(s, spell));
  nat_call_near(s, 0x9A66);
  nat_rts(s);
}
void kaw_cast_0(Snes *s) { cast_box(s, 0x0000, true); }     /* 0E:9940 */
void kaw_cast_2(Snes *s) { cast_box(s, 0x0002, false); }    /* 0E:9AD2 */
void kaw_cast_4(Snes *s) { cast_box(s, 0x0004, false); }    /* 0E:9ABB */
void kaw_cast_10(Snes *s) { cast_box(s, 0x000A, false); }   /* 0E:9C16 */
void kaw_cast_12(Snes *s) { cast_box(s, 0x000C, false); }   /* 0E:9980 */
void kaw_cast_14(Snes *s) { cast_box(s, 0x000E, false); }   /* 0E:9894 */
void kaw_cast_16(Snes *s) { cast_box(s, 0x0010, false); }   /* 0E:990C */
void kaw_cast_18(Snes *s) { cast_box(s, 0x0012, false); }   /* 0E:98E6 */

/* 0E:989D (a spell's routine, from 00:8732): a shot (template $13B8) from
 * the leader, 14 pixels ahead facing right (6 behind facing left, as it
 * reads) and 4 down, flying at 4 / -4 pixels a frame */
void kaw_spell_shot(Snes *s) {
  uint16_t me = x_set(s, dp_get(s, DP_LEADER));
  dp_set(s, 0x0A, nat_adc16(s, obj_get(s, me, OBJ_Y), 0x0004, false));
  if (field_and(s, OBJ_ATTR, 0x4000)) {                       /* facing right */
    dp_set(s, 0x08, nat_adc16(s, obj_get(s, me, OBJ_X), 0x000E, false));
    dp_set(s, 0x45, 0x0004);
  } else {
    dp_set(s, 0x08, nat_adc16(s, obj_get(s, me, OBJ_X), (uint16_t)~0x0006, true));
    dp_set(s, 0x45, 0xFFFC);
  }
  uint16_t o = spawn(s, 0x13B8);
  if (o != 0xFFFF) {
    obj_set(s, o, OBJ_X, dp_get(s, 0x08));
    obj_set(s, o, OBJ_Y, dp_get(s, 0x0A));
    obj_set(s, o, OBJ_VY, 0);
    obj_set(s, o, OBJ_VY_FRAC, 0);
    obj_set(s, o, OBJ_VX, a_set(s, dp_get(s, 0x45)));
  }
  nat_rts(s);
}

/* 0E:9915 (spell 16's routine, from 00:8732; X = the caster): an object
 * (template $0544) above the caster: its x, 120 pixels higher (y 8 when
 * that's above the top). X = the caster after. */
void kaw_spell_above(Snes *s) {
  dp_set(s, 0x59, s->cpu.x);
  uint16_t o = spawn(s, 0x0544);
  if (o != 0xFFFF) {
    dp_set(s, 0x45, o);
    uint16_t me = dp_get(s, 0x59);
    obj_set(s, o, OBJ_X, obj_get(s, me, OBJ_X));
    uint16_t y = nat_adc16(s, obj_get(s, me, OBJ_Y), (uint16_t)~0x0078, true);   /* (C, V of this sbc) */
    obj_set(s, o, OBJ_Y, s->cpu.a = (y & 0x8000) ? 0x0008 : y);
  }
  x_set(s, dp_get(s, 0x59));
  nat_rts(s);
}

/* 0E:9AE9 (jsr, from the spells' routines, dp $0E = the side, dp $45 =
 * the effect's index in 00:8746): the units on screen get an effect. Used
 * by 0E:9ADB (spell 2's routine, from 0E:9A66's jmp ($00e0)), which
 * strengthens the player's units on screen: 0E:9AE9 with dp $0E = 0 (the side: W $07A3; the
 * player's units have state bit 0 clear, enemies set) and dp $45 = 2: every
 * object from the last in the list (dp $5F) down to the second, of kind 1 (a
 * unit), on that side (state bit 0), with a type (not $FFFF), within 2
 * pixels left / 254 right of the camera's x and above its y + $AA (dp $51
 * counts the ones left of it), gets 0E:9B71 (00:8746 + 2): state bit 1 and
 * $3C's timer = 600 steps, during which 0E:9BB9 (combat.c) flashes it and
 * sets its $3A to twice its type's + 2 (7E:F318). Spell 4 (0E:9AC4, effect
 * 9B5B, original) is the same with state bit 2 for 1200 steps: no damage
 * taken (0E:C271, 0E:C7E7) and health kept at half its type's full at least. */
static void spell_effect_strength(Snes *s) {                  /* 0E:9B71 */
  uint16_t o = x_set(s, dp_get(s, 0x0A));
  obj_or(s, o, OBJ_STATE, 0x0002);
  obj_set(s, o, OBJ_LAYER, a_set(s, (obj_get(s, o, OBJ_LAYER) & 0x0001) | 0x04B0));
}
/* 0E:995C (spell 0's effect): full health (7E:F2F0 by its type), state bit
 * 2 (no damage) for 4 steps */
static void spell_effect_heal(Snes *s) {
  uint16_t o = s->cpu.x = dp_get(s, 0x0A);
  obj_set(s, o, OBJ_COUNTDOWN, long_get(s, 0x7EF2F0, obj_get(s, o, OBJ_UNIT) & 0x00FF));
  obj_or(s, o, OBJ_STATE, 0x0004);
  obj_set(s, o, OBJ_LAYER, a_set(s, (obj_get(s, o, OBJ_LAYER) & 0x0001) | 0x0008));
}
static bool spell_target(Snes *s, uint16_t o) {               /* the tests, with their flags */
  uint16_t v = obj_get(s, o, OBJ_KIND);
  cmp_with(s, v, 0x0001);
  if (v != 0x0001) return false;                              /* not a unit */
  uint16_t side = db_get(s, 0x07A3);
  cmp_with(s, v = obj_get(s, o, OBJ_STATE) & 0x0001, side);
  if (v != side) return false;
  cmp_with(s, v = obj_get(s, o, OBJ_UNIT), 0xFFFF);
  if (v == 0xFFFF) return false;                              /* no type */
  v = s->cpu.a = nat_adc16(s, obj_get(s, o, OBJ_X), (uint16_t)~dp_get(s, DP_CAMERA_X), true);
  if (v & 0x8000) {                                           /* left of the camera */
    dp_set(s, 0x51, (uint16_t)(dp_get(s, 0x51) + 1));
    cmp_flags(s, v, 0xFFFE);
    if (v < 0xFFFE) return false;
  } else {
    cmp_flags(s, v, 0x00FE);
    if (v >= 0x00FE) return false;
  }
  v = s->cpu.a = nat_adc16(s, obj_get(s, o, OBJ_Y), (uint16_t)~dp_get(s, DP_CAMERA_Y), false);
  cmp_flags(s, v, 0x00AA);
  return v < 0x00AA;
}
static void spell_units(Snes *s, void (*effect)(Snes *)) {
  db_set(s, 0x07A3, a_set(s, dp_get(s, 0x0E)));             /* 9AE9 */
  uint16_t y = (uint16_t)(dp_get(s, 0x5F) - 2);
  do {
    db_set(s, 0x0114, s->cpu.y = y);                          /* 9AF2 */
    uint16_t o = x_set(s, dbx_get(s, 0x0665, y));
    dp_set(s, 0x59, o);
    if (spell_target(s, o)) {
      dp_set(s, 0x0A, o);
      s->cpu.a = dbx_get(s, 0x8746, x_set(s, dp_get(s, 0x45)));
      dp_set(s, 0xE0, s->cpu.a);
      x_set(s, dp_get(s, 0x59));
      effect(s);                                              /* (jmp ($00e0), back at 9B52) */
    }
    y = (uint16_t)(y - 2);                                    /* 9B52 */
  } while (y);
  s->cpu.y = 0;
  nat_nz16(s, 0);
}

/* 0E:9B5B (spell 4's effect): state bit 2 (no damage, health kept at half
 * at least: combat.c's 0E:9B87) for 1200 steps */
static void spell_effect_protect(Snes *s) {
  uint16_t o = x_set(s, dp_get(s, 0x0A));
  obj_or(s, o, OBJ_STATE, 0x0004);
  obj_set(s, o, OBJ_LAYER, a_set(s, (obj_get(s, o, OBJ_LAYER) & 0x0001) | 0x0960));
}
/* 0E:98FD (spell 18's effect): the unit dies (0E:9D32, with 7F:6709 =
 * $9E14) */
static void spell_effect_kill(Snes *s) {
  s->cpu.x = dp_get(s, 0x0A);
  nat_w16(s, 0x7F6709, a_set(s, 0x9E14));
  nat_call_near(s, 0x9D32);
}
/* 0E:9997 (spell 12's effect): a unit with a collision type loses half its
 * health and one more (it dies, 0E:9D32, if that leaves less than 0) and
 * stops: horizontal movement off (bit 1 of $0E), waiting (bit 5 of $10), no
 * secondary handler (0E:877D), $2A = 0 */
static void spell_effect_halve(Snes *s) {
  uint16_t o = x_set(s, dp_get(s, 0x0A));
  if (!a_set(s, obj_get(s, o, OBJ_COLLIDE))) return;
  uint16_t h = obj_get(s, o, OBJ_COUNTDOWN);
  nat_setp(s, FLAG_C, h & 1);                                 /* (lsr ; dec) */
  h = a_set(s, (uint16_t)((h >> 1) - 1));
  if (h & 0x8000) { nat_call_near(s, 0x9D32); return; }
  obj_set(s, o, OBJ_COUNTDOWN, h);
  obj_or(s, o, OBJ_MOVE, 0x0002);
  obj_or(s, o, OBJ_TILE, 0x0020);
  obj_set(s, o, OBJ_HANDLER2, a_set(s, 0x877D));
  obj_set(s, o, OBJ_ANIM_STEP, 0);
}
/* the spells' routines that run 0E:9AE9: the side (dp $0E), the effect's
 * index (dp $45); `call` = the routine's jsr $9ae9, where a table that isn't
 * the ROM's hands over */
static void spell_run(Snes *s, uint16_t side, uint16_t idx, uint16_t want, uint32_t call,
                      void (*effect)(Snes *)) {
  dp_set(s, 0x0E, a_set(s, side));
  dp_set(s, 0x45, a_set(s, idx));
  if (dbx_get(s, 0x8746, idx) != want) { jump_to(s, call); return; }
  spell_units(s, effect);
  nat_rts(s);
}
/* 0E:9AC4 (spell 4's routine): protect the player's units on screen */
void kaw_spell_protect(Snes *s) { spell_run(s, 0, 0, 0x9B5B, 0x0E9ACE, spell_effect_protect); }
/* 0E:98EF (spell 18's routine): kill the enemies on screen */
void kaw_spell_kill(Snes *s) { spell_run(s, 1, 4, 0x98FD, 0x0E98F9, spell_effect_kill); }
/* 0E:9989 (spell 12's routine): halve the enemies on screen's health */
void kaw_spell_halve(Snes *s) { spell_run(s, 1, 8, 0x9997, 0x0E9993, spell_effect_halve); }

/* 0E:994E (spell 0's routine): heal the player's units on screen (0E:9AE9,
 * dp $0E = 0, dp $45 = 6: effect 0E:995C) */
void kaw_spell_heal(Snes *s) { spell_run(s, 0, 6, 0x995C, 0x0E9958, spell_effect_heal); }
/* 0E:9ADB (spell 2's routine): strengthen the player's units on screen */
void kaw_spell_strength(Snes *s) { spell_run(s, 0, 2, 0x9B71, 0x0E9AE5, spell_effect_strength); }

/* 0E:9C1F (spell 10's routine, from 0E:9A66's jmp ($00e0), X = the
 * caster): an object from template $00C4 (0E:BD56) at the caster's x - 125,
 * y - 100 (at least 0); its handler is 0E:9C48 (below) */
void kaw_spell_cloud(Snes *s) {
  uint16_t me = s->cpu.x;
  dp_set(s, 0x08, obj_get(s, me, OBJ_X));
  dp_set(s, 0x0A, a_set(s, obj_get(s, me, OBJ_Y)));
  uint16_t o = spawn(s, 0x00C4);
  if (o != 0xFFFF) {
    obj_set(s, o, OBJ_X, nat_adc16(s, dp_get(s, 0x08), (uint16_t)~0x007D, true));
    uint16_t y = nat_adc16(s, dp_get(s, 0x0A), (uint16_t)~0x0064, true);
    obj_set(s, o, OBJ_Y, (y & 0x8000) ? a_set(s, 0) : (s->cpu.a = y));
  }
  nat_rts(s);
}

/* 0E:9C48 (the handler of spell 10's object, X = it): $1E counts down, at
 * below 0 the object goes (0E:8FF9); meanwhile one frame in 16 (random & 15
 * = 5) an object from template $0744 at its x + random 0-255 (+ carry) - 16,
 * same y, its x speed's fraction $2710. Ends at 0E:877D. */
void kaw_spell_cloud_step(Snes *s) {
  uint16_t o = s->cpu.x;
  if (timer_down(s, o) & 0x8000) nat_call_near(s, 0x8FF9);    /* gone (X = it, Y as entered) */
  else if ((rnd(s) & 0x000F) == 0x0005) {
    dp_set(s, 0x0C, rnd(s) & 0x00FF);
    uint16_t carry = s->cpu.p & FLAG_C;                       /* (the adc has no clc: the random routine's carry) */
    dp_set(s, 0x08, (uint16_t)(obj_get(s, o, OBJ_X) + dp_get(s, 0x0C) + carry));
    dp_set(s, 0x0A, obj_get(s, o, OBJ_Y));
    s->cpu.x = 0x0744;
    nat_call_near(s, 0xBD56);
    uint16_t n = s->cpu.x;
    if (n != 0xFFFF) {
      obj_set(s, n, OBJ_X, (uint16_t)(dp_get(s, 0x08) - 0x10));
      obj_set(s, n, OBJ_Y, dp_get(s, 0x0A));
      obj_set(s, n, OBJ_VX_FRAC, 0x2710);
    }
  }
  jump_to(s, 0x0E877D);
}

/* the caster's states after a spell (state handlers, X = the caster; set by
 * kaw_cast_start). 0E:957B: $1E counts down (from $3C); then it's put back
 * at the tent, dp $E6 / $E8 (0E:B286 drops it there), $2E = $0E8B, $32 = $20, for $1E =
 * $1E frames (0E:95B6), then $2E = 0 for $32 frames (0E:95CF), then it
 * walks again (0E:A1F0, target $8000). An enemy caster (state bit 0) would
 * be freed instead (0E:958B, never seen in play, forced). */
void kaw_cast_after(Snes *s) {
  uint16_t o = s->cpu.x;
  if (timer_down(s, o) & 0x8000) {
    if (obj_get(s, o, OBJ_STATE) & 0x0001) {                  /* 958B: an enemy's, freed */
      s->cpu.y = rd7e(s, 0x0114);
      call(s, 0x8FF9, o);
      jump_to(s, 0x0E877D);
      return;
    }
    obj_set(s, o, OBJ_PARTS, 0x0E8B);                         /* 9594 */
    obj_set(s, o, OBJ_DRAW, 0x0020);
    obj_set(s, o, OBJ_HANDLER, 0x95B6);
    obj_set(s, o, OBJ_COUNTER, 0x001E);
    obj_set(s, o, OBJ_X, dp_get(s, 0xE6));
    obj_set(s, o, OBJ_Y, dp_get(s, 0xE8));
    call(s, 0xB286, o);
  }
  jump_to(s, 0x0E877D);
}
void kaw_cast_appear(Snes *s) {                              /* 0E:95B6 */
  uint16_t o = s->cpu.x;
  if (timer_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_PARTS, 0);
    obj_set(s, o, OBJ_COUNTER, 0x0032);
    obj_set(s, o, OBJ_HANDLER, 0x95CF);
  }
  jump_to(s, 0x0E877D);
}
void kaw_cast_resume(Snes *s) {                              /* 0E:95CF */
  uint16_t o = s->cpu.x;
  if (timer_down(s, o) & 0x8000) {
    obj_set(s, o, OBJ_TARGET, 0x8000);
    obj_set(s, o, OBJ_HANDLER, 0xA1F0);
  }
  jump_to(s, 0x0E877D);
}

/* 0E:D4E4 (an action in every class's table at 00:8694, X = the unit; also
 * from 0E:DEA0): back to the tent (home.c). B held (dp $F8 bit 15). A unit
 * being made (handler 0E:87F5) just gets $0E bit 7 and no target; one with
 * no target ($FFFF) or $8000 is left as it is; otherwise its target and
 * secondary handler go, $0A / $0C / $2E / $32 cleared, walking ($0E bit 1,
 * $10 bit 5 cleared, $0E bit 7 set), facing and heading for dp $E6's x
 * (the tent; x speed $91D5 right, -1 + $6E2B left, fractions), $1E = $7F.
 * A builder on the ram (secondary handler 0E:DD7D / DE40): its troop's ram
 * units go in (0E:D56E, kaw_ram_troop_home). */
void kaw_action_home(Snes *s) {
  uint16_t o = s->cpu.x, v;
  dp_set(s, DP_JOY_HELD, a_set(s, dp_get(s, DP_JOY_HELD) | 0x8000));
  cmp_with(s, v = obj_get(s, o, OBJ_HANDLER), 0x87F5);
  if (v == 0x87F5) {                                          /* being made */
    obj_or(s, o, OBJ_MOVE, 0x0080);
    obj_set(s, o, OBJ_TARGET, a_set(s, 0xFFFF));
    nat_rts(s);
    return;
  }
  cmp_with(s, v = obj_get(s, o, OBJ_TARGET), 0xFFFF);        /* D4FF */
  if (v == 0xFFFF) { nat_rts(s); return; }
  cmp_flags(s, v, 0x8000);
  if (v == 0x8000) { nat_rts(s); return; }
  cmp_with(s, v = obj_get(s, o, OBJ_HANDLER2), 0xDD7D);
  if (v != 0xDD7D) cmp_flags(s, v, 0xDE40);
  if (v == 0xDD7D || v == 0xDE40) { jump_to(s, 0x0ED56E); return; }   /* on the ram */
  obj_set(s, o, OBJ_TARGET, 0xFFFF);
  obj_set(s, o, OBJ_HANDLER2, 0x877D);
  obj_set(s, o, OBJ_GOAL_X, 0);
  obj_set(s, o, OBJ_GOAL_Y, 0);
  obj_set(s, o, OBJ_PARTS, 0);
  obj_set(s, o, OBJ_DRAW, 0);
  obj_set(s, o, OBJ_MOVE, (obj_get(s, o, OBJ_MOVE) & 0xFFFD) | 0x0080);
  obj_and(s, o, OBJ_TILE, 0xFFDF);
  uint16_t home = dp_get(s, 0xE6);                            /* D540 */
  cmp_flags(s, home, obj_get(s, o, OBJ_X));
  if (home < obj_get(s, o, OBJ_X)) {                          /* left */
    obj_and(s, o, OBJ_ATTR, 0xBFFF);
    obj_set(s, o, OBJ_VX_FRAC, 0x6E2B);
    obj_set(s, o, OBJ_VX, 0xFFFF);
  } else {
    obj_or(s, o, OBJ_ATTR, 0x4000);
    obj_set(s, o, OBJ_VX_FRAC, 0x91D5);
    obj_set(s, o, OBJ_VX, 0);
  }
  obj_set(s, o, OBJ_COUNTER, a_set(s, 0x007F));
  nat_rts(s);
}
