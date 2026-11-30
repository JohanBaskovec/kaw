/*
 * Object occupancy grid (WRAM 7E:A000-7E:DFFF).
 *
 * Each frame the game clears the cells objects occupied (04:B80A), moves them,
 * then marks the new cells (04:B915). A cell holds the pointer of the object
 * in it; a multi-part object marks one cell per part, with the part record's
 * table pointer in the cell one row below. When a cell is already taken,
 * 0E:C107 handles the meeting of the two objects (collision).
 *
 * Cell address = $A000 + (((y + $23) >> 3 & $FE) << 8 | ((x + $23) >> 3 & $1FE)) & $3FFF
 * where dp $23 cycles 0, 4, 8, 12 every frame (04:B915). Coordinates are an
 * object's position (+ part offsets for multi-part objects).
 *
 * Both routines run with DB = $7E (they set it and restore it), M=0, X=0, and
 * restore P with PLP. Part tables are read as bank 00: $93B3 or $BE66 (9-byte
 * records; see sprites.c), chosen by bit 14 of the object's $22.
 */
#include "kaw_game.h"

typedef struct { Snes *s; uint16_t d; } Ctx;

static uint16_t dp16(Ctx *k, uint8_t off) { return nat_r16(k->s, (uint16_t)(k->d + off)); }
static void set_dp16(Ctx *k, uint8_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + 1), v >> 8);
}
static uint16_t field(Ctx *k, uint16_t obj, uint8_t off) { return nat_r16(k->s, (uint16_t)(k->d + off + obj)); }
static void set_field(Ctx *k, uint16_t obj, uint8_t off, uint16_t v) {
  nat_w8(k->s, (uint16_t)(k->d + off + obj), v & 0xFF);
  nat_w8(k->s, (uint16_t)(k->d + off + obj + 1), v >> 8);
}
/* DB-relative (DB is $7E while these run, unless a called routine changes it) */
static uint32_t dba(Ctx *k, uint16_t a) { return ((uint32_t)k->s->cpu.db << 16) + a; }
static uint16_t abs16(Ctx *k, uint16_t a) { return nat_r16(k->s, dba(k, a)); }
static void set_abs16(Ctx *k, uint16_t a, uint16_t v) { nat_w16(k->s, dba(k, a), v); }
static uint16_t part16(Ctx *k, uint32_t table, uint16_t x, int off) {   /* lda $00tttt+off,x */
  return nat_r16(k->s, (table + off + x) & 0xFFFFFF);
}
static uint32_t part_table(Ctx *k, uint16_t obj) { return (field(k, obj, OBJ_ATTR) & 0x4000) ? 0x0093B3 : 0x00BE66; }

/* php ; phb ; rep #$30 ; set DB=$7E   /   plb ; plp ; rtl */
typedef struct { uint8_t p, db; } Saved;
static Saved enter(Snes *s) {
  Saved v = { s->cpu.p, s->cpu.db };
  s->cpu.p &= ~(FLAG_M | FLAG_X);
  s->cpu.db = 0x7E;
  return v;
}
static void leave(Snes *s, Saved v) { s->cpu.db = v.db; s->cpu.p = v.p; nat_rtl(s); }

/* Builds the cell address the way the original does, through $1C7D/$1C7E
 * (stz $1c7d ; sta $1c7e ; ... ; ora $1c7d), with the carry threaded through
 * the additions and shifts. `c` is the carry before the first `adc $23`. */
static uint16_t cell_address(Ctx *k, uint16_t ysum, uint16_t xsum, bool *c) {
  set_abs16(k, 0x1C7D, 0);
  uint16_t t = dp16(k, DP_GRID_PHASE);
  uint32_t r = (uint32_t)ysum + t + *c;
  uint16_t a = (uint16_t)r;
  *c = (a >> 2) & 1;                          /* last bit shifted out by the 3rd lsr */
  set_abs16(k, 0x1C7E, (uint16_t)((a >> 3) & 0x00FE));
  r = (uint32_t)xsum + t + *c;
  a = (uint16_t)r;
  *c = (a >> 2) & 1;
  a = (uint16_t)(((a >> 3) & 0x01FE) | abs16(k, 0x1C7D));
  a &= 0x3FFF;
  r = (uint32_t)a + 0xA000;                   /* clc ; adc #$a000 */
  *c = r > 0xFFFF;
  return (uint16_t)r;
}

/* 04:B80A  Clear the cells occupied by every active object (but the first). */
void kaw_grid_clear(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  Saved sv = enter(s);
  uint16_t a = s->cpu.a, x = s->cpu.x, y = dp16(k, DP_ACTIVE_COUNT2);
  set_abs16(k, 0x0114, y);
  for (;;) {
    y = (uint16_t)(abs16(k, 0x0114) - 2);
    if (y == 0) break;
    set_abs16(k, 0x0114, y);
    x = abs16(k, (uint16_t)(0x0665 + y));
    a = field(k, x, OBJ_GRID_PARTS);
    if (a == 0) {
      /* single-cell object: clear the cell it recorded in $34 */
      a = field(k, x, OBJ_STATE) & 0x2000;
      if (a) continue;
      a = field(k, x, OBJ_GRID_CELL);
      x = a;
      set_abs16(k, x, 0);
      continue;
    }
    a = field(k, x, OBJ_DRAW) & 0x0010;
    if (!a) continue;
    set_dp16(k, 0x45, field(k, x, OBJ_X));
    set_dp16(k, 0x47, field(k, x, OBJ_Y));
    uint32_t table = part_table(k, x);
    x = field(k, x, OBJ_GRID_PARTS);
    for (;; x = (uint16_t)(x + 9), a = x) {
      a = part16(k, table, x, 0) & 0x001F;
      if (!a) break;
      if (part16(k, table, x, 0) & 0x0020) continue;
      /* clc ; adc $45 ; adc $23 (carry chained) -- same for y with $47 */
      uint32_t px = (uint32_t)part16(k, table, x, 1) + dp16(k, 0x45);
      uint32_t py = (uint32_t)part16(k, table, x, 3) + dp16(k, 0x47);
      bool cx = px > 0xFFFF, cy = py > 0xFFFF;
      uint16_t t = dp16(k, DP_GRID_PHASE);
      uint16_t yy = (uint16_t)((uint16_t)px + t + cx);
      set_abs16(k, 0x1C7D, 0);
      uint16_t row = (uint16_t)((uint16_t)py + t + cy);
      set_abs16(k, 0x1C7E, (uint16_t)((row >> 3) & 0x00FE));
      uint16_t cell = (uint16_t)((((yy >> 3) & 0x01FE) | abs16(k, 0x1C7D)) & 0x3FFF);
      cell = (uint16_t)(cell + 0xA000);
      set_abs16(k, cell, 0);
    }
  }
  s->cpu.a = a;
  s->cpu.x = x;
  s->cpu.y = 0;
  leave(s, sv);
}

/* 04:B915  Mark the cells of every active object (but the first); handle
 * objects meeting in a cell through 0E:C107. */
void kaw_grid_mark(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  Saved sv = enter(s);
  uint32_t r = (uint32_t)dp16(k, DP_GRID_PHASE) + 4;
  bool c = r > 0xFFFF;
  set_dp16(k, DP_GRID_PHASE, (uint16_t)r & 0x000C);
  set_dp16(k, 0x81, (uint16_t)((dp16(k, 0x81) ^ 3) & 3));
  set_abs16(k, 0x0114, dp16(k, DP_ACTIVE_COUNT2));
  for (;;) {
    uint16_t y = (uint16_t)(abs16(k, 0x0114) - 2);
    if (y == 0) break;
    set_abs16(k, 0x0114, y);
    uint16_t obj = abs16(k, (uint16_t)(0x0665 + y));
    uint16_t parts = field(k, obj, OBJ_PARTS);
    set_field(k, obj, OBJ_GRID_PARTS, parts);
    if (parts == 0) {
      /* single cell */
      if (field(k, obj, OBJ_STATE) & 0x2000) continue;
      uint16_t cell = cell_address(k, field(k, obj, OBJ_Y), field(k, obj, OBJ_X), &c);
      set_field(k, obj, OBJ_GRID_CELL, cell);
      set_dp16(k, DP_COLL_A, obj);
      uint16_t other = abs16(k, cell);
      if (!other) { set_abs16(k, cell, obj); continue; }
      set_dp16(k, DP_COLL_B, other);
      set_dp16(k, DP_COLL_A_LAYER, field(k, obj, OBJ_LAYER));
      set_dp16(k, 0x2B, field(k, obj, OBJ_X));
      set_dp16(k, 0x2F, field(k, obj, OBJ_Y));
      set_abs16(k, cell, obj);
      /* registers as the original has them at its jsl: A = X = object, Y = cell,
       * flags from the last load; carry/overflow clear (from adc #$a000) */
      s->cpu.a = obj; s->cpu.x = obj; s->cpu.y = cell;
      nat_nz16(s, obj); nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false);
      nat_call_long(s, 0x0EC107);
      c = s->cpu.p & FLAG_C;                    /* the carry survives into the next object */
      continue;
    }
    if (!(field(k, obj, OBJ_DRAW) & 0x0010)) continue;
    /* multi-part: one cell per part, part table pointer in the cell below */
    set_dp16(k, DP_GRID_OBJ, obj);
    uint32_t table = part_table(k, obj);
    set_dp16(k, 0x45, field(k, obj, OBJ_X));
    set_dp16(k, 0x47, field(k, obj, OBJ_Y));
    for (uint16_t x = parts;; x = (uint16_t)(x + 9), c = false) {   /* clc ; adc #9 */
      if (!(part16(k, table, x, 0) & 0x001F)) break;
      if (part16(k, table, x, 0) & 0x0020) continue;
      set_abs16(k, 0x1C7D, 0);
      set_dp16(k, DP_COLL_A_LAYER, part16(k, table, x, 7));
      uint32_t py = (uint32_t)part16(k, table, x, 3) + dp16(k, 0x47);
      set_dp16(k, 0x2F, (uint16_t)py);
      bool cy = py > 0xFFFF;
      uint16_t t = dp16(k, DP_GRID_PHASE);
      uint16_t row = (uint16_t)((uint16_t)py + t + cy);
      set_abs16(k, 0x1C7E, (uint16_t)((row >> 3) & 0x00FE));
      uint32_t px = (uint32_t)part16(k, table, x, 1) + dp16(k, 0x45);
      set_dp16(k, 0x2B, (uint16_t)px);
      bool cx = px > 0xFFFF;
      uint16_t col = (uint16_t)((uint16_t)px + t + cx);
      uint16_t cell = (uint16_t)((((col >> 3) & 0x01FE) | abs16(k, 0x1C7D)) & 0x3FFF);
      cell = (uint16_t)(cell + 0xA000);
      uint16_t other = abs16(k, cell);
      if (other) {
        set_dp16(k, DP_COLL_B, other);
        set_dp16(k, DP_COLL_A, dp16(k, DP_GRID_OBJ));
        /* at the original's jsl: A = object ($F4), X = part pointer, Y = cell */
        s->cpu.a = dp16(k, DP_GRID_OBJ); s->cpu.x = x; s->cpu.y = cell;
        nat_nz16(s, s->cpu.a); nat_setp(s, FLAG_C, false); nat_setp(s, FLAG_V, false);
        nat_call_long(s, 0x0EC107);
      }
      set_abs16(k, cell, dp16(k, DP_GRID_OBJ));
      set_abs16(k, (uint16_t)(cell + 0x0100), x);
    }
  }
  leave(s, sv);
}
