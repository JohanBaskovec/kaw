/*
 * Combat (bank 0E): what happens when two objects collide (the pair
 * handlers that 0E:C22F jumps to, see collide.c) and the helpers they share:
 * damage, knocking a unit back, sparks. Written with the register mirror of
 * kaw_util.h, so registers and flags come out as the original's.
 *
 * Object fields used here (see kaw_mem.h for the common ones): $0E / $10 /
 * $12 state flags, $14 / $16 x speed, $18 / $1A y speed, $1C timer, $20 unit
 * type (low byte), $22 attributes (bit 14: facing), $24 state handler, $26
 * kind, $28 / $2A / $2C / $2E / $32 animation, $36 health, $38 collision
 * type, $3A strength.
 */
#include "kaw_util.h"

/* ---- helpers (each a native of its own: RTS) ---- */

/* 0E:CB44: face the way the object moves: bit 14 of $22 set when $14 >= 0 */
static void face_by_speed(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_VX));
  bool back = f_n(r);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR));
  if (back) op_and(r, 0xBFFF); else op_ora(r, 0x4000);
  wr_f(r, r->x, OBJ_ATTR, r->a);
}
void kaw_face_by_speed(Snes *s) { Regs rr = regs_enter(s), *r = &rr; face_by_speed(r); regs_leave(r); nat_rts(s); }

/* phx ; tax (A = an index) ; lda table,x (7E:xxxx) ; plx ; cmp #$0000 */
static void type_table(Regs *r, uint32_t table) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF);
  op_push16(r, r->x);
  op_tax(r);
  op_lda(r, rd_long(r, table, r->x));
  op_ldx(r, op_pull16(r));
  op_cmp(r, 0x0000);
}

/* 0E:CB58: X = an object, A = how it was hit (0 / 1 / 2 / other): it's
 * knocked out of what it was doing (collision type 0, flags, animation),
 * then stunned for a while ($1C) or, if its unit type has a "hit"
 * animation for that kind of hit (tables 7E:F228 / F2C8 / F278), shown
 * with it; its state handler becomes 0E:CA8A (recovering). Unit type
 * whose 7E:F340 entry is $07C4, with bit 7 of $0E: only turned to face its
 * way. */
static void knock(Regs *r) {
  wr_dp(r, 0x2F, r->a);
  wr_dp(r, 0x59, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x));
  op_cmp(r, 0x07C4);
  if (f_z(r)) {
    op_ldx(r, rd_dp(r, 0x59));
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0080);
    if (!f_z(r)) { face_by_speed(r); return; }               /* (jsr $cb44 ; jmp $cc40) */
  }
  op_ldx(r, rd_dp(r, 0x59));                                 /* CB7D */
  wr_f(r, r->x, OBJ_COLLIDE, 0);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0800);
  bool b11 = !f_z(r);
  op_lda(r, rd_f(r, r->x, OBJ_STATE));
  if (b11) op_ora(r, 0x0200); else op_and(r, 0xFDFF);
  wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0xFEFF); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0002);
  if (!f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x0100); wr_f(r, r->x, OBJ_STATE, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  wr_f(r, r->x, OBJ_HANDLER2, 0);
  op_lda(r, 0x0003); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x000C); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, rd_dp(r, 0x2F));
  bool anim;                                                 /* a hit animation (CC37), else stunned (CBDA) */
  if (f_z(r)) {
    anim = false;
  } else if (op_cmp(r, 0x0001), f_z(r)) {                    /* CBE4 */
    jsr_keep(r, 0x9379);
    op_and(r, 0x0003); op_clc(r); op_adc(r, 0x0002);
    wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    type_table(r, 0x7EF228);
    anim = !f_z(r);
  } else if (op_cmp(r, 0x0002), f_z(r)) {                    /* CC06 */
    type_table(r, 0x7EF2C8);
    anim = !f_z(r);
  } else {                                                   /* CC1C */
    op_lda(r, 0x0009); wr_f(r, r->x, OBJ_HANDLER2, r->a);
    wr_f(r, r->x, OBJ_ANIM_STEP, 0);
    type_table(r, 0x7EF278);
    anim = !f_z(r);
  }
  if (anim) {
    wr_f(r, r->x, OBJ_PARTS, r->a);
    wr_f(r, r->x, OBJ_DRAW, 0);
  } else {
    op_lda(r, 0x000A); wr_f(r, r->x, OBJ_HANDLER2, r->a);
    wr_f(r, r->x, OBJ_ANIM_STEP, 0);
  }
  op_lda(r, 0xCA8A); wr_f(r, r->x, OBJ_HANDLER, r->a);              /* CC3B */
}
void kaw_knock(Snes *s) { Regs rr = regs_enter(s), *r = &rr; knock(r); regs_leave(r); nat_rts(s); }

/* 0E:CA45: X = an object: a spark (object template $10B8) at its position
 * + 1 (+ the carry) plus 0-7 at random each way. Keeps X. */
static void spark_at(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_adc(r, 0x0001); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_adc(r, 0x0001); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0x9379);
  op_and(r, 0x0007); op_adc(r, rd_dp(r, 0x08)); wr_dp(r, 0x08, r->a);
  jsr_keep(r, 0x9379);
  op_and(r, 0x0007); op_adc(r, rd_dp(r, 0x0A)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, 0x10B8);
  jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
  }
  op_ldx(r, op_pull16(r));
}
void kaw_spark_at(Snes *s) { Regs rr = regs_enter(s), *r = &rr; spark_at(r); regs_leave(r); nat_rts(s); }

/* 0E:CA1E: X = an object: a spark, then knocked (0E:CB58) with a random
 * kind: 0, 2, 2 or 3 */
static void spark_and_knock(Regs *r) {
  jsr_keep(r, 0xCA45);
  jsr_keep(r, 0x9379);
  op_and(r, 0x0003);
  op_cmp(r, 0x0002);
  if (!f_z(r)) {
    op_cmp(r, 0x0003);
    if (!f_z(r)) {
      op_cmp(r, 0x0001);
      if (f_z(r)) op_lda(r, 0x0002);
    }
  }
  jsr_keep(r, 0xCB58);
}
void kaw_spark_and_knock(Snes *s) { Regs rr = regs_enter(s), *r = &rr; spark_and_knock(r); regs_leave(r); nat_rts(s); }

/* 0E:C271: X = an object, A = damage: health ($36) minus the damage (a
 * health that reaches exactly 0 becomes -1), unless it's kind 1 with bit 2
 * of $12 (not hurt). Returns A = the health, N set when it's below 0. */
static void damage(Regs *r) {
  wr_dp(r, 0x2D, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_KIND));
  op_cmp(r, 0x0001);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0004);
    if (!f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); return; }
  }
  op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); op_sec(r); op_sbc(r, rd_dp(r, 0x2D));
  wr_f(r, r->x, OBJ_HEALTH, r->a);
  if (f_z(r)) { op_lda(r, (uint16_t)(r->a - 1)); wr_f(r, r->x, OBJ_HEALTH, r->a); }
}
void kaw_damage(Snes *s) { Regs rr = regs_enter(s), *r = &rr; damage(r); regs_leave(r); nat_rts(s); }

/* 0E:C292 / 0E:C2A8: X = an object: unless bit 0 of $12, DB $0769[its unit
 * type] = 5 / -17. Keeps X. */
static void unit_note(Regs *r, uint16_t v) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
    op_lda(r, v);
    wr_abs(r, 0x0769, r->x, r->a);
  }
  op_ldx(r, op_pull16(r));
}
void kaw_unit_note5(Snes *s) { Regs rr = regs_enter(s), *r = &rr; unit_note(r, 0x0005); regs_leave(r); nat_rts(s); }
void kaw_unit_note_m17(Snes *s) { Regs rr = regs_enter(s), *r = &rr; unit_note(r, 0xFFEF); regs_leave(r); nat_rts(s); }

static void set_sound(Regs *r, uint16_t v);
/* 0E:9D32 (jsr, X = an object): it's killed. No more collisions, no
 * secondary handler; the leader with the box state 1 (7F:646F) closes the
 * box (7, timer $28); unless "off" (bit 0 of $12) it's noted (0E:C2A8).
 * Units (kind 1): an "off" one takes one from 7F:6417 (not below 0); a unit
 * type's own death routine (04:9EE4 by its record 7E:F340) runs if it has
 * one, else the routine in 7F:6709 (normally 0E:9DF6: start dying, handler
 * 0E:9E04); 7F:6709 is reset to 0E:9DF6. Other kinds: handler 0E:8CBA
 * (gone). Unit types $14 and up (never seen) hand over. */
void kaw_kill(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x59, r->x);
  wr_f(r, r->x, OBJ_COLLIDE, 0);
  op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  op_cmp_v(r, r->x, rd_dp(r, DP_LEADER));
  if (f_z(r)) {
    op_lda(r, nat_r16(s, 0x7F646F)); op_cmp(r, 0x0001);
    if (f_z(r)) {
      op_lda(r, 0x0007); nat_w16(s, 0x7F646F, r->a);
      op_lda(r, 0x0028); nat_w16(s, 0x7F6471, r->a);
    }
  }
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);         /* 9D56 */
  if (f_z(r)) jsr_keep(r, 0xC2A8);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0001);
  if (!f_z(r)) {                                                  /* 9DD7 */
    op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
    set_sound(r, 0x9DF6);
    regs_leave(r); nat_rts(s); return;
  }
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (!f_z(r)) {
    op_lda(r, nat_r16(s, 0x7F6417)); op_lda(r, (uint16_t)(r->a - 1));
    if (!f_n(r)) nat_w16(s, 0x7F6417, r->a);
  }
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, 0x0014);   /* 9D7B */
  if (f_c(r)) { regs_leave(r); s->cpu.pc = 0x9D9F; return; }     /* (never seen: original) */
  op_tax(r); op_lda(r, rd_long(r, 0x7EF340, r->x));
  op_tax(r); op_lda(r, rd_long(r, 0x049EE4, r->x));
  uint16_t to;
  if (!f_z(r)) {
    wr_dp(r, 0x08, r->a); to = r->a;
  } else {
    op_lda(r, nat_r16(s, 0x7F6709)); wr_dp(r, 0x08, r->a); to = r->a;   /* 9DE4 */
  }
  set_sound(r, 0x9DF6);
  op_ldx(r, rd_dp(r, 0x59));
  if (to != 0x9DF6) { regs_leave(r); s->cpu.pc = to; return; }   /* jmp ($0008): the type's own */
  op_lda(r, 0x9E04); wr_dp(r, 0x08, r->a);                        /* 9DF6 */
  op_lda(r, 0x0086); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0xA136);
  regs_leave(r); nat_rts(s);
}

/* ---- pair handlers (entered by 0E:C22F's jmp; see kaw_pair_run) ---- */

static void set_sound(Regs *r, uint16_t v) {               /* lda #v ; sta $7f6709 */
  op_lda(r, v);
  nat_w16(r->s, 0x7F6709, v);
}

/* 0E:C93A: two units fight. A sound at the first; the one further left
 * ($79 after a swap) pushes the other away (0B:ECEE scales the gap), they
 * face each other, both are noted (0E:C292); each side's strength plus 0-7
 * at random: the weaker one gets a spark and is knocked about (0E:CA1E),
 * the stronger knocked with kind 1 and hurt by the weaker's strength; if
 * that takes its health below 0, the death sound (0E:9D32). */
static bool pair_fight(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x0004); jsr_keep(r, 0xC005);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_X));
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_cmp(r, rd_f(r, r->x, OBJ_X));
  if (!f_c(r)) {
    op_lda(r, rd_dp(r, DP_COLL_A)); op_ldx(r, rd_dp(r, DP_COLL_B));
    wr_dp(r, DP_COLL_A, r->x); wr_dp(r, DP_COLL_B, r->a);
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_X));          /* C954 */
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_sec(r); op_sbc(r, rd_f(r, r->x, OBJ_X));
  op_sec(r); op_adc(r, 0x000A);
  jsl_keep(r, 0x0BECEE);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X));
  wr_f(r, r->x, OBJ_X, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_X));
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_cmp(r, rd_f(r, r->x, OBJ_X));
  uint8_t fr = f_c(r) ? DP_COLL_B : DP_COLL_A, ba = f_c(r) ? DP_COLL_A : DP_COLL_B;   /* (C98A: the other way round) */
  op_ldx(r, rd_dp(r, fr)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_ora(r, 0x4000); wr_f(r, r->x, OBJ_ATTR, r->a);
  op_ldx(r, rd_dp(r, ba)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xBFFF); wr_f(r, r->x, OBJ_ATTR, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);   /* C99C */
  if (f_z(r)) jsr_keep(r, 0xC292);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (f_z(r)) jsr_keep(r, 0xC292);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x08, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0x9379); op_and(r, 0x0007); op_clc(r); op_adc(r, rd_dp(r, 0x08)); wr_dp(r, 0x08, r->a);
  jsr_keep(r, 0x9379); op_and(r, 0x0007); op_clc(r); op_adc(r, rd_dp(r, 0x0A)); wr_dp(r, 0x0A, r->a);
  op_cmp(r, rd_dp(r, 0x08));
  uint8_t weak = f_c(r) ? DP_COLL_A : DP_COLL_B, strong = f_c(r) ? DP_COLL_B : DP_COLL_A;
  op_ldx(r, rd_dp(r, weak)); jsr_keep(r, 0xCA1E);
  op_ldx(r, rd_dp(r, strong)); op_lda(r, 0x0001); jsr_keep(r, 0xCB58);
  op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));
  op_ldx(r, rd_dp(r, weak)); jsr_keep(r, 0xC271);
  if (f_n(r)) { set_sound(r, 0x9DF6); jsr_keep(r, 0x9D32); }
  return true;
}

/* 0E:C702: a unit runs into something that hurts it by the other's
 * strength. Dead: the other is knocked (0E:CB58) and it's killed (0E:9D32,
 * the death sound). Still alive: it's thrown back (state 0E:D345, its animation),
 * the death sound for the other (0E:9D32), and a puff (object template
 * $0F78) at the other's position, counted in 7F:6417, its $36 from the
 * other's unit type (7E:F2F0, low 3 bits - 2, at least 0). Returns from
 * 0E:C10B directly (plx ; rts drop 0E:C22F's return address). */
static bool pair_hurt(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x08, r->a);   /* C70E */
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  wr_f(r, r->x, OBJ_HEALTH, r->a);
  if (f_n(r)) {                                              /* C78D: it dies */
    op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, 0x0001); jsr_keep(r, 0xCB58);
    op_ldx(r, rd_dp(r, DP_COLL_A)); set_sound(r, 0x9DF6); jsr_keep(r, 0x9D32);
    return true;
  }
  op_lda(r, 0xD345); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x2481); wr_f(r, r->x, OBJ_PARTS, r->a);
  wr_f(r, r->x, OBJ_DRAW, 0);
  op_lda(r, 0x0001); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0006); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  set_sound(r, 0x9DF6); jsr_keep(r, 0x9D32);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x2B, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x2F, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF2F0, r->x));
  op_ldx(r, op_pull16(r));                                   /* plx: 0E:C22F's return address */
  op_and(r, 0x0007);
  op_lda(r, (uint16_t)(r->a - 1)); op_lda(r, (uint16_t)(r->a - 1));
  if (f_n(r)) op_lda(r, 0x0000);
  wr_dp(r, 0x0A, r->a);
  op_ldx(r, 0x0F78); jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, (uint16_t)(nat_r16(r->s, 0x7F6417) + 1));
    nat_w16(r->s, 0x7F6417, r->a);
    op_lda(r, rd_dp(r, 0x2B)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x2F)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_HEALTH, r->a);
    op_lda(r, 0x0037); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  }
  return true;
}

/* phx ; a burst (0E:95F3, size 15) ; plx ; sounds (0E:C005 $9C, 0E:9D32
 * with $9E14): X = the object that died */
static void burst(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, 0x000F); wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0x95F3);
  op_ldx(r, op_pull16(r));
  op_lda(r, 0x009C); jsr_keep(r, 0xC005);
  set_sound(r, 0x9E14); jsr_keep(r, 0x9D32);
}

/* 0E:C3BD: something hits an object of kind $0A ($79 after a swap): the
 * other ($7B) is hurt by its strength (0E:C271). Still alive: a spark
 * (0E:CA45) and a sound; dead: a burst (0E:95F3, size 15) and other sounds
 * (0E:C005, 0E:9D32). */
static bool pair_hit(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x000A);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));        /* C3C9 */
  op_ldx(r, rd_dp(r, DP_COLL_B)); jsr_keep(r, 0xC271);
  if (!f_n(r)) {
    jsr_keep(r, 0xCA45);
    op_lda(r, 0x0004); jsr_keep(r, 0xC005);
    return true;
  }
  burst(r);
  return true;
}

/* 0E:C3FB: something hits an object of kind 2 ($79 after a swap; 0E:C39B
 * first). When the kind-2 object's $12 is 2, or equals the other's: the
 * other's health is taken from its own (below 0: unless bit 1 of its $0E,
 * its handler becomes 0E:8CBA); then the other is hurt by its strength as
 * in 0E:C3BD. */
static bool pair_hit2(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0002);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); jsr_keep(r, 0xC39B);                   /* C407 */
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_cmp(r, 0x0002);
  if (!f_z(r)) {
    op_ldx(r, rd_dp(r, DP_COLL_B)); op_cmp(r, rd_f(r, r->x, OBJ_STATE));
    if (!f_z(r)) return true;
  }
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); wr_dp(r, 0x08, r->a);   /* C41C */
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (!f_n(r)) {
    wr_f(r, r->x, OBJ_HEALTH, r->a);
  } else {
    op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0002);
    if (f_z(r)) { op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a); }
  }
  op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));                            /* C43D */
  op_ldx(r, rd_dp(r, DP_COLL_B)); jsr_keep(r, 0xC271);
  if (!f_n(r)) {
    jsr_keep(r, 0xCA45);
    op_lda(r, 0x0004); jsr_keep(r, 0xC005);
    return true;
  }
  burst(r);
  return true;
}

/* 0E:C4E8: something meets an object of kind 1 ($7B after a swap): unless
 * bit 2 of its $12, a sound (0E:C005, $20) and the death sound (0E:9D32) */
static bool pair_touch(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0001);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0004);
  if (f_z(r)) {
    set_sound(r, 0x9DF6);
    op_lda(r, 0x0020); jsr_keep(r, 0xC005);
    jsr_keep(r, 0x9D32);
  }
  return true;
}

/* 0E:C5C0: an object of kind 5 ($7B after a swap) carries the other along:
 * the other's position + its speed ($14, $18) */
static bool pair_carry(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0005);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_VX)); wr_dp(r, 0x0A, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VY)); wr_dp(r, 0x0C, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_Y, r->a);
  return true;
}

/* 0E:C5E7: seven times in eight, a walking unit ($79, handler 0E:A1F0,
 * animation done) picks up the other (handler 0E:BA31) unless its
 * strength is negative: that one's strength -1, the unit carries it
 * (handler 0E:BA9B, $08 = it), flags */
static bool pair_pick_up(Regs *r) {
  jsr_keep(r, 0x9379);
  op_and(r, 0x0007); op_cmp(r, 0x0001);
  if (f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xBA31);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xA1F0);
  if (!f_z(r)) return true;
  op_lda(r, rd_f(r, r->x, OBJ_PARTS));
  if (!f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));
  if (f_n(r)) return true;
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_STRENGTH, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, 0xBA9B); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_dp(r, DP_COLL_B)); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x3FFF); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x2000); wr_f(r, r->x, OBJ_STATE, r->a);
  return true;
}

/* 0E:C581: an object of kind 5 ($7B after a swap) carries the other along
 * (the other's position + its speed) and hurts it by its strength
 * (0E:C271); dead, the death sound (0E:9D32) */
static bool pair_carry_hurt(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0005);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VX)); wr_dp(r, 0x0A, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_VY)); wr_dp(r, 0x0C, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_Y, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));
  op_ldx(r, rd_dp(r, DP_COLL_A));
  jsr_keep(r, 0xC271);
  if (f_n(r)) { set_sound(r, 0x9DF6); jsr_keep(r, 0x9D32); }
  return true;
}

/* 0E:C630: like 0E:C5E7 without the chance: a unit of collision type 6
 * ($79, low byte of $20) picks up the other (handler 0E:BA31) unless its
 * strength is negative: that one's strength -1, the unit carries it
 * (handler 0E:BA38, $26 = it), flags */
static bool pair_pick_up_6(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xBA31);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, 0x0006);
  if (!f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));
  if (f_n(r)) return true;
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_STRENGTH, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, 0xBA38); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_dp(r, DP_COLL_B)); wr_f(r, r->x, OBJ_KIND, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x3FFF); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x2000); wr_f(r, r->x, OBJ_STATE, r->a);
  return true;
}

/* 0E:CC85: a type-$1E object ($7B after a swap) meets the other: the
 * other's strength in dp $08, a type-2 one first 0E:C39B; when the other's
 * $12 is set it hurts the type-$1E one by it (never seen in play, forced;
 * 0E:CCB2, or 0E:CD49 on level 21, which has its own copy at 0E:CD32 and
 * first runs 0E:D0B8): dead, its handler $F887 ($FE58), a sound, and off
 * level 21 the boss's parts updated; either way the other's handler 8CBA */
static bool pair_cc85(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x001E);
  if (f_z(r)) jsr_keep(r, 0xC24A);
  op_lda(r, rd_dp(r, DP_LEVEL)); op_cmp(r, 0x0015);
  bool l21 = f_z(r);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0002);
  if (f_z(r)) jsr_keep(r, 0xC39B);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_cmp(r, 0x0000);
  if (f_z(r)) return true;
  if (l21) jsr_keep(r, 0xD0B8);                              /* CD49 */
  op_ldx(r, rd_dp(r, DP_COLL_B));
  if (!l21) { op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a); }   /* CCB2 */
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (!f_n(r)) { wr_f(r, r->x, OBJ_COUNTDOWN, r->a); goto done; }
  op_lda(r, l21 ? 0xFE58 : 0xF887); wr_f(r, r->x, OBJ_HANDLER, r->a);   /* dead */
  op_lda(r, 0x009C); jsr_keep(r, 0xC005);
  op_lda(r, l21 ? 0x0020 : 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  if (!l21) {                                                /* CCDD: the boss's parts ($0773-$0777) */
    static const uint16_t part[3] = { 0x0773, 0x0775, 0x0777 }, bit[3] = { 2, 4, 8 };
    for (int i = 0; i < 3; i++) {
      op_cmp_v(r, r->x, rd_abs(r, part[i], 0));
      if (f_z(r)) { op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, (uint16_t)~bit[i]); wr_abs(r, 0x078F, 0, r->a); }
    }
    op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x000A);
    if (f_z(r)) {                                            /* parts 1 and 3 both gone */
      op_ldx(r, rd_abs(r, 0x0771, 0)); op_lda(r, 0xF8E6); wr_f(r, r->x, OBJ_HANDLER2, r->a);
      for (int i = 0; i < 3; i++) { op_ldx(r, rd_abs(r, part[i], 0)); wr_f(r, r->x, OBJ_ANIM_STEP, 0); }
    }
  }
done:                                                        /* CD2A / CD74 */
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
  return true;
}

/* 0E:C6C5: an object of kind $20 ($79 after a swap) hits the other, which
 * is hurt by its strength (0E:C271): still alive, a spark and a sound;
 * dead, two sparks and the death sound. Either way the kind-$20 object's
 * handler becomes 0E:8CBA. */
static bool pair_hit3(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0020);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH));
  op_ldx(r, rd_dp(r, DP_COLL_B)); jsr_keep(r, 0xC271);
  if (!f_n(r)) {
    jsr_keep(r, 0xCA45);
    op_lda(r, 0x0004); jsr_keep(r, 0xC005);
    op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
    return true;
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_B));
  jsr_keep(r, 0xCA45); jsr_keep(r, 0xCA45);
  op_ldx(r, rd_dp(r, DP_COLL_B)); jsr_keep(r, 0x9D32);
  return true;
}

/* 0E:CC41: something touches an object waiting in state 0E:C66D ($7B, after
 * a swap if needed), which wakes it: its counter ($1E, what 0E:C66D waits
 * on) and animation step $78, animation $1BB1 from the start (period $F0),
 * drawing $20, state 0; dp $59 = it */
static bool pair_wake(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xC66D);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B));                            /* CC4D */
  op_lda(r, 0x0078); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0x1BB1); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x0078); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  wr_f(r, r->x, OBJ_STATE, 0);
  op_lda(r, 0x00F0); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  wr_dp(r, DP_CUR_OBJ, r->x);
  return true;
}

/* 0E:C47A: $79 hits $7B (sound $1A; after a swap if $79 is "off"):
 * 0E:C292 on $79, 0E:CB58 (1) on $7B; $79's strength ($36) down by one,
 * and unless that uses it up or the two face the same way (then $79 is
 * killed, 0E:9D32), $7B is pushed 8 pixels the way $79 faces (0B:ECEE) */
static bool pair_c47a(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x001A); jsr_keep(r, 0xC005);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_A)); jsr_keep(r, 0xC292);       /* C48E */
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, 0x0001); jsr_keep(r, 0xCB58);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); op_lda(r, (uint16_t)(r->a - 1));
  bool kill = f_z(r) || f_n(r);
  if (!kill) {
    wr_f(r, r->x, OBJ_HEALTH, r->a);
    op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000); wr_dp(r, 0x0A, r->a);
    op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); wr_dp(r, 0x0C, r->a);
    op_and(r, 0x4000); op_cmp(r, rd_dp(r, 0x0A));
    kill = f_z(r);
  }
  if (kill) {                                                /* C4E2 */
    op_ldx(r, rd_dp(r, DP_COLL_A)); jsr_keep(r, 0x9D32);
    return true;
  }
  op_lda(r, rd_dp(r, 0x0C)); op_and(r, 0x4000);
  bool right = f_z(r);                                       /* (facing right: bit 14 clear) */
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, right ? 0xFFF8 : 0x0008);
  jsl_keep(r, 0x0BECEE);
  op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_X)); wr_f(r, r->x, OBJ_X, r->a);
  return true;
}

/* 0E:C816: something touches a treasure (kind $16; after a swap, the
 * treasure is $79): taken only by the king (unit type 6) when he's not
 * "off" ($12 bit 0): a sound ($AA), its value ($0A) added to the score
 * (7F:6567), and it goes (no collision, drawing $20, handler 0E:8CBA) */
static bool pair_treasure(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0016);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);   /* C822 */
  if (!f_z(r)) return true;
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, 0x0006);
  if (!f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, 0x00AA); jsr_keep(r, 0xC005);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, nat_r16(r->s, 0x7F6567)); op_clc(r); op_adc(r, rd_f(r, r->x, OBJ_GOAL_X));
  nat_w16(r->s, 0x7F6567, r->a);
  wr_f(r, r->x, OBJ_COLLIDE, 0);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
  return true;
}

/* The pairs at 0E:CD7C..0E:D05C share a shape: make the object of one
 * collision type $79 (0E:C24A swaps), keep its strength ($3A) in $08,
 * 0E:C39B first when its type is 2. */
static void pair_strength(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0002);
  if (f_z(r)) jsr_keep(r, 0xC39B);
}

/* 0E:CD7C: type $1C meets something ($79 the other after the swap): only
 * when the other's $12 isn't 0 does anything happen (0E:CD9F, never seen in
 * play, forced): the $1C object's attribute bits $0E00 cleared, its
 * countdown less the strength (below 0: dead, handler $F8FB, a sound, no
 * more collisions), the other's handler 8CBA */
static bool pair_cd7c(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x001C);
  if (f_z(r)) jsr_keep(r, 0xC24A);
  pair_strength(r);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_cmp(r, 0x0000);
  if (f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_B));                            /* CD9F */
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (!f_n(r)) wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  else {                                                     /* CDB5: dead */
    op_lda(r, 0xF8FB); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x009C); jsr_keep(r, 0xC005);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    wr_f(r, r->x, OBJ_COLLIDE, 0);
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);   /* CDD0 */
  return true;
}

/* 0E:CE6F: type $1B ($79) meets something: the other's handler becomes
 * 0E:F406 with $79 as its target; the object at $077B gets parts $1F05,
 * handler 0E:F5B4 and counter $10. (With the types the other way round,
 * 0E:CE96, never seen in play: the same for the $7B one.) */
static bool pair_ce6f(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x001B);
  bool a = f_z(r);                                           /* (else CE96, never seen in play) */
  if (a) op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, 0xF406); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_dp(r, a ? DP_COLL_A : DP_COLL_B)); wr_f(r, r->x, OBJ_TARGET, r->a);
  op_ldx(r, rd_abs(r, 0x077B, 0));
  op_lda(r, 0x1F05); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0xF5B4); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x0010); wr_f(r, r->x, OBJ_COUNTER, r->a);
  return true;
}

/* 0E:CEC8: type $1A meets something: 0E:F58C on the other one, a sound
 * ($24) */
static bool pair_cec8(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x001A);
  if (f_z(r)) op_ldx(r, rd_dp(r, DP_COLL_B));
  jsr_keep(r, 0xF58C);
  op_lda(r, 0x0024); jsr_keep(r, 0xC005);
  return true;
}

/* 0E:CF02: something meets type $19 (made $7B): the other ($79) is
 * knocked down: handler 0E:F563, secondary handler 0E:877D, counter $40,
 * moving again, parts $1D2C, drawing $20, animation step 1 period 4, no
 * more collisions */
static bool pair_cf02(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0019);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  pair_strength(r);
  op_ldx(r, rd_dp(r, DP_COLL_A));
  op_lda(r, 0xF563); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  op_lda(r, 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, 0x1D2C); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x0001); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0004); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_COLLIDE, 0);
  return true;
}

/* 0E:CF4D: type $18 hits something: outside level $15, the objects at
 * $0779 and $077B lose attribute bits $0E00 (level $15: 0E:D0B8); the
 * other's countdown less the strength, the $18 object gone (0E:8CBA).
 * Below 0 (0E:CF99, never seen in play, forced) the boss is beaten: parts
 * $1EE7 for $077B and handler $F20D, parts $1E72 for $0779 (level $15:
 * handler $F282 for $077D), a sound. */
static bool pair_cf4d(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0018);
  if (f_z(r)) jsr_keep(r, 0xC24A);
  pair_strength(r);
  op_lda(r, rd_dp(r, DP_LEVEL)); op_cmp(r, 0x0015);
  bool l21 = f_z(r);
  if (l21) jsr_keep(r, 0xD0B8);                              /* CF87 */
  else {
    op_ldx(r, rd_abs(r, 0x0779, 0));
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_ldx(r, rd_abs(r, 0x077B, 0));
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
  }
  op_ldx(r, rd_dp(r, DP_COLL_B));                            /* CF8A */
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (!f_n(r)) wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  else {                                                     /* CF99: dead (never seen in play) */
    op_lda(r, rd_dp(r, DP_LEVEL)); op_cmp(r, 0x0015);
    if (!f_z(r)) {
      op_ldx(r, rd_abs(r, 0x077B, 0));
      op_lda(r, 0x1EE7); wr_f(r, r->x, OBJ_PARTS, r->a);
      op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
      op_ldx(r, rd_abs(r, 0x0779, 0));
      op_lda(r, 0xF20D); wr_f(r, r->x, OBJ_HANDLER, r->a);
      op_lda(r, 0x009C); jsr_keep(r, 0xC005);
      op_lda(r, 0x1E72); wr_f(r, r->x, OBJ_PARTS, r->a);
    } else {                                                 /* CFD2 */
      op_ldx(r, rd_abs(r, 0x077D, 0));
      op_lda(r, 0xF282); wr_f(r, r->x, OBJ_HANDLER, r->a);
      op_lda(r, 0x009C); jsr_keep(r, 0xC005);
    }
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);   /* CFCA */
  return true;
}

/* 0E:CFEE: type $17 hits something (both paths never seen in play,
 * forced). Level $0B (0E:D05D): unless bits 1-3 of $078F, and when the
 * other's $12 is set, the $17 object's attribute bits $0E00 cleared and
 * its countdown less the strength (below 0: dead, handler $FA0A, a sound;
 * else the other's handler 8CBA). Other levels: nothing while bit 0 of
 * $078F is set, else (0E:D019) a type 2 or 6 other clears the attribute
 * bits of the part at $0775, the $17 object's countdown less the strength
 * (below 0: the part at $0775 dies, handler $F322), the other's handler
 * 8CBA. */
static bool pair_cfee(Regs *r) {
  op_lda(r, rd_dp(r, DP_LEVEL)); op_cmp(r, 0x000B);
  if (f_z(r)) {                                              /* D05D (never seen in play) */
    op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x000E);
    if (!f_z(r)) return true;
    op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0017);
    if (f_z(r)) jsr_keep(r, 0xC24A);
    pair_strength(r);
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_cmp(r, 0x0000);
    if (f_z(r)) return true;
    op_ldx(r, rd_dp(r, DP_COLL_B));
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
    wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
    if (!f_n(r)) { op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a); return true; }
    op_lda(r, 0xFA0A); wr_f(r, r->x, OBJ_HANDLER, r->a);     /* dead (the other's handler kept) */
    op_lda(r, 0x009C); jsr_keep(r, 0xC005);
    op_lda(r, 0x0040); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    return true;
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_cmp(r, 0x0017);
  if (f_z(r)) jsr_keep(r, 0xC24A);
  pair_strength(r);
  op_lda(r, rd_abs(r, 0x078F, 0)); op_and(r, 0x0001);
  if (!f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_COLLIDE));   /* D019 (never seen in play) */
  op_cmp(r, 0x0002); bool t2 = f_z(r);
  if (!t2) op_cmp(r, 0x0006);
  if (f_z(r)) {
    op_ldx(r, rd_abs(r, 0x0775, 0));
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
  }
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, rd_dp(r, 0x08));
  if (!f_n(r)) wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  else {                                                     /* D040: the part at $0775 dies */
    op_ldx(r, rd_abs(r, 0x0775, 0));
    op_lda(r, 0xF322); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x009C); jsr_keep(r, 0xC005);
    op_lda(r, 0x0080); wr_f(r, r->x, OBJ_COUNTER, r->a);
    wr_f(r, r->x, OBJ_COLLIDE, 0);
  }
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);   /* D055 */
  return true;
}

/* 0E:D0E3 (jsr): attribute bits $0E00 of the object X cleared */
static void attr_clear(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); wr_f(r, r->x, OBJ_ATTR, r->a);
}
void kaw_attr_clear(Snes *s) { Regs rr = regs_enter(s), *r = &rr; attr_clear(r); regs_leave(r); nat_rts(s); }

/* 0E:D0B8 (jsr, level $15's boss hit: 0E:CC85, 0E:CF4D): 0E:D0E3 for each
 * of the parts at DB $0775-$0781 */
void kaw_boss21_attr_clear(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  for (uint16_t a = 0x0775; a <= 0x0781; a += 2) { op_ldx(r, rd_abs(r, a, 0)); attr_clear(r); }
  regs_leave(r); nat_rts(s);
}

/* Runs the translated pair handler at h (0E:C22F's target, with its
 * registers in r and the original's stack: 0E:C10B's and 0E:C22F's return
 * addresses pushed). Returns 0 if h isn't translated; 1 when it finished
 * (the caller returns from 0E:C107: the handler's rts, then jmp $c22e ;
 * rts ; rtl, or plx ; rts ; rtl, leave the registers and flags alone); 2
 * when it handed over to the original (PC set). */
/* 0E:C7A2: an object of type $1F ($79 after a swap) and another ($7B):
 * standing still, it starts rolling the way the other faces (x speed 1 or
 * -1, $1E = 0); rolling faster than 1, it costs the other 10 health
 * (0E:AFE7, its hit animation 0E:85A8). The other protected (state bit 2:
 * $79 bounces up, y speed -3) or dying (health 0 or less: 0E:9D32, sound
 * $9DF6) were never seen in play (forced). */
static bool pair_roller(Regs *r) {
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x001F);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, DP_COLL_A)); op_lda(r, rd_f(r, r->x, OBJ_VX));
  if (f_z(r)) {
    op_ldx(r, rd_dp(r, DP_COLL_B)); op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    op_lda(r, f_z(r) ? 0xFFFF : 0x0001); wr_dp(r, 0x08, r->a);
    op_ldx(r, rd_dp(r, DP_COLL_A));
    wr_f(r, r->x, OBJ_VX_FRAC, 0);
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_VX, r->a);
    wr_f(r, r->x, OBJ_COUNTER, 0);
    return true;
  }
  op_cmp(r, 0x0001);                                           /* C7DB */
  if (f_z(r)) return true;
  op_cmp(r, 0xFFFF);
  if (f_z(r)) return true;
  op_ldx(r, rd_dp(r, DP_COLL_B));
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0004);
  if (!f_z(r)) {                                             /* C801: protected, it bounces up */
    op_ldx(r, rd_dp(r, DP_COLL_A));
    op_lda(r, 0xFFFD); wr_f(r, r->x, OBJ_VY, r->a); wr_f(r, r->x, OBJ_VY_FRAC, 0);
    return true;
  }
  op_lda(r, rd_f(r, r->x, OBJ_COUNTDOWN)); op_sec(r); op_sbc(r, 0x000A);
  if (f_z(r) || f_n(r)) {                                    /* C80B: dying, 0E:9D32 (sound $9DF6) */
    set_sound(r, 0x9DF6);
    jsr_keep(r, 0x9D32);
    return true;
  }
  wr_f(r, r->x, OBJ_COUNTDOWN, r->a);
  jsr_keep(r, 0xAFE7);
  jsr_keep(r, 0x85A8);
  return true;
}

int kaw_pair_run(Regs *r, uint16_t h) {
  bool done;
  switch (h) {
    case 0xC93A: done = pair_fight(r); break;
    case 0xC702: done = pair_hurt(r); break;
    case 0xC3BD: done = pair_hit(r); break;
    case 0xC3FB: done = pair_hit2(r); break;
    case 0xC4E8: done = pair_touch(r); break;
    case 0xC5C0: done = pair_carry(r); break;
    case 0xC5E7: done = pair_pick_up(r); break;
    case 0xC581: done = pair_carry_hurt(r); break;
    case 0xC630: done = pair_pick_up_6(r); break;
    case 0xCC85: done = pair_cc85(r); break;
    case 0xC6C5: done = pair_hit3(r); break;
    case 0xC816: done = pair_treasure(r); break;
    case 0xCC41: done = pair_wake(r); break;
    case 0xC47A: done = pair_c47a(r); break;
    case 0xC7A2: done = pair_roller(r); break;
    case 0xCD7C: done = pair_cd7c(r); break;
    case 0xCE6F: done = pair_ce6f(r); break;
    case 0xCEC8: done = pair_cec8(r); break;
    case 0xCF02: done = pair_cf02(r); break;
    case 0xCF4D: done = pair_cf4d(r); break;
    case 0xCFEE: done = pair_cfee(r); break;
    default: return 0;
  }
  return done ? 1 : 2;
}

/* ---- object state handlers (entered by a jump with X = the object; they
 * leave by 0E:877D, the next object) ---- */

static void next_object(Regs *r) { regs_leave(r); jump_to(r->s, 0x0E877D); }

/* 0E:CA8A: a unit knocked about (0E:CB58): it moves (0E:AFCD); its timer
 * ($1C) counts down, or without one it waits for its animation ($2E) to
 * end. Then it's back to its unit type's own state: animation, timer,
 * handler and collision type from its type's record (7E:F340, then tables
 * 04:9EB4..9ECE), flags, 0D:F65A, facing (0E:CB44). */
void kaw_recover(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xAFCD);
  op_lda(r, rd_f(r, r->x, OBJ_HANDLER2));
  if (!f_z(r)) {
    uint16_t v = (uint16_t)(r->a - 1);                       /* dec $1c,x */
    wr_f(r, r->x, OBJ_HANDLER2, v); nat_nz16(s, v);
    if (v) { next_object(r); return; }
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_PARTS));
    if (!f_z(r)) { next_object(r); return; }
  }
  wr_dp(r, 0x0C, r->x);                                      /* CAA1 */
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x)); wr_dp(r, 0x08, r->a);
  static const uint16_t from[7] = { 0x9EC6, 0x9EC2, 0x9EC4, 0x9EC8, 0x9EB4, 0x9EBC, 0x9ECE };
  static const uint8_t to[7] = { 0x2E, 0x2A, 0x2C, 0x32, 0x1C, 0x24, 0x38 };
  for (int i = 0; i < 7; i++) {
    op_ldx(r, rd_dp(r, 0x08));
    op_lda(r, rd_long(r, 0x040000 | from[i], r->x));
    op_ldx(r, rd_dp(r, 0x0C));
    wr_f(r, r->x, to[i], r->a);
  }
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0xDFFF); wr_f(r, r->x, OBJ_STATE, r->a);
  jsl_keep(r, 0x0DF65A);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0200);
  if (!f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a); }   /* (CB12; never seen in play) */
  else { op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xF7FF); wr_f(r, r->x, OBJ_MOVE, r->a); }
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0100);
  if (!f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
  }
  jsr_keep(r, 0xCB44);
  next_object(r);
}

/* 0E:C2BE (jsr, a unit type's start): the object in dp $7B becomes a
 * shooter (animation $1017, $32 = $20, timer 1, handler 0E:C2E1). When
 * its $26 isn't $11 the pair is swapped first (0E:C24A; never seen in play). */
void kaw_shooter_start(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, 0x7B));
  op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_cmp(r, 0x0011);
  if (!f_z(r)) { jsr_keep(r, 0xC24A); }   /* (the pair swapped) */
  op_ldx(r, rd_dp(r, 0x7B));
  op_lda(r, 0x1017); wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x0001); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, 0xC2E1); wr_f(r, r->x, OBJ_HANDLER, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:C2E1: an object that shoots while its timer ($1E) runs: each frame a
 * shot (object template $0644) 3 pixels above it and in front of it (16
 * to the right, or 9 to the left when bit 14 of $22 is set), moving that
 * way ($14 / $16 = 0 / $7530 or -1 / $84D0) and up ($1A = $84D0). When the
 * timer runs out: animation $20, handler 0E:C358 (kaw_countdown_parts),
 * timer 300. */
void kaw_shooter(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);          /* dec $1e,x */
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0xC358); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x012C); wr_f(r, r->x, OBJ_COUNTER, r->a);
    next_object(r);
    return;
  }
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_sec(r); op_sbc(r, 0x0003); wr_dp(r, 0x0A, r->a);
  op_lda(r, 0x84D0); wr_dp(r, 0x0E, r->a);
  wr_dp(r, 0x0C, 0);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
  if (f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, 0x0010); wr_dp(r, 0x08, r->a);
    op_lda(r, 0x7530); wr_dp(r, 0x45, r->a);
    wr_dp(r, 0x0C, 0);
  } else {
    op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_sbc(r, 0x0008); wr_dp(r, 0x08, r->a);
    op_lda(r, 0x84D0); wr_dp(r, 0x45, r->a);
    op_lda(r, 0xFFFF); wr_dp(r, 0x0C, r->a);
  }
  op_ldx(r, 0x0644);                                         /* C322 */
  jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
    wr_f(r, r->x, OBJ_VY, 0);
    op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_VY_FRAC, r->a);
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_VX, r->a);
    op_lda(r, rd_dp(r, 0x45)); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  }
  next_object(r);
}

/* 0E:B9BE (jsr, X = a unit): one time in 128 (random & $7F = $0A) a shot
 * (object $0644) 3 pixels above it, in front (6 left or 17 right, by bit
 * 14 of $22: with the carry the cmp left), moving 4 that way, y speed
 * $7FFF. Ends with X = dp $59. */
static void shoot_chance(Regs *r) {
  jsr_keep(r, 0x9379);
  op_and(r, 0x007F); op_cmp(r, 0x000A);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    bool right = !f_z(r);
    op_lda(r, rd_f(r, r->x, OBJ_X));
    if (!right) { op_sec(r); op_sbc(r, 0x0006); } else op_adc(r, 0x0010);
    wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_sec(r); op_sbc(r, 0x0003); wr_dp(r, 0x0A, r->a);
    op_lda(r, right ? 0x0004 : 0xFFFC); wr_dp(r, 0x0C, r->a);
    op_lda(r, 0x0001); wr_dp(r, 0x0E, r->a);
    op_ldx(r, 0x0644); jsr_keep(r, 0xBD56);
    op_cmp_v(r, r->x, 0xFFFF);
    if (!f_z(r)) {
      op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
      op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
      op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_VX, r->a);
      wr_f(r, r->x, OBJ_VY, 0);
      op_lda(r, 0x7FFF); wr_f(r, r->x, OBJ_VY_FRAC, r->a);
    }
  }
  op_ldx(r, rd_dp(r, 0x59));
}
void kaw_shoot_chance(Snes *s) { Regs rr = regs_enter(s), *r = &rr; shoot_chance(r); regs_leave(r); nat_rts(s); }

/* 0E:BA29: X = dp $59; its handler becomes 0E:D4AC */
void kaw_handler_d4ac(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, 0xD4AC); wr_f(r, r->x, OBJ_HANDLER, r->a);
  regs_leave(r); nat_rts(s);
}

/* 0E:BA38: a unit held by a hook (its $26 = the hook): effects (0E:AFCD);
 * it hangs 1 right of and 1 above the hook, not moving; with bits 14-15 of
 * its $0E set (up / down) it lets go: the hook gets strength -30,
 * countdown 60, drawing $20, and the unit walks again (kind 1, handler
 * 0E:A1F0, back on the grid). */
void kaw_hooked(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x59, r->x);
  jsr_keep(r, 0xAFCD);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xC000);
  if (!f_z(r)) {
    op_push16(r, r->x);
    op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_tax(r);
    op_lda(r, 0xFFE2); wr_f(r, r->x, OBJ_STRENGTH, r->a);
    op_lda(r, 0x003C); wr_f(r, r->x, OBJ_HEALTH, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_ldx(r, op_pull16(r));
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_KIND, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x3FFF); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0xDFFF); wr_f(r, r->x, OBJ_STATE, r->a);
    next_object(r); return;
  }
  op_lda(r, rd_f(r, r->x, OBJ_KIND)); op_tax(r);              /* BA73 */
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, (uint16_t)(rd_dp(r, 0x08) + 1)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, (uint16_t)(rd_dp(r, 0x0A) - 1)); wr_f(r, r->x, OBJ_Y, r->a);
  next_object(r);
}

/* 0E:AA1F (jsr): the troop's next unit (dp $08 += 2, by 0E:D5AC, up to
 * $0C): A = 1 with $0A = it when it stands at ($45, $47), walking (handler
 * 0E:A1F0, no secondary handler); A = 1 too when there's none left; else
 * A = 0, and that unit loses its intents (bits of $0E, $10). X, Y kept. */
void kaw_troop_unit_at(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x); op_push16(r, r->y);
  op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);
  op_lda(r, rd_dp(r, 0x08)); op_cmp(r, 0x000C);
  uint16_t res = 1;
  if (!f_z(r)) {
    for (;;) {
      jsr_keep(r, 0xD5AC);                                     /* AA2C */
      if (!f_n(r)) break;
      op_inc_dp(r, 0x08); op_inc_dp(r, 0x08);                  /* AA54 */
      op_lda(r, rd_dp(r, 0x08)); op_cmp(r, 0x000C);
      if (f_z(r)) goto out;
    }
    op_tax(r);
    bool here = false;
    op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, rd_dp(r, 0x45));
    if (f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_Y)); op_cmp(r, rd_dp(r, 0x47)); }
    if (f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xA1F0); }
    if (f_z(r)) { op_lda(r, rd_f(r, r->x, OBJ_HANDLER2)); op_cmp(r, 0x877D); here = f_z(r); }
    if (here) {
      wr_dp(r, 0x0A, r->x);
    } else {
      op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x3F7D); wr_f(r, r->x, OBJ_MOVE, r->a);
      op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
      res = 0;
    }
  }
out:
  op_ldy(r, op_pull16(r)); op_ldx(r, op_pull16(r));
  op_lda(r, res);
  regs_leave(r); nat_rts(s);
}

/* 0E:BA9B (state handler, X = something carried by the unit in its $08):
 * one time in 256 (random byte = $65) the carrier gets strength -30,
 * health 60 and animation $20, and this one lets go (flags, $08 = 0,
 * handler 0E:A1F0); otherwise it follows the carrier (1 right, 1 up), with
 * bits 5 of $10 and 1 of $0E set. */
void kaw_carried(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x59, r->x);
  jsr_keep(r, 0x9379);
  op_and(r, 0x00FF); op_cmp(r, 0x0065);
  if (f_z(r)) {
    op_push16(r, r->x);
    op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_tax(r);
    op_lda(r, 0xFFE2); wr_f(r, r->x, OBJ_STRENGTH, r->a);
    op_lda(r, 0x003C); wr_f(r, r->x, OBJ_HEALTH, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_ldx(r, op_pull16(r));
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
    wr_f(r, r->x, OBJ_TARGET, 0);
    op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0xDFFF); wr_f(r, r->x, OBJ_STATE, r->a);
  } else {
    op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0A, r->a);
    op_ldx(r, rd_dp(r, 0x59));
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, (uint16_t)(rd_dp(r, 0x08) + 1)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, (uint16_t)(rd_dp(r, 0x0A) - 1)); wr_f(r, r->x, OBJ_Y, r->a);
  }
  next_object(r);
}

/* 0E:B969 (state handler, X = a unit with a weapon): maybe a shot
 * (0E:B9BE); its timer ($1E) counts down; then (timer 10 again) a puff
 * (0E:B92A) in front of it (9 right, or 1 left with bit 14 of $22; 14
 * up) and a sound ($22). Then 0E:B309 (turning at edges). */
void kaw_gunner(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xB9BE);
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);          /* dec $1e,x */
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0x000A); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    bool left = !f_z(r);
    op_lda(r, rd_f(r, r->x, OBJ_X));
    if (!left) { op_clc(r); op_adc(r, 0x0009); } else { op_sec(r); op_sbc(r, 0x0001); }
    wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_sec(r); op_sbc(r, 0x000E); wr_dp(r, 0x0A, r->a);
    wr_dp(r, 0x0C, 0); wr_dp(r, 0x0E, 0);
    jsr_keep(r, 0xB92A);
    op_lda(r, 0x0022); jsr_keep(r, 0xC005);
  }
  regs_leave(r);
  jump_to(s, 0x0EB309);
}

/* 0E:B286 (jsr, X = an object): a new object (0E:8FCF) 7 pixels below it:
 * animation $13EB / $20 / 2 / 5, kind 6, handler 0E:B2CF, no unit type,
 * timer 75. Keeps X. */
static void drop(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x0007); wr_dp(r, 0x0C, r->a);
  jsr_keep(r, 0x8FCF);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0x0006); wr_f(r, r->x, OBJ_KIND, r->a);
    op_lda(r, 0xB2CF); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x13EB); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0002); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    op_lda(r, 0x0005); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
    wr_f(r, r->x, OBJ_ANIM_TIME, 0);
    op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_UNIT, r->a);
    op_lda(r, 0x004B); wr_f(r, r->x, OBJ_COUNTER, r->a);
  }
  op_ldx(r, op_pull16(r));
}
void kaw_drop(Snes *s) { Regs rr = regs_enter(s), *r = &rr; drop(r); regs_leave(r); nat_rts(s); }

/* 0E:95F3 (jsr, X = an object): a burst (0E:8FCF) at its position, its
 * size from dp $08 / $0A into $0A / $0C: handler 0E:9638, timer 50, kind 0,
 * $12 = 1, animation $0E8B / $20 / 0 / 10. Keeps X. */
static void burst_at(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x0C, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); wr_dp(r, 0x0E, r->a);
  jsr_keep(r, 0x8FCF);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_GOAL_X, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, 0x9638); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0032); wr_f(r, r->x, OBJ_COUNTER, r->a);
    wr_f(r, r->x, OBJ_KIND, 0);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_STATE, r->a);
    op_lda(r, 0x0E8B); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    wr_f(r, r->x, OBJ_ANIM_STEP, 0);
    op_lda(r, 0x000A); wr_f(r, r->x, OBJ_ANIM_TIME, r->a);
  }
  op_ldx(r, op_pull16(r));
}
void kaw_burst_at(Snes *s) { Regs rr = regs_enter(s), *r = &rr; burst_at(r); regs_leave(r); nat_rts(s); }

/* 0E:85D1 (state handler, X = a unit finishing an action): turning flag
 * set, it moves (0E:AFCD); once its animation has ended it walks again
 * (handler 0E:A1F0, timer from its type's record via 7E:F340 and table
 * 04:9EB4), flags reset, and with bit 8 of $12 it stops turning and
 * 0D:F65A. */
void kaw_action_done(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  jsr_keep(r, 0xAFCD);
  op_lda(r, rd_f(r, r->x, OBJ_PARTS));
  if (!f_z(r)) { next_object(r); return; }
  op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x)); op_tax(r);
  op_lda(r, rd_long(r, 0x049EB4, r->x));
  op_ldx(r, op_pull16(r));
  wr_f(r, r->x, OBJ_HANDLER2, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xC7FF); op_ora(r, 0x0002); wr_f(r, r->x, OBJ_MOVE, r->a);
  wr_dp(r, 0x59, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x)); op_cmp(r, 0x0844);
  if (f_z(r)) {                    /* 8615 (never seen in play): bit 7 of $0E cleared, but X is */
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFF7F); wr_f(r, r->x, OBJ_MOVE, r->a);   /* still the type (dp $0E + type) */
  }
  op_ldx(r, rd_dp(r, 0x59));
  op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0100);
  if (!f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0xFFFD); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_and(r, 0xFFDF); wr_f(r, r->x, OBJ_TILE, r->a);
    jsl_keep(r, 0x0DF65A);
  }
  next_object(r);
}

/* 0E:DB82 (jsr, X = an object): on even frames of its $1E, a puff (object
 * $0404) 12 pixels below it, up to 32 pixels either side at random, still,
 * handler 0E:DBCB. Ends with X = dp $59. */
static void puff_below(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_COUNTER)); op_and(r, 0x0001);
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, 0x000C); wr_dp(r, 0x0A, r->a);
    jsr_keep(r, 0x9379);
    op_and(r, 0x003F); op_sec(r); op_sbc(r, 0x0020); op_clc(r); op_adc(r, rd_dp(r, 0x08));
    wr_dp(r, 0x08, r->a);
    wr_dp(r, 0x0C, 0); wr_dp(r, 0x0E, 0);
    op_ldx(r, 0x0404); jsr_keep(r, 0xBD56);
    op_cmp_v(r, r->x, 0xFFFF);
    if (!f_z(r)) {
      op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
      op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
      op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_VX, r->a);
      op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_VY, r->a);
      op_lda(r, 0xDBCB); wr_f(r, r->x, OBJ_HANDLER, r->a);
    }
  }
  op_ldx(r, rd_dp(r, 0x59));
}
void kaw_puff_below(Snes *s) { Regs rr = regs_enter(s), *r = &rr; puff_below(r); regs_leave(r); nat_rts(s); }

/* ---- a unit's temporary effects ---- */

/* phx ; lda $20,x ; and #$ff ; tax ; lda table,x ; plx */
static void type_value(Regs *r, uint32_t table) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, table, r->x));
  op_ldx(r, op_pull16(r));
}

/* 0E:9BF6 (X = a unit): its palette bits (9-11 of $22) back to its type's
 * (7E:F340, then 04:9EBA) */
static void type_palette(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF340, r->x)); op_tax(r);
  op_lda(r, rd_long(r, 0x049EBA, r->x));
  op_ldx(r, op_pull16(r));
  op_and(r, 0x0E00); wr_dp(r, 0x0E, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0xF1FF); op_ora(r, rd_dp(r, 0x0E));
  wr_f(r, r->x, OBJ_ATTR, r->a);
}
void kaw_type_palette(Snes *s) { Regs rr = regs_enter(s), *r = &rr; type_palette(r); regs_leave(r); nat_rts(s); }

/* 0E:AFCD (jsr, X = a unit, each frame): its effects (bits 1-5 of $12).
 * Bit 2 (0E:9B87): a countdown in $3C (bits 1 up, bit 0 set while it
 * runs) flips its palette (bits 9-10 of $22) each step, its health capped
 * at half its type's (7E:F2F0); when it ends, bit 2 goes and the palette
 * is the type's again. Bit 1 (0E:9BB9): the same, its strength ($3A) is
 * twice its type's + 1 meanwhile (7E:F318), and the type's when it ends. */
static void effect_step(Regs *r, bool health);
static void effects(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x003E);
  if (f_z(r)) return;
  op_and(r, 0x0004);
  bool health = !f_z(r);
  if (!health) {
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0002);
    if (f_z(r)) return;
  }
  effect_step(r, health);                                    /* (jmp $9b87 / $9bb9) */
}
void kaw_effects(Snes *s) { Regs rr = regs_enter(s), *r = &rr; effects(r); regs_leave(r); nat_rts(s); }

/* 0E:9B87 / 0E:9BB9: one step of the health / strength effect (above) */
static void effect_step(Regs *r, bool health) {
  op_lda(r, rd_f(r, r->x, OBJ_LAYER)); op_lsr(r); op_lda(r, (uint16_t)(r->a - 1));
  if (!f_n(r)) {
    op_asl(r); op_ora(r, 0x0001); wr_f(r, r->x, OBJ_LAYER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_eor(r, 0x0600); wr_f(r, r->x, OBJ_ATTR, r->a);
    if (health) {
      type_value(r, 0x7EF2F0);
      op_lsr(r); op_cmp(r, rd_f(r, r->x, OBJ_HEALTH));
      if (f_c(r)) wr_f(r, r->x, OBJ_HEALTH, r->a);
    } else {                                                 /* (inc ; asl before the plx) */
      op_push16(r, r->x);
      op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_tax(r);
      op_lda(r, rd_long(r, 0x7EF318, r->x));
      op_lda(r, (uint16_t)(r->a + 1)); op_asl(r);
      op_ldx(r, op_pull16(r));
      wr_f(r, r->x, OBJ_STRENGTH, r->a);
    }
    return;
  }
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, health ? 0xFFFB : 0xFFFD); wr_f(r, r->x, OBJ_STATE, r->a);
  if (!health) { type_value(r, 0x7EF318); wr_f(r, r->x, OBJ_STRENGTH, r->a); }
  op_push16(r, health ? 0x9BB7 : 0x9BF4);                    /* (jsr $9bf6: its return address) */
  type_palette(r);
  r->s->cpu.s += 2;
}
void kaw_effect_health(Snes *s) { Regs rr = regs_enter(s), *r = &rr; effect_step(r, true); regs_leave(r); nat_rts(s); }
void kaw_effect_strength(Snes *s) { Regs rr = regs_enter(s), *r = &rr; effect_step(r, false); regs_leave(r); nat_rts(s); }

/* 0E:AFE7 (X = a unit): bit 8 of $12 cleared, then set again unless it's
 * turning (bit 1 of $0E) */
static void turn_flag(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0xFEFF); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_and(r, 0x0002);
  if (!f_z(r)) return;
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x0100); wr_f(r, r->x, OBJ_STATE, r->a);
}
void kaw_turn_flag(Snes *s) { Regs rr = regs_enter(s), *r = &rr; turn_flag(r); regs_leave(r); nat_rts(s); }

/* 0E:A136 (jsr, from 0E:9E00): the unit at dp $59 starts dying: its type's
 * palette (0E:9BF6), the sound in dp $0A, bit 14 of $12 and bit 11 of $0E
 * set, its type's death animation (7E:F2A0, then $20 / $280), handler from
 * dp $08; unless bit 0 of $12, 0E:86BD with Y = DB $0114. */
static void start_dying(Regs *r) {
  op_ldx(r, rd_dp(r, 0x59));
  jsr_keep(r, 0x9BF6);
  op_lda(r, rd_dp(r, 0x0A)); jsr_keep(r, 0xC005);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x4000); wr_f(r, r->x, OBJ_STATE, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF);
  op_push16(r, r->x); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF2A0, r->x));
  op_ldx(r, op_pull16(r));
  wr_f(r, r->x, OBJ_PARTS, r->a);
  wr_f(r, r->x, OBJ_DRAW, 0);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0280); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_and(r, 0x0001);
  if (!f_z(r)) return;
  wr_dp(r, 0x59, r->x);
  op_ldy(r, rd_abs(r, 0x0114, 0));
  jsr_keep(r, 0x86BD);
}
void kaw_start_dying(Snes *s) { Regs rr = regs_enter(s), *r = &rr; start_dying(r); regs_leave(r); nat_rts(s); }

/* 0B:ED30: dp $08 = 0 when the map tile word A has attribute bits 0-2 or
 * 13 (7E:E100). Keeps Y. */
static void push_tile(Regs *r) {
  op_push16(r, r->y);
  op_and(r, 0x03FF); op_asl(r); op_tay(r);
  op_lda(r, rd_abs(r, 0xE100, r->y)); op_and(r, 0x2007);
  if (!f_z(r)) wr_dp(r, 0x08, 0);
  op_ldy(r, op_pull16(r));
}

/* 0B:ECEE (jsl, from 0E:C93A, A = how far to push, X = the object): no push
 * when one of the three map tiles that way (0E:E20F's address in Y: the
 * row and the two above when pushing left, the three after it when
 * pushing right) is solid. Returns A = the push (dp $08). */
void kaw_push_limit(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->x); wr_dp(r, 0x0C, r->y);
  op_lda(r, rd_dp(r, 0x08));
  if (!f_z(r)) {
    bool left = f_n(r);
    jsl_keep(r, 0x0EE20F);
    for (int i = 0; i < 3; i++) {
      if (left) {
        if (i) { op_ldy(r, (uint16_t)(r->y - 1)); op_ldy(r, (uint16_t)(r->y - 1)); }
        op_lda(r, rd_abs(r, 0x0000, r->y));
      } else {
        op_lda(r, rd_abs(r, (uint16_t)(2 + 2 * i), r->y));
      }
      op_push16(r, 0xED00);                                  /* (jsr $ed30) */
      push_tile(r);
      r->s->cpu.s += 2;
    }
  }
  op_lda(r, rd_dp(r, 0x08));
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:D0EB (state handler, X = an object starting): its kind ($26) from
 * 0D:F5C4; its settings in $0A unpacked: bits 0-4 the speed ($14), bit 5
 * which handler (0E:D124, or 0E:D1F7 with it), bits 6-15 into $0A; no
 * animation, $12 = 1. Next object. */
void kaw_mover_start(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsl_keep(r, 0x0DF5C4);
  wr_f(r, r->x, OBJ_KIND, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_X)); op_and(r, 0x001F); wr_f(r, r->x, OBJ_VX, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_X)); op_and(r, 0x0020);
  op_lda(r, f_z(r) ? 0xD124 : 0xD1F7); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_GOAL_X));
  for (int i = 0; i < 6; i++) op_lsr(r);
  op_and(r, 0x03FF); wr_f(r, r->x, OBJ_GOAL_X, r->a);
  wr_f(r, r->x, OBJ_ANIM_STEP, 0); wr_f(r, r->x, OBJ_ANIM_PERIOD, 0);
  op_lda(r, 0x0001); wr_f(r, r->x, OBJ_STATE, r->a);
  next_object(r);
}

/* 0E:C8C7 (state handler, X = the special object after meeting, now the
 * leader): it walks left ($14:$16 = -1:$6E2B, no y speed; 0E:8D29 moves
 * it) until it reaches its stopping point ($0A); then handler 0E:C8FE,
 * timer 90, bit 5 of $10. Next object. */
void kaw_special_walk(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, DP_LEADER, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, 0x6E2B); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
  op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a);
  wr_f(r, r->x, OBJ_VY_FRAC, 0); wr_f(r, r->x, OBJ_VY, 0);
  jsr_keep(r, 0x8D29);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_cmp(r, rd_f(r, r->x, OBJ_GOAL_X));
  if (f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, 0xC8FE); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x005A); wr_f(r, r->x, OBJ_COUNTER, r->a);
  }
  next_object(r);
}

/* 0E:C8FE: it waits ($1E, with its effects, 0E:AFCD); then the level's
 * outcome (7F:6465) is its kind ($26). Next object. */
void kaw_special_done(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, DP_LEADER, r->x);
  jsr_keep(r, 0xAFCD);
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
    op_lda(r, rd_f(r, r->x, OBJ_KIND)); nat_w16(s, 0x7F6465, r->a);
  }
  next_object(r);
}

/* 0E:B257 (state handler): its timer ($1E) counts down; then it wanders
 * (handler 0E:AFFD, animation $12FA / $30 / 1 / 20, timer 100, collision
 * type 3). Next object. */
void kaw_settle(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0xAFFD); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x12FA); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0030); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    op_lda(r, 0x0014); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
    wr_f(r, r->x, OBJ_ANIM_TIME, 0);
    op_lda(r, 0x0064); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, 0x0003); wr_f(r, r->x, OBJ_COLLIDE, r->a);
  }
  next_object(r);
}

/* 0E:D4AC (state handler): unless 0E:A061 (offsets -10, -11 in dp $0C /
 * $0E) says no (-1), 16 pieces (0E:C857), a sound ($9E), and handler
 * 0E:9E04 with animation 0 / 1 / 15. Next object. */
void kaw_break_up(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0xFFF6); wr_dp(r, 0x0C, r->a);
  op_lda(r, 0xFFF5); wr_dp(r, 0x0E, r->a);
  jsr_keep(r, 0xA061);
  op_cmp(r, 0xFFFF);
  if (!f_z(r)) {
    op_lda(r, 0x000F); jsr_keep(r, 0xC857);
    op_lda(r, 0x009E); jsr_keep(r, 0xC005);
    op_lda(r, 0x0000); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0x9E04); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    op_lda(r, 0x000F); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
    wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  }
  next_object(r);
}

/* 0E:85A8 (jsr, X = a unit): its type's hit animation (7E:F2C8) / 2 / 25,
 * bit 11 of $0E, handler 0E:85D1 */
static void hit_anim(Regs *r) {
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF);
  op_push16(r, r->x); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF2C8, r->x));
  op_ldx(r, op_pull16(r));
  wr_f(r, r->x, OBJ_PARTS, r->a);
  wr_f(r, r->x, OBJ_DRAW, 0);
  op_lda(r, 0x0002); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0019); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, 0x85D1); wr_f(r, r->x, OBJ_HANDLER, r->a);
}
void kaw_hit_anim(Snes *s) { Regs rr = regs_enter(s), *r = &rr; hit_anim(r); regs_leave(r); nat_rts(s); }

/* 0E:9FD8 (an action, X = a unit): it dies: handler 0E:A013, bit 11 of
 * $0E, timer 120, its type's death animation (7E:F2A0) / $20 / $20 /
 * $280 */
static void die_anim(Regs *r) {
  op_lda(r, 0xA013); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0800); wr_f(r, r->x, OBJ_MOVE, r->a);
  op_lda(r, 0x0078); wr_f(r, r->x, OBJ_COUNTER, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF);
  op_push16(r, r->x); op_tax(r);
  op_lda(r, rd_long(r, 0x7EF2A0, r->x));
  op_ldx(r, op_pull16(r));
  wr_f(r, r->x, OBJ_PARTS, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
  op_lda(r, 0x0020); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, 0x0280); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
}
void kaw_die_anim(Snes *s) { Regs rr = regs_enter(s), *r = &rr; die_anim(r); regs_leave(r); nat_rts(s); }

/* 0E:A061 (jsr, X = an object): an object $12F8 at its position + dp $0C /
 * $0E; A = 0, or -1 when there was no free object. Keeps X. */
static void spawn_offset(Regs *r) {
  op_push16(r, r->x);
  op_lda(r, rd_f(r, r->x, OBJ_X)); op_clc(r); op_adc(r, rd_dp(r, 0x0C)); wr_dp(r, 0x08, r->a);
  op_lda(r, rd_f(r, r->x, OBJ_Y)); op_clc(r); op_adc(r, rd_dp(r, 0x0E)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, 0x12F8); jsr_keep(r, 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (f_z(r)) {
    op_lda(r, 0xFFFF);
    op_ldx(r, op_pull16(r));
    return;
  }
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
  op_ldx(r, op_pull16(r));
  op_lda(r, 0x0000);
}
void kaw_spawn_offset(Snes *s) { Regs rr = regs_enter(s), *r = &rr; spawn_offset(r); regs_leave(r); nat_rts(s); }

/* 0E:D2BB (state handler): counts $0C down; when it goes negative, the
 * animation $2409 (frames 1, every 5, frame 0), $32 = 0, and handler
 * 0E:D2E0. Next object. */
void kaw_count_to_d2e0(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_GOAL_Y) - 1);
  wr_f(r, r->x, OBJ_GOAL_Y, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0x2409); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
    op_lda(r, 0x0005); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
    wr_f(r, r->x, OBJ_ANIM_TIME, 0);
    op_lda(r, 0x0000); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0xD2E0); wr_f(r, r->x, OBJ_HANDLER, r->a);
  }
  next_object(r);
}

/* 0E:D2E0 (state handler): once the animation is over ($2E = 0), handler
 * 0E:A1F0, $38 = 20, $12 = 1, and VX = -$B716 (-0.7, fixed point $14:$16)
 * facing left, +$B716 facing right (bit 14 of $22; never seen in play).
 * Next object. */
void kaw_anim_to_a1f0(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (op_lda(r, rd_f(r, r->x, OBJ_PARTS)) == 0) {
    op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0014); wr_f(r, r->x, OBJ_COLLIDE, r->a);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_STATE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000);
    bool right = !f_z(r);
    op_lda(r, 0xB716); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
    op_lda(r, 0xFFFF); wr_f(r, r->x, OBJ_VX, r->a);
    if (right) {                                                /* D307: facing right: negated */
      op_lda(r, rd_f(r, r->x, OBJ_VX_FRAC)); op_eor(r, 0xFFFF); op_clc(r); op_adc(r, 0x0001); wr_f(r, r->x, OBJ_VX_FRAC, r->a);
      op_lda(r, rd_f(r, r->x, OBJ_VX)); op_eor(r, 0xFFFF); op_adc(r, 0x0000); wr_f(r, r->x, OBJ_VX, r->a);
    }
  }
  next_object(r);
}

/* 0E:D345 (state handler): waits for the animation ($2E = 0), then
 * handler 0E:A1F0 with $38 = $14. Next object. */
void kaw_anim_to_a1f0_short(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (op_lda(r, rd_f(r, r->x, OBJ_PARTS)) == 0) {
    op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0014); wr_f(r, r->x, OBJ_COLLIDE, r->a);
  }
  next_object(r);
}

/* 0E:E38A (state handler): counts $1E down; when it goes negative, a free
 * unit ($08 = 0) becomes the followed one ($FC), and it's handler 0E:A1F0
 * with $38 = 1, no animation. Next object. */
void kaw_count_to_a1f0(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    if (op_lda(r, rd_f(r, r->x, OBJ_TARGET)) == 0) wr_dp(r, 0xFC, r->x);
    op_lda(r, 0x0001); wr_f(r, r->x, OBJ_COLLIDE, r->a);
    op_lda(r, 0xA1F0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    wr_f(r, r->x, OBJ_PARTS, 0);
    wr_f(r, r->x, OBJ_DRAW, 0);
  }
  next_object(r);
}

/* 0E:93F4 (state handler, level 21): $26 = 5, $3A = 0, and the object's
 * speeds ($14, $18) copied from the object in 7E:0771. Next object. */
void kaw_copy_speed_0771(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x0005); wr_f(r, r->x, OBJ_KIND, r->a);
  wr_f(r, r->x, OBJ_STRENGTH, 0);
  op_push16(r, r->x);                                        /* phx */
  op_ldx(r, rd_abs(r, 0x0771, 0));
  wr_dp(r, 0x08, op_lda(r, rd_f(r, r->x, OBJ_VX)));
  wr_dp(r, 0x0A, op_lda(r, rd_f(r, r->x, OBJ_VY)));
  op_ldx(r, op_pull16(r));                                   /* plx */
  wr_f(r, r->x, OBJ_VX, op_lda(r, rd_dp(r, 0x08)));
  wr_f(r, r->x, OBJ_VY, op_lda(r, rd_dp(r, 0x0A)));
  next_object(r);
}

/* 0E:BBDD (state handler, level 26): a sound ($9C, 0E:C005), a burst
 * (0E:95F3) at 31, 31, three pieces (0E:8EDF), then handler 0E:8CBA. Next
 * object. */
void kaw_burst_to_8cba(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_push16(r, r->x);                                        /* phx */
  op_lda(r, 0x009C); jsr_keep(r, 0xC005);
  op_lda(r, 0x001F); wr_dp(r, 0x08, r->a); wr_dp(r, 0x0A, r->a);
  jsr_keep(r, 0x95F3);
  jsr_keep(r, 0x8EDF); jsr_keep(r, 0x8EDF); jsr_keep(r, 0x8EDF);
  op_ldx(r, op_pull16(r));                                   /* plx */
  op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);
  next_object(r);
}

/* ---- batch 5: small handlers and unit-type starts ---- */

/* an animation from 0: parts, drawing flags, step and period; handler */
static void anim_start(Regs *r, uint16_t parts, uint16_t draw, uint16_t handler, uint16_t step, uint16_t period) {
  op_lda(r, parts); wr_f(r, r->x, OBJ_PARTS, r->a);
  if (draw) { op_lda(r, draw); wr_f(r, r->x, OBJ_DRAW, r->a); } else wr_f(r, r->x, OBJ_DRAW, 0);
  op_lda(r, handler); wr_f(r, r->x, OBJ_HANDLER, r->a);
  op_lda(r, step); wr_f(r, r->x, OBJ_ANIM_STEP, r->a);
  op_lda(r, period); wr_f(r, r->x, OBJ_ANIM_PERIOD, r->a);
  wr_f(r, r->x, OBJ_ANIM_TIME, 0);
}

/* 0E:D32C / 0E:D41C (jsr, unit-type starts): knocked-over animations
 * ($23C2 step $20 period $C0; $2A4C step 3 period 10), handler 0E:9E04 */
void kaw_start_23c2(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  anim_start(r, 0x23C2, 0, 0x9E04, 0x0020, 0x00C0);
  regs_leave(r); nat_rts(s);
}
void kaw_start_2a4c(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  anim_start(r, 0x2A4C, 0, 0x9E04, 0x0003, 0x000A);
  regs_leave(r); nat_rts(s);
}

/* 0E:B2F0 (state handler): counts $1E down; past 0, animation $0E8B
 * (drawing $20) and handler 0E:B199. Next object. */
void kaw_count_to_b199(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t); nat_nz16(s, t);
  if (f_n(r)) {
    op_lda(r, 0x0E8B); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0xB199); wr_f(r, r->x, OBJ_HANDLER, r->a);
  }
  next_object(r);
}

/* 0E:B2CF (state handler): counts $1E down; when it goes negative,
 * handler 0E:B2E0, its animation from the start. Next object. */
void kaw_count_to_b2e0(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t);
  if (t & 0x8000) {
    op_lda(r, 0xB2E0); wr_f(r, r->x, OBJ_HANDLER, r->a);
    wr_f(r, r->x, OBJ_DRAW, 0);
  }
  next_object(r);
}

/* 0E:B2E0, 0E:9E04, 0E:DBCB (state handlers): when its animation ends ($2E = 0), the object
 * is freed (0E:8FF9, Y = DB $0114). Next object. */
void kaw_anim_then_free(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (op_lda(r, rd_f(r, r->x, OBJ_PARTS)) == 0) {
    r->y = rd_abs(r, 0x0114, 0);
    jsr_keep(r, 0x8FF9);
  }
  next_object(r);
}

/* 0E:A054, 0E:CA7D (state handlers): the same, with Y as it is. Next
 * object. */
void kaw_anim_then_free_y(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (op_lda(r, rd_f(r, r->x, OBJ_PARTS)) == 0) jsr_keep(r, 0x8FF9);
  next_object(r);
}

/* 0E:EBA9, EBBA, EBCB, EBDC (state handlers, menu buttons): 7F:6601 = the
 * next menu ($4E, $148, $380, $2CC) and 7F:6603 = $E8A4 (as 0E:806A sets
 * them for a level's end). Next object. */
static void set_menu(Snes *s, uint16_t menu) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, menu); nat_w16(s, 0x7F6601, r->a);
  op_lda(r, 0xE8A4); nat_w16(s, 0x7F6603, r->a);
  next_object(r);
}
void kaw_set_6601_2cc(Snes *s) { set_menu(s, 0x02CC); }
void kaw_set_menu_4e(Snes *s) { set_menu(s, 0x004E); }
void kaw_set_menu_148(Snes *s) { set_menu(s, 0x0148); }
void kaw_set_menu_380(Snes *s) { set_menu(s, 0x0380); }

/* 0E:EC23 (menu button): back to the main menu (7F:6601 = 0, 6603 = $E8A4),
 * sound command 4 to the sound CPU ($2140). Next object. */
void kaw_menu_back(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0x0000); nat_w16(s, 0x7F6601, r->a);
  op_lda(r, 0xE8A4); nat_w16(s, 0x7F6603, r->a);
  r->a = (uint16_t)((r->a & 0xFF00) | 0x04); nat_nz8(s, 0x04);   /* sep #$20 : lda #$04 */
  nat_w8(s, 0x002140, 0x04);
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  next_object(r);
}

/* 0E:EB93 (password screen button, X = it): flips its character's bit
 * (7F:641B + its $38). Next object. */
void kaw_password_flip(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_tax(r);
  uint32_t at = (0x7F641Bu + r->x) & 0xFFFFFF;
  uint8_t v = (uint8_t)(nat_r8(s, at) ^ 0x01);                /* sep #$20 : lda : eor #$01 : sta */
  nat_nz8(s, v); nat_w8(s, at, v);
  r->a = (uint16_t)((r->a & 0xFF00) | v);
  next_object(r);
}

/* 0E:EBED / EC08 (menu $148's buttons, X = it): its digit (7F:FF35 +
 * ($38 - 1) * 2) down to 1 / up to 6, then shown again (0E:ED74). Next
 * object. */
static void option_step(Snes *s, uint16_t limit, int d) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_lda(r, (uint16_t)(r->a - 1)); op_asl(r); op_tax(r);
  op_lda(r, rd_long(r, 0x7FFF35, r->x)); op_cmp(r, limit);
  if (!f_z(r)) {
    op_lda(r, (uint16_t)(r->a + d));
    nat_w16(s, (0x7FFF35u + r->x) & 0xFFFFFF, r->a);
    jsr_keep(r, 0xED74);
  }
  next_object(r);
}
void kaw_option_down(Snes *s) { option_step(s, 0x0001, -1); }
void kaw_option_up(Snes *s) { option_step(s, 0x0006, 1); }

/* 0E:ECF7 (password screen's OK): the 16 bits (7F:641B..) as '0' / '1'
 * looked up in the passwords at 0B:8000 (17 bytes each: the level, then 16
 * characters; a level 0 ends them); found: that level ($FE, 01:FE97) and
 * menu $356, else menu $366 and level $18 (the first). 7F:6603 = $E8A4.
 * Next object. */
void kaw_password_check(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  wr_dp(r, 0x08, 0);
  for (;;) {
    op_lda(r, rd_dp(r, 0x08)); op_tax(r);                     /* ECFB */
    op_lda(r, rd_long(r, 0x0B8000, r->x)); op_and(r, 0x00FF);
    if (f_z(r)) {                                             /* ED5A: none */
      op_lda(r, 0x0366); nat_w16(s, 0x7F6601, r->a);
      op_lda(r, 0x0018); wr_dp(r, DP_LEVEL, r->a);
      regs_leave(r); nat_exec_hooks(s, 0x0EED66);             /* (kaw-headless -l warps the level here) */
      jsl_keep(r, 0x01FE97);
      op_lda(r, 0xE8A4); nat_w16(s, 0x7F6603, r->a);
      next_object(r);
      return;
    }
    wr_dp(r, 0x0A, r->a);
    op_ldy(r, 0x0000);
    bool same = true;
    do {
      op_ldx(r, (uint16_t)(r->x + 1));                         /* ED0F */
      op_lda(r, rd_long(r, 0x0B8000, r->x)); op_and(r, 0x00FF);
      wr_dp(r, 0x59, r->x);
      op_ldx(r, r->y);
      wr_dp(r, 0x0C, r->a);
      op_lda(r, rd_long(r, 0x7F641B, r->x)); op_clc(r); op_adc(r, 0x0030); op_and(r, 0x00FF);
      op_cmp(r, rd_dp(r, 0x0C));
      if (!f_z(r)) { same = false; break; }
      op_ldx(r, rd_dp(r, 0x59));
      op_ldy(r, (uint16_t)(r->y + 1));
      op_cmp_v(r, r->y, 0x0010);
    } while (!f_z(r));
    if (same) break;
    op_lda(r, rd_dp(r, 0x08)); op_clc(r); op_adc(r, 0x0011); wr_dp(r, 0x08, r->a);   /* ED36 */
  }
  op_lda(r, rd_dp(r, 0x0A)); wr_dp(r, DP_LEVEL, r->a);         /* ED41: found */
  jsl_keep(r, 0x01FE97);
  op_lda(r, 0x0356); nat_w16(s, 0x7F6601, r->a);
  op_lda(r, 0xE8A4); nat_w16(s, 0x7F6603, r->a);
  next_object(r);
}

/* 0E:C39B, 0E:8ACE (jsr, X = an object): the camera in mode 3 (7F:646F)
 * on this object (7F:6475) goes to mode 4 for $3C frames (7F:6471) */
void kaw_camera_mode3_done(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, nat_r16(s, 0x7F646F)); op_cmp(r, 0x0003);
  if (f_z(r)) {
    op_lda(r, nat_r16(s, 0x7F6475)); wr_dp(r, 0x08, r->a);
    op_cmp_v(r, r->x, r->a);
    if (f_z(r)) {
      op_lda(r, 0x0004); nat_w16(s, 0x7F646F, r->a);
      op_lda(r, 0x003C); nat_w16(s, 0x7F6471, r->a);
    }
  }
  regs_leave(r);
  nat_rts(s);
}

/* 0E:9425 (state handler): near the special object (0E:94B1; never seen
 * in play), that one (dp $E4) gets handler 0E:C8FE, $26 = 2, $38 = 0, $1E
 * = $1E and flags, and this one animation $1BE7, $32 = $20, $1C = 0E:877D.
 * Next object. */
void kaw_wait_near_special(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0x94B1);
  if (!f_z(r)) {                                            /* 942D: near it (never seen in play) */
    op_ldx(r, rd_dp(r, 0xE4));                               /* the special object */
    op_lda(r, 0xC8FE); wr_f(r, r->x, OBJ_HANDLER, r->a);
    op_lda(r, 0x0002); wr_f(r, r->x, OBJ_KIND, r->a);
    op_lda(r, 0x0000); wr_f(r, r->x, OBJ_COLLIDE, r->a);
    op_lda(r, 0x001E); wr_f(r, r->x, OBJ_COUNTER, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_STATE)); op_ora(r, 0x2000); wr_f(r, r->x, OBJ_STATE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_ora(r, 0x0020); wr_f(r, r->x, OBJ_TILE, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_MOVE)); op_ora(r, 0x0802); wr_f(r, r->x, OBJ_MOVE, r->a);
    op_ldx(r, rd_dp(r, 0x59));                               /* this one */
    op_lda(r, 0x1BE7); wr_f(r, r->x, OBJ_PARTS, r->a);
    op_lda(r, 0x0020); wr_f(r, r->x, OBJ_DRAW, r->a);
    op_lda(r, 0x877D); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  }
  next_object(r);
}

/* 0E:C66D (state handler): while its $1E is 0, next object. Otherwise
 * (never seen in play): when no sound is waiting (7F:65FF) and its $12 is
 * 0, $12 = 1 and the next sound of the list 0B:D9E0 (index 7F:65FD, back
 * to the start at a 0) is played (0E:C005), 7F:65FF = $0F; then $2A and
 * $1E count down, and at 0: animation $1BDB, $32 = $30, $12 = 0. */
void kaw_wait_1e(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  if (op_lda(r, rd_f(r, r->x, OBJ_COUNTER))) {                      /* C674 */
    op_lda(r, nat_r16(s, 0x7F65FF));
    if (f_z(r)) op_lda(r, rd_f(r, r->x, OBJ_STATE));
    if (f_z(r)) {
      op_lda(r, 0x0001); wr_f(r, r->x, OBJ_STATE, r->a);
      for (;;) {                                             /* C683 */
        op_lda(r, nat_r16(s, 0x7F65FD)); op_tax(r);
        op_inc(r); nat_w16(s, 0x7F65FD, r->a);
        op_lda(r, rd_long(r, 0x0BD9E0, r->x)); op_and(r, 0x00FF);
        if (!f_z(r)) break;
        op_lda(r, 0x0000); nat_w16(s, 0x7F65FD, r->a);        /* C6A4 */
      }
      op_ldx(r, rd_dp(r, 0x59));
      jsr_keep(r, 0xC005);
      op_lda(r, 0x000F); nat_w16(s, 0x7F65FF, r->a);
    }
    uint16_t v = (uint16_t)(rd_f(r, r->x, OBJ_ANIM_STEP) - 1); wr_f(r, r->x, OBJ_ANIM_STEP, v);   /* C6AD */
    v = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1); wr_f(r, r->x, OBJ_COUNTER, v); nat_nz16(s, v);
    if (!v) {
      op_lda(r, 0x1BDB); wr_f(r, r->x, OBJ_PARTS, r->a);
      op_lda(r, 0x0030); wr_f(r, r->x, OBJ_DRAW, r->a);
      wr_f(r, r->x, OBJ_STATE, 0);
    }
  }
  next_object(r);
}

/* 0E:8CBA (state handler): the object is freed (0E:8FF9, Y = DB $0114).
 * Next object. */
void kaw_free_now(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  r->y = rd_abs(r, 0x0114, 0);
  jsr_keep(r, 0x8FF9);
  next_object(r);
}

/* 0E:EB89 (state handler): 7F:6603 = $E973. Next object. */
void kaw_set_6603_e973(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, 0xE973); nat_w16(s, 0x7F6603, r->a);
  next_object(r);
}

/* 0E:A08D (state handler): counts $1E down, moving near at random
 * (0E:A09D) while it lasts; when it goes negative, the object is freed
 * (0E:8FF9). Next object. */
void kaw_wander_then_free(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_COUNTER) - 1);
  wr_f(r, r->x, OBJ_COUNTER, t);
  nat_nz16(s, t);                                            /* (flags of the dec) */
  jsr_keep(r, (t & 0x8000) ? 0x8FF9 : 0xA09D);
  next_object(r);
}

/* 0E:B0A9 (jsr, a pair: dp $79 / $7B): unless $79's handler is 0E:B070,
 * 0E:C24A first; with dp $7D set, $7B killed (0E:9D32); else 0E:B0C4:
 * $7B's $36 less $79's $3A while it stays above 0; at or below 0 (never
 * seen in play) $7B is killed (0E:9D32) and, unless it's the king (type
 * 6), gets handler 0E:B0FB, $38 = 0, $08 = $79, $0A = 0 */
static void pair_b0c4(Regs *r) {
  op_ldx(r, rd_dp(r, 0x79));
  op_lda(r, rd_f(r, r->x, OBJ_STRENGTH)); wr_dp(r, 0x0A, r->a);
  op_ldx(r, rd_dp(r, 0x7B));
  op_lda(r, rd_f(r, r->x, OBJ_HEALTH)); op_sec(r); op_sbc(r, rd_dp(r, 0x0A));
  if (f_z(r) || f_n(r)) {                                   /* B0DA: used up (never seen in play) */
    op_lda(r, rd_f(r, r->x, OBJ_UNIT)); op_and(r, 0x00FF); op_cmp(r, 0x0006);
    if (f_z(r)) { jsr_keep(r, 0x9D32); regs_leave(r); nat_rts(r->s); return; }   /* (B0F7) killed */
    op_push16(r, r->x); jsr_keep(r, 0x9D32); op_ldx(r, op_pull16(r));   /* phx ; killed ; plx */
    op_lda(r, 0xB0FB); wr_f(r, r->x, OBJ_HANDLER, r->a);
    wr_f(r, r->x, OBJ_COLLIDE, 0);
    op_lda(r, rd_dp(r, 0x79)); wr_f(r, r->x, OBJ_TARGET, r->a);
    wr_f(r, r->x, OBJ_GOAL_X, 0);
    regs_leave(r); nat_rts(r->s); return;
  }
  wr_f(r, r->x, OBJ_HEALTH, r->a);
  regs_leave(r); nat_rts(r->s);
}
void kaw_pair_b0c4(Snes *s) { Regs rr = regs_enter(s); pair_b0c4(&rr); }

/* 0E:B0FB (state handler, X = an object pair_b0c4 killed, $08 = the one
 * that did it): for $3C frames ($0A counts) it's held at that one's x plus
 * an offset by its frame ($0A & $1E) from 03:F8AE (facing right) / 03:F8CE
 * (left); then, or once the other's $0A is $FFFF, handler 0E:8CBA and
 * sound $0A */
void kaw_held_object(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  wr_dp(r, 0x59, r->x);
  uint16_t t = (uint16_t)(rd_f(r, r->x, OBJ_GOAL_X) + 1);
  wr_f(r, r->x, OBJ_GOAL_X, t);
  op_lda(r, t); op_cmp(r, 0x003C);
  if (!f_z(r)) {
    op_lda(r, rd_f(r, r->x, OBJ_TARGET)); op_tax(r);
    op_lda(r, rd_f(r, r->x, OBJ_X)); wr_dp(r, 0x0E, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_ATTR)); op_and(r, 0x4000); wr_dp(r, 0x08, r->a);
    op_lda(r, rd_f(r, r->x, OBJ_GOAL_X));
    op_ldx(r, rd_dp(r, 0x59));
    op_cmp(r, 0xFFFF);
    if (!f_z(r)) {
      wr_dp(r, 0x0A, r->a);
      uint32_t tab = rd_dp(r, 0x08) ? 0x03F8CE : 0x03F8AE;
      op_lda(r, rd_dp(r, 0x08));
      op_lda(r, rd_dp(r, 0x0A)); op_and(r, 0x001E); op_tax(r);
      op_lda(r, nat_r16(s, tab + r->x)); wr_dp(r, 0x0C, r->a);
      op_ldx(r, rd_dp(r, 0x59));
      op_lda(r, rd_dp(r, 0x0E)); op_clc(r); op_adc(r, rd_dp(r, 0x0C));
      wr_f(r, r->x, OBJ_X, r->a);
      next_object(r);
      return;
    }
  }
  op_lda(r, 0x8CBA); wr_f(r, r->x, OBJ_HANDLER, r->a);              /* B14C */
  op_lda(r, 0x000A); jsr_keep(r, 0xC005);
  next_object(r);
}
void kaw_pair_b0a9(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, rd_dp(r, 0x79));
  op_lda(r, rd_f(r, r->x, OBJ_HANDLER)); op_cmp(r, 0xB070);
  if (!f_z(r)) jsr_keep(r, 0xC24A);
  op_ldx(r, rd_dp(r, 0x79));
  if (op_lda(r, rd_dp(r, 0x7D)) == 0) { pair_b0c4(r); return; }
  op_ldx(r, rd_dp(r, 0x7B));
  jsr_keep(r, 0x9D32);
  regs_leave(r); nat_rts(s);
}
