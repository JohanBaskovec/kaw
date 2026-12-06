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
  Cpu *c = nat_cpu(s);
  nat_push8(s, c->p);                           /* php */
  nat_push8(s, c->db);                          /* phb */
  c->p &= ~(FLAG_M | FLAG_X);                   /* rep #$30 */
  c->a = 0x7E7E;                                /* lda #$7e7e ; pha ; plb ; plb (A then passes */
  c->db = 0x7E;                                 /* from handler to handler) */
  uint16_t y = (uint16_t)(dp_get(s, DP_ACTIVE_COUNT2) - 2);
  for (;;) {
    db_set(s, 0x0114, y);                       /* the list index */
    uint16_t o = db_get(s, (uint16_t)(0x0665 + y));
    dp_set(s, DP_CUR_OBJ, o);
    uint16_t h = long_get(s, 0x0E0024, o);     /* jmp ($0024,x) reads through bank 0E */
    c->x = o;
    if (frozen && h != 0xDA38) {
      y = (uint16_t)(y - 2);
      if (!y) break;
      continue;
    }
    c->y = y;                                   /* run the handler until it comes back to 877D */
    nat_nz16(s, o);
    c->pb = 0x0E;
    c->pc = h;
    nat_run_until(s, 0x0E, 0x877D);
    y = (uint16_t)(db_get(s, 0x0114) - 2);
    if (!y) break;
  }
  c->y = 0;
  c->db = nat_pull8(s);                         /* plb */
  c->p = nat_pull8(s);                          /* plp */
  nat_rts(s);
}
