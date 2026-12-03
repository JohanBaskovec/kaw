/*
 * Two bosses' levels (bank 0E, 0E:F2F3..0E:F800), translated: level 4's
 * critters (unit type $0A, kind 3, a dozen or more roaming the ground) and
 * what a boss part does to them, and level 11's Steam Hammer.
 *
 * Both bosses are chains of objects (the first at 7E:095B, each part's $08
 * the one before); 7E:0773..0785 hold their parts (absolute words in bank
 * 7E), 7E:078F their state bits. Handlers run with X = the object (dp $59),
 * DB = $7E, M=0 X=0, and leave by 0E:877D (next object) or 0E:8778 (the
 * secondary handler first); registered with snes_set_native_jump. Translated
 * literally (kaw_util.h), branches never seen handed over to the original.
 */
#include "kaw_util.h"

#define NEXT        0x877D
#define NEXT_VIA_1C 0x8778

static void leave_to(Regs *r, uint16_t pc) { regs_leave(r); jump_to(r->s, 0x0E0000 | pc); }

/* dec $off,x (N, Z from the result) */
static uint16_t dec_f(Regs *r, uint16_t off) {
  uint16_t v = (uint16_t)(rd_f(r, r->x, off) - 1);
  wr_f(r, r->x, off, v);
  nat_nz16(r->s, v);
  return v;
}
static uint16_t part(Regs *r, uint16_t slot) { return op_ldx(r, rd_abs(r, slot, 0)); }   /* ldx $07xx */

/* jsr $ac25 ; jsr $ac73 ; jsr $ae6d: move (speed, terrain, edges) */
static void move(Regs *r) { jsr_keep(r, 0xAC25); jsr_keep(r, 0xAC73); jsr_keep(r, 0xAE6D); }

/* 0E:F30B: the current object ($59) to the position of object X (subpixels
 * 0); A = y, X = $59 */
static void to_position_of(Regs *r) {
  op_lda(r, rd_f(r, r->x, 0x00)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, 0x04)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, 0x00, r->a); wr_f(r, r->x, 0x02, 0);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, 0x04, r->a); wr_f(r, r->x, 0x06, 0);
}
void kaw_to_position_of(Snes *s) { Regs rr = regs_enter(s), *r = &rr; to_position_of(r); regs_leave(r); nat_rts(s); }

/* ---- level 4: the critters ---- */

/* 0E:F481: a critter roams: when its timer ($1E) runs out, one of four moves
 * at random (table 0E:F4A6): sit (0E:F4AE, parts $1D16), run left
 * (0E:F4C7) or right (0E:F4F1), or stand (0E:F518); then it moves. */
void kaw_critter_roam(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    jsr_keep(r, 0x9379);
    op_lda(r, rd_dp(r, 0xAC)); op_and(r, 0x0003); op_asl(r); op_tax(r);
    op_lda(r, rd_long(r, 0x0EF4A6, r->x)); wr_dp(r, 0xE0, r->a);
    op_ldx(r, rd_dp(r, 0x59));
    switch (r->a) {
      case 0xF4AE:
        op_lda(r, 0x0030); wr_f(r, r->x, 0x1E, r->a);
        op_lda(r, rd_f(r, r->x, 0x0E)); op_ora(r, 0x0002); wr_f(r, r->x, 0x0E, r->a);
        op_lda(r, 0x1D16); wr_f(r, r->x, 0x2E, r->a);
        op_lda(r, 0x0002); wr_f(r, r->x, 0x2A, r->a);
        break;
      case 0xF4C7:
        op_lda(r, 0x0028); wr_f(r, r->x, 0x1E, r->a);
        op_lda(r, rd_f(r, r->x, 0x0E)); op_and(r, 0xFFFD); wr_f(r, r->x, 0x0E, r->a);
        op_lda(r, 0x6E2B); wr_f(r, r->x, 0x16, r->a);
        op_lda(r, 0xFFFF); wr_f(r, r->x, 0x14, r->a);
        op_lda(r, rd_f(r, r->x, 0x22)); op_and(r, 0xBFFF); wr_f(r, r->x, 0x22, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, 0x2E, r->a);
        op_lda(r, 0x0004); wr_f(r, r->x, 0x2A, r->a);
        break;
      case 0xF4F1:
        op_lda(r, 0x0028); wr_f(r, r->x, 0x1E, r->a);
        op_lda(r, rd_f(r, r->x, 0x0E)); op_and(r, 0xFFFD); wr_f(r, r->x, 0x0E, r->a);
        op_lda(r, 0x91D5); wr_f(r, r->x, 0x16, r->a);
        wr_f(r, r->x, 0x14, 0);
        op_lda(r, rd_f(r, r->x, 0x22)); op_ora(r, 0x4000); wr_f(r, r->x, 0x22, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, 0x2E, r->a);
        op_lda(r, 0x0004); wr_f(r, r->x, 0x2A, r->a);
        break;
      case 0xF518:
        op_lda(r, 0x0018); wr_f(r, r->x, 0x1E, r->a);
        op_lda(r, rd_f(r, r->x, 0x0E)); op_ora(r, 0x0002); wr_f(r, r->x, 0x0E, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, 0x2E, r->a);
        wr_f(r, r->x, 0x2A, 0);
        break;
      default: leave_to(r, r->a); return;                   /* jmp ($00e0) */
    }
  }
  move(r);                                                   /* F49A */
  leave_to(r, NEXT);
}

/* 0E:F406: a critter a boss part has hold of ($08 = the part, pair 0E:CE6F)
 * follows it; when the part's parts list is $1F11 the critter is carried
 * off (handler 0E:F440, $38 frames, $08 = the part at $0775). (The part's
 * list $1EA2: original from 0E:F41D, never seen.) */
void kaw_critter_held(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, 0x08)); op_tax(r);
  op_lda(r, rd_f(r, r->x, 0x2E)); op_cmp(r, 0x1F11);
  if (f_z(r)) {
    op_ldx(r, rd_dp(r, 0x59));                               /* F42C */
    op_lda(r, 0xF440); wr_f(r, r->x, 0x24, r->a);
    op_lda(r, 0x0038); wr_f(r, r->x, 0x1E, r->a);
    op_lda(r, rd_abs(r, 0x0775, 0)); wr_f(r, r->x, 0x08, r->a);
    leave_to(r, NEXT); return;
  }
  to_position_of(r);
  op_lda(r, rd_f(r, r->x, 0x2E)); op_cmp(r, 0x1EA2);
  if (f_z(r)) { leave_to(r, 0xF41D); return; }
  leave_to(r, NEXT);
}

/* 0E:F440: a critter carried: 8 pixels below its carrier ($08) for its
 * timer (parts $0E8B at 16 left), then dropped: speed 2 right, -1 up,
 * parts $1D60, handler 0E:F52E */
void kaw_critter_carried(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E); op_lda(r, rd_f(r, r->x, 0x1E));
  if (!f_n(r)) {
    op_cmp(r, 0x0010);
    if (f_z(r)) { op_lda(r, 0x0E8B); wr_f(r, r->x, 0x2E, r->a); }
    op_lda(r, rd_f(r, r->x, 0x08)); op_tax(r);               /* F450 */
    to_position_of(r);
    op_clc(r); op_adc(r, 0x0008); wr_f(r, r->x, 0x04, r->a);
    leave_to(r, NEXT); return;
  }
  op_ldx(r, rd_dp(r, 0x59));                                 /* F45F */
  op_lda(r, 0x0002); wr_f(r, r->x, 0x14, r->a); wr_f(r, r->x, 0x16, 0);
  op_lda(r, 0xFFFF); wr_f(r, r->x, 0x18, r->a); wr_f(r, r->x, 0x1A, 0);
  op_lda(r, 0x1D60); wr_f(r, r->x, 0x2E, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, 0x32, r->a);
  op_lda(r, 0xF52E); wr_f(r, r->x, 0x24, r->a);
  leave_to(r, NEXT);
}

/* 0E:F52E: a dropped critter falls (0E:8D29, gravity $2800 a frame up to
 * 16) until the tile under it has an attribute in bits 0-2: then it's gone
 * (0E:8FF9) */
void kaw_critter_fall(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0x8D29);
  op_lda(r, rd_f(r, r->x, 0x1A)); op_clc(r); op_adc(r, 0x2800); wr_f(r, r->x, 0x1A, r->a);
  op_lda(r, rd_f(r, r->x, 0x18)); op_adc(r, 0x0000); op_cmp(r, 0x0010);
  if (!f_z(r)) wr_f(r, r->x, 0x18, r->a);
  jsr_keep(r, 0xE213);                                       /* F545 */
  op_lda(r, rd_abs(r, 0x0000, r->y)); op_and(r, 0x03FF); op_asl(r); op_tay(r);
  op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x0007);
  if (!f_z(r)) {
    op_ldy(r, rd_abs(r, 0x0114, 0));
    op_ldx(r, rd_dp(r, 0x59));
    jsr_keep(r, 0x8FF9);
  }
  leave_to(r, NEXT);
}

/* 0E:F58C: a critter is hit (pair 0E:CEC8, 0E:F563): handler 0E:F5A7,
 * parts $1D54, drawing $20, animation stopped, $14 frames */
void kaw_critter_hit(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0xF5A7); wr_f(r, r->x, 0x24, r->a);
  op_lda(r, 0x1D54); wr_f(r, r->x, 0x2E, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, 0x32, r->a);
  wr_f(r, r->x, 0x2A, 0); wr_f(r, r->x, 0x2C, 0); wr_f(r, r->x, 0x28, 0);
  op_lda(r, 0x0014); wr_f(r, r->x, 0x1E, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:F563: a critter knocked down (pair 0E:CF02) moves for its timer; then
 * a puff (0E:F2F3 at 3, 4), it's hit (0E:F58C) and a sound ($24) */
void kaw_critter_knocked(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (!(dec_f(r, 0x1E) & 0x8000)) {
    move(r);                                                 /* F580 */
    leave_to(r, NEXT); return;
  }
  op_lda(r, 0x0003); wr_dp(r, 0x08, r->a);
  op_lda(r, 0x0004); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xF2F3);
  jsr_keep(r, 0xF58C);
  op_lda(r, 0x0024); jsr_keep(r, 0xC005);
  leave_to(r, NEXT);
}

/* 0E:F5A7: a hit critter is gone (0E:8FF9) when its timer runs out */
void kaw_critter_gone(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    op_ldy(r, rd_abs(r, 0x0114, 0));
    jsr_keep(r, 0x8FF9);
  }
  leave_to(r, NEXT);
}

/* 0E:F5B4: the boss part that caught a critter (pair 0E:CE6F), when its
 * timer runs out: the part at $077B gets parts $1F11 (the held critter is
 * carried off, 0E:F406) and stops, $0779 parts $1ED2, $0775 animates
 * (step $20) with handler 0E:F5E2 for $40 frames */
void kaw_boss4_catch(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    part(r, 0x077B);
    op_lda(r, 0x1F11); wr_f(r, r->x, 0x2E, r->a);
    op_lda(r, 0x877D); wr_f(r, r->x, 0x24, r->a);
    part(r, 0x0779);
    op_lda(r, 0x1ED2); wr_f(r, r->x, 0x2E, r->a);
    part(r, 0x0775);
    op_lda(r, 0x0020); wr_f(r, r->x, 0x2A, r->a);
    op_lda(r, 0xF5E2); wr_f(r, r->x, 0x24, r->a);
    op_lda(r, 0x0040); wr_f(r, r->x, 0x1E, r->a);
  }
  leave_to(r, NEXT);
}

/* 0E:F5E2: the part at $0775 eats: at 8 frames left a puff (0E:F625) and a
 * sound ($22); at the end it stops (parts $1DF0), and unless $0779's parts
 * are $1EA2 the parts at $0779 and $077B go back ($1E72, $1EE7) */
void kaw_boss4_eat(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E); op_lda(r, rd_f(r, r->x, 0x1E));
  if (!f_n(r)) {
    op_cmp(r, 0x0008);                                       /* F614 */
    if (f_z(r)) { jsr_keep(r, 0xF625); op_lda(r, 0x0022); jsr_keep(r, 0xC005); }
    leave_to(r, NEXT); return;
  }
  part(r, 0x0775);
  op_lda(r, 0x877D); wr_f(r, r->x, 0x24, r->a);
  op_lda(r, 0x1DF0); wr_f(r, r->x, 0x2E, r->a);
  wr_f(r, r->x, 0x2A, 0);
  part(r, 0x0779);
  op_lda(r, rd_f(r, r->x, 0x2E)); op_cmp(r, 0x1EA2);
  if (!f_z(r)) {
    op_lda(r, 0x1E72); wr_f(r, r->x, 0x2E, r->a);           /* F604 */
    part(r, 0x077B);
    op_lda(r, 0x1EE7); wr_f(r, r->x, 0x2E, r->a);
  }
  leave_to(r, NEXT);
}

/* ---- level 11: the Steam Hammer ---- */

/* 0E:F652: the Steam Hammer's head each frame: 0E:F05A, its parts' sprite
 * attributes (0E:F66F: $0800 for $0773, $0775, $0777, $0785; $0C00 for
 * $0779, $077B), 0E:8D29; with none of state bits $043E left (7E:078F), the
 * level is won (7F:6465 = 2) */
void kaw_hammer(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xF05A);
  static const uint16_t slots[6] = { 0x0773, 0x0775, 0x0777, 0x0785, 0x0779, 0x077B };
  for (int i = 0; i < 6; i++) {
    part(r, slots[i]);
    op_lda(r, i < 4 ? 0x0800 : 0x0C00); wr_f(r, r->x, 0x22, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));
  jsr_keep(r, 0x8D29);
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x043E);
  if (f_z(r)) { op_lda(r, 0x0002); nat_w16(s, 0x7F6465, r->a); }
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:F75F / 0E:F79A: a Steam Hammer part facing left / right: every $80
 * frames, while state bit $10 is set, nothing (otherwise it fires: original
 * from 0E:F77A / 0E:F7B5, never seen) */
static void hammer_side(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, 0x22));
  if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
  wr_f(r, r->x, 0x22, r->a);
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0x0080); wr_f(r, r->x, 0x1E, r->a);
    op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x0010);
    if (f_z(r)) { leave_to(r, right ? 0xF7B5 : 0xF77A); return; }
  }
  leave_to(r, NEXT);
}
void kaw_hammer_left(Snes *s) { hammer_side(s, false); }
void kaw_hammer_right(Snes *s) { hammer_side(s, true); }

/* 0E:F7D5: every $200 frames, something spawned at the part's position
 * (0E:F7F0) */
void kaw_hammer_spawner(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0x0200); wr_f(r, r->x, 0x1E, r->a);
    op_lda(r, rd_f(r, r->x, 0x00)); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, 0x04)); wr_dp(r, 0x0A, r->a);
    wr_dp(r, 0x49, 0); wr_dp(r, 0x0C, 0);
    jsr_keep(r, 0xF7F0);
  }
  leave_to(r, NEXT_VIA_1C);
}
