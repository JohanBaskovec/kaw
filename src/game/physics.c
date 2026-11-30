/*
 * Object movement and terrain helpers (bank 0E). All are called with JSR,
 * M=0, X=0; callers use the registers and flags they leave, so the
 * translations reproduce those exactly.
 *
 * Object fields (X = object pointer, dp-indexed):
 *   $00/$02  x position, integer / fraction     $14/$16  x velocity, int / frac
 *   $04/$06  y position, integer / fraction     $18/$1A  y velocity, int / frac
 *   $0E      flags (bit 1: horizontal movement off)
 * The level map is at 7E:2000 (128 x 128 words), so the map word for tile
 * (tx, ty) is at $2000 + ty * $100 + tx * 2. Tile attributes are at 7E:E100
 * (one word per tile number); see docs/ROM_ANALYSIS.md.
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
static uint32_t dba(Ctx *k, uint16_t a) { return ((uint32_t)k->s->cpu.db << 16) + a; }
static uint16_t abs16(Ctx *k, uint16_t a, uint16_t idx) { return nat_r16(k->s, (dba(k, a) + idx) & 0xFFFFFF); }
static void set_abs16(Ctx *k, uint16_t a, uint16_t v) { nat_w16(k->s, dba(k, a), v); }

/* 0E:AC25  Move object $59 by its velocity (16.16 fixed point); the x part is
 * skipped when bit 1 of its $0E is set. Leaves X = object, A = last sum. */
void kaw_apply_velocity(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  Cpu *c = nat_cpu(s);
  uint16_t x = dp16(k, DP_CUR_OBJ);
  c->x = x;
  uint16_t a = nat_adc16(s, field(k, x, OBJ_Y_FRAC), field(k, x, OBJ_VY_FRAC), false);
  set_field(k, x, OBJ_Y_FRAC, a);
  a = nat_adc16(s, field(k, x, OBJ_Y), field(k, x, OBJ_VY), s->cpu.p & FLAG_C);
  set_field(k, x, OBJ_Y, a);
  a = field(k, x, OBJ_MOVE) & 0x0002;
  if (a) {
    nat_nz16(s, a);                     /* and #$0002 */
  } else {
    a = nat_adc16(s, field(k, x, OBJ_X_FRAC), field(k, x, OBJ_VX_FRAC), false);
    set_field(k, x, OBJ_X_FRAC, a);
    a = nat_adc16(s, field(k, x, OBJ_X), field(k, x, OBJ_VX), s->cpu.p & FLAG_C);
    set_field(k, x, OBJ_X, a);
  }
  c->a = a;
  nat_rts(s);
}

/* 0E:AF92 / 0E:AFB0  Map address of the tile under object X: AF92 is one row
 * down and one tile left of AFB0's. Built through $1C7D/$1C7E like the
 * original; returns it in A and Y. */
static uint16_t tile_address(Ctx *k, uint16_t x, bool below_left) {
  set_abs16(k, 0x1C7D, 0);
  set_abs16(k, 0x1C7E, (uint16_t)((field(k, x, OBJ_Y) >> 2) & 0x00FE));
  uint16_t a = (uint16_t)(field(k, x, OBJ_X) >> 2);
  if (below_left) a = (uint16_t)(a - 1);
  a = (uint16_t)((a & 0x01FE) | abs16(k, 0x1C7D, 0));
  a = nat_adc16(k->s, a, below_left ? 0x2200 : 0x2000, false);
  k->s->cpu.a = a;
  k->s->cpu.y = a;
  return a;
}
void kaw_tile_addr_below(Snes *s) { Ctx kk = { s, s->cpu.d }; tile_address(&kk, s->cpu.x, true); nat_rts(s); }
void kaw_tile_addr(Snes *s) { Ctx kk = { s, s->cpu.d }; tile_address(&kk, s->cpu.x, false); nat_rts(s); }

/* 0E:AC49  Read the map words around object X (from AF92's address y):
 *   $BE = [y], $C0 = [y+2], $C2 = [y+4], $07A9 = [y+6],
 *   $07A5 = [y+$200], $BC = [y+$202], $07A7 = [y+$204].
 * Leaves Y = address, A = the last word read. */
void kaw_read_tiles(Snes *s) {
  Ctx kk = { s, s->cpu.d }, *k = &kk;
  uint16_t y = tile_address(k, s->cpu.x, true);
  set_dp16(k, 0xBE, abs16(k, 0x0000, y));
  set_dp16(k, 0xC0, abs16(k, 0x0002, y));
  set_dp16(k, 0xC2, abs16(k, 0x0004, y));
  set_abs16(k, 0x07A9, abs16(k, 0x0006, y));
  set_abs16(k, 0x07A5, abs16(k, 0x0200, y));
  set_abs16(k, 0x07A7, abs16(k, 0x0204, y));
  uint16_t a = abs16(k, 0x0202, y);
  set_dp16(k, 0xBC, a);
  s->cpu.a = a;
  nat_nz16(s, a);
  nat_rts(s);
}

/* ---- 0E:AC73  Terrain response for object $59 ----
 *
 * Reads the tiles around the object (AC49) and, from their attributes in the
 * table at DB:$E100 (one word per tile number), keeps it on the ground, moves
 * it along slopes, or lets it fall:
 *   attribute bits: $0001/$0004 solid, $0100 ..., $4000 slope direction,
 *   bits 2-5 ($003C) height profile index into DB:$F100 / DB:$F180 (8 rows
 *   of 8 pixels, chosen by the slope direction).
 * Falling (ADD1) adds gravity ($4000/65536 per frame) to the y velocity; at
 * speeds 3-4 a falling animation starts, from 5 on the object is hurt (C005)
 * unless it's of a kind that survives falls.
 * Callees: AFE7 (start falling), C005 (sound/hurt), 85A8, 9D32 (landing).
 *
 * Registers: A, X, Y are reproduced; callers don't read the flags. */

typedef struct {
  Ctx k;
  uint16_t a, x, y;
} Phys;

static uint16_t attr(Phys *p, uint16_t tile) {      /* and #$03ff ; asl ; tay ; lda $e100,y */
  p->y = (uint16_t)((tile & 0x03FF) << 1);
  return abs16(&p->k, 0xE100, p->y);
}
static void call(Phys *p, uint16_t addr) {           /* jsr addr (original code) */
  Snes *s = p->k.s;
  s->cpu.a = p->a; s->cpu.x = p->x; s->cpu.y = p->y;
  nat_nz16(s, p->a);
  nat_call_near(s, addr);
  p->a = s->cpu.a; p->x = s->cpu.x; p->y = s->cpu.y;
}

/* AF40: landing handler, depending on the object's state bits */
static void landed(Phys *p) {
  p->a = field(&p->k, p->x, 0x0E) & 0x3000;
  if (!p->a) return;
  if (p->a & 0x2000) { p->a &= 0x2000; call(p, 0x9D32); }
  else { p->a &= 0x2000; call(p, 0x85A8); }
}

/* AF54: start walking (give a default x velocity if none) */
static void walk_on(Phys *p) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  if (field(k, x, OBJ_VX_FRAC) | field(k, x, OBJ_VX)) { landed(p); return; }
  set_field(k, x, OBJ_VX_FRAC, 0x6E2B);
  set_field(k, x, OBJ_VX, 0xFFFF);
  if (field(k, x, OBJ_ATTR) & 0x4000) {                  /* facing the other way: negate */
    uint32_t lo = (uint32_t)(field(k, x, OBJ_VX_FRAC) ^ 0xFFFF) + 1;
    set_field(k, x, OBJ_VX_FRAC, (uint16_t)lo);
    uint16_t hi = (uint16_t)((field(k, x, OBJ_VX) ^ 0xFFFF) + (lo > 0xFFFF));
    set_field(k, x, OBJ_VX, hi);
  }
  landed(p);
}

/* AF20: on the ground: stop falling */
static void on_ground(Phys *p) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  p->a = field(k, x, OBJ_VY) | field(k, x, OBJ_VY_FRAC);
  if (!p->a) { landed(p); return; }
  set_field(k, x, OBJ_VY, 0);
  set_field(k, x, OBJ_VY_FRAC, 0);
  p->a = field(k, x, OBJ_MOVE) & 0x3000;
  if (p->a == 0) { walk_on(p); return; }
  p->a &= 0x2000;
  if (p->a) { call(p, 0x9D32); return; }
  call(p, 0x85A8);
  walk_on(p);
}

/* ADD1: in the air: gravity, fall states */
static void fall(Phys *p) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  uint32_t f = (uint32_t)field(k, x, OBJ_VY_FRAC) + 0x4000;
  set_field(k, x, OBJ_VY_FRAC, (uint16_t)f);
  p->a = (uint16_t)(field(k, x, OBJ_VY) + (f > 0xFFFF));
  if ((p->a & 0x8000) || p->a < 3) { set_field(k, x, OBJ_VY, p->a); return; }
  if (p->a < 5) {
    set_field(k, x, OBJ_VY, p->a);
    p->a = field(k, x, OBJ_HANDLER);
    if (p->a == 0xF144) return;
    p->a = field(k, x, OBJ_PARTS);
    if (p->a) return;
    p->a = field(k, x, OBJ_MOVE) & 0x3000;
    if (p->a) return;
    call(p, 0xAFE7);
    x = p->x;
    p->a = field(k, x, OBJ_MOVE) | 0x1002;
    set_field(k, x, OBJ_MOVE, p->a);
    p->a = nat_r16(k->s, (0x7EF278 + (field(k, x, OBJ_UNIT) & 0x00FF)) & 0xFFFFFF);
    set_field(k, x, OBJ_PARTS, p->a);
    set_field(k, x, OBJ_DRAW, 0x0020);
    set_field(k, x, OBJ_ANIM_STEP, 0);
    set_field(k, x, OBJ_ANIM_PERIOD, 0x000A);
    set_field(k, x, OBJ_ANIM_TIME, 0);
    p->a = 0x000A;
    return;
  }
  /* AE28: falling fast */
  set_dp16(k, 0x08, p->a);
  p->a = field(k, x, OBJ_HANDLER);
  if (p->a == 0xF144) { p->a = dp16(k, 0x08); set_field(k, x, OBJ_VY, p->a); return; }
  p->a = field(k, x, OBJ_MOVE) & 0x2000;
  if (p->a) return;
  p->a = nat_r16(k->s, (0x7EF340 + (field(k, x, OBJ_UNIT) & 0x00FF)) & 0xFFFFFF);
  if (p->a == 0x04C4 || p->a == 0x0DB8 || p->a == 0x0444) return;
  p->a = field(k, x, OBJ_STATE) & 0x0004;
  if (p->a) return;
  p->a = 0x0082;
  call(p, 0xC005);
  x = p->x;
  p->a = field(k, x, OBJ_MOVE) | 0x2000;
  set_field(k, x, OBJ_MOVE, p->a);
}

/* x position +/- 0x4E20/65536 (sloped ground pushes the object sideways) */
static void nudge(Phys *p, bool left) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  uint16_t frac = field(k, x, OBJ_X_FRAC);
  if (!left) {
    uint32_t r = (uint32_t)frac + 0x4E20;
    set_field(k, x, OBJ_X_FRAC, (uint16_t)r);
    p->a = (uint16_t)(field(k, x, OBJ_X) + (r > 0xFFFF));
  } else {
    /* clc ; sbc #$4e20 ; sbc #$0000: subtracts one more, borrow chained */
    int32_t r = (int32_t)frac - 0x4E20 - 1;
    set_field(k, x, OBJ_X_FRAC, (uint16_t)r);
    p->a = (uint16_t)(field(k, x, OBJ_X) - 0 - (r < 0 ? 1 : 0));
  }
  set_field(k, x, OBJ_X, p->a);
}

/* AD13: standing on a profiled tile ($45 = its attributes) */
static void stand_profiled(Phys *p) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  p->a = dp16(k, 0x45) & 0x003C;
  if (!p->a) {                                        /* ADC6: flat */
    p->a = field(k, x, OBJ_Y) & 0xFFF8;
    set_field(k, x, OBJ_Y, p->a);
    on_ground(p);
    return;
  }
  p->a &= 0x0038;
  set_abs16(k, 0x011C, p->a);
  p->a = (uint16_t)(((field(k, x, OBJ_X) & 0x0007) | abs16(k, 0x011C, 0)) << 1);
  p->y = p->a;
  uint16_t table = (dp16(k, 0xBC) & 0x4000) ? 0xF180 : 0xF100;
  uint16_t h = abs16(k, table, p->y);
  p->a = (uint16_t)((field(k, x, OBJ_Y) & 0x0007) - h);
  if (p->a & 0x8000) { fall(p); return; }             /* above the surface */
  p->a = (uint16_t)((field(k, x, OBJ_Y) & 0xFFF8) | h);
  set_field(k, x, OBJ_Y, p->a);
  walk_on(p);
}

/* AD6D: inside a profiled tile: climb onto it if it slopes the right way */
static void climb(Phys *p) {
  Ctx *k = &p->k;
  uint16_t x = p->x;
  set_dp16(k, 0x45, p->a);
  bool facing = field(k, x, OBJ_ATTR) & 0x4000;
  bool slope = dp16(k, 0xC0) & 0x4000;
  if (facing == slope) { p->a = dp16(k, 0xC0) & 0x4000; on_ground(p); return; }
  p->a = dp16(k, 0x45) & 0x0038;
  set_abs16(k, 0x011C, p->a);
  p->a = (uint16_t)(((field(k, x, OBJ_X) & 0x0007) + abs16(k, 0x011C, 0)) << 1);
  p->y = p->a;
  uint16_t table = (dp16(k, 0xC0) & 0x4000) ? 0xF180 : 0xF100;
  p->a = (uint16_t)(((field(k, x, OBJ_Y) - 8) & 0xFFF8) | abs16(k, table, p->y));
  set_field(k, x, OBJ_Y, p->a);
  on_ground(p);
}

void kaw_terrain(Snes *s) {
  Phys pp = { { s, s->cpu.d }, 0, 0, 0 }, *p = &pp;
  Ctx *k = &p->k;
  p->x = dp16(k, DP_CUR_OBJ);
  s->cpu.x = p->x;
  /* AC49: read the surrounding tiles */
  p->y = tile_address(k, p->x, true);
  set_dp16(k, 0xBE, abs16(k, 0x0000, p->y));
  set_dp16(k, 0xC0, abs16(k, 0x0002, p->y));
  set_dp16(k, 0xC2, abs16(k, 0x0004, p->y));
  set_abs16(k, 0x07A9, abs16(k, 0x0006, p->y));
  set_abs16(k, 0x07A5, abs16(k, 0x0200, p->y));
  set_abs16(k, 0x07A7, abs16(k, 0x0204, p->y));
  set_dp16(k, 0xBC, abs16(k, 0x0202, p->y));
  set_dp16(k, 0x35, p->y);

  p->a = attr(p, dp16(k, 0xBC));                      /* tile under the feet */
  set_dp16(k, 0x45, p->a);
  if (!(p->a & 0x0105)) {
    fall(p);
  } else {
    p->a = attr(p, dp16(k, 0xC0)) & 0x4005;           /* tile in front */
    if (p->a) {
      if (p->a & 0x4000) nudge(p, dp16(k, 0xC0) & 0x4000);
      p->a = abs16(k, 0xE100, p->y) & 0x003C;
      if (p->a) {
        climb(p);
      } else {
        p->a = (uint16_t)(field(k, p->x, OBJ_Y) - 8);
        set_field(k, p->x, OBJ_Y, p->a);
        on_ground(p);
      }
    } else {
      if (dp16(k, 0x45) & 0x4000) nudge(p, dp16(k, 0xBC) & 0x4000);
      stand_profiled(p);
    }
  }
  s->cpu.a = p->a; s->cpu.x = p->x; s->cpu.y = p->y;
  nat_rts(s);
}

/* ---- 0E:AE6D  Edge and wall checks for object $59 (after kaw_terrain) ----
 * AECB: if the tiles on both sides below the object have attribute bit 1 (a
 * gap), the object is stopped at the edge: $0E |= 2, $10 |= $20, x snapped
 * to (x & ~7) | 5. Otherwise, a blocking tile ahead (bit $0100, or bit 1
 * when the object's $12 bit 0 is set) makes it turn around (B38E).
 * Always ends with $45 = attributes of the tile under the feet | the tile two
 * rows below. Callers don't read the flags afterwards. */

/* AECB: returns 1 (and stops the object) at a gap edge, else 0 */
static uint16_t edge_stop(Phys *p) {
  Ctx *k = &p->k;
  if (!(attr(p, dp16(k, 0xBE)) & 0x0002)) return 0;
  if (!(attr(p, dp16(k, 0xC2)) & 0x0002) && !(attr(p, abs16(k, 0x07A9, 0)) & 0x0002)) return 0;
  uint16_t x = p->x;
  set_field(k, x, OBJ_MOVE, field(k, x, OBJ_MOVE) | 0x0002);
  set_field(k, x, OBJ_TILE, field(k, x, OBJ_TILE) | 0x0020);
  set_field(k, x, OBJ_X, (uint16_t)((field(k, x, OBJ_X) & 0xFFF8) | 0x0005));
  set_dp16(k, 0x45, 0);
  set_dp16(k, 0x47, 0);
  return 1;
}

void kaw_edge_check(Snes *s) {
  Phys pp = { { s, s->cpu.d }, s->cpu.a, s->cpu.x, s->cpu.y }, *p = &pp;
  Ctx *k = &p->k;
  p->x = dp16(k, DP_CUR_OBJ);
  p->a = edge_stop(p);
  if (!p->a) {
    p->a = attr(p, dp16(k, 0xC0));
    set_dp16(k, 0x47, p->a);
    uint16_t ahead = (field(k, p->x, OBJ_ATTR) & 0x4000) ? dp16(k, 0xC2) : dp16(k, 0xBE);
    p->a = attr(p, ahead) & 0x0102;
    set_dp16(k, 0x08, p->a);
    if (!(field(k, p->x, OBJ_STATE) & 0x0001)) p->a &= 0x0002;
    if (p->a) call(p, 0xB38E);
  }
  /* AEAF */
  p->a = attr(p, dp16(k, 0xBC));
  set_dp16(k, 0x45, p->a);
  p->a = (uint16_t)(attr(p, abs16(k, 0x07A5, 0)) | dp16(k, 0x45));
  set_dp16(k, 0x45, p->a);
  s->cpu.a = p->a; s->cpu.x = p->x; s->cpu.y = p->y;
  nat_rts(s);
}
