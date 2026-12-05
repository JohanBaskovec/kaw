/*
 * The bosses' levels (bank 0E, 0E:F05A..0E:FFC0), translated: what all the
 * bosses share (their parts placed, their scripts), level 4's boss and its
 * critters (unit type $0A, kind 3, a dozen or more roaming the ground),
 * level 11's Steam Hammer, level 21's boss.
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
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a); wr_f(r, r->x, 0x02, 0);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a); wr_f(r, r->x, 0x06, 0);
}
void kaw_to_position_of(Snes *s) { Regs rr = regs_enter(s), *r = &rr; to_position_of(r); regs_leave(r); nat_rts(s); }

static void inc_f(Regs *r, uint16_t off) {                   /* inc $off,x */
  uint16_t v = (uint16_t)(rd_f(r, r->x, off) + 1);
  wr_f(r, r->x, off, v); nat_nz16(r->s, v);
}

/* ---- all the bosses ---- */

/* 0E:FC6C (handler of the bosses' controller object): every part (the list
 * at 7E:0771, its length 7E:078D) at the head's position (the first) plus
 * its offset ($0A, $0C), facing the way the part before it ($08) faces */
void kaw_boss_parts(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  part(r, 0x0771);
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x47, r->a);
  op_ldy(r, 0x0002);
  do {
    op_lda(r, rd_abs(r, 0x0771, r->y)); op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_GOAL_X)); op_clc(r); op_adc(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_GOAL_Y)); op_clc(r); op_adc(r, rd_dp(r, 0x47)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_TARGET));
    if (!f_z(r) && !f_n(r)) {
      uint16_t me = r->x;
      op_tax(r);
      op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000); wr_dp(r, 0x08, r->a);
      op_ldx(r, me);
      op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xBFFF); op_ora(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_ATTR, r->a);
    }
    op_ldy(r, (uint16_t)(r->y + 1)); op_ldy(r, (uint16_t)(r->y + 1));
    op_cmp_v(r, r->y, rd_abs(r, 0x078D, 0));
  } while (!f_z(r));
  op_ldx(r, rd_dp(r, 0x59));
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:F05A (jsr, X = a boss's head): its script. When the head's timer
 * ($1E) runs out, the next step (7E:0791 += 7E:0795; table 0E:F0D9; a 0
 * entry: back to 7E:0793) through the boss's step reader (7E:0797: 0E:F086
 * / F09B: a time and an action; 0E:F0B0: also an offset for $0A, $0C); the
 * action runs and returns for it (0E:F141: none). */
void kaw_boss_script(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (!(dec_f(r, 0x1E) & 0x8000)) { op_ldx(r, rd_dp(r, 0x59)); regs_leave(r); nat_rts(s); return; }
  op_lda(r, rd_abs(r, 0x0791, 0)); op_clc(r); op_adc(r, rd_abs(r, 0x0795, 0)); wr_abs(r, 0x0791, 0, r->a);
  op_tax(r);
  op_lda(r, rd_long(r, 0x0EF0D9, r->x));
  if (f_z(r)) { op_lda(r, rd_abs(r, 0x0793, 0)); wr_abs(r, 0x0791, 0, r->a); op_tax(r); }
  op_lda(r, rd_abs(r, 0x0797, 0)); wr_dp(r, 0xE0, r->a);
  uint16_t reader = r->a;
  if (reader != 0xF086 && reader != 0xF09B && reader != 0xF0B0) { leave_to(r, reader); return; }
  op_lda(r, rd_long(r, 0x0EF0D9, r->x)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_long(r, 0x0EF0DB, r->x)); wr_dp(r, 0xE0, r->a);
  if (reader == 0xF0B0) {
    op_lda(r, rd_long(r, 0x0EF0DD, r->x)); wr_dp(r, 0x0C, r->a);
    op_lda(r, rd_long(r, 0x0EF0DF, r->x)); wr_dp(r, 0x0E, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_COUNTER, r->a);
  if (reader == 0xF0B0) {
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_GOAL_X, r->a);
    op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));                                 /* F07E */
  uint16_t action = rd_dp(r, 0xE0);
  if (action == 0xF141) { op_ldx(r, rd_dp(r, 0x59)); regs_leave(r); nat_rts(s); return; }   /* jmp $f083 */
  leave_to(r, action);
}

/* 0E:F16B (jsr, X = a part): its sprite attributes: palette 6 */
static void part_palette(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); op_ora(r, 0x0C00); wr_f(r, r->x, OBJ_ATTR, r->a);
}
void kaw_part_palette(Snes *s) { Regs rr = regs_enter(s), *r = &rr; part_palette(r); regs_leave(r); nat_rts(s); }
static void parts_palette(Snes *s, const uint16_t *slots, int n) {
  Regs rr = regs_enter(s), *r = &rr;
  for (int i = 0; i < n; i++) { part(r, slots[i]); part_palette(r); }
  regs_leave(r); nat_rts(s);
}
/* 0E:F158 / 0E:FECE: that for level 4's three parts / level 21's seven */
void kaw_boss4_palette(Snes *s) { static const uint16_t p[] = { 0x0775, 0x0779, 0x077B }; parts_palette(s, p, 3); }
void kaw_boss21_palette(Snes *s) {
  static const uint16_t p[] = { 0x0775, 0x0777, 0x0779, 0x077B, 0x077D, 0x077F, 0x0781 };
  parts_palette(s, p, 7);
}

/* ---- level 4: the boss ---- */

/* 0E:F176: past x $258 the script loops from its start (7E:0793 = 0;
 * past $39C from $56: never seen) */
static void boss4_bounds(Regs *r) {
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, 0x039C);
  if (f_c(r)) { op_lda(r, 0x0056); wr_abs(r, 0x0793, 0, r->a); return; }
  op_cmp(r, 0x0258);
  if (f_c(r)) return;
  op_lda(r, 0x0000); wr_abs(r, 0x0793, 0, r->a);
}

/* 0E:F144: level 4's boss head each frame: its script, its parts' palette,
 * it moves (0E:AC25, 0E:AC73), the script's bounds */
void kaw_boss4(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xF05A);
  jsr_keep(r, 0xF158);
  op_ldx(r, rd_dp(r, 0x59));
  jsr_keep(r, 0xAC25); jsr_keep(r, 0xAC73);
  boss4_bounds(r);
  leave_to(r, NEXT);
}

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
        op_lda(r, 0x0030); wr_f(r, r->x, OBJ_COUNTER, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
        op_lda(r, 0x1D16); wr_f(r, r->x, OBJ_PARTS, r->a);
        op_lda(r, 0x0002); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
        break;
      case 0xF4C7:
        op_lda(r, 0x0028); wr_f(r, r->x, OBJ_COUNTER, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
        op_lda(r, 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
        op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xBFFF); wr_f(r, r->x, OBJ_ATTR, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, OBJ_PARTS, r->a);
        op_lda(r, 0x0004); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
        break;
      case 0xF4F1:
        op_lda(r, 0x0028); wr_f(r, r->x, OBJ_COUNTER, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
        op_lda(r, 0x91D5); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
        wr_f(r, r->x, OBJ_VX, 0);
        op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_ora(r, 0x4000); wr_f(r, r->x, OBJ_ATTR, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, OBJ_PARTS, r->a);
        op_lda(r, 0x0004); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
        break;
      case 0xF518:
        op_lda(r, 0x0018); wr_f(r, r->x, OBJ_COUNTER, r->a);
        op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
        op_lda(r, 0x1CB0); wr_f(r, r->x, OBJ_PARTS, r->a);
        wr_f(r, r->x, OBJ_ANIM_STEP, 0);
        break;
      default: leave_to(r, r->a); return;                   /* jmp ($00e0) */
    }
  }
  move(r);                                                   /* F49A */
  leave_to(r, NEXT);
}

/* 0E:F406: a critter a boss part has hold of ($08 = the part, pair 0E:CE6F)
 * follows it; when the part's parts list is $1F11 the critter is carried
 * off (handler 0E:F440, $38 frames, $08 = the part at $0775); else it
 * moves to the part (0E:F30B, which leaves X = the critter), and when the
 * critter's own parts list is $1EA2 (0E:F41D, never seen in play, forced)
 * its handler becomes 0E:F481, counter 0. */
void kaw_critter_held(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_tax(r);
  op_lda(r, rd_f(r, r->x, OBJ_PARTS)); op_cmp(r, 0x1F11);
  if (f_z(r)) {
    op_ldx(r, rd_dp(r, 0x59));                               /* F42C */
    op_lda(r, 0xF440); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0038); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_abs(r, 0x0775, 0)); wr_f(r, r->x, OBJ_TARGET, r->a);
    leave_to(r, NEXT); return;
  }
  to_position_of(r);
  op_lda(r, rd_f(r, r->x, OBJ_PARTS)); op_cmp(r, 0x1EA2);
  if (f_z(r)) {                                              /* F41D (never seen in play, forced) */
    op_ldx(r, rd_dp(r, 0x59));
    op_lda(r, 0xF481); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0000); wr_f(r, r->x, OBJ_COUNTER, r->a);
  }
  leave_to(r, NEXT);
}

/* 0E:F440: a critter carried: 8 pixels below its carrier ($08) for its
 * timer (parts $0E8B at 16 left), then dropped: speed 2 right, -1 up,
 * parts $1D60, handler 0E:F52E */
void kaw_critter_carried(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E); op_lda(r, rd_f(r, r->x, OBJ_COUNTER));
  if (!f_n(r)) {
    op_cmp(r, 0x0010);
    if (f_z(r)) { op_lda(r, 0x0E8B); wr_f(r, r->x, OBJ_PARTS, r->a); }
    op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_tax(r);               /* F450 */
    to_position_of(r);
    op_clc(r); op_adc(r, 0x0008); wr_f(r, r->x, OBJ_Y, r->a);
    leave_to(r, NEXT); return;
  }
  op_ldx(r, rd_dp(r, 0x59));                                 /* F45F */
  op_lda(r, 0x0002); wr_f(r, r->x, OBJ_VX, r->a); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VY, r->a); wr_f(r, r->x, OBJ_VY_FRAC, 0);
  op_lda(r, 0x1D60); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0xF52E); wr_f(r, r->x, OBJ_HANDLER, r->a);
  leave_to(r, NEXT);
}

/* 0E:F52E: a dropped critter falls (0E:8D29, gravity $2800 a frame up to
 * 16) until the tile under it has an attribute in bits 0-2: then it's gone
 * (0E:8FF9) */
void kaw_critter_fall(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0x8D29);
  op_lda(r, rd_f(r, r->x, OBJ_VY_FRAC)); op_clc(r); op_adc(r, 0x2800); wr_f(r, r->x, OBJ_VY_FRAC, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VY)); op_adc(r, 0x0000); op_cmp(r, 0x0010);
  if (!f_z(r)) wr_f(r, r->x, OBJ_VY, r->a);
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
  op_lda(r, 0xF5A7); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x1D54); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  wr_f(r, r->x, OBJ_ANIM_STEP, 0); wr_f(r, r->x, OBJ_ANIM_PERIOD, 0); wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, 0x0014); wr_f(r, r->x, OBJ_COUNTER, r->a);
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
    op_lda(r, 0x1F11); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER, r->a);
    part(r, 0x0779);
    op_lda(r, 0x1ED2); wr_f(r, r->x, OBJ_PARTS, r->a);
    part(r, 0x0775);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    op_lda(r, 0xF5E2); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
  }
  leave_to(r, NEXT);
}

/* 0E:F5E2: the part at $0775 eats: at 8 frames left a puff (0E:F625) and a
 * sound ($22); at the end it stops (parts $1DF0), and unless $0779's parts
 * are $1EA2 the parts at $0779 and $077B go back ($1E72, $1EE7) */
void kaw_boss4_eat(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E); op_lda(r, rd_f(r, r->x, OBJ_COUNTER));
  if (!f_n(r)) {
    op_cmp(r, 0x0008);                                       /* F614 */
    if (f_z(r)) { jsr_keep(r, 0xF625); op_lda(r, 0x0022); jsr_keep(r, 0xC005); }
    leave_to(r, NEXT); return;
  }
  part(r, 0x0775);
  op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x1DF0); wr_f(r, r->x, OBJ_PARTS, r->a);
  wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  part(r, 0x0779);
  op_lda(r, rd_f(r, r->x, OBJ_PARTS)); op_cmp(r, 0x1EA2);
  if (!f_z(r)) {
    op_lda(r, 0x1E72); wr_f(r, r->x, OBJ_PARTS, r->a);           /* F604 */
    part(r, 0x077B);
    op_lda(r, 0x1EE7); wr_f(r, r->x, OBJ_PARTS, r->a);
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
    op_lda(r, i < 4 ? 0x0800 : 0x0C00); wr_f(r, r->x, OBJ_ATTR, r->a);
  }
  op_ldx(r, rd_dp(r, 0x59));
  jsr_keep(r, 0x8D29);
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x043E);
  if (f_z(r)) { op_lda(r, 0x0002); nat_w16(s, 0x7F6465, r->a); }
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:F75F / 0E:F79A: a Steam Hammer part facing left / right: every $80
 * frames, unless bit 4 of $078F is set (always, in play), it fires a spark
 * (0E:FB47) 12 pixels that way and 4 down, moving 3 (-4) and -1 a frame
 * (0E:F77A / 0E:F7B5, forced) */
static void hammer_side(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_ATTR));
  if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
  wr_f(r, r->x, OBJ_ATTR, r->a);
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0x0080); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x0010);
    if (f_z(r)) {                                            /* F77A / F7B5 (never seen in play, forced) */
      op_lda(r, rd_f(r, r->x, OBJ_X));
      if (right) { op_clc(r); op_adc(r, 0x000C); } else { op_sec(r); op_sbc(r, 0x000C); }
      wr_dp(r, 0x45, r->a);
      op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x0004); wr_dp(r, 0x47, r->a);
      op_lda(r, right ? 0x0003 : 0xFFFC); wr_dp(r, 0x08, r->a);
      op_lda(r, 0xFFFF); wr_dp(r, 0x0A, r->a);
      jsr_keep(r, 0xFB47);                                   /* a spark, that way */
    }
  }
  leave_to(r, NEXT);
}
void kaw_hammer_left(Snes *s) { hammer_side(s, false); }
void kaw_hammer_right(Snes *s) { hammer_side(s, true); }

/* 0E:F80C / 0E:F834 / 0E:F842: a Steam Hammer part going up and down: up
 * one pixel a frame over 32 frames ($0C = -20 - n), a wait of 32, then down
 * 8 a frame ($0C = -52 + n) */
void kaw_hammer_rise(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  inc_f(r, 0x1E);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_and(r, 0x001F); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0xFFEC); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_COUNTER)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_cmp(r, 0x001F);
  if (f_z(r)) {
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, 0xF834); wr_f(r, r->x, OBJ_HANDLER, r->a);
  }
  leave_to(r, NEXT_VIA_1C);
}
void kaw_hammer_top(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0xF842); wr_f(r, r->x, OBJ_HANDLER, r->a);
    wr_f(r, r->x, OBJ_COUNTER, 0);
  }
  leave_to(r, NEXT_VIA_1C);
}
void kaw_hammer_drop(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_clc(r); op_adc(r, 0x0008); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0xFFCC); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_COUNTER)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_cmp(r, 0x0020);
  if (f_z(r)) {
    wr_f(r, r->x, OBJ_COUNTER, 0);
    op_lda(r, 0xF80C); wr_f(r, r->x, OBJ_HANDLER, r->a);
  }
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:F866: every 16 frames a puff of steam (0E:F2F3 at 4, -8) and a sound
 * ($22) */
void kaw_hammer_steam(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0x0010); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, 0x0004); wr_dp(r, 0x08, r->a);
    op_lda(r, 0xFFF8); wr_dp(r, 0x0A, r->a);
    jsr_keep(r, 0xF2F3);
    op_lda(r, 0x0022); jsr_keep(r, 0xC005);
  }
  op_ldx(r, rd_dp(r, 0x59));
  leave_to(r, NEXT_VIA_1C);
}

/* 0E:FAEB: every 128 frames (at 12) a spark (0E:FB47 at +32, +6, speed 6,
 * -2..1) */
void kaw_hammer_spark(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_and(r, 0x007F); op_cmp(r, 0x000C);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x0020); wr_dp(r, 0x45, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x0006); wr_dp(r, 0x47, r->a);
    op_lda(r, 0x0006); wr_dp(r, 0x08, r->a);
    jsr_keep(r, 0x9379);
    op_and(r, 0x0003); op_sec(r); op_sbc(r, 0x0002); wr_dp(r, 0x0A, r->a);
    jsr_keep(r, 0xFB47);
  }
  op_ldx(r, rd_dp(r, 0x59));
  leave_to(r, NEXT);
}

/* 0E:F7D5: every $200 frames, something spawned at the part's position
 * (0E:F7F0) */
void kaw_hammer_spawner(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (dec_f(r, 0x1E) & 0x8000) {
    op_lda(r, 0x0200); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
    wr_dp(r, 0x49, 0); wr_dp(r, 0x0C, 0);
    jsr_keep(r, 0xF7F0);
  }
  leave_to(r, NEXT_VIA_1C);
}

/* ---- level 21: the boss ---- */

/* 0E:FE3B: level 21's boss head each frame: its script, its parts'
 * palette, homing in (0E:FF43); with none of state bits $0F left (7E:078F)
 * the level is won (7F:6465 = 2) */
void kaw_boss21(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xF05A);
  jsr_keep(r, 0xFECE);
  op_ldx(r, rd_dp(r, 0x59));
  jsr_keep(r, 0xFF43);
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x000F);
  if (f_z(r)) { op_lda(r, 0x0002); nat_w16(s, 0x7F6465, r->a); }
  leave_to(r, NEXT);
}

/* 0E:FEF9: a part that fires: parts $2913 at $38 frames left, $28F5 at 8;
 * every $40 frames a shot (0E:FB47 at +8, +10; speed -4..3, 3) */
void kaw_boss21_gun(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  dec_f(r, 0x1E);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_cmp(r, 0x0038);
  if (f_z(r)) { op_lda(r, 0x2913); wr_f(r, r->x, OBJ_PARTS, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_cmp(r, 0x0008);
  if (f_z(r)) { op_lda(r, 0x28F5); wr_f(r, r->x, OBJ_PARTS, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER));
  if (f_n(r)) {
    op_lda(r, 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x0008); wr_dp(r, 0x45, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x000A); wr_dp(r, 0x47, r->a);
    jsr_keep(r, 0x9379);
    op_and(r, 0x0007); op_sec(r); op_sbc(r, 0x0004); wr_dp(r, 0x08, r->a);
    op_lda(r, 0x0003); wr_dp(r, 0x0A, r->a);
    jsr_keep(r, 0xFB47);
  }
  leave_to(r, NEXT);
}

/* 0E:FF43 (jsr, X = an object): it homes in on ($0A, $0C): each speed
 * ($14, $18) one nearer that way, within -3..3, and it moves */
void kaw_home_in(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_X)); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_Y)); wr_dp(r, 0x47, r->a);
  static const uint16_t pos[2] = { 0x00, 0x04 }, spd[2] = { 0x14, 0x18 }, to[2] = { 0x45, 0x47 };
  for (int i = 0; i < 2; i++) {
    op_lda(r, rd_f(r, r->x, pos[i])); op_cmp(r, rd_dp(r, to[i]));
    if (!f_c(r)) {
      op_lda(r, rd_f(r, r->x, spd[i])); op_cmp(r, 0x0003);
      if (!f_z(r)) inc_f(r, spd[i]);
    } else {
      op_lda(r, rd_f(r, r->x, spd[i])); op_cmp(r, 0xFFFD);
      if (!f_z(r)) dec_f(r, spd[i]);
    }
  }
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VX)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_VY)); wr_f(r, r->x, OBJ_Y, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:FF90: a 16-step cycle ($1E): two values from tables 0E:FFC2 / 0E:FFCA
 * into 7E:079D / 079F each step, 7E:079B = 1 every fourth */
void kaw_boss21_cycle(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  op_lda(r, (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) + 1)); op_and(r, 0x000F); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lsr(r); op_and(r, 0x00FE); op_tax(r);
  op_lda(r, rd_long(r, 0x0EFFC2, r->x)); nat_w16(s, 0x00079D, r->a);
  op_lda(r, rd_long(r, 0x0EFFCA, r->x)); nat_w16(s, 0x00079F, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_and(r, 0x0003);
  if (f_z(r)) { op_lda(r, 0x0001); nat_w16(s, 0x00079B, r->a); }
  leave_to(r, NEXT);
}

/* 0E:F192 / 0E:F1DB: two of the bosses' script actions (level 4): the head
 * held (bit 1 of $0E) and the parts at 7E:0771 / 0777 stopped; or the head
 * moving right ($91D5 / 65536 a frame, facing right, bit 1 cleared) with
 * those parts animated (parts $202A / $20D0, step $20). Then ldx $59 : rts
 * (0E:F083) for the script's jsr. */
void kaw_boss_hold(Snes *s) {                                /* 0E:F192 */
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_ldx(r, rd_abs(r, 0x0771, 0)); wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  op_ldx(r, rd_abs(r, 0x0777, 0)); wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
/* 0E:F1A6 / 0E:F1DB: the head moving left ($6E2B / 65536 - 1 a frame,
 * facing left; parts $1F1D / $1FD5) or right ($91D5 / 65536, facing right;
 * parts $202A / $20D0), bit 1 of $0E cleared, the parts animated (step $20) */
static void boss_go(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, right ? 0x91D5 : 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  if (right) wr_f(r, r->x, OBJ_VX, 0); else { op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR));
  if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
  wr_f(r, r->x, OBJ_ATTR, r->a);
  op_ldx(r, rd_abs(r, 0x0771, 0));
  op_lda(r, right ? 0x202A : 0x1F1D); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_ldx(r, rd_abs(r, 0x0777, 0));
  op_lda(r, right ? 0x20D0 : 0x1FD5); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
void kaw_boss_go_left(Snes *s) { boss_go(s, false); }        /* 0E:F1A6 */
void kaw_boss_go_right(Snes *s) { boss_go(s, true); }        /* 0E:F1DB */

/* 0E:F6A0 / 0E:F6EA: script actions: when state bits $0A are set, the head
 * moves left at full speed (VX = -1, facing left) or right (VX = 1, facing
 * right), and the parts in the state's bits $02 / $04 / $08 animate (step
 * $20): 0773 / 0775 / 0777 going left, the same parts for bits $04 / $08 /
 * $02 going right. 0E:F731: the head stopped, those parts too. Then
 * 0E:F083 (ldx $59 : rts) for the script's jsr. */
static bool state_bit(Regs *r, uint16_t bit) {
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, bit); return !f_z(r);
}
static void boss_walk(Snes *s, bool right) {
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t left_bits[3] = { 0x0002, 0x0004, 0x0008 }, right_bits[3] = { 0x0004, 0x0008, 0x0002 };
  static const uint16_t parts[3] = { 0x0773, 0x0775, 0x0777 };
  if (state_bit(r, 0x000A)) {
    if (right) op_lda(r, 0x0001); else { op_lda(r, 0x8000); op_lda(r, 0xFFFF); }
    wr_f(r, r->x, OBJ_VX, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR));
    if (right) op_ora(r, 0x4000); else op_and(r, 0xBFFF);
    wr_f(r, r->x, OBJ_ATTR, r->a);
    for (int i = 0; i < 3; i++)
      if (state_bit(r, right ? right_bits[i] : left_bits[i])) {
        part(r, parts[i]); op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
      }
  }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}
void kaw_boss_walk_left(Snes *s) { boss_walk(s, false); }    /* 0E:F6A0 */
void kaw_boss_walk_right(Snes *s) { boss_walk(s, true); }    /* 0E:F6EA */
void kaw_boss_stop(Snes *s) {                                /* 0E:F731 */
  Regs rr = regs_enter(s), *r = &rr;
  static const uint16_t bits[3] = { 0x0002, 0x0004, 0x0008 }, parts[3] = { 0x0773, 0x0775, 0x0777 };
  wr_f(r, r->x, OBJ_VX, 0); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  for (int i = 0; i < 3; i++)
    if (state_bit(r, bits[i])) { part(r, parts[i]); wr_f(r, r->x, OBJ_ANIM_STEP, 0); }
  op_ldx(r, rd_dp(r, 0x59));
  regs_leave(r); nat_rts(s);
}

/* 0E:FB47 (jsr): a spark (object kind $0644) at dp $45, $47, moving dp $08,
 * $0A pixels a frame; none when no slot is free. */
void kaw_spark(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x0644); jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) { regs_leave(r); nat_rts(s); return; }   /* (none free: never seen in play, forced) */
  op_lda(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x47)); wr_f(r, r->x, OBJ_Y, r->a);
  wr_f(r, r->x, 0x02, 0); wr_f(r, r->x, 0x06, 0);
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_VX, r->a); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_VY, r->a); wr_f(r, r->x, OBJ_VY_FRAC, 0);
  op_lda(r, 0x8000); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_lda(r, 0x0002); wr_f(r, r->x, OBJ_KIND, r->a);
  wr_f(r, r->x, OBJ_GRID_PARTS, 0); wr_f(r, r->x, OBJ_COUNTER, 0);
  op_lda(r, 0x0250); wr_f(r, r->x, OBJ_MOVE, r->a);
  wr_f(r, r->x, OBJ_LAYER, 0); wr_f(r, r->x, OBJ_STATE, 0);
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_UNIT, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:F2F3 (jsr): a puff (0E:B92A) at the object's position + (dp $08,
 * $0A), not moving; X kept */
void kaw_puff_near(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_dp(r, 0x0A)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  wr_dp(r, 0x0C, 0); wr_dp(r, 0x0E, 0);
  jsr_keep(r, 0xB92A);
  op_ldx(r, op_pull16(r));                                   /* plx */
  regs_leave(r); nat_rts(s);
}

/* 0E:F7F0 (jsr, level 11): an object from template $0444 (0E:B7E5) at dp
 * $08, $0A, not moving (none when there's no free slot) */
void kaw_new_0444(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x0444);
  jsr_keep(r, 0xB7E5);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
    wr_f(r, r->x, OBJ_VY, 0); wr_f(r, r->x, OBJ_VY_FRAC, 0);
    wr_f(r, r->x, OBJ_VX, 0); wr_f(r, r->x, OBJ_VX_FRAC, 0);
  }
  regs_leave(r); nat_rts(s);
}

/* 0E:F625 (jsr, X = the eating part): a puff (0E:F2F3 at 10, 4) and a
 * spark (0E:FB47) at its position + (8, 10), moving (3, 2); X kept */
void kaw_boss4_puff(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_lda(r, 0x000A); wr_dp(r, 0x08, r->a);
  op_lda(r, 0x0004); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xF2F3);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, 0x0008); wr_dp(r, 0x45, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x000A); wr_dp(r, 0x47, r->a);
  op_lda(r, 0x0003); wr_dp(r, 0x08, r->a);
  op_lda(r, 0x0002); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xFB47);
  op_ldx(r, op_pull16(r));                                   /* plx */
  regs_leave(r); nat_rts(s);
}
