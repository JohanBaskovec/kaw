/*
 * Collisions between objects (bank 0E). The occupancy grid (grid.c) calls
 * 0E:C107 when an object enters a cell another object already holds:
 *   dp $79 = the moving object, $7B = the one in the cell,
 *   $2B/$2F = the mover's position (or its part's), $7D = its layer ($3C or
 *   the part's), Y = cell address.
 * 0E:C10B works out the other object's position and layer ($2D/$31, $7F; from
 * its part record in the cell below for multi-part objects), tests whether
 * the two boxes overlap and, if so, runs the handler for the pair of object
 * types (0E:C22F). Layers: same layer 1 = 24x24 test, same other layer = 8x8,
 * different layers = 22x22 with the layer-1 object first (0E:C24A swaps).
 * Runs with DB = $7E, M=0, X=0.
 *
 * Clean C (docs/TRANSLATION.md, "Clean subsystems"): names, no
 * instruction-by-instruction flag emulation. What leaves it exactly as the
 * original: memory, and the registers and flags the callers use. Without a
 * collision that is the carry (the grid's next cell address adds it,
 * 04:B915) and, since verify compares them, A/X/Y and N/Z/C/V as the failed
 * test leaves them; with one, the registers 0E:C22F hands the pair's
 * handler.
 */
#include "kaw_util.h"

static uint16_t dp(Snes *s, uint16_t off) { return nat_r16(s, (uint16_t)(s->cpu.d + off)); }
static void set_dp(Snes *s, uint16_t off, uint16_t v) { nat_w16(s, (uint16_t)(s->cpu.d + off), v); }
static uint16_t field(Snes *s, uint16_t obj, uint16_t off) { return dp(s, (uint16_t)(obj + off)); }
/* abs,y (DB-relative; the index can carry into the next bank) */
static uint16_t data(Snes *s, uint16_t a, uint16_t y) { return nat_r16(s, (((uint32_t)s->cpu.db << 16) + a + y) & 0xFFFFFF); }
static void push16(Snes *s, uint16_t v) { nat_push8(s, v >> 8); nat_push8(s, v & 0xFF); }
/* lda long,x into a part table: an open-bus read gives the operand's bank byte */
static uint16_t part16(Snes *s, uint32_t a, uint16_t x) { s->mdr = (uint8_t)(a >> 16); return nat_r16(s, (a + x) & 0xFFFFFF); }

/* 0E:C24A  Swap the two objects of a collision: $79<->$7B, $2B<->$2D,
 * $2F<->$31, $7D<->$7F. Leaves X = old $7F, Y = old $7D (and N/Z from Y). */
static void swap_pair(Snes *s) {
  static const uint8_t pairs[4][2] = { { 0x7B, 0x79 }, { 0x2D, 0x2B }, { 0x31, 0x2F }, { 0x7F, 0x7D } };
  for (int i = 0; i < 4; i++) {
    uint16_t a = dp(s, pairs[i][0]), b = dp(s, pairs[i][1]);
    set_dp(s, pairs[i][1], a);
    set_dp(s, pairs[i][0], b);
    s->cpu.x = a; s->cpu.y = b;
  }
  nat_nz16(s, s->cpu.y);
}

/* 0E:C22F  The handler for the pair: table 7E:FB68 indexed by
 * type($7B) * 2 + type($79) / 64, types the high byte of field $38 (the
 * original: lda ; xba ; lsr ; lsr). It leaves A = the handler, X = $7B,
 * Y = the index, N/Z from the handler, C/V from the index's addition; the
 * original then jumps to it (jmp ($0008), bank 0E).
 *
 * The handlers are entered with the original's stack frames: some return
 * early with `plx ; rts` (0E:C702 drops C22F's return address and returns
 * straight from C10B), so kaw_collide pushes the return addresses the
 * original would. */
static uint16_t pair_handler(Snes *s) {
  uint16_t ta = field(s, dp(s, DP_COLL_A), OBJ_COLLIDE);
  uint16_t swapped = (uint16_t)((ta >> 8) | (ta << 8));        /* xba */
  uint16_t a8 = (uint16_t)(swapped >> 2);
  uint16_t b2 = (uint16_t)(field(s, dp(s, DP_COLL_B), OBJ_COLLIDE) << 1);
  uint32_t sum = (uint32_t)b2 + a8;
  uint16_t index = (uint16_t)sum;
  uint16_t h = data(s, 0xFB68, index);
  set_dp(s, 0x08, h);
  s->cpu.a = h; s->cpu.x = dp(s, DP_COLL_B); s->cpu.y = index;
  nat_setp(s, FLAG_C, sum > 0xFFFF);
  nat_setp(s, FLAG_V, ~(b2 ^ a8) & (b2 ^ index) & 0x8000);
  nat_nz16(s, h);
  return nat_r16(s, 0x000008);                                 /* jmp ($0008): reads bank 00 */
}

/* One axis of the overlap test: 0 <= a + add - b < size (the original:
 * lda a ; clc ; adc #add ; sec ; sbc b ; bpl + ; fail ; + cmp #size ; bcc
 * ok). On failure A and the flags are left as the original leaves them. */
static bool overlap(Snes *s, uint16_t a, uint16_t b, uint16_t add, uint16_t size) {
  uint16_t v = (uint16_t)(a + add);
  uint16_t d = (uint16_t)(v - b);
  if (!(d & 0x8000) && d < size) return true;
  s->cpu.a = d;
  if (d & 0x8000) {                                            /* the sbc's result */
    nat_setp(s, FLAG_C, v >= b);
    nat_nz16(s, d);
  } else {                                                     /* the cmp's */
    nat_setp(s, FLAG_C, true);
    nat_nz16(s, (uint16_t)(d - size));
  }
  nat_setp(s, FLAG_V, (v ^ b) & (v ^ d) & 0x8000);             /* (the sbc's; cmp keeps V) */
  return false;
}

/* The other object's position and layer into $2D, $31, $7F: its own, or
 * for a multi-part object its part's (the part record's address is in the
 * cell below; 9-byte records in bank 00, $93B3 facing left (bit 14 of
 * field $22), $BE66 right: +1 x, +3 y, +7 layer, added to the object's
 * position). Leaves X = $7B, Y = the cell (+$100 for a part). */
static void other_position(Snes *s) {
  uint16_t obj = dp(s, DP_COLL_B);
  if (!field(s, obj, OBJ_PARTS)) {                             /* C171 */
    set_dp(s, 0x2D, field(s, obj, OBJ_X));
    set_dp(s, 0x31, field(s, obj, OBJ_Y));
    set_dp(s, DP_COLL_B_LAYER, field(s, obj, OBJ_LAYER));
  } else {
    uint32_t table = (field(s, obj, OBJ_ATTR) & 0x4000) ? 0x0093B3 : 0x00BE66;
    s->cpu.y = (uint16_t)(s->cpu.y + 0x0100);
    uint16_t part = data(s, 0x0000, s->cpu.y);
    /* (in the original's order: a stray object (seen at $002C on level 11)
     * has fields over these variables) */
    set_dp(s, 0x31, part16(s, table + 3, part));
    set_dp(s, DP_COLL_B_LAYER, part16(s, table + 7, part));
    uint16_t px = part16(s, table + 1, part);
    if (table == 0x00BE66) set_dp(s, 0x2D, px);                 /* (C15F: an extra sta) */
    set_dp(s, 0x2D, (uint16_t)(px + field(s, obj, OBJ_X)));
    set_dp(s, 0x31, (uint16_t)(dp(s, 0x31) + field(s, obj, OBJ_Y)));
  }
  s->cpu.x = obj;
}

/* 0E:C10B up to the handler: 0 when the boxes don't meet, else the return
 * address of the original's `jsr $c22f` (which test passed). */
static uint16_t collide(Snes *s) {
  other_position(s);
  uint16_t la = dp(s, DP_COLL_A_LAYER), lb = dp(s, DP_COLL_B_LAYER);
  if (la == lb && la == 1) {                                   /* both on layer 1: 24x24 */
    if (!overlap(s, dp(s, 0x2B), dp(s, 0x2D), 6, 0x18)) return 0;
    if (!overlap(s, dp(s, 0x2F), dp(s, 0x31), 6, 0x18)) return 0;
    return 0xC1BC;
  }
  if (la == lb) {                                              /* C1FC: another layer: 8x8 */
    if (!overlap(s, dp(s, 0x2B), dp(s, 0x2D), 4, 0x08)) return 0;
    if (!overlap(s, dp(s, 0x2F), dp(s, 0x31), 4, 0x08)) return 0;
    return 0xC22A;
  }
  if (la != 1) swap_pair(s);                                   /* C1C0: layers differ */
  if (!overlap(s, dp(s, 0x2D), dp(s, 0x2B), 6, 0x16)) return 0;
  if (!overlap(s, dp(s, 0x31), dp(s, 0x2F), 6, 0x16)) return 0;
  return 0xC1F8;
}

/* 0E:C107  jsr $c10b ; rtl */
void kaw_collide(Snes *s) {
  uint16_t sp0 = s->cpu.s;
  push16(s, 0xC109);                                       /* jsr $c10b */
  uint16_t site = collide(s);
  if (!site) {
    s->cpu.s += 2;                                             /* rts */
    nat_rtl(s);
    return;
  }
  push16(s, site);                                         /* jsr $c22f */
  uint16_t h = pair_handler(s);
  if (h == 0xC249) {                   /* the empty handler (the usual case): its rts, */
    s->cpu.s += 4;                     /* jmp $c22e, rts, then C10A's rtl */
    nat_rtl(s);
    return;
  }
  /* translated handlers (combat.c): then the same way out (or plx ; rts ;
   * rtl for those that drop C22F's return address), registers and flags as
   * the handler left them. Exec hooks at the handler first, as the
   * original's jmp there runs them (sandbox forces). */
  nat_exec_hooks(s, 0x0E0000u | h);
  Regs rr = regs_enter(s), *r = &rr;
  switch (kaw_pair_run(r, h)) {
    case 1: regs_leave(r); s->cpu.s = sp0; nat_rtl(s); return;
    case 2: return;                                            /* (handed over: PC set) */
  }
  regs_leave(r);
  nat_cpu(s)->pc = h;                                          /* original: ... rts ; (C10A) rtl */
}
void kaw_collision_swap(Snes *s) {            /* 0E:C24A */
  swap_pair(s);
  nat_rts(s);
}
void kaw_pair_handler(Snes *s) {              /* 0E:C22F (also jsr'd from elsewhere) */
  nat_cpu(s)->pc = pair_handler(s);
}
