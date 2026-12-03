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

/* ---- the dispatch (literal; Regs mirror the registers, op_* the flags) ---- */

#define LDA_F(off) op_lda(&r, rd_f(&r, r.x, (off)))
#define STA_F(off) wr_f(&r, r.x, (off), r.a)
#define STZ_F(off) wr_f(&r, r.x, (off), 0)
#define LDA_DP(off) op_lda(&r, rd_dp(&r, (off)))

/* the action's address for class*16 + 2*index (00:8694 through DB) */
static uint16_t action_entry(Regs *r, uint16_t index) {
  op_lda(r, rd_abs(r, 0x0721, r->y));                       /* lda $0721,y */
  for (int i = 0; i < 4; i++) op_asl(r);
  op_clc(r);
  op_adc(r, index);
  op_adc(r, index);
  op_tay(r);
  op_lda(r, rd_abs(r, 0x8694, r->y));                       /* lda $8694,y */
  wr_dp(r, 0xE0, r->a);                                     /* sta $e0 */
  wr_dp(r, 0x59, r->x);                                     /* stx $59 */
  return r->a;                                              /* jmp ($00e0) */
}

/* 0E:930F (jsr from 0E:9302, X = the leader): the status bar's box (DB
 * $011A) run as the troop's class's action; it returns to 9302's rtl */
void kaw_box_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  uint16_t to = action_entry(&r, rd_abs(&r, 0x011A, 0));
  regs_leave(&r);
  s->cpu.pc = to;
}

/* 0E:932E (jsl; jsr $9332 ; rtl, X = a troop's head, 04:C564): the
 * troop's chosen action (07:19), unless none (0) or busy ($80), run as
 * the class's action; it returns to the rtl at 9331 */
void kaw_troop_action(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, rd_abs(&r, 0x0719, r.y));
  if (r.a == 0) { regs_leave(&r); nat_rtl(s); return; }
  op_cmp(&r, 0x0080);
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
  op_adc(r, rd_abs(r, 0x0731, r->y));
  op_tay(r);
  op_lda(r, rd_abs(r, 0x0739, r->y));
}
void kaw_troop_unit(Snes *s) { Regs r = regs_enter(s); troop_unit(&r); regs_leave(&r); nat_rts(s); }

/* 0E:D59F body: the troop's action back to none */
static void action_clear(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tay(r);
  op_lda(r, 0);
  wr_abs(r, 0x0719, r->y, 0);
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
    LDA_F(OBJ_HANDLER2); op_cmp(&r, 0xD6C7);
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
    op_lda(r, rd_f(r, r->x, OBJ_HANDLER2)); op_cmp(r, 0xD6C7);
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
  op_lda(r, rd_abs(r, 0x0719, r->y));
  op_cmp(r, n);
  if (f_z(r)) return;
  op_lda(r, n);
  wr_abs(r, 0x0719, r->y, r->a);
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
  LDA_F(OBJ_HANDLER2); op_cmp(&r, 0xD639);
  if (f_z(&r)) goto end;
  halt_into(&r, 0x0002, 0xD5C2);
end:
  regs_leave(&r);
  nat_rtl(s);
}

/* 0D:F8C9 (jsr): a tent pole at dp $45 / $47 (the list 07:AD / 07:BD,
 * 07:CF bytes): A = 1 and 07:CD = its index, else A = 0; X = dp $59 */
void kaw_pole_here(Snes *s) {
  Regs r = regs_enter(s);
  op_ldx(&r, 0);
  op_cmp_v(&r, r.x, rd_abs(&r, 0x07CF, 0));
  while (!f_z(&r)) {
    op_lda(&r, nat_r16(s, (uint32_t)(0x0007AD + r.x)));
    op_cmp(&r, rd_dp(&r, 0x45));
    if (f_z(&r)) {
      op_lda(&r, nat_r16(s, (uint32_t)(0x0007BD + r.x)));
      op_cmp(&r, rd_dp(&r, 0x47));
      if (f_z(&r)) {
        wr_abs(&r, 0x07CD, 0, r.x);
        op_ldx(&r, rd_dp(&r, 0x59));
        op_lda(&r, 1);
        regs_leave(&r); nat_rts(s); return;
      }
    }
    op_ldx(&r, (uint16_t)(r.x + 1)); op_ldx(&r, (uint16_t)(r.x + 1));   /* inx ; inx */
    op_cmp_v(&r, r.x, rd_abs(&r, 0x07CF, 0));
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
  action_set(&r, 0x0002);
  LDA_F(OBJ_HANDLER2); op_cmp(&r, 0x877D);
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
  op_lda(&r, rd_abs(&r, 0x0729, r.y)); op_cmp(&r, 0x0004);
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
  op_lda(&r, 0xDC5C); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0); STA_F(OBJ_COUNTER);
  jsl_keep(&r, 0x0ED59B);
  op_ldx(&r, rd_abs(&r, 0x07CD, 0));
  op_lda(&r, 0);
  nat_w16(s, (uint32_t)(0x0007AD + r.x), r.a);
  nat_w16(s, (uint32_t)(0x0007BD + r.x), r.a);
  goto end;
give_up:
  op_ldx(&r, rd_dp(&r, 0x59));
  op_lda(&r, 0); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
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
  action_set(&r, 0x0003);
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
  halt_into(&r, 0x0002, 0xDC9B);
  LDA_F(OBJ_UNIT); op_and(&r, 0x00FF); op_tay(&r);
  op_lda(&r, 0x0080); wr_abs(&r, 0x0719, r.y, r.a);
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
  action_set(&r, 0x0004);
  LDA_F(OBJ_MOVE); op_and(&r, 0x0880);
  if (!f_z(&r)) goto end;
  LDA_F(OBJ_VY); op_cmp(&r, 0x0001);
  if (f_c(&r)) goto end;
  if (test_fails(&r, 0x0BED44) || test_fails(&r, 0x0BEF66)) goto end;
  LDA_F(OBJ_X); op_and(&r, 0x0003); op_cmp(&r, 0x0001);
  if (!f_z(&r)) goto end;
  op_lda(&r, 0x0082); STA_F(OBJ_MOVE);
  op_lda(&r, 0xDF7B); STA_F(OBJ_HANDLER2);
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
  op_lda(&r, rd_abs(&r, 0x0719, r.y)); op_cmp(&r, 0x0005);
  if (!f_z(&r)) {
    op_lda(&r, 0x0005); wr_abs(&r, 0x0719, r.y, r.a);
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
  op_lda(&r, 0xE0AE); STA_F(OBJ_HANDLER2);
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
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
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
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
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
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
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
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
  STZ_F(OBJ_PARTS);
  regs_leave(&r);
  nat_rtl(s);
}

/* ---- handlers (run by the object loop; X = the object, end at 0E:877D) ---- */

static void next_object(Snes *s, Regs *r, uint8_t p) { regs_leave(r); s->cpu.p = p; jump_to(s, 0x0E877D); }
static void sta_map(Regs *r, uint16_t at, uint16_t v) { wr_abs(r, at, 0, v); }

/* 0E:DF67 (jsr): the tile in A also into the map's copy (7F:670B + Y -
 * $2000); A, X kept */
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
  Regs r = regs_enter(s);
  uint8_t p = s->cpu.p;
  LDA_F(OBJ_X); wr_dp(&r, 0x45, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x47, r.a);
  LDA_F(OBJ_COUNTER); op_lda(&r, (uint16_t)(r.a + 1)); STA_F(OBJ_COUNTER);
  op_cmp(&r, 0x0100);
  if (f_z(&r)) {
    op_ldx(&r, rd_dp(&r, 0x59));
    STZ_F(OBJ_MOVE);
    LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
    op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
    next_object(s, &r, p); return;
  }
  call_near(&r, 0xE19B);
  op_cmp(&r, 0x0003);
  if (f_c(&r)) {
    LDA_F(OBJ_X); op_sec(&r); op_sbc(&r, 0x000C); wr_dp(&r, 0x08, r.a);
    LDA_F(OBJ_Y); wr_dp(&r, 0x0A, r.a);
    op_lda(&r, 0x0015); wr_dp(&r, 0x0C, r.a);
    call_near(&r, 0xE08E);
    LDA_DP(0x08); op_clc(&r); op_adc(&r, 0x0010); wr_dp(&r, 0x08, r.a);
    call_near(&r, 0xE08E);
    LDA_DP(0x08); op_sec(&r); op_sbc(&r, 0x000C); wr_dp(&r, 0x08, r.a);
    LDA_DP(0x0A); op_sec(&r); op_sbc(&r, 0x0008); wr_dp(&r, 0x0A, r.a);
    call_near(&r, 0xE08E);
    op_ldx(&r, rd_dp(&r, 0x59));
    op_lda(&r, 0xD639); STA_F(OBJ_HANDLER2);
    op_lda(&r, 0x0020); STA_F(OBJ_DRAW);
  }
  next_object(s, &r, p);
}

/* 0E:D639 (handler2, once the pieces are done): the catapult (0E:8FCF, then
 * 0D:FA80) at the head's place, the troop around it (0E:D75A), the head
 * works it (0E:D6C7), walking 24 left / 16 right of it (its facing flips) */
void kaw_catapult_make(Snes *s) {
  Regs r = regs_enter(s);
  uint8_t p = s->cpu.p;
  LDA_F(OBJ_X); wr_dp(&r, 0x45, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x47, r.a);
  LDA_F(OBJ_ATTR); op_and(&r, 0x4000); wr_dp(&r, 0x0E, r.a);
  LDA_F(OBJ_PARTS);
  if (!f_z(&r)) goto end;
  call_near(&r, 0x8FCF);
  op_cmp_v(&r, r.x, 0xFFFF);
  if (f_z(&r)) goto end;
  jsl_keep(&r, 0x0DFA80);
  op_ldx(&r, rd_dp(&r, 0x59));
  call_near(&r, 0xD75A);
  STZ_F(OBJ_TARGET); STZ_F(OBJ_COUNTER);
  op_lda(&r, 0x0080); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, 0xD6C7); STA_F(OBJ_HANDLER2);
  op_lda(&r, 0x0030); STA_F(OBJ_DRAW);
  STZ_F(OBJ_PARTS);
  LDA_DP(0x0E); op_and(&r, 0x4000);
  if (!f_z(&r)) {
    LDA_DP(0x45); op_sec(&r); op_sbc(&r, 0x0018); wr_dp(&r, 0x45, r.a);
    LDA_F(OBJ_ATTR); op_and(&r, 0xBFFF); STA_F(OBJ_ATTR);
    op_lda(&r, 0x6E2B); STA_F(OBJ_VX_FRAC);
    op_lda(&r, 0xFFFF); STA_F(OBJ_VX);
  } else {
    LDA_DP(0x45); op_clc(&r); op_adc(&r, 0x0010); wr_dp(&r, 0x45, r.a);
    LDA_F(OBJ_ATTR); op_ora(&r, 0x4000); STA_F(OBJ_ATTR);
    op_lda(&r, 0x91D5); STA_F(OBJ_VX_FRAC);
    STZ_F(OBJ_VX);
  }
  LDA_DP(0x45); STA_F(OBJ_GOAL_X);
  LDA_DP(0x47); STA_F(OBJ_GOAL_Y);
end:
  op_ldx(&r, rd_dp(&r, 0x59));
  next_object(s, &r, p);
}

/* 0E:DC5C (handler2, the tent's head): $80 steps, then the old tent becomes
 * a pole's picture (0E:DA1E at dp $E6 / $E8), the tent's place moves
 * (0D:FAD9) and the head goes in (0E:D542) */
void kaw_tent_up(Snes *s) {
  Regs r = regs_enter(s);
  op_ldx(&r, rd_dp(&r, 0x59));
  LDA_F(OBJ_COUNTER); op_cmp(&r, 0x0080);
  if (!f_z(&r)) {
    op_lda(&r, (uint16_t)(r.a + 1)); STA_F(OBJ_COUNTER);
  } else {
    LDA_DP(0xE6); wr_dp(&r, 0x45, r.a);
    LDA_DP(0xE8); wr_dp(&r, 0x47, r.a);
    jsl_keep(&r, 0x0EDA1E);
    op_cmp_v(&r, r.x, 0xFFFF);
    if (!f_z(&r)) {
      jsl_keep(&r, 0x0DFAD9);
      LDA_DP(0xE6);
      call_near(&r, 0xD542);
    }
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  regs_leave(&r);
  jump_to(s, 0x0E877D);
}

/* 0E:DF7B (handler2, the barrels' head at a hole's edge): its x a little
 * ahead (13 left facing left, 7 right facing right; 8 less facing right
 * when the cell ahead is solid); if the cell ahead at the ground's row is
 * empty (& $CF), a barrel (0E:8FCF, 0D:FB11) and the builder leaves
 * (0E:A4F6, B38E); else the action ends and the head walks on */
void kaw_barrel_drop(Snes *s) {
  Regs r = regs_enter(s);
  uint8_t p = s->cpu.p;
  LDA_F(OBJ_X); wr_dp(&r, 0x45, r.a);
  LDA_F(OBJ_Y); wr_dp(&r, 0x47, r.a);
  LDA_F(OBJ_ATTR); op_and(&r, 0x4000);
  if (!f_z(&r)) {
    call_near(&r, 0xE213);
    op_lda(&r, rd_abs(&r, 0x0202, r.y)); op_and(&r, 0x03FF); op_asl(&r); op_tay(&r);
    op_lda(&r, rd_abs(&r, W_TILE_ATTR, r.y)); op_and(&r, 0x00CF);
    if (f_z(&r)) { LDA_DP(0x45); op_sec(&r); op_sbc(&r, 0x0008); wr_dp(&r, 0x45, r.a); }
  }
  call_near(&r, 0xE213);
  LDA_F(OBJ_ATTR); op_and(&r, 0x4000);
  if (f_z(&r)) {
    op_ldy(&r, (uint16_t)(r.y - 1)); op_ldy(&r, (uint16_t)(r.y - 1));
    LDA_DP(0x45); op_sec(&r); op_sbc(&r, 0x000D); wr_dp(&r, 0x45, r.a);
  } else {
    op_ldy(&r, (uint16_t)(r.y + 1)); op_ldy(&r, (uint16_t)(r.y + 1));
    LDA_DP(0x45); op_clc(&r); op_adc(&r, 0x0007); wr_dp(&r, 0x45, r.a);
  }
  op_lda(&r, rd_abs(&r, 0x0202, r.y)); op_and(&r, 0x03FF); op_asl(&r); op_tay(&r);
  op_lda(&r, rd_abs(&r, W_TILE_ATTR, r.y)); op_and(&r, 0x00CF);
  if (!f_z(&r)) {
    op_ldx(&r, rd_dp(&r, 0x59));
    call_near(&r, 0xD59F);
    op_ldx(&r, rd_dp(&r, 0x59));
    LDA_F(OBJ_MOVE); op_and(&r, 0xF77D); STA_F(OBJ_MOVE);
    LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
    op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
    STZ_F(OBJ_PARTS);
    next_object(s, &r, p); return;
  }
  call_near(&r, 0x8FCF);
  op_cmp_v(&r, r.x, 0xFFFF);
  if (!f_z(&r)) {
    jsl_keep(&r, 0x0DFB11);
    call_near(&r, 0xA4F6);
    call_near(&r, 0xB38E);
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  next_object(s, &r, p);
}

/* 0E:E019 (handler, a barrel falling): y += vy (16.16), vy += 1/4 up to 6;
 * on solid ground (& $010F) the cell above becomes dp $33's tile (unless
 * it has the priority bit, or the barrel is still above y $08), and it's
 * freed */
void kaw_barrel_fall(Snes *s) {
  Regs r = regs_enter(s);
  LDA_F(OBJ_Y_FRAC); op_clc(&r); op_adc(&r, rd_f(&r, r.x, OBJ_VY_FRAC)); STA_F(OBJ_Y_FRAC);
  LDA_F(OBJ_Y); op_adc(&r, rd_f(&r, r.x, OBJ_VY)); STA_F(OBJ_Y);
  LDA_F(OBJ_VY_FRAC); op_clc(&r); op_adc(&r, 0x4000); STA_F(OBJ_VY_FRAC);
  LDA_F(OBJ_VY); op_adc(&r, 0x0000);
  op_cmp(&r, 0x0006);
  if (f_n(&r)) STA_F(OBJ_VY);
  call_near(&r, 0xE213);
  op_lda(&r, rd_abs(&r, 0x0002, r.y)); op_and(&r, 0x03FF); op_asl(&r); op_tax(&r);
  op_lda(&r, rd_abs(&r, W_TILE_ATTR, r.x)); op_and(&r, 0x010F);
  if (!f_z(&r)) {
    op_lda(&r, r.y); op_sec(&r); op_sbc(&r, 0x0200); op_tay(&r);
    op_lda(&r, rd_abs(&r, 0x0002, r.y)); op_and(&r, 0x2000);
    if (f_z(&r)) {
      op_ldx(&r, rd_dp(&r, 0x59));
      LDA_F(OBJ_Y); op_cmp(&r, rd_f(&r, r.x, OBJ_TARGET));
      if (f_c(&r)) { LDA_DP(0x33); sta_map(&r, (uint16_t)(r.y + 2), r.a); }
    }
    op_ldx(&r, rd_dp(&r, 0x59));
    op_ldy(&r, rd_abs(&r, 0x0114, 0));
    call_near(&r, 0x8FF9);
  }
  op_ldx(&r, rd_dp(&r, 0x59));
  regs_leave(&r);
  jump_to(s, 0x0E877D);
}

/* 0E:E0AE (handler2, the ladder's head once its wait is over): if there's
 * still room (0B:EEB7), the ladder's 6 tiles (DB $07DB-07E5) into the map
 * at the head's two columns, 3 rows up; the builder leaves (target $8000,
 * to the tent 0E:D542, 0E:A4F6) and the next walks on (0E:E13C); else the
 * action ends */
void kaw_ladder_build(Snes *s) {
  Regs r = regs_enter(s);
  uint8_t p = s->cpu.p;
  LDA_F(OBJ_PARTS);
  if (!f_z(&r)) goto end;
  if (test_fails(&r, 0x0BEEB7)) {
    op_ldx(&r, rd_dp(&r, 0x59));
    op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
    STZ_F(OBJ_PARTS);
    LDA_F(OBJ_MOVE); op_and(&r, 0xF77D); STA_F(OBJ_MOVE);
    LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
    call_near(&r, 0xD59F);
    next_object(s, &r, p); return;
  }
  call_near(&r, 0xE213);
  op_lda(&r, r.y); op_sec(&r); op_sbc(&r, 0x0400); op_tay(&r);
  static const uint16_t at[6] = { 0x0000, 0x0002, 0x0200, 0x0202, 0x0400, 0x0402 };
  for (int i = 0; i < 6; i++) { op_lda(&r, rd_abs(&r, (uint16_t)(0x07DB + i * 2), 0)); sta_map(&r, (uint16_t)(r.y + at[i]), r.a); }
  op_ldx(&r, rd_dp(&r, 0x59));
  call_near(&r, 0xD59F);
  op_lda(&r, 0x8000); STA_F(OBJ_TARGET);
  LDA_DP(0xE6);
  call_near(&r, 0xD542);
  call_near(&r, 0xA4F6);
  LDA_F(OBJ_MOVE); op_and(&r, 0xFFFD); STA_F(OBJ_MOVE);
  LDA_F(OBJ_TILE); op_and(&r, 0xFFDF); STA_F(OBJ_TILE);
  op_lda(&r, 0x877D); STA_F(OBJ_HANDLER2);
  STZ_F(OBJ_PARTS);
  call_near(&r, 0xE13C);
end:
  op_ldx(&r, rd_dp(&r, 0x59));
  next_object(s, &r, p);
}
