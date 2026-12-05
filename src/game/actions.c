/*
 * The units' actions (the status bar's boxes): the dispatch and the
 * builders' five actions, translated (docs/TRANSLATION.md). Literal first:
 * same memory, same final registers; names from kaw_mem.h. The handlers
 * (the object loop's, ending at 0E:877D / 8778) are plain C since: A, X, Y
 * and the flags are dead where they end (see "clean C" below).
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

/* ---- the dispatch (literal; Regs mirror the registers, op_* the flags) ---- */

#define LDA_F(off) op_lda(&r, rd_f(&r, r.x, (off)))
#define STA_F(off) wr_f(&r, r.x, (off), r.a)
#define STZ_F(off) wr_f(&r, r.x, (off), 0)
#define LDA_DP(off) op_lda(&r, rd_dp(&r, (off)))

/* the action's address for class*16 + 2*index (00:8694 through DB) */
static uint16_t action_entry(Regs *r, uint16_t index) {
  op_lda(r, rd_abs(r, W_TROOP_CLASS, r->y));                       /* lda $0721,y */
  for (int i = 0; i < 4; i++) op_asl(r);
  op_clc(r);
  op_adc(r, index);
  op_adc(r, index);
  op_tay(r);
  r->s->mdr = (uint8_t)(W_ACTION_TABLE >> 8);              /* (an index past the table reads open bus: */
  op_lda(r, rd_abs(r, (W_ACTION_TABLE & 0xFFFF), r->y));   /* the operand's high byte; seen when forced) lda $8694,y */
  wr_dp(r, 0xE0, r->a);                                     /* sta $e0 */
  wr_dp(r, 0x59, r->x);                                     /* stx $59 */
  return r->a;                                              /* jmp ($00e0) */
}

/* 0E:930F (jsr from 0E:9302, X = the leader): the status bar's box (DB
 * $011A) run as the troop's class's action; it returns to 9302's rtl */
void kaw_box_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  uint16_t to = action_entry(&r, rd_abs(&r, W_BOX, 0));
  regs_leave(&r);
  s->cpu.pc = to;
}

/* 0E:932E (jsl; jsr $9332 ; rtl, X = a troop's head, 04:C564): the
 * troop's chosen action (07:19), unless none (0) or busy ($80), run as
 * the class's action; it returns to the rtl at 9331 */
void kaw_troop_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, rd_abs(&r, W_TROOP_ACTION, r.y));
  if (r.a == 0) { regs_leave(&r); nat_rtl(s); return; }
  op_cmp(&r, ACTION_BUSY);
  if (f_z(&r)) { regs_leave(&r); nat_rtl(s); return; }
  wr_dp(&r, 0x08, r.a);
  uint16_t to = action_entry(&r, rd_dp(&r, 0x08));
  regs_leave(&r);
  nat_push8(s, 0x93); nat_push8(s, 0x30);                   /* (jsr $9332's return: 9330 + 1 = the rtl) */
  s->cpu.pc = to;
}

/* ---- the troop: its units (07:39, from 07:31[g]) ---- */

/* 0E:D5AC body: A = the unit at dp $08 (0, 2 ... $0A) of X's troop, Y its index */
static void troop_unit(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, rd_dp(r, 0x08));
  op_clc(r);
  op_adc(r, rd_abs(r, W_TROOP_BASE, r->y));
  op_tay(r);
  op_lda(r, rd_abs(r, W_UNIT_GROUPS, r->y));
}
void kaw_troop_unit(Snes *s) { Regs r = regs_enter(s); troop_unit(&r); regs_leave(&r); nat_rts(s); }
/* 0E:D5BD (jsr): 0D:F7A6 (a catapult's start) from bank 0E */
void kaw_catapult_start_near(Snes *s) { Regs r = regs_enter(s); jsl_keep(&r, 0x0DF7A6); regs_leave(&r); nat_rts(s); }

/* 0E:D59F body: the troop's action back to none */
static void action_clear(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, 0);
  wr_abs(r, W_TROOP_ACTION, r->y, 0);
}
void kaw_action_clear_rts(Snes *s) { Regs r = regs_enter(s); action_clear(&r); regs_leave(&r); nat_rts(s); }
void kaw_action_clear_rtl(Snes *s) { Regs r = regs_enter(s); action_clear(&r); regs_leave(&r); nat_rtl(s); }

/* the loops over the troop's 6 places (dp $08 = 0, 2 ... $0A); each
 * keeps X and Y (phx / phy ... ply / plx: N, Z from X) */
static bool next_place(Regs *r) {                            /* inc $08 ; inc $08 ; lda $08 ; cmp #$000c ; bne */
  op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);
  op_lda(r, rd_dp(r, 0x08));
  op_cmp(r, 0x000C);
  return !f_z(r);
}
static void restore_xy(Regs *r, uint16_t x, uint16_t y) { op_ldy(r, y); op_ldx(r, x); }

/* 0E:A4F6 (jsr, a builder leaving its troop): when the object in dp $59
 * isn't the one in any of its troop's 6 places, a new leader is picked
 * (04:D255); X = dp $59 */
void kaw_leave_troop(Snes *s) {
  Regs r = regs_enter(s);
  wr_dp(&r, 0x08, 0);
  for (;;) {
    troop_unit(&r);
    if (!f_n(&r)) {
      op_tax(&r);
      LDA_F(0x08); op_cmp(&r, rd_dp(&r, 0x59));
      if (f_z(&r)) break;
    }
    if (!next_place(&r)) { jsl_keep(&r, 0x04D255); break; }
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  regs_leave(&r); nat_rts(s);
}

/* 0E:E16B (jsl): builders in X's troop that can work: not working a
 * catapult (handler2 0E:D6C7), not leaving ($08 = $8000); A = how many */
void kaw_troop_workers(Snes *s) {
  Regs r = regs_enter(s);
  uint16_t x0 = r.x, y0 = r.y;
  wr_dp(&r, 0x0C, 0); wr_dp(&r, 0x08, 0);
  do {
    troop_unit(&r);
    if (f_n(&r)) continue;
    op_tax(&r);
    LDA_F(OBJ_HANDLER2); op_cmp(&r, H2_CATAPULT_WORKER);
    if (f_z(&r)) continue;
    LDA_F(OBJ_TARGET); op_cmp(&r, 0x8000);
    if (f_z(&r)) continue;
    op_inc_dp(&r, 0x0C);
  } while (next_place(&r));
  restore_xy(&r, x0, y0);
  LDA_DP(0x0C);
  regs_leave(&r);
  nat_rtl(s);
}

/* 0E:E19B body: units of X's troop at dp $45 / $47, not leaving (A = how
 * many); dp $0E goes down by one for each catapult worker met */
static void troop_gathered(Regs *r) {
  uint16_t x0 = r->x, y0 = r->y;
  wr_dp(r, 0x0C, 0); wr_dp(r, 0x08, 0);
  do {
    troop_unit(r);
    if (f_n(r)) continue;
    op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_HANDLER2)); op_cmp(r, H2_CATAPULT_WORKER);
    if (f_z(r)) { uint16_t v = (uint16_t)(rd_dp(r, 0x0E) - 1); wr_dp(r, 0x0E, v); nat_nz16(r->s, v); }   /* dec $0e */
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, rd_dp(r, 0x45));
    if (!f_z(r)) continue;
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_cmp(r, rd_dp(r, 0x47));
    if (!f_z(r)) continue;
    op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, 0x8000);
    if (f_z(r)) continue;
    op_inc_dp(r, 0x0C);
  } while (next_place(r));
  restore_xy(r, x0, y0);
  op_lda(r, rd_dp(r, 0x0C));
}
void kaw_troop_gathered_rts(Snes *s) { Regs r = regs_enter(s); troop_gathered(&r); regs_leave(&r); nat_rts(s); }
void kaw_troop_gathered_rtl(Snes *s) { Regs r = regs_enter(s); troop_gathered(&r); regs_leave(&r); nat_rtl(s); }

/* 0E:E1D9 body: the first 4 units of X's troop at dp $45 / $47 become busy
 * ($0E bit 7: the tent going up takes them) */
static void troop_take(Regs *r) {
  uint16_t x0 = r->x, y0 = r->y;
  wr_dp(r, 0x0C, 0); wr_dp(r, 0x08, 0);
  do {
    troop_unit(r);
    if (f_n(r)) continue;
    op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, rd_dp(r, 0x45));
    if (!f_z(r)) continue;
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_cmp(r, rd_dp(r, 0x47));
    if (!f_z(r)) continue;
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0080); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_inc_dp(r, 0x0C);
    op_lda(r, rd_dp(r, 0x0C)); op_cmp(r, 0x0004);
    if (f_z(r)) break;
  } while (next_place(r));
  restore_xy(r, x0, y0);
}
void kaw_troop_take_rts(Snes *s) { Regs r = regs_enter(s); troop_take(&r); regs_leave(&r); nat_rts(s); }
void kaw_troop_take_rtl(Snes *s) { Regs r = regs_enter(s); troop_take(&r); regs_leave(&r); nat_rtl(s); }

/* 0E:E13C (jsr): the unit of X's troop that follows dp $59 walks on (its
 * $0E bit 1 and $10 bit 5 cleared) */
void kaw_troop_release_follower(Snes *s) {
  Regs r = regs_enter(s);
  uint16_t x0 = r.x, y0 = r.y;
  wr_dp(&r, 0x08, 0);
  do {
    troop_unit(&r);
    if (f_n(&r)) continue;
    op_tax(&r);
    LDA_F(OBJ_TARGET); op_cmp(&r, rd_dp(&r, 0x59));
    if (!f_z(&r)) continue;
    LDA_F(OBJ_MOVE); op_and(&r, 0xFFFD); STA_F(OBJ_MOVE);
    LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
    break;
  } while (next_place(&r));
  restore_xy(&r, x0, y0);
  regs_leave(&r);
  nat_rts(s);
}

/* ---- spawning: 0E:BD56 makes an object from template X (X = it, or $FFFF) ---- */

/* 0E:DA1E / DA24 (jsl): the pole picture (template $13F8) / the tent going
 * up ($1378) at dp $45 / $47 */
static void spawn_at45(Regs *r, uint16_t tmpl) {
  op_ldx(r, tmpl);
  call_near(r, CODE_SPAWN & 0xFFFF);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) return;
  op_lda(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x47)); wr_f(r, r->x, OBJ_Y, r->a);
}
void kaw_spawn_pole(Snes *s) { Regs r = regs_enter(s); spawn_at45(&r, 0x13F8); regs_leave(&r); nat_rtl(s); }
void kaw_spawn_tent(Snes *s) { Regs r = regs_enter(s); spawn_at45(&r, 0x1378); regs_leave(&r); nat_rtl(s); }
/* 04:D5FD (jsl, from a table): the tent going up (0E:DA24) at dp $E6 / $E8 */
void kaw_spawn_tent_here(Snes *s) {
  Regs r = regs_enter(s);
  op_lda(&r, rd_dp(&r, 0xE6)); wr_dp(&r, 0x45, r.a);
  op_lda(&r, rd_dp(&r, 0xE8)); wr_dp(&r, 0x47, r.a);
  jsl_keep(&r, 0x0EDA24);                                  /* (in bank 0E) */
  regs_leave(&r);
  nat_charge(s, 234);                                      /* (its own time: it runs as a level starts) */
  nat_rtl(s);
}

/* 0E:E08E body: a piece of work (template $1278) at dp $08 - 4, $0A + 8,
 * its counter $1E = dp $0C */
static void spawn_piece(Regs *r) {
  op_ldx(r, 0x1278);
  call_near(r, CODE_SPAWN & 0xFFFF);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) return;
  op_lda(r, rd_dp(r, 0x08)); op_sec(r); op_sbc(r, 0x0004); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x0A)); op_clc(r); op_adc(r, 0x0008); wr_f(r, r->x, OBJ_Y, r->a);
  op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_COUNTER, r->a);
}
void kaw_spawn_piece_rts(Snes *s) { Regs r = regs_enter(s); spawn_piece(&r); regs_leave(&r); nat_rts(s); }
void kaw_spawn_piece_rtl(Snes *s) { Regs r = regs_enter(s); spawn_piece(&r); regs_leave(&r); nat_rtl(s); }

/* ---- the builders' actions (bank 0D; jsl, X = the troop's head) ---- */

/* the troop's action set to n (unless it is already) */
static void action_set(Regs *r, uint16_t n) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, rd_abs(r, W_TROOP_ACTION, r->y));
  op_cmp(r, n);
  if (f_z(r)) return;
  op_lda(r, n);
  wr_abs(r, W_TROOP_ACTION, r->y, r->a);
}
static bool test_fails(Regs *r, uint32_t test) { jsl_keep(r, test); op_lda(r, rd_dp(r, 0xE2)); return !f_z(r); }
/* the head halts ($0E = 2, $10 bit 5), its counter $1E back to 0, handler2 h */
static void halt_into(Regs *r, uint16_t move, uint16_t h) {
  op_lda(r, move); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, 0); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, h); wr_f(r, r->x, OBJ_HANDLER2, r->a);
}

/* 0D:F7A6 (catapult, from 0E:D5BD; one try: the action is cleared first):
 * the head not busy, no hazard around it, no wall, ground ahead, 3 workers,
 * not making one already (0E:D639): it halts and waits for the troop
 * (0E:D5C2) */
void kaw_catapult_start(Snes *s) {
  Regs r = regs_enter(s);
  jsl_keep(&r, 0x0ED59B);
  LDA_F(OBJ_MOVE); op_and(&r, 0x0080);
  if (!f_z(&r)) goto end;
  if (test_fails(&r, 0x0BED44) || test_fails(&r, 0x0BEDA5) || test_fails(&r, 0x0BEE43)) goto end;
  jsl_keep(&r, 0x0EE16B);
  op_cmp(&r, 0x0003);
  if (!f_c(&r)) goto end;
  LDA_F(OBJ_HANDLER2); op_cmp(&r, H2_CATAPULT_MAKE);
  if (f_z(&r)) goto end;
  halt_into(&r, 0x0002, H2_CATAPULT_WAIT);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:F8C9 (jsr): a tent pole at dp $45 / $47 (the list 07:AD / 07:BD,
 * 07:CF bytes): A = 1 and 07:CD = its index, else A = 0; X = dp $59 */
void kaw_pole_here(Snes *s) {
  Regs r = regs_enter(s);
  op_ldx(&r, 0);
  op_cmp_v(&r, r.x, rd_abs(&r, W_POLE_SIZE, 0));
  while (!f_z(&r)) {
    op_lda(&r, nat_r16(s, (uint32_t)(W_POLE_X + r.x)));
    op_cmp(&r, rd_dp(&r, 0x45));
    if (f_z(&r)) {
      op_lda(&r, nat_r16(s, (uint32_t)(W_POLE_Y + r.x)));
      op_cmp(&r, rd_dp(&r, 0x47));
      if (f_z(&r)) {
        wr_abs(&r, W_POLE_INDEX, 0, r.x);
        op_ldx(&r, rd_dp(&r, 0x59));
        op_lda(&r, 1);
        regs_leave(&r); nat_rts(s); return;
      }
    }
    op_ldx(&r, (uint16_t)(r.x + 1)); op_ldx(&r, (uint16_t)(r.x + 1));   /* inx ; inx */
    op_cmp_v(&r, r.x, rd_abs(&r, W_POLE_SIZE, 0));
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  op_lda(&r, 0);
  regs_leave(&r); nat_rts(s);
}

/* 0D:F7F0 (tent, from 0E:DA19; held): the head idle, 4 workers; on a pole
 * it halts ($0E = $0882) and waits up to $140 steps for 4 of the troop on
 * it (0E:E197), then the tent goes up there (0E:DA24, handler 0E:DC5C),
 * those 4 taken (0E:E1D5), the pole used up; too long or the troop too
 * small: it walks on */
void kaw_tent_action(Snes *s) {
  Regs r = regs_enter(s);
  action_set(&r, BUILD_TENT);
  LDA_F(OBJ_HANDLER2); op_cmp(&r, H2_NONE);
  if (!f_z(&r)) goto end;
  jsl_keep(&r, 0x0EE16B);
  op_cmp(&r, 0x0004);
  if (!f_c(&r)) goto end;
  LDA_F(OBJ_X); wr_dp(&r, 0x45, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x47, r.a);
  LDA_F(OBJ_MOVE); op_and(&r, 0x0880);
  if (f_z(&r)) {
    call_near(&r, 0xF8C9);
    if (f_z(&r)) goto end;
    halt_into(&r, 0x0882, rd_f(&r, r.x, OBJ_HANDLER2));       /* (F831: $0E, $10, $1E; the handler stays) */
  }
  LDA_F(OBJ_COUNTER); op_lda(&r, (uint16_t)(r.a + 1)); STA_F(OBJ_COUNTER);   /* lda ; inc a ; sta */
  op_cmp(&r, 0x0140);
  if (f_z(&r)) goto give_up;
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, rd_abs(&r, W_TROOP_COUNT, r.y)); op_cmp(&r, 0x0004);
  if (!f_c(&r)) goto give_up;
  jsl_keep(&r, 0x0EE197);
  op_cmp(&r, 0x0004);
  if (!f_c(&r)) goto end;
  call_near(&r, 0xF8C9);
  if (f_z(&r)) goto end;
  op_ldx(&r, rd_dp(&r, 0x59));
  LDA_F(OBJ_X); wr_dp(&r, 0x45, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x47, r.a);
  jsl_keep(&r, 0x0EDA24);
  op_cmp_v(&r, r.x, 0xFFFF);
  if (f_z(&r)) goto end;
  op_ldx(&r, rd_dp(&r, 0x59));
  jsl_keep(&r, 0x0EE1D5);
  op_lda(&r, 0x0020); STA_F(OBJ_DRAW);
  STZ_F(OBJ_COLLIDE);
  op_lda(&r, H2_TENT_UP); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0); STA_F(OBJ_COUNTER);
  jsl_keep(&r, 0x0ED59B);
  op_ldx(&r, rd_abs(&r, W_POLE_INDEX, 0));
  op_lda(&r, 0);
  nat_w16(s, (uint32_t)(W_POLE_X + r.x), r.a);
  nat_w16(s, (uint32_t)(W_POLE_Y + r.x), r.a);
  goto end;
give_up:
  op_ldx(&r, rd_dp(&r, 0x59));
  op_lda(&r, 0); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  jsl_keep(&r, 0x0ED59B);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:F8F7 (ram, from 0E:DC96; held): 2 workers, the head not busy, a door
 * ahead (0B:EE03), no hazard, its x & 7 = 1: it halts (handler 0E:DC9B
 * gathers the troop), the action busy ($80), dp $F8 bit 15 */
void kaw_ram_action(Snes *s) {
  Regs r = regs_enter(s);
  action_set(&r, BUILD_RAM);
  jsl_keep(&r, 0x0EE16B);
  op_cmp(&r, 0x0002);
  if (!f_c(&r)) goto end;
  LDA_F(OBJ_MOVE); op_and(&r, 0x0080);
  if (!f_z(&r)) goto end;
  jsl_keep(&r, 0x0BEE03); op_lda(&r, rd_dp(&r, 0xE2));
  if (f_z(&r)) goto end;
  if (test_fails(&r, 0x0BED44)) goto end;
  LDA_F(OBJ_X); op_and(&r, 0x0007); op_cmp(&r, 0x0001);
  if (!f_z(&r)) goto end;
  STZ_F(OBJ_X_FRAC);
  halt_into(&r, 0x0002, H2_RAM_GATHER);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, 0x0080); wr_abs(&r, W_TROOP_ACTION, r.y, r.a);
  op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:F964 (barrels, from 0E:DF76; held): the head not busy, not falling
 * ($18 < 1), no hazard, a hole ahead (0B:EF66), x & 3 = 1: it halts and
 * drops a barrel (0E:DF7B) */
void kaw_barrels_action(Snes *s) {
  Regs r = regs_enter(s);
  action_set(&r, BUILD_BARRELS);
  LDA_F(OBJ_MOVE); op_and(&r, 0x0880);
  if (!f_z(&r)) goto end;
  LDA_F(OBJ_VY); op_cmp(&r, 0x0001);
  if (f_c(&r)) goto end;
  if (test_fails(&r, 0x0BED44) || test_fails(&r, 0x0BEF66)) goto end;
  LDA_F(OBJ_X); op_and(&r, 0x0003); op_cmp(&r, 0x0001);
  if (!f_z(&r)) goto end;
  op_lda(&r, 0x0082); STA_F(OBJ_MOVE);
  op_lda(&r, H2_BARREL_DROP); STA_F(OBJ_HANDLER2);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:F9AB (ladder, from 0E:E078; held): dp $F8 bit 15 when first chosen;
 * the head not busy, no hazard, room for a ladder (0B:EEB7), halted or x
 * & 3 = 0: it halts ($0E = $82), the troop waits (0E:D731), handler2
 * 0E:E0AE builds it after $60 steps ($2C), a piece ($1E = $15) over it */
void kaw_ladder_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, rd_abs(&r, W_TROOP_ACTION, r.y)); op_cmp(&r, 0x0005);
  if (!f_z(&r)) {
    op_lda(&r, 0x0005); wr_abs(&r, W_TROOP_ACTION, r.y, r.a);
    op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
  }
  LDA_F(OBJ_MOVE); op_and(&r, 0x0880);
  if (!f_z(&r)) goto end;
  if (test_fails(&r, 0x0BED44) || test_fails(&r, 0x0BEEB7)) goto end;
  LDA_F(OBJ_MOVE); op_and(&r, 0x0002);
  if (f_z(&r)) {
    LDA_F(OBJ_X); op_and(&r, 0x0003); op_cmp(&r, 0x0000);
    if (!f_z(&r)) goto end;
  }
  op_lda(&r, 0x0082); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_ora(&r, 0x0020); STA_F(OBJ_TILE);
  jsl_keep(&r, 0x0ED731);
  op_lda(&r, 0x0060); STA_F(OBJ_ANIM_PERIOD);
  op_lda(&r, H2_LADDER_BUILD); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0x0015); STA_F(OBJ_COUNTER);
  op_lda(&r, (uint16_t)(r.a - 1)); wr_dp(&r, 0x0C, r.a);      /* dec a ; sta $0c */
  LDA_F(OBJ_X); op_and(&r, 0xFFF8); wr_dp(&r, 0x08, r.a);
  LDA_F(OBJ_ATTR); op_and(&r, 0x4000);
  if (!f_z(&r)) { op_lda(&r, rd_dp(&r, 0x08)); op_clc(&r); op_adc(&r, 0x0008); wr_dp(&r, 0x08, r.a); }
  LDA_F(OBJ_Y); wr_dp(&r, 0x0A, r.a);
  jsl_keep(&r, 0x0EE08A);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:FA80 (jsl, X = a new object, from 0E:D65B): it becomes the catapult
 * at dp $45 / $47, worked by dp $59 (handler 0E:D80D, parts $0634, angle
 * -5, its facing from dp $0E) */
void kaw_catapult_init(Snes *s) {
  Regs r = regs_enter(s);
  LDA_DP(0x45); STA_F(OBJ_X);
  LDA_DP(0x47); STA_F(OBJ_Y);
  STZ_F(OBJ_X_FRAC); STZ_F(OBJ_Y_FRAC); STZ_F(OBJ_VX_FRAC); STZ_F(OBJ_VY_FRAC);
  LDA_DP(0x59); STA_F(OBJ_TARGET);
  op_lda(&r, 0x0003); STA_F(OBJ_KIND);
  op_lda(&r, 0x0634); STA_F(OBJ_PARTS); STA_F(OBJ_GRID_PARTS);
  op_lda(&r, 0x0020); STA_F(OBJ_DRAW);
  STZ_F(OBJ_ANIM_TIME); STZ_F(OBJ_ANIM_STEP); STZ_F(OBJ_ANIM_PERIOD); STZ_F(OBJ_COUNTER); STZ_F(OBJ_TILE);
  op_lda(&r, 0x0802); STA_F(OBJ_MOVE);
  op_lda(&r, 0xD80D); STA_F(OBJ_HANDLER);
  op_lda(&r, 0xFFFB); STA_F(OBJ_GOAL_Y);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0xA000); STA_F(OBJ_GRID_CELL);
  STZ_F(OBJ_COLLIDE);
  op_lda(&r, 0x2600); op_ora(&r, rd_dp(&r, 0x0E)); STA_F(OBJ_ATTR);
  STZ_F(OBJ_LAYER);
  op_lda(&r, 0xFFFF); STA_F(OBJ_UNIT);
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:FAD9 (jsl, from the tent going up, 0E:DC7C): the tent's place (dp
 * $E6 / $E8) is dp $59's, which goes back into it (target $FFFF, as the
 * first box sends units) */
void kaw_tent_moved(Snes *s) {
  Regs r = regs_enter(s);
  op_ldx(&r, rd_dp(&r, 0x59));
  LDA_F(OBJ_X); wr_dp(&r, 0xE6, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0xE8, r.a);
  STZ_F(OBJ_GOAL_X); STZ_F(OBJ_GOAL_Y);
  op_lda(&r, 0xFFFF); STA_F(OBJ_TARGET);
  STZ_F(OBJ_COUNTER);
  op_lda(&r, 0x0080); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0x0030); STA_F(OBJ_DRAW);
  op_lda(&r, 0x0001); STA_F(OBJ_COLLIDE);
  LDA_F(OBJ_MOVE); op_and(&r, 0xF7FF); STA_F(OBJ_MOVE);
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:FB11 (jsl, X = a new object, from 0E:DFE9): it becomes a barrel
 * falling from dp $45 + 7, $47 + 3 (handler 0E:E019, tile $06F0) until y
 * $47 + 16; dp $59, the builder, leaves the troop ($08 = $8000) */
void kaw_barrel_init(Snes *s) {
  Regs r = regs_enter(s);
  LDA_DP(0x45); op_clc(&r); op_adc(&r, 0x0007); STA_F(OBJ_X);
  LDA_DP(0x47); op_clc(&r); op_adc(&r, 0x0003); STA_F(OBJ_Y);
  STZ_F(OBJ_X_FRAC); STZ_F(OBJ_Y_FRAC); STZ_F(OBJ_VX); STZ_F(OBJ_VX_FRAC); STZ_F(OBJ_VY);
  LDA_DP(0x47); op_clc(&r); op_adc(&r, 0x0010); STA_F(OBJ_TARGET);
  op_lda(&r, 0x3E80); STA_F(OBJ_VY_FRAC);
  STZ_F(OBJ_COLLIDE);
  op_lda(&r, 0x0005); STA_F(OBJ_KIND);
  STZ_F(OBJ_ANIM_TIME); STZ_F(OBJ_ANIM_STEP); STZ_F(OBJ_ANIM_PERIOD); STZ_F(OBJ_DRAW); STZ_F(OBJ_PARTS);
  STA_F(OBJ_GRID_PARTS);
  STZ_F(OBJ_COUNTER);
  op_lda(&r, 0x06F0); STA_F(OBJ_TILE);
  STZ_F(OBJ_MOVE);
  op_lda(&r, 0xE019); STA_F(OBJ_HANDLER);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0xA000); STA_F(OBJ_GRID_CELL);
  op_lda(&r, 0x6600); STA_F(OBJ_ATTR);
  STZ_F(OBJ_LAYER);
  op_lda(&r, 0x2001); STA_F(OBJ_STATE);
  op_lda(&r, 0xFFFF); STA_F(OBJ_UNIT);
  op_ldx(&r, rd_dp(&r, 0x59));
  op_lda(&r, 0x8000); STA_F(OBJ_TARGET);
  STZ_F(OBJ_COUNTER);
  op_lda(&r, 0x0080); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  STZ_F(OBJ_PARTS);
  regs_leave(&r);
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
  Regs rr = regs_enter(s), *r = &rr;
  jsl_keep(r, 0x0DF964);
  regs_leave(r);
  nat_charge(s, 104);
  nat_rts(s);
}

/* 0E:86BD (jsr, X = an object): unless its byte $12 has bit 0, 0E:8D67
 * then 0E:8D44; X kept (phx / plx) */
void kaw_object_step_8d67(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);
  op_lda(r, rd_dp(r, (uint16_t)(r->x + 0x12)) & 1);
  if (f_z(r)) { jsr_keep(r, 0x8D67); jsr_keep(r, 0x8D44); }   /* (bit 0 set: never seen in play, forced) */
  r->x = op_pull16(r);
  regs_leave(r);
  nat_rts(s);
}

void kaw_map_copy_put(Snes *s) {
  Regs r = regs_enter(s);
  uint16_t a0 = r.a, x0 = r.x;
  op_lda(&r, r.y); op_sec(&r); op_sbc(&r, 0x2000); op_tax(&r);
  op_lda(&r, a0);
  nat_w16(s, (0x7F670Bu + r.x) & 0xFFFFFF, r.a);
  op_ldx(&r, x0);
  regs_leave(&r);
  nat_rts(s);
}

/* 0E:D73D / D735 (jsr) and D731 (jsl): a unit's working animation (its
 * type's part list from 7E:F228, timer $20 / $E0), $32 = 0 / $20 */
static void work_anim(Regs *r, uint16_t draw) {
  wr_f(r, r->x, OBJ_DRAW, draw);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF);
  uint16_t x0 = r->x;
  op_tax(r);
  op_lda(r, nat_r16(r->s, 0x7EF228u + r->x));
  op_ldx(r, x0);
  wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x00E0); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
}
void kaw_work_anim(Snes *s) { Regs r = regs_enter(s); work_anim(&r, 0); regs_leave(&r); nat_rts(s); }
void kaw_work_anim_drawn(Snes *s) { Regs r = regs_enter(s); op_lda(&r, 0x0020); work_anim(&r, 0x0020); regs_leave(&r); nat_rts(s); }
void kaw_work_anim_long(Snes *s) { Regs r = regs_enter(s); work_anim(&r, 0); regs_leave(&r); nat_rtl(s); }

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
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x); op_push16(r, r->y);
  wr_dp(r, 0x0C, 0);
  op_lda(r, 0x00FF); wr_dp(r, 0x0A, r->a);
  wr_dp(r, 0x08, 0);
  bool workers = true;
  for (;;) {
    if (workers) {
      op_lda(r, rd_dp(r, 0x0C)); op_cmp(r, 0x0003);
      if (f_z(r)) workers = false;                                /* D7B5 */
    }
    jsr_keep(r, 0xD5AC);
    if (!f_n(r)) {
      op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, rd_dp(r, 0x45));
      if (f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_Y)); op_cmp(r, rd_dp(r, 0x47)); }
      if (f_z(r)) {
        if (!workers) {
          wr_f(r, r->x, OBJ_TARGET, 0);
          op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
          op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
          break;
        }
        op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_COUNTER, r->a);
        op_lda(r, 0xD7E8); wr_f(r, r->x, OBJ_HANDLER2, r->a);
        op_lda(r, rd_dp(r, 0x0A)); op_sec(r); op_sbc(r, 0x0024); wr_dp(r, 0x0A, r->a);
        op_lda(r, rd_dp(r, 0xE6));
        jsr_keep(r, 0xD542);
        op_lda(r, 0x8000); wr_f(r, r->x, OBJ_TARGET, r->a);
        op_lda(r, 0x0082); wr_f(r, r->x, OBJ_MOVE, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
        op_inc_dp(r, 0x0C);
      }
    }
    op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);
    op_lda(r, rd_dp(r, 0x08)); op_cmp(r, 0x000C);
    if (f_z(r)) break;
  }
  op_ldy(r, op_pull16(r)); op_ldx(r, op_pull16(r));
  regs_leave(r);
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
void kaw_door_open(Snes *s) {
  Regs r = regs_enter(s);
  uint8_t p = s->cpu.p, db = s->cpu.db;
  s->cpu.db = 0x7E;
  r.y = map_addr(s, r.x);
  op_ldy(&r, (uint16_t)(r.y - 1)); op_ldy(&r, (uint16_t)(r.y - 1));
  wr_dp(&r, 0xE2, 0); wr_dp(&r, 0x0A, 0);
  LDA_F(OBJ_ATTR); op_and(&r, 0x4000);
  if (!f_z(&r)) {
    op_lda(&r, r.y); op_clc(&r); op_adc(&r, 0x0008); op_tay(&r);
    op_lda(&r, 0x4000); wr_dp(&r, 0x0A, r.a);
    for (int16_t k = 3; k >= 0; k--) {
      wr_dp(&r, 0x08, (uint16_t)k);
      op_lda(&r, rd_abs(&r, 0x0000, r.y)); op_and(&r, 0x03FF); op_asl(&r); op_tax(&r);
      op_lda(&r, rd_abs(&r, W_TILE_ATTR, r.x));
      op_lda(&r, rd_abs(&r, 0x0000, r.y)); op_lda(&r, (uint16_t)(r.a + 1)); op_lda(&r, (uint16_t)(r.a + 1));
      op_and(&r, 0xBFFF); op_ora(&r, rd_dp(&r, 0x0A));
      wr_abs(&r, 0x0000, r.y, r.a);
      call_near(&r, 0xDF67);
      op_ldy(&r, (uint16_t)(r.y + 1)); op_ldy(&r, (uint16_t)(r.y + 1));
      op_lda(&r, (uint16_t)(r.a - 1));
      wr_abs(&r, 0x0000, r.y, r.a);
      call_near(&r, 0xDF67);
      op_lda(&r, r.y); op_sec(&r); op_sbc(&r, 0x0202); op_tay(&r);   /* tya ; sec ; sbc #$0202 ; tay */
      op_ldx(&r, rd_dp(&r, 0x08));
      op_ldx(&r, (uint16_t)(r.x - 1));
    }
  } else {
    op_ldy(&r, (uint16_t)(r.y - 1)); op_ldy(&r, (uint16_t)(r.y - 1));
    for (int16_t k = 3; k >= 0; k--) {
      wr_dp(&r, 0x08, (uint16_t)k);
      op_lda(&r, rd_abs(&r, 0x0002, r.y)); op_and(&r, 0x03FF); op_asl(&r); op_tax(&r);
      op_lda(&r, rd_abs(&r, W_TILE_ATTR, r.x));
      op_lda(&r, rd_abs(&r, 0x0002, r.y)); op_lda(&r, (uint16_t)(r.a + 1)); op_lda(&r, (uint16_t)(r.a + 1));
      op_and(&r, 0xBFFF);
      op_ldy(&r, (uint16_t)(r.y + 1)); op_ldy(&r, (uint16_t)(r.y + 1));
      wr_abs(&r, 0x0000, r.y, r.a);
      call_near(&r, 0xDF67);
      op_lda(&r, (uint16_t)(r.a - 1));
      op_ldy(&r, (uint16_t)(r.y - 1)); op_ldy(&r, (uint16_t)(r.y - 1));
      wr_abs(&r, 0x0000, r.y, r.a);
      call_near(&r, 0xDF67);
      op_lda(&r, r.y); op_sec(&r); op_sbc(&r, 0x0200); op_tay(&r);
      op_ldx(&r, rd_dp(&r, 0x08));
      op_ldx(&r, (uint16_t)(r.x - 1));
    }
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  regs_leave(&r);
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
static void walk_towards(Regs *r) {
  op_cmp(r, rd_f(r, r->x, OBJ_X));
  if (f_c(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_ora(r, 0x4000); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_lda(r, 0x91D5); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
    wr_f(r, r->x, OBJ_VX, 0);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xBFFF); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_lda(r, 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
    op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a);
  }
  op_lda(r, 0x007F); wr_f(r, r->x, OBJ_COUNTER, r->a);
}
void kaw_walk_towards(Snes *s) { Regs r = regs_enter(s); walk_towards(&r); regs_leave(&r); nat_rts(s); }

/* 0D:FA5C (jsl): the unit leaves its troop ($08 = $8000, $0E bit 7) and
 * stops what it was doing */
void kaw_unit_drop_out(Snes *s) {
  Regs r = regs_enter(s);
  op_lda(&r, H2_NONE); STA_F(OBJ_HANDLER2);
  LDA_F(OBJ_MOVE); op_and(&r, 0xFFFD); op_ora(&r, 0x0080); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  STZ_F(OBJ_GOAL_X); STZ_F(OBJ_GOAL_Y); STZ_F(OBJ_PARTS); STZ_F(OBJ_DRAW);
  op_lda(&r, 0x8000); STA_F(OBJ_TARGET);
  regs_leave(&r);
  nat_rtl(s);
}

/* 0E:D56E (jsr, from 0E:D4E4 for a troop with the ram): its units carrying
 * or knocking (0E:DD7D / DE40) drop out and go in */
void kaw_ram_troop_home(Snes *s) {
  Regs r = regs_enter(s);
  uint16_t x0 = r.x, y0 = r.y;
  wr_dp(&r, 0x08, 0);
  do {
    troop_unit(&r);
    if (f_n(&r)) continue;
    op_tax(&r);
    LDA_F(OBJ_HANDLER2); op_cmp(&r, H2_RAM_CARRY);
    if (!f_z(&r)) { op_cmp(&r, H2_RAM_KNOCK); if (!f_z(&r)) continue; }
    jsl_keep(&r, 0x0DFA5C);
    LDA_DP(0xE6);
    call_near(&r, 0xD542);
  } while (next_place(&r));
  restore_xy(&r, x0, y0);
  regs_leave(&r);
  nat_rts(s);
}

/* ---- the archers (class 3): boxes 1-3 shoot at three angles ---- */

/* 0E:854C body (X = a unit, dp $0A = the angle bits: $1000 / $4000 /
 * $5000): each archer of the troop that's free (handler2 none; not
 * shooting already 0E:A703 / A993, not leaving) halts and draws (0E:8E15
 * after dp $08 steps: 0, 2 ... a stagger), its $12 with the angle; a unit
 * leaving or busy, or the head in the way ($0E bit 7), stops the round */
static void archers_attack(Regs *r) {
  uint16_t x0 = r->x, y0 = r->y;
  wr_dp(r, 0x08, 0);
  do {
    troop_unit(r);
    if (f_n(r)) continue;
    op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_HANDLER2));
    op_cmp(r, 0xA703); if (f_z(r)) break;
    op_cmp(r, 0xA993); if (f_z(r)) break;
    op_cmp(r, H2_NONE); if (!f_z(r)) continue;
    op_lda(r, rd_f(r, r->x, OBJ_TARGET));
    if (f_n(r)) break;
    if (f_z(r)) {
      op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
      if (!f_z(r)) continue;
      op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0080);
      if (!f_z(r)) break;
      op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0080); wr_f(r, r->x, OBJ_MOVE, r->a);
    }
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_STATE, r->a);
    wr_f(r, r->x, OBJ_COUNTER, 0);
    op_lda(r, 0x8E15); wr_f(r, r->x, OBJ_HANDLER2, r->a);
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_COUNTER, r->a);
  } while (op_lda(r, rd_dp(r, 0x08)), op_lda(r, (uint16_t)(r->a + 1)), op_lda(r, (uint16_t)(r->a + 1)),
           wr_dp(r, 0x08, r->a), op_cmp(r, 0x000C), !f_z(r));
  restore_xy(r, x0, y0);
}
void kaw_archers_attack(Snes *s) { Regs r = regs_enter(s); archers_attack(&r); regs_leave(&r); nat_rts(s); }
/* 0E:852B / 8536 / 8541 (the archers' boxes 1-3): the leader's troop
 * shoots low / middle / high */
static void archers_box(Snes *s, uint16_t angle) {
  Regs r = regs_enter(s);
  op_ldx(&r, rd_dp(&r, DP_LEADER));
  op_lda(&r, angle); wr_dp(&r, 0x0A, r.a);
  regs_leave(&r);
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
static void spawn_arrow(Regs *r) {
  op_ldx(r, 0x0B44);
  call_near(r, CODE_SPAWN & 0xFFFF);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) return;
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
  op_lda(r, rd_dp(r, 0x49)); wr_f(r, r->x, OBJ_VY, r->a);
  call_near(r, CODE_RANDOM & 0xFFFF); wr_f(r, r->x, OBJ_VY_FRAC, r->a);
  op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_VX, r->a);
}
void kaw_spawn_arrow(Snes *s) { Regs r = regs_enter(s); spawn_arrow(&r); regs_leave(&r); nat_rts(s); }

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
  Regs r = regs_enter(s);
  op_lda(&r, nat_r16(s, 0x7F63B1));
  if (f_z(&r)) {
    op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
    op_lda(&r, 0x000A); nat_w16(s, 0x7F63B1, r.a);
  } else {
    op_lda(&r, 0x0003); nat_w16(s, 0x7F6465, r.a);
    s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                  /* rep #$30 */
  }
  regs_leave(&r);
  nat_rts(s);
}

/* 0E:9218 (class 2's boxes, the king's box 1): dp $F8 bit 15; unless X's
 * $12 bits 1-4 are set already, the leader's $12 bit 1 and $3C bit 2 */
void kaw_guard_action(Snes *s) {
  Regs r = regs_enter(s);
  op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
  LDA_F(OBJ_STATE); op_and(&r, 0x001E);
  if (f_z(&r)) {
    op_ldx(&r, rd_dp(&r, DP_LEADER));
    LDA_F(OBJ_STATE); op_ora(&r, 0x0002); STA_F(OBJ_STATE);
    LDA_F(OBJ_LAYER); op_and(&r, 0x0001); op_ora(&r, 0x0004); STA_F(OBJ_LAYER);
  }
  regs_leave(&r);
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
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, nat_r16(s, 0x7F6559)); op_and(r, bit);
  if (f_z(r)) { regs_leave(r); nat_rts(s); return; }
  op_lda(r, spell); wr_dp(r, 0x2B, r->a);
  nat_push8(s, s->cpu.p); nat_push8(s, s->cpu.db);              /* php ; phb */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, 0x7E7E); op_push16(r, r->a);
  s->cpu.db = nat_pull8(s); s->cpu.db = nat_pull8(s); nat_nz8(s, s->cpu.db);
  op_ldx(r, rd_dp(r, DP_LEADER));
  jsr_keep(r, 0xAFB0);
  wr_dp(r, 0x59, r->x);
  bool step = false;
  for (int k = 0; k < 4 && !step; k += 2) {
    op_lda(r, rd_abs(r, (uint16_t)(0x0200 + k), r->y)); op_and(r, 0x03FF); op_asl(r); op_tax(r);
    op_lda(r, rd_long(r, 0x7EE100, r->x)); op_and(r, 0x0001);
    if (!f_z(r)) step = true;                                  /* (92F5) */
  }
  op_ldx(r, rd_dp(r, 0x59));
  if (!step) {
    op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_abs(r, 0x0002, r->y)); op_and(r, 0x03FF); wr_dp(r, 0x0A, r->a);
    wr_dp(r, 0x2F, 0);
    op_lda(r, rd_dp(r, 0xFE)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_tax(r);
    op_lda(r, rd_long(r, 0x03FE36, r->x)); op_tax(r);
  }
  for (;; step = true) {
    if (step) { op_txa(r); op_clc(r); op_adc(r, 0x0008); op_tax(r); }   /* 92F7 */
    op_lda(r, rd_long(r, 0x03F954, r->x)); op_cmp(r, 0x0000);
    if (f_z(r)) break;
    wr_dp(r, 0x0C, r->a);
    op_lda(r, rd_long(r, 0x03F956, r->x)); wr_dp(r, 0x0E, r->a);
    regs_leave(r); nat_exec_hooks(s, 0x0E92D7);              /* (forced tests: kaw-headless -e force:0E92D7:..) */
    op_lda(r, rd_dp(r, 0x08)); op_cmp(r, rd_dp(r, 0x0C));
    if (!f_z(r)) continue;
    op_lda(r, rd_dp(r, 0x0A)); op_cmp(r, rd_dp(r, 0x0E));
    if (!f_z(r)) continue;
    op_lda(r, rd_long(r, 0x03F95A, r->x)); wr_dp(r, 0x2F, r->a);
    op_lda(r, rd_long(r, 0x03F958, r->x)); op_tax(r);
    jsl_keep(r, 0x04D60A);
    break;
  }
  s->cpu.db = nat_pull8(s); nat_nz8(s, s->cpu.db); s->cpu.p = nat_pull8(s);   /* plb ; plp */
  regs_leave(r);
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
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t at[6] = { 0x0000, 0x0002, 0x0200, 0x0202, 0x0400, 0x0402 };
  op_lda(r, rd_dp(r, 0x2B)); op_cmp(r, rd_dp(r, 0x2F));
  if (f_z(r)) {
    op_lda(r, r->y); op_sec(r); op_sbc(r, 0x0200); op_tay(r);
    for (int i = 0; i < 6; i++) { op_lda(r, rd_long(r, 0x03F8F0u + 2u * i, r->x)); wr_abs(r, at[i], r->y, r->a); }
    op_push16(r, r->x);
    op_lda(r, r->y); op_sec(r); op_sbc(r, 0x2000); op_tax(r);
    for (int i = 0; i < 6; i++) {
      op_lda(r, rd_long(r, 0x7E2000u + at[i], r->x));
      nat_w16(s, (0x7F670Bu + at[i] + r->x) & 0xFFFFFF, r->a);
    }
    op_ldx(r, op_pull16(r));
  }
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:8641 (class 4's box 1): a walking unit (0E:A1F0) that's free (no
 * animation, handler2 none, not shooting, not leaving): the leader halts
 * with collision type $13 and its type's action animation (00:9243, timer
 * 1 / 7), handler2 0E:86A1 */
void kaw_class4_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_PARTS);
  if (!f_z(&r)) goto end;
  op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
  LDA_F(OBJ_HANDLER); op_cmp(&r, 0xA1F0);
  if (!f_z(&r)) goto end;
  LDA_F(OBJ_HANDLER2);
  op_cmp(&r, 0xA703); if (f_z(&r)) goto end;
  op_cmp(&r, 0xA993); if (f_z(&r)) goto end;
  op_cmp(&r, H2_NONE); if (!f_z(&r)) goto end;
  LDA_F(OBJ_MOVE); op_and(&r, 0x0080);
  if (!f_z(&r)) goto end;
  op_ldx(&r, rd_dp(&r, DP_LEADER));
  op_lda(&r, 0x0013); STA_F(OBJ_COLLIDE);
  op_lda(&r, 0x86A1); STA_F(OBJ_HANDLER2);
  LDA_F(OBJ_MOVE); op_and(&r, 0x3FFF); op_ora(&r, 0x0002); STA_F(OBJ_MOVE);
  op_lda(&r, 0x0001); STA_F(OBJ_ANIM_STEP);
  op_lda(&r, 0x0007); STA_F(OBJ_ANIM_PERIOD);
  STZ_F(OBJ_ANIM_TIME);
  LDA_F(OBJ_UNIT);
  { uint16_t x0 = r.x;
    op_and(&r, 0x00FF); op_tax(&r);
    op_lda(&r, nat_r16(s, 0x009243u + r.x));
    op_ldx(&r, x0); }
  STA_F(OBJ_PARTS);
  op_lda(&r, 0x0030); STA_F(OBJ_DRAW);
end:
  regs_leave(&r);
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
  Regs r = regs_enter(s);
  LDA_F(OBJ_TARGET); op_cmp(&r, 0x8000);
  if (f_z(&r)) goto end;
  LDA_F(OBJ_MOVE); op_and(&r, 0x0080);
  if (!f_z(&r)) goto end;
  LDA_F(OBJ_HANDLER); op_cmp(&r, 0xA1F0);
  if (!f_z(&r)) goto end;
  op_ldx(&r, 0x0204);
  call_near(&r, CODE_SPAWN & 0xFFFF);
  op_cmp_v(&r, r.x, 0xFFFF);
  if (f_z(&r)) goto end;
  wr_dp(&r, 0x45, r.x);
  op_ldx(&r, rd_dp(&r, 0x59));
  op_lda(&r, 0x8000); STA_F(OBJ_TARGET);
  LDA_F(OBJ_MOVE); op_and(&r, 0xFFFD); op_ora(&r, 0x0080); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  LDA_DP(0xE6);
  call_near(&r, 0xD542);
  call_near(&r, 0xA4F6);
  op_lda(&r, rd_dp(&r, 0xF8)); op_ora(&r, 0x8000); wr_dp(&r, 0xF8, r.a);
  LDA_F(OBJ_X); op_clc(&r); op_adc(&r, 0x0004);
  op_ldx(&r, rd_dp(&r, 0x45)); STA_F(OBJ_X);
  op_ldx(&r, rd_dp(&r, 0x59)); LDA_F(OBJ_Y);
  op_ldx(&r, rd_dp(&r, 0x45)); STA_F(OBJ_Y);
  LDA_F(OBJ_X); op_clc(&r); op_adc(&r, 0x0004); op_and(&r, 0xFFF8); STA_F(OBJ_X);
end:
  regs_leave(&r);
  nat_rts(s);
}

/* 0E:8EDF (jsr): a piece of debris (0E:8F74 with template $0604) at X's place */
void kaw_debris(Snes *s) {
  Regs r = regs_enter(s);
  uint16_t x0 = r.x;
  LDA_F(OBJ_X); wr_dp(&r, 0x0A, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x0C, r.a);
  op_lda(&r, 0x0604);
  call_near(&r, 0x8F74);
  op_ldx(&r, x0);
  regs_leave(&r);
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
  Regs r = regs_enter(s);
  uint16_t x0 = r.x;
  LDA_F(OBJ_STATE); op_and(&r, 0x0001);
  if (f_z(&r)) { jsl_keep(&r, 0x0DEF17); op_ldx(&r, x0); }
  call_near(&r, 0xB286); op_ldx(&r, x0);
  op_lda(&r, 0x003C); STA_F(OBJ_COUNTER);
  LDA_F(OBJ_MOVE); op_ora(&r, 0x0800); STA_F(OBJ_MOVE);
  LDA_F(OBJ_STATE); op_ora(&r, 0x2000); STA_F(OBJ_STATE);
  op_lda(&r, 0x957B); STA_F(OBJ_HANDLER);
  regs_leave(&r);
  nat_rts(s);
}

/* 0E:9A66 (jsr, X = the caster, dp $08 = the spell, 0-18): with room for
 * objects (dp $5D < $A2), one of that spell in stock (7F:FF21 + spell) and
 * the caster not leaving: it leaves ($08 = $8000), the stock goes down
 * (the status bar redrawn when it's out: dp $21 = 2), it starts casting
 * (0E:9550), and the spell's routine (00:8732 + spell) runs, returning to
 * the box's caller */
void kaw_cast(Snes *s) {
  Regs r = regs_enter(s);
  wr_dp(&r, 0x59, r.x);
  op_lda(&r, rd_dp(&r, 0x5D)); op_cmp(&r, 0x00A2);
  if (f_c(&r)) goto no;
  op_ldy(&r, rd_abs(&r, 0x0114, 0));
  op_ldx(&r, rd_dp(&r, 0x08)); wr_dp(&r, 0x45, r.x);
  op_lda(&r, rd_long(&r, 0x7E0000u + W_SPELLS, r.x));
  if (f_z(&r)) goto no;
  op_ldx(&r, rd_dp(&r, 0x59));
  LDA_F(OBJ_TARGET); op_cmp(&r, 0x8000);
  if (f_z(&r)) goto no;
  op_lda(&r, 0x8000); STA_F(OBJ_TARGET);
  op_ldx(&r, rd_dp(&r, 0x45));
  op_lda(&r, rd_long(&r, 0x7E0000u + W_SPELLS, r.x)); op_lda(&r, (uint16_t)(r.a - 1));
  if (f_z(&r)) {
    op_lda(&r, 0x0002); wr_dp(&r, 0x21, r.a);
    op_lda(&r, rd_long(&r, 0x7E0000u + W_SPELLS, r.x)); op_lda(&r, (uint16_t)(r.a - 1));
  }
  nat_w16(s, (0x7E0000u + W_SPELLS + r.x) & 0xFFFFFF, r.a);
  op_ldx(&r, rd_dp(&r, 0x59));
  { uint16_t x0 = r.x; call_near(&r, 0x9550); op_ldx(&r, x0); }
  op_ldx(&r, rd_dp(&r, 0x45));
  op_lda(&r, rd_abs(&r, 0x8732, r.x)); wr_dp(&r, 0xE0, r.a);
  op_ldx(&r, rd_dp(&r, 0x59));
  regs_leave(&r);
  s->cpu.pc = r.a;                                          /* jmp ($00e0) */
  return;
no:
  regs_leave(&r);
  nat_rts(s);
}

/* the boxes: dp $08 = the spell (class 5's first also dp $0E = 1) */
static void cast_box(Snes *s, uint16_t spell, bool e) {
  Regs r = regs_enter(s);
  if (e) { op_lda(&r, 0x0001); wr_dp(&r, 0x0E, r.a); }
  op_lda(&r, spell); wr_dp(&r, 0x08, r.a);
  regs_leave(&r);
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
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, DP_LEADER));
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x0004); wr_dp(r, 0x0A, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
  if (!f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x000E); wr_dp(r, 0x08, r->a);
    op_lda(r, 0x0004); wr_dp(r, 0x45, r->a);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_sec(r); op_sbc(r, 0x0006); wr_dp(r, 0x08, r->a);
    op_lda(r, 0xFFFC); wr_dp(r, 0x45, r->a);
  }
  op_ldx(r, 0x13B8);
  jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
    wr_f(r, r->x, OBJ_VY, 0);
    wr_f(r, r->x, OBJ_VY_FRAC, 0);
    op_lda(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_VX, r->a);
  }
  regs_leave(r);
  nat_rts(s);
}

/* 0E:9915 (spell 16's routine, from 00:8732; X = the caster): an object
 * (template $0544) above the caster: its x, 120 pixels higher (y 8 when
 * that's above the top). X = the caster after. */
void kaw_spell_above(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x59, r->x);
  op_ldx(r, 0x0544);
  jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    wr_dp(r, 0x45, r->x);
    uint16_t me = rd_dp(r, 0x59), o = r->x;
    op_ldx(r, me); op_lda(r, rd_f(r, me, OBJ_X));
    op_ldx(r, o); wr_f(r, o, OBJ_X, r->a);
    op_ldx(r, me); op_lda(r, rd_f(r, me, OBJ_Y)); op_sec(r); op_sbc(r, 0x0078);
    if (f_n(r)) op_lda(r, 0x0008);
    op_ldx(r, o); wr_f(r, o, OBJ_Y, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r);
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
static void spell_effect_strength(Regs *r) {                  /* 0E:9B71 */
  op_ldx(r, rd_dp(r, 0x0A));
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_LAYER)); op_and(r, 0x0001); op_ora(r, 0x04B0);
  wr_f(r, r->x, OBJ_LAYER, r->a);
}
/* 0E:995C (spell 0's effect): full health (7E:F2F0 by its type), state bit
 * 2 (no damage) for 4 steps */
static void spell_effect_heal(Regs *r) {
  op_ldx(r, rd_dp(r, 0x0A));
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF2F0, r->x));
  op_ldx(r, op_pull16(r));
  wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x0004); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_LAYER)); op_and(r, 0x0001); op_ora(r, 0x0008);
  wr_f(r, r->x, OBJ_LAYER, r->a);
}
static void spell_units(Regs *r, void (*effect)(Regs *)) {
  op_lda(r, rd_dp(r, 0x0E)); wr_abs(r, 0x07A3, 0, r->a);     /* 9AE9 */
  op_ldy(r, rd_dp(r, 0x5F));
  op_ldy(r, (uint16_t)(r->y - 1)); op_ldy(r, (uint16_t)(r->y - 1));
  for (;;) {
    op_push16(r, r->y);                                       /* 9AF2 */
    wr_abs(r, 0x0114, 0, r->y);
    op_ldx(r, rd_abs(r, 0x0665, r->y));
    wr_dp(r, 0x59, r->x);
    bool hit = false;
    op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0001);
    if (f_z(r)) {
      op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001); op_cmp(r, rd_abs(r, 0x07A3, 0));
      if (f_z(r)) {
        op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_cmp(r, 0xFFFF);
        if (!f_z(r)) {
          bool in;
          op_lda(r, rd_f(r, r->x, OBJ_X)); op_sec(r); op_sbc(r, rd_dp(r, DP_CAMERA_X));
          if (f_n(r)) {
            op_inc_dp(r, 0x51);
            op_cmp(r, 0xFFFE); in = f_c(r);
          } else {
            op_cmp(r, 0x00FE); in = !f_c(r);
          }
          if (in) {
            op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_sbc(r, rd_dp(r, DP_CAMERA_Y));
            op_cmp(r, 0x00AA);
            hit = !f_c(r);
          }
        }
      }
    }
    if (hit) {
      wr_dp(r, 0x0A, r->x);
      op_ldx(r, rd_dp(r, 0x45));
      op_lda(r, rd_abs(r, 0x8746, r->x)); wr_dp(r, 0xE0, r->a);
      op_ldx(r, rd_dp(r, 0x59));
      effect(r);                                              /* (jmp ($00e0), back at 9B52) */
    }
    op_ldy(r, op_pull16(r));                                  /* 9B52 */
    op_ldy(r, (uint16_t)(r->y - 1)); op_ldy(r, (uint16_t)(r->y - 1));
    if (f_z(r)) break;
  }
}
void kaw_spell_strength(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x0000); wr_dp(r, 0x0E, r->a);
  if (rd_abs(r, 0x8748, 0) != 0x9B71) {                       /* (another table: original) */
    regs_leave(r);
    jump_to(s, 0x0E9AE0);
    return;
  }
  op_lda(r, 0x0002); wr_dp(r, 0x45, r->a);
  spell_units(r, spell_effect_strength);
  regs_leave(r);
  nat_rts(s);
}

/* 0E:9B5B (spell 4's effect): state bit 2 (no damage, health kept at half
 * at least: combat.c's 0E:9B87) for 1200 steps */
static void spell_effect_protect(Regs *r) {
  op_ldx(r, rd_dp(r, 0x0A));
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x0004); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_LAYER)); op_and(r, 0x0001); op_ora(r, 0x0960);
  wr_f(r, r->x, OBJ_LAYER, r->a);
}
/* 0E:98FD (spell 18's effect): the unit dies (0E:9D32, with 7F:6709 =
 * $9E14) */
static void spell_effect_kill(Regs *r) {
  op_ldx(r, rd_dp(r, 0x0A));
  op_lda(r, 0x9E14); nat_w16(r->s, 0x7F6709, r->a);
  call_near(r, 0x9D32);
}
/* 0E:9997 (spell 12's effect): a unit with a collision type loses half its
 * health and one more (it dies, 0E:9D32, if that leaves less than 0) and
 * stops: horizontal movement off (bit 1 of $0E), waiting (bit 5 of $10), no
 * secondary handler (0E:877D), $2A = 0 */
static void spell_effect_halve(Regs *r) {
  op_ldx(r, rd_dp(r, 0x0A));
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE));
  if (f_z(r)) return;
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_lsr(r); op_lda(r, (uint16_t)(r->a - 1));
  if (f_n(r)) { call_near(r, 0x9D32); return; }
  wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  wr_f(r, r->x, OBJ_ANIM_STEP, 0);
}
/* the spells' routines that run 0E:9AE9: the side (dp $0E), the effect's
 * index (dp $45); `call` = the routine's jsr $9ae9, where a table that isn't
 * the ROM's hands over */
static void spell_run(Snes *s, uint16_t side, uint16_t idx, uint16_t want, uint32_t call,
                      void (*effect)(Regs *)) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, side); wr_dp(r, 0x0E, r->a);
  op_lda(r, idx); wr_dp(r, 0x45, r->a);
  if (rd_abs(r, (uint16_t)(0x8746 + idx), 0) != want) { regs_leave(r); jump_to(s, call); return; }
  spell_units(r, effect);
  regs_leave(r);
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

/* 0E:9C1F (spell 10's routine, from 0E:9A66's jmp ($00e0), X = the
 * caster): an object from template $00C4 (0E:BD56) at the caster's x - 125,
 * y - 100 (at least 0); its handler is 0E:9C48 (below) */
void kaw_spell_cloud(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, 0x00C4);
  call_near(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); op_sec(r); op_sbc(r, 0x007D); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); op_sec(r); op_sbc(r, 0x0064);
    if (f_n(r)) op_lda(r, 0x0000);
    wr_f(r, r->x, OBJ_Y, r->a);
  }
  regs_leave(r);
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
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_dp(r, DP_JOY_HELD)); op_ora(r, 0x8000); wr_dp(r, DP_JOY_HELD, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0x87F5);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0080); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_TARGET, r->a);
    regs_leave(r); nat_rts(s); return;
  }
  op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_cmp(r, 0xFFFF);   /* D4FF */
  if (f_z(r)) { regs_leave(r); nat_rts(s); return; }
  op_cmp(r, 0x8000);
  if (f_z(r)) { regs_leave(r); nat_rts(s); return; }
  op_lda(r, rd_f(r, r->x, OBJ_HANDLER2)); op_cmp(r, 0xDD7D);
  if (!f_z(r)) op_cmp(r, 0xDE40);
  if (f_z(r)) { regs_leave(r); jump_to(s, 0x0ED56E); return; }
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  wr_f(r, r->x, OBJ_GOAL_X, 0); wr_f(r, r->x, OBJ_GOAL_Y, 0); wr_f(r, r->x, OBJ_PARTS, 0); wr_f(r, r->x, OBJ_DRAW, 0);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); op_ora(r, 0x0080); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, rd_dp(r, 0xE6)); op_cmp(r, rd_f(r, r->x, OBJ_X)); /* D540 */
  if (!f_c(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xBFFF); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_lda(r, 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
    op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_ora(r, 0x4000); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_lda(r, 0x91D5); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
    wr_f(r, r->x, OBJ_VX, 0);
  }
  op_lda(r, 0x007F); wr_f(r, r->x, OBJ_COUNTER, r->a);
  regs_leave(r);
  nat_rts(s);
}
