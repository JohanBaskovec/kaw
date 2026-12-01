/*
 * The input script engine (bank 0E): scripted play for the attract demo and
 * the tutorials. 7F:6575 is the position in the script (bank 0A, from
 * $E7B8), 7F:6577 / 6579 the state of the current step, 7F:657D / 657F a
 * stack of return positions. Opcode handlers are entered by a jump with X =
 * the script position and end with rts (natives of their own, written with
 * the register mirror so registers and flags match the original's).
 */
#include "kaw_util.h"

#define POS 0x7F6575

static uint16_t operand(Regs *r, uint16_t off) { return rd_long(r, 0x0AE7B8 + off, r->x); }

/* 0E:E5F2: the script position + A (clc ; adc ; sta) */
static void advance(Regs *r) {
  op_clc(r); op_adc(r, nat_r16(r->s, POS));
  nat_w16(r->s, POS, r->a);
}
static void advance_by(Regs *r, uint16_t n) { op_lda(r, n); advance(r); }

#define RTS_NATIVE(name, body) \
  void name(Snes *s) { Regs rr = regs_enter(s), *r = &rr; body; regs_leave(r); nat_rts(s); }

RTS_NATIVE(kaw_script_advance, advance(r))

/* 0E:E5FC: pick the unit the operand names (04:BF55; dp $45, -1 = none)
 * as the leader; next step (+4) */
static void op_pick(Regs *r) {
  op_lda(r, operand(r, 0));
  jsl_keep(r, 0x04BF55);
  op_lda(r, rd_dp(r, 0x45)); op_cmp(r, 0xFFFF);
  if (!f_z(r)) wr_dp(r, DP_LEADER, r->a);
  advance_by(r, 4);
}
RTS_NATIVE(kaw_script_pick, op_pick(r))

/* 0E:E614: wait the operand's frames (7F:6579, state 1); next step (+4) */
static void op_wait(Regs *r) {
  op_lda(r, operand(r, 0)); nat_w16(r->s, 0x7F6579, r->a);
  op_lda(r, 0x0001); nat_w16(r->s, 0x7F6577, r->a);
  advance_by(r, 4);
}
RTS_NATIVE(kaw_script_wait, op_wait(r))

/* 0E:E649 / 0E:E651: state 2 / 3 */
RTS_NATIVE(kaw_script_state2, op_lda(r, 0x0002); nat_w16(r->s, 0x7F6577, r->a))
RTS_NATIVE(kaw_script_state3, op_lda(r, 0x0003); nat_w16(r->s, 0x7F6577, r->a))

/* 0E:E666: 04:BFDD on the leader; next step (+2) */
static void op_leader(Regs *r) {
  op_ldx(r, rd_dp(r, DP_LEADER));
  jsl_keep(r, 0x04BFDD);
  advance_by(r, 2);
}
RTS_NATIVE(kaw_script_leader, op_leader(r))

/* 0E:E710: 0E:EAB9, then the text 0E:E839; next step (+10) */
static void op_text(Regs *r) {
  jsr_keep(r, 0xEAB9);
  jsl_keep(r, 0x0EE839);
  advance_by(r, 10);
}
RTS_NATIVE(kaw_script_text, op_text(r))

/* 0E:E75B: jsr $e75f ; rtl */
void kaw_clear_text_long(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xE75F);
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:E777: the VBlank handler's second half (dp $02): $80DB becomes $8074,
 * and then the next step (+2) */
static void op_vblank(Regs *r) {
  op_lda(r, rd_dp(r, 0x02)); op_cmp(r, 0x80DB);
  if (!f_z(r)) return;
  op_lda(r, 0x8074); wr_dp(r, 0x02, r->a);
  advance_by(r, 2);
}
RTS_NATIVE(kaw_script_vblank, op_vblank(r))

/* 0E:E78A / 0E:E7A8: the value at the operand's long address (dp $08 /
 * $0A) one up while below 15 / one down while above 0; once there, the
 * next step (+6) */
static uint32_t long_ptr(Regs *r) {
  op_lda(r, operand(r, 0)); wr_dp(r, 0x08, r->a);
  op_lda(r, operand(r, 2)); wr_dp(r, 0x0A, r->a);
  return ((uint32_t)(rd_dp(r, 0x0A) & 0xFF) << 16) | rd_dp(r, 0x08);
}
static void op_up(Regs *r) {
  uint32_t p = long_ptr(r);
  op_lda(r, nat_r16(r->s, p)); op_cmp(r, 0x000F);
  if (f_z(r)) { advance_by(r, 6); return; }
  op_lda(r, (uint16_t)(r->a + 1)); nat_w16(r->s, p, r->a);
}
static void op_down(Regs *r) {
  uint32_t p = long_ptr(r);
  op_lda(r, nat_r16(r->s, p));
  if (f_z(r)) { advance_by(r, 6); return; }
  op_lda(r, (uint16_t)(r->a - 1)); nat_w16(r->s, p, r->a);
}
RTS_NATIVE(kaw_script_up, op_up(r))
RTS_NATIVE(kaw_script_down, op_down(r))

/* 0E:E7C3: call: the position after this step (+4) onto the return stack
 * (7F:657F, index 7F:657D), then go to the operand. php / plp. */
static void op_call(Regs *r) {
  uint8_t p0 = r->s->cpu.p;
  r->s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, operand(r, 0)); wr_dp(r, 0x0A, r->a);
  op_lda(r, nat_r16(r->s, POS)); op_clc(r); op_adc(r, 0x0004); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(r->s, 0x7F657D)); op_tax(r);
  op_lda(r, rd_dp(r, 0x08)); nat_w16(r->s, (0x7F657F + r->x) & 0xFFFFFF, r->a);
  op_txa(r); op_lda(r, (uint16_t)(r->a + 1)); op_lda(r, (uint16_t)(r->a + 1));
  nat_w16(r->s, 0x7F657D, r->a);
  op_lda(r, rd_dp(r, 0x0A)); nat_w16(r->s, POS, r->a);
  r->s->cpu.p = p0;
}
RTS_NATIVE(kaw_script_call, op_call(r))

/* 0E:E7F0: return: the position from the return stack. php / plp. */
static void op_return(Regs *r) {
  uint8_t p0 = r->s->cpu.p;
  r->s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, nat_r16(r->s, 0x7F657D)); op_lda(r, (uint16_t)(r->a - 1)); op_lda(r, (uint16_t)(r->a - 1));
  nat_w16(r->s, 0x7F657D, r->a);
  op_tax(r);
  op_lda(r, nat_r16(r->s, (0x7F657F + r->x) & 0xFFFFFF)); nat_w16(r->s, POS, r->a);
  r->s->cpu.p = p0;
}
RTS_NATIVE(kaw_script_return, op_return(r))

/* ---- the menu engine's script (bank 01 from $F972; position 7F:6575 as
 * above; the loop at 0E:EA9C dispatches each opcode, which jumps back) ---- */

/* 0E:EAB9 / 0E:EAD2: four operands into dp $08, $0A, $0C, $0E (the input
 * script's, bank 0A from $E7BA / the menu script's, bank 01 from $F974) */
static void operands(Regs *r, uint32_t base) {
  for (int i = 0; i < 4; i++) { op_lda(r, rd_long(r, base + 2 * i, r->x)); wr_dp(r, (uint16_t)(0x08 + 2 * i), r->a); }
}
RTS_NATIVE(kaw_script_operands, operands(r, 0x0AE7B8))
RTS_NATIVE(kaw_menu_operands, operands(r, 0x01F974))

static void menu_loop(Regs *r) { regs_leave(r); jump_to(r->s, 0x0EEA9C); }

/* 0E:EAEB: text (0E:E839) with the operands; next (+10) */
void kaw_menu_text(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xEAD2);
  jsl_keep(r, 0x0EE839);
  advance_by(r, 10);
  menu_loop(r);
}

/* 0E:EAFB: a button (object template $1238) at the operands' position
 * (dp $08 / $0A; the first one remembered in 7F:65F1 / 65F3, 7F:65F5 set),
 * $10 = dp $0C (its bits 10-12 also into $22), action ($38) and kind ($0A)
 * from the next two words; kind 3: $26 = $20, then (kinds 1 and 3) $0C =
 * 1 - the option's value (7F:641B[action], a byte), and with it $10 + 2;
 * $1C = dp $0E; next (+14) */
void kaw_menu_button(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xEAD2);
  op_lda(r, rd_long(r, 0x01F97C, r->x)); wr_dp(r, 0x2B, r->a);
  op_lda(r, rd_long(r, 0x01F97E, r->x)); wr_dp(r, 0x2F, r->a);
  op_lda(r, nat_r16(s, 0x7F65F5));
  if (f_z(r)) {
    op_lda(r, rd_dp(r, 0x08)); nat_w16(s, 0x7F65F1, r->a);
    op_lda(r, rd_dp(r, 0x0A)); nat_w16(s, 0x7F65F3, r->a);
    op_lda(r, 0x0001); nat_w16(s, 0x7F65F5, r->a);
  }
  op_ldx(r, 0x1238);
  jsr_keep(r, 0xBD56);
  wr_f(r, r->x, 0x12, 0);
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, 0x00, r->a);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, 0x04, r->a);
  op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, 0x10, r->a);
  op_lda(r, rd_dp(r, 0x0C)); op_and(r, 0x1C00);
  if (!f_z(r)) wr_f(r, r->x, 0x22, r->a);
  op_lda(r, rd_dp(r, 0x2B)); wr_f(r, r->x, 0x38, r->a);
  op_lda(r, rd_dp(r, 0x2F)); wr_f(r, r->x, 0x0A, r->a);
  wr_f(r, r->x, 0x0C, 0);
  op_lda(r, rd_dp(r, 0x2F)); op_cmp(r, 0x0003);
  bool value = f_z(r);
  if (value) { op_lda(r, 0x0020); wr_f(r, r->x, 0x26, r->a); }
  else { op_cmp(r, 0x0001); value = f_z(r); }
  if (value) {
    op_push16(r, r->x);
    op_lda(r, rd_f(r, r->x, 0x38)); op_tax(r);
    op_lda(r, rd_long(r, 0x7F641B, r->x)); op_and(r, 0x00FF);
    op_ldx(r, op_pull16(r));
    op_eor(r, 0x0001); wr_f(r, r->x, 0x0C, r->a);
    if (!f_z(r)) {
      op_lda(r, rd_f(r, r->x, 0x10)); op_clc(r); op_adc(r, 0x0002); wr_f(r, r->x, 0x10, r->a);
    }
  }
  op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, 0x1C, r->a);
  wr_f(r, r->x, 0x2E, 0);
  wr_f(r, r->x, 0x32, 0);
  advance_by(r, 14);
  menu_loop(r);
}

/* ---- text ---- */

/* 0E:E889: the text buffer offset of column dp $08, row $0A (32 a row,
 * words) into dp $2B */
static void text_pos(Regs *r) {
  op_lda(r, rd_dp(r, 0x0A));
  for (int i = 0; i < 5; i++) op_asl(r);
  op_clc(r); op_adc(r, rd_dp(r, 0x08)); op_asl(r);
  wr_dp(r, 0x2B, r->a);
}

/* 0E:E839 (jsl): write the text at the long address dp $0C (bank in $0E)
 * into the text buffer (7E:F368) from column dp $08, row $0A: each byte a
 * character (tile from 00:91C1, ored with the attribute 7F:6469); 1 = a
 * new attribute (the next word), $0D = the next row, 0 = the end. */
void kaw_text(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  text_pos(r);
  op_ldy(r, 0x0000);
  for (;;) {
    uint32_t p = ((uint32_t)(rd_dp(r, 0x0E) & 0xFF) << 16) | rd_dp(r, 0x0C);
    op_lda(r, nat_r16(s, (p + r->y) & 0xFFFFFF)); op_and(r, 0x00FF);
    op_cmp(r, 0x0001);
    if (f_z(r)) {                                            /* E87A */
      op_ldy(r, (uint16_t)(r->y + 1));
      op_lda(r, nat_r16(s, (p + r->y) & 0xFFFFFF));
      nat_w16(s, 0x7F6469, r->a);
      op_ldy(r, (uint16_t)(r->y + 1)); op_ldy(r, (uint16_t)(r->y + 1));
      continue;
    }
    op_cmp(r, 0x0000);
    if (f_z(r)) break;
    op_cmp(r, 0x000D);
    if (f_z(r)) {                                            /* E86F */
      wr_dp(r, 0x08, 0);
      op_inc_dp(r, 0x0A);
    } else {
      op_tax(r);
      op_lda(r, rd_long(r, 0x0091C1, r->x)); op_and(r, 0x00FF);
      op_ldx(r, rd_dp(r, 0x2B));
      op_ora(r, nat_r16(s, 0x7F6469));
      nat_w16(s, (0x7EF368 + r->x) & 0xFFFFFF, r->a);
      op_inc_dp(r, 0x08);
    }
    text_pos(r);
    op_ldy(r, (uint16_t)(r->y + 1));
  }
  regs_leave(r);
  nat_rtl(s);
}
