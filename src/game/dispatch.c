/*
 * 0E:875F  Per-frame object update dispatcher.
 *
 * Walks the active object list from the end down to index 2 (index 0 isn't
 * updated here) and runs each object's state handler, whose address is in the
 * object's field $24 (bank 0E). Handlers don't return: they jump back to
 * 0E:877D (next object), or to 0E:8778, which runs the secondary handler at
 * field $1C and then jumps to 0E:877D.
 *   $0114 = current index, dp $59 = current object (handlers read it).
 * Runs with DB = $7E; saves P and DB on the stack like the original (php/phb),
 * so handlers see the same stack. Called with JSR.
 */
#include "kaw_util.h"
#include "kaw_editor.h"

void kaw_update_objects(Snes *s) {
  /* the level editor (an addition): nothing moves but the tent going up
   * (it draws itself into the map: handler 0E:DA38) */
  bool frozen = kaw_editor_frozen() && dp_get(s, DP_VBLANK) == 0x8045;
  Regs rr = regs_enter(s), *r = &rr;
  Cpu *c = nat_cpu(s);
  nat_push8(s, c->p);                           /* php */
  nat_push8(s, c->db);                          /* phb */
  c->p &= ~(FLAG_M | FLAG_X);                   /* rep #$30 */
  r->a = 0x7E7E;                                /* lda #$7e7e ; pha ; plb ; plb */
  c->db = 0x7E;
  r->y = (uint16_t)(rd_dp(r, DP_ACTIVE_COUNT2) - 2);
  for (;;) {
    wr_abs(r, 0x0114, 0, r->y);
    r->x = rd_abs(r, 0x0665, r->y);
    wr_dp(r, DP_CUR_OBJ, r->x);
    if (frozen && rd_long(r, 0x0E0024, r->x) != 0xDA38) {
      r->y = (uint16_t)(r->y - 2);
      if (r->y == 0) break;
      continue;
    }
    /* jmp ($0024,x): run the handler until it comes back to 877D */
    c->a = r->a; c->x = r->x; c->y = r->y;
    nat_nz16(s, r->x);
    c->pb = 0x0E;
    c->pc = rd_long(r, 0x0E0024, r->x);          /* jmp ($0024,x) reads through bank 0E */
    nat_run_until(s, 0x0E, 0x877D);
    r->a = c->a; r->x = c->x;
    r->y = (uint16_t)(rd_abs(r, 0x0114, 0) - 2);
    if (r->y == 0) break;
  }
  r->y = 0;
  c->db = nat_pull8(s);                         /* plb */
  c->p = nat_pull8(s);                          /* plp */
  regs_leave(r);
  nat_rts(s);
}
