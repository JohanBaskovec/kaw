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
 */
#include "kaw_util.h"

/* 0E:C24A  Swap the two objects of a collision: $79<->$7B, $2B<->$2D,
 * $2F<->$31, $7D<->$7F. Leaves X = old $7F, Y = old $7D. */
static void swap_pair(Regs *r) {
  static const uint8_t pairs[4][2] = { { 0x7B, 0x79 }, { 0x2D, 0x2B }, { 0x31, 0x2F }, { 0x7F, 0x7D } };
  for (int i = 0; i < 4; i++) {
    op_ldx(r, rd_dp(r, pairs[i][0]));
    op_ldy(r, rd_dp(r, pairs[i][1]));
    wr_dp(r, pairs[i][1], r->x);
    wr_dp(r, pairs[i][0], r->y);
  }
}

/* 0E:C22F  Find the handler for the pair: table 7E:FB68 indexed by
 * type($7B) * 2 + type($79) / 64, types from field $38; the original jumps to
 * it with jmp ($0008). Returns the handler address (bank 0E).
 *
 * The handlers run as original code, entered with the original's stack
 * frames: some return early with `plx ; rts` (0E:C702 drops C22F's return
 * address and returns straight from C10B), so the native code ends by jumping
 * to the handler, and the original code finishes the call. */
static uint16_t pair_handler(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE));
  r->a = (uint16_t)((r->a >> 8) | (r->a << 8));                /* xba */
  op_lsr(r); op_lsr(r);
  wr_dp(r, 0x08, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE));
  op_asl(r);
  op_clc(r); op_adc(r, rd_dp(r, 0x08));
  op_tay(r);
  op_lda(r, rd_abs(r, 0xFB68, r->y));
  wr_dp(r, 0x08, r->a);
  return nat_r16(r->s, 0x000008);                              /* jmp ($0008): reads bank 00 */
}

/* lda $a ; clc ; adc #add ; sec ; sbc $b ; bpl + ; (fail) ; + cmp #size ; bcc ok
 * true when 0 <= a + add - b < size */
static bool within(Regs *r, uint8_t a, uint8_t b, uint16_t add, uint16_t size) {
  op_lda(r, rd_dp(r, a)); op_clc(r); op_adc(r, add); op_sec(r); op_sbc(r, rd_dp(r, b));
  if (f_n(r)) return false;
  op_cmp(r, size);
  return !f_c(r);
}

/* Returns 0 when nothing happens, else the return address of the original's
 * `jsr $c22f` (which test passed). */
static uint16_t collide(Regs *r) {
  /* the other object's position and layer */
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_PARTS));
  if (f_z(r)) {                                                /* C171: single-part */
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x2D, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x31, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_LAYER)); wr_dp(r, DP_COLL_B_LAYER, r->a);
  } else {
    /* multi-part: the part record pointer is in the cell below; part tables
     * $93B3 (facing left, bit 14 of $22) or $BE66 (bank 00, 9-byte records) */
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    bool left = !f_z(r);
    uint32_t t = left ? 0x0093B3 : 0x00BE66;
    op_lda(r, r->y); op_clc(r); op_adc(r, 0x0100); op_tay(r);   /* tya ; clc ; adc #$100 ; tay */
    op_lda(r, rd_abs(r, 0x0000, r->y)); op_tax(r);
    op_lda(r, rd_long(r, t + 3, r->x)); wr_dp(r, 0x31, r->a);
    op_lda(r, rd_long(r, t + 7, r->x)); wr_dp(r, DP_COLL_B_LAYER, r->a);
    op_lda(r, rd_long(r, t + 1, r->x));
    if (!left) wr_dp(r, 0x2D, r->a);                             /* (C15F: an extra sta) */
    op_ldx(r, rd_dp(r, DP_COLL_B));
    op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x2D, r->a);
    op_lda(r, rd_dp(r, 0x31)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x31, r->a);
  }
  /* C17D */
  op_lda(r, rd_dp(r, DP_COLL_A_LAYER)); op_cmp(r, rd_dp(r, DP_COLL_B_LAYER));
  if (f_z(r)) {
    op_cmp(r, 0x0001);
    if (f_z(r)) {                                              /* both on layer 1: 24x24 */
      if (!within(r, 0x2B, 0x2D, 6, 0x18)) return 0;
      if (!within(r, 0x2F, 0x31, 6, 0x18)) return 0;
      return 0xC1BC;
    } else {                                                   /* C1FC: same layer: 8x8 */
      if (!within(r, 0x2B, 0x2D, 4, 0x08)) return 0;
      if (!within(r, 0x2F, 0x31, 4, 0x08)) return 0;
      return 0xC22A;
    }
  } else {                                                     /* C1C0: different layers */
    op_lda(r, rd_dp(r, DP_COLL_A_LAYER)); op_cmp(r, 0x0001);
    if (!f_z(r)) swap_pair(r);
    if (!within(r, 0x2D, 0x2B, 6, 0x16)) return 0;
    if (!within(r, 0x31, 0x2F, 6, 0x16)) return 0;
    return 0xC1F8;
  }
}

/* jump to the pair's handler (bank 0E), as the original's jmp ($0008) */
static void tail_to_handler(Regs *r) {
  uint16_t h = pair_handler(r);
  regs_leave(r);
  nat_cpu(r->s)->pc = h;
}

/* 0E:C107  jsr $c10b ; rtl */
void kaw_collide(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t sp0 = s->cpu.s;
  op_push16(r, 0xC109);                                        /* jsr $c10b */
  uint16_t site = collide(r);
  if (site) {
    op_push16(r, site);                                        /* jsr $c22f */
    uint16_t h = pair_handler(r);
    if (h == 0xC249) {                 /* the empty handler (the usual case): its rts, */
      s->cpu.s += 4;                   /* jmp $c22e, rts, then C10A's rtl; no register */
      regs_leave(r);                   /* or flag changes */
      nat_rtl(s);
      return;
    }
    /* translated handlers (combat.c): then the same way out (or plx ; rts ;
     * rtl for those that drop C22F's return address), registers and flags
     * as the handler left them */
    regs_leave(r);                     /* (exec hooks at the handler, as the original's */
    nat_exec_hooks(s, 0x0E0000u | h);  /* jmp there runs them: sandbox forces) */
    *r = regs_enter(s);
    switch (kaw_pair_run(r, h)) {
      case 1: regs_leave(r); s->cpu.s = sp0; nat_rtl(s); return;
      case 2: return;                                          /* (handed over: PC set) */
    }
    regs_leave(r);
    nat_cpu(s)->pc = h;                                        /* ... rts ; (C10A) rtl */
    return;
  }
  s->cpu.s += 2;                                               /* rts */
  regs_leave(r);
  nat_rtl(s);
}
void kaw_collision_swap(Snes *s) {            /* 0E:C24A */
  Regs rr = regs_enter(s), *r = &rr;
  swap_pair(r);
  regs_leave(r);
  nat_rts(s);
}
void kaw_pair_handler(Snes *s) {              /* 0E:C22F (also jsr'd from elsewhere) */
  Regs rr = regs_enter(s), *r = &rr;
  tail_to_handler(r);
}
