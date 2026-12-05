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

/* 0E:E62A: the same wait in state 10 ($0A); next step (+4) */
static void op_wait10(Regs *r) {
  op_lda(r, operand(r, 0)); nat_w16(r->s, 0x7F6579, r->a);
  op_lda(r, 0x000A); nat_w16(r->s, 0x7F6577, r->a);
  advance_by(r, 4);
}
RTS_NATIVE(kaw_script_wait10, op_wait10(r))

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

/* 0E:E659: 04:BFD9 on the leader; next step (+2) */
static void op_leader_c034(Regs *r) {
  op_ldx(r, rd_dp(r, DP_LEADER));
  jsl_keep(r, 0x04BFD9);
  advance_by(r, 2);
}
RTS_NATIVE(kaw_script_leader_c034, op_leader_c034(r))

/* 0E:E6CF: the tent's spot (dp $E6 / $E8), the box (DB $011A) and dp $DA
 * from the operands, then the leader sends out that type's units (04:C658,
 * dp $21 = 7 meanwhile, then 0); next step (+10) */
static void op_send(Regs *r) {
  op_lda(r, 0x0007); wr_dp(r, 0x21, r->a);
  op_lda(r, operand(r, 0)); wr_dp(r, 0xE6, r->a);
  op_lda(r, operand(r, 2)); wr_dp(r, 0xE8, r->a);
  op_lda(r, operand(r, 4)); wr_abs(r, 0x011A, 0, r->a);
  op_lda(r, operand(r, 6)); wr_dp(r, 0xDA, r->a);
  wr_dp(r, 0x21, 0);
  op_ldx(r, rd_dp(r, DP_LEADER));
  jsl_keep(r, 0x04C658);
  advance_by(r, 10);
}
RTS_NATIVE(kaw_script_send, op_send(r))

/* 0E:E6FC: the box (DB $011A) from the operand, run as the leader's action
 * (0E:9302: it can wait for frames, so the jsl is handed over, its return
 * pushed); then 0E:E709: next step (+4) */
void kaw_script_box(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, operand(r, 0)); wr_abs(r, 0x011A, 0, r->a);
  op_ldx(r, rd_dp(r, DP_LEADER));
  regs_leave(r);
  nat_push8(s, 0x0E); nat_push8(s, 0xE7); nat_push8(s, 0x08);   /* (jsl $0e9302 at E705) */
  jump_to(s, 0x0E9302);
}
RTS_NATIVE(kaw_script_box_end, advance_by(r, 4))

/* 0E:E710: 0E:EAB9, then the text 0E:E839; next step (+10) */
static void op_text(Regs *r) {
  jsr_keep(r, 0xEAB9);
  jsl_keep(r, 0x0EE839);
  advance_by(r, 10);
}
RTS_NATIVE(kaw_script_text, op_text(r))

/* 0D:F229 (jsl): the tile buffer's offset (7E:2000) for column dp $08,
 * row $0A: (row * 256 + column) * 2, flags from the last asl */
static void text_cell(Regs *r) {
  op_lda(r, rd_dp(r, 0x0A));
  for (int i = 0; i < 8; i++) op_asl(r);
  op_clc(r); op_adc(r, rd_dp(r, 0x08)); op_asl(r);
}
static void iny(Regs *r) { r->y = (uint16_t)(r->y + 1); nat_nz16(r->s, r->y); }

/* 0D:F1E8 (jsl): the text at [$0C] into the tile buffer (7E:2000) from
 * column dp $08, row $0A: a byte each, 0 the end; 1 takes the next word
 * as the attribute (7F:6469); a character's tile is 00:91C1 + it, | the
 * attribute. The credits' text (the ending's script, 0E:E71E). */
static void credits_text(Regs *r) {
  text_cell(r); wr_dp(r, 0x2B, r->a);
  op_ldy(r, 0);
  for (;;) {
    uint32_t text = rd_dp(r, 0x0C) | ((uint32_t)nat_r8(r->s, (uint16_t)(r->d + 0x0E)) << 16);
    op_lda(r, nat_r16(r->s, (text + r->y) & 0xFFFFFF)); op_and(r, 0x00FF);   /* lda [$0c],y */
    op_cmp(r, 0x0001);
    if (f_z(r)) {                                              /* F21E */
      iny(r);
      op_lda(r, nat_r16(r->s, (text + r->y) & 0xFFFFFF));
      nat_w16(r->s, 0x7F6469, r->a);
      iny(r); iny(r);
      continue;
    }
    op_cmp(r, 0x0000);
    if (f_z(r)) return;                                        /* F21D: rtl */
    op_tax(r); op_lda(r, rd_long(r, 0x0091C1, r->x)); op_and(r, 0x00FF);
    op_ldx(r, rd_dp(r, 0x2B));
    op_ora(r, nat_r16(r->s, 0x7F6469));
    nat_w16(r->s, (0x7E2000 + r->x) & 0xFFFFFF, r->a);
    op_inc_dp(r, 0x08);
    text_cell(r); wr_dp(r, 0x2B, r->a);
    iny(r);
  }
}
void kaw_credits_text(Snes *s) { Regs rr = regs_enter(s), *r = &rr; credits_text(r); regs_leave(r); nat_rtl(s); }
void kaw_text_cell(Snes *s) { Regs rr = regs_enter(s), *r = &rr; text_cell(r); regs_leave(r); nat_rtl(s); }

/* 0E:E71E: 0E:EAB9, then the credits' text (0D:F1E8); next step (+10) */
static void op_credits_text(Regs *r) {
  jsr_keep(r, 0xEAB9);
  credits_text(r);
  advance_by(r, 10);
}
RTS_NATIVE(kaw_script_credits_text, op_credits_text(r))

/* 0E:E673 / 0E:E677: a new object from the template the operand names
 * (0E:BD56; its speeds $14-$1A cleared) or a unit of the type it names
 * (0E:B7E5; dp $0E = 1), at the operands' x and y, with its $0A and $0C
 * from the next two (none free: nothing); next step (+12). The ending's
 * parade. */
static void op_spawn(Regs *r, bool unit) {
  if (unit) { op_lda(r, 0x0001); wr_dp(r, 0x0E, r->a); }
  else wr_dp(r, 0x0E, 0);
  op_lda(r, operand(r, 0)); op_tay(r);
  op_lda(r, operand(r, 2)); wr_dp(r, 0x2B, r->a);
  op_lda(r, operand(r, 4)); wr_dp(r, 0x2F, r->a);
  op_lda(r, operand(r, 6)); wr_dp(r, 0x0A, r->a);
  op_lda(r, operand(r, 8)); wr_dp(r, 0x0C, r->a);
  r->x = r->y; nat_nz16(r->s, r->x);                         /* tyx */
  op_lda(r, rd_dp(r, 0x0E));
  jsr_keep(r, unit ? 0xB7E5 : 0xBD56);
  op_cmp_v(r, r->x, 0xFFFF);
  if (!f_z(r)) {
    if (!unit) for (uint16_t f = 0x14; f <= 0x1A; f += 2) wr_f(r, r->x, f, 0);
    op_lda(r, rd_dp(r, 0x2B)); wr_f(r, r->x, OBJ_X, r->a);
    op_lda(r, rd_dp(r, 0x2F)); wr_f(r, r->x, OBJ_Y, r->a);
    op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_GOAL_X, r->a);
    op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
  }
  advance_by(r, 12);
}
RTS_NATIVE(kaw_script_spawn_object, op_spawn(r, false))
RTS_NATIVE(kaw_script_spawn_unit, op_spawn(r, true))

/* 0E:E75B and 0E:EF96: jsr $e75f ; rtl */
void kaw_clear_text_long(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xE75F);
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:EF5C (jsl): a new object from template $11B8 (0E:BD56), its address
 * (or $FFFF) in 7F:65F7. Charges the original's own time (menu setup). */
void kaw_new_11b8(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_ldx(r, 0x11B8);
  jsr_keep(r, 0xBD56);
  op_lda(r, r->x);
  nat_w16(s, 0x7F65F7, r->a);
  regs_leave(r);
  nat_charge(s, 176);
  nat_rtl(s);
}

/* 0E:EF9A (jsl): jsr $ea8d ; rtl (a menu script started at 7F:6601).
 * Charges the jsr and rtl's time (it runs in level loads). */
void kaw_menu_script_long(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  jsr_keep(r, 0xEA8D);
  regs_leave(r);
  nat_charge(s, 90);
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

/* 0E:EA9C (jsr): the menu script's loop: the opcode at 01:F972 + the
 * position; 0 ends it (rts), else its handler (01:F622, 2 bytes an opcode
 * from 1) entered with X = the position (jmp ($0008)); the handlers jump
 * back here. Charges the original's time (master cycles). */
void kaw_menu_loop(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, nat_r16(s, 0x7F6575)); op_tax(r);
  op_lda(r, rd_long(r, 0x01F972, r->x));
  if (f_z(r)) { nat_charge(s, 174); regs_leave(r); nat_rts(s); return; }
  op_lda(r, (uint16_t)(r->a - 1));
  op_asl(r); op_tax(r);
  op_lda(r, rd_long(r, 0x01F622, r->x)); wr_dp(r, 0x08, r->a);
  uint16_t to = r->a;
  op_lda(r, nat_r16(s, 0x7F6575)); op_tax(r);
  nat_charge(s, 350);
  regs_leave(r);
  s->cpu.pc = to;
}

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
  wr_f(r, r->x, OBJ_STATE, 0);
  op_lda(r, rd_dp(r, 0x08)); wr_f(r, r->x, OBJ_X, r->a);
  op_lda(r, rd_dp(r, 0x0A)); wr_f(r, r->x, OBJ_Y, r->a);
  op_lda(r, rd_dp(r, 0x0C)); wr_f(r, r->x, OBJ_TILE, r->a);
  op_lda(r, rd_dp(r, 0x0C)); op_and(r, 0x1C00);
  if (!f_z(r)) wr_f(r, r->x, OBJ_ATTR, r->a);
  op_lda(r, rd_dp(r, 0x2B)); wr_f(r, r->x, OBJ_COLLIDE, r->a);
  op_lda(r, rd_dp(r, 0x2F)); wr_f(r, r->x, OBJ_GOAL_X, r->a);
  wr_f(r, r->x, OBJ_GOAL_Y, 0);
  op_lda(r, rd_dp(r, 0x2F)); op_cmp(r, 0x0003);
  bool value = f_z(r);
  if (value) { op_lda(r, 0x0020); wr_f(r, r->x, OBJ_KIND, r->a); }
  else { op_cmp(r, 0x0001); value = f_z(r); }
  if (value) {
    op_push16(r, r->x);
    op_lda(r, rd_f(r, r->x, OBJ_COLLIDE)); op_tax(r);
    op_lda(r, rd_long(r, 0x7F641B, r->x)); op_and(r, 0x00FF);
    op_ldx(r, op_pull16(r));
    op_eor(r, 0x0001); wr_f(r, r->x, OBJ_GOAL_Y, r->a);
    if (!f_z(r)) {
      op_lda(r, rd_f(r, r->x, OBJ_TILE)); op_clc(r); op_adc(r, 0x0002); wr_f(r, r->x, OBJ_TILE, r->a);
    }
  }
  op_lda(r, rd_dp(r, 0x0E)); wr_f(r, r->x, OBJ_HANDLER2, r->a);
  wr_f(r, r->x, OBJ_PARTS, 0);
  wr_f(r, r->x, OBJ_DRAW, 0);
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

/* ---- the score tally (the input script's opcodes $10, $11, $16 and the
 * routines its scripts call; 7F:6567 the points to add, 7F:6569 the total,
 * 7F:656B the number shown, counting to 7F:656D; 7F:656F / 6571 the box's
 * column and row) ---- */

#define SCORE_ADD 0x7F6567
#define SCORE_TOTAL 0x7F6569
#define SCORE_SHOWN 0x7F656B
#define SCORE_TARGET 0x7F656D
#define BOX_COL 0x7F656F
#define BOX_ROW 0x7F6571

/* 0E:BFDC (jsr, 8-bit A): a command to the sound CPU: port 2 = Y, port 1 =
 * X, or X + 1 every other call (00:0010 bit 0 toggles), so the same command
 * twice in a row reads as a new one. B (A's high byte) is kept. (effects.c
 * has its own copy for the sound effects.) */
static void sound_cmd(Regs *r) {
  Snes *s = r->s;
  uint8_t t = (uint8_t)(nat_r8(s, 0x000010) ^ 0x01);
  nat_w8(s, 0x000010, t);
  nat_w8(s, 0x002142, (uint8_t)r->y);
  uint8_t v = (uint8_t)((uint8_t)r->x + (t & 1));
  nat_w8(s, 0x002141, v);
  r->a = (uint16_t)((r->a & 0xFF00) | v);
  nat_setp(s, FLAG_Z, v == 0); nat_setp(s, FLAG_N, v & 0x80);
}

/* 0E:EEED (jsl): one step of the count: the shown number moves 1/32 of the
 * way (+1) to the target and is drawn (0D:F0A9) at the box's column + 6,
 * row + 1; on the count's first step dp $02 (VBlank) $80DB becomes $8074 */
static void tally_step(Regs *r) {
  Snes *s = r->s;
  op_lda(r, nat_r16(s, SCORE_SHOWN)); op_cmp(r, nat_r16(s, SCORE_TARGET));
  if (f_z(r)) return;
  op_lda(r, nat_r16(s, BOX_COL)); op_clc(r); op_adc(r, 0x0006); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(s, BOX_ROW)); op_inc(r); wr_dp(r, 0x0A, r->a);
  text_pos(r);                                               /* jsl 0E:E885 */
  op_lda(r, nat_r16(s, SCORE_TARGET)); op_sec(r); op_sbc(r, nat_r16(s, SCORE_SHOWN));
  bool down = f_n(r);
  if (down) op_eor(r, 0xFFFF);
  for (int i = 0; i < 5; i++) op_lsr(r);
  op_inc(r); wr_dp(r, 0x2F, r->a);
  op_lda(r, nat_r16(s, SCORE_SHOWN));
  if (down) { op_sec(r); op_sbc(r, rd_dp(r, 0x2F)); }
  else { op_clc(r); op_adc(r, rd_dp(r, 0x2F)); }
  nat_w16(s, SCORE_SHOWN, r->a);
  op_lda(r, nat_r16(s, SCORE_SHOWN));
  op_ldx(r, rd_dp(r, 0x2B));
  jsl_keep(r, 0x0DF0A9);
  op_lda(r, rd_dp(r, 0x02)); op_cmp(r, 0x80DB);
  if (f_z(r)) { op_lda(r, 0x8074); wr_dp(r, 0x02, r->a); }
}

/* 0E:ED7D (opcode $11): count until the shown number reaches the target,
 * with a tick sound ($AA) each step; then the next step (+2) */
static void op_tally(Regs *r) {
  op_lda(r, nat_r16(r->s, SCORE_SHOWN)); op_cmp(r, nat_r16(r->s, SCORE_TARGET));
  if (f_z(r)) { advance_by(r, 2); return; }
  tally_step(r);
  r->s->cpu.p |= FLAG_M;                                      /* sep #$20 */
  op_ldy(r, 0x00AA); op_ldx(r, 0x00AA);
  sound_cmd(r);                                               /* jsl 0E:C09E */
  r->s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                 /* rep #$30 */
}
RTS_NATIVE(kaw_script_tally, op_tally(r))

/* 0E:EE5F (opcode $16): 7F:6573 = 1; next step (+2) */
static void op_flag(Regs *r) {
  op_lda(r, 0x0001); nat_w16(r->s, 0x7F6573, r->a);
  advance_by(r, 2);
}
RTS_NATIVE(kaw_script_flag, op_flag(r))

/* 0E:E72C (opcode $10): call the routine at the operand (with A = $E747,
 * the return address it was pushed as); the position and the step's state
 * are kept around it; next step (+4). php / plp. */
static void op_routine(Regs *r) {
  Snes *s = r->s;
  uint8_t p0 = s->cpu.p;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  op_lda(r, operand(r, 0)); wr_dp(r, 0x08, r->a);
  uint16_t pos = nat_r16(s, POS);
  op_lda(r, nat_r16(s, 0x7F6577));
  uint16_t st = r->a;
  uint8_t p1 = s->cpu.p;                                      /* php */
  op_lda(r, 0xE747);                                          /* lda #$e748 ; dec a */
  jsr_keep(r, rd_dp(r, 0x08));
  s->cpu.p = p1;                                              /* plp */
  op_lda(r, st); nat_w16(s, 0x7F6577, r->a);
  op_lda(r, pos); nat_w16(s, POS, r->a);
  advance_by(r, 4);
  s->cpu.p = p0;
}
RTS_NATIVE(kaw_script_routine, op_routine(r))

/* 0E:EDA1 (an opcode $10 routine): the score box: a corner tile ($045E) at
 * column + 5, row + 2; the 5 x 4 picture from tile $105F at the box's
 * column, row; the shown number at column + 6, row + 1 */
static void score_box(Regs *r) {
  Snes *s = r->s;
  op_lda(r, nat_r16(s, BOX_COL)); op_clc(r); op_adc(r, 0x0005); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(s, BOX_ROW)); op_clc(r); op_adc(r, 0x0002); wr_dp(r, 0x0A, r->a);
  text_pos(r);
  op_ldx(r, rd_dp(r, 0x2B));
  op_lda(r, 0x045E); nat_w16(s, (0x7EF368 + r->x) & 0xFFFFFF, r->a);
  op_lda(r, nat_r16(s, BOX_COL)); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(s, BOX_ROW)); wr_dp(r, 0x0A, r->a);
  text_pos(r);
  op_ldx(r, rd_dp(r, 0x2B));
  op_lda(r, 0x105F); wr_dp(r, 0x08, r->a);
  op_ldy(r, 0x0000);
  do {
    op_push16(r, r->y);
    op_ldy(r, 0x0000);
    do {
      op_lda(r, rd_dp(r, 0x08)); nat_w16(s, (0x7EF368 + r->x) & 0xFFFFFF, r->a);
      op_inc_dp(r, 0x08);
      op_ldx(r, (uint16_t)(r->x + 1)); op_ldx(r, (uint16_t)(r->x + 1));
      op_ldy(r, (uint16_t)(r->y + 1));
      op_cmp_v(r, r->y, 0x0005);
    } while (!f_z(r));
    op_txa(r); op_clc(r); op_adc(r, 0x0036); op_tax(r);
    op_ldy(r, op_pull16(r));
    op_ldy(r, (uint16_t)(r->y + 1));
    op_cmp_v(r, r->y, 0x0004);
  } while (!f_z(r));
  op_lda(r, nat_r16(s, BOX_COL)); op_clc(r); op_adc(r, 0x0006); wr_dp(r, 0x08, r->a);
  op_lda(r, nat_r16(s, BOX_ROW)); op_inc(r); wr_dp(r, 0x0A, r->a);
  text_pos(r);
  op_lda(r, nat_r16(s, SCORE_SHOWN));
  op_ldx(r, rd_dp(r, 0x2B));
  jsl_keep(r, 0x0DF0A9);
}
RTS_NATIVE(kaw_score_box, score_box(r))

/* 0E:EE34 / 0E:EE4D (opcode $10 routines): add the points to the total and
 * count the shown number from it down to 0 / up from the old total to it */
static void score_to_zero(Regs *r) {
  Snes *s = r->s;
  op_lda(r, nat_r16(s, SCORE_TOTAL)); op_clc(r); op_adc(r, nat_r16(s, SCORE_ADD));
  nat_w16(s, SCORE_TOTAL, r->a); nat_w16(s, SCORE_SHOWN, r->a);
  op_lda(r, 0x0000); nat_w16(s, SCORE_TARGET, r->a);
}
static void score_up(Regs *r) {
  Snes *s = r->s;
  op_lda(r, nat_r16(s, SCORE_TOTAL)); nat_w16(s, SCORE_SHOWN, r->a);
  op_clc(r); op_adc(r, nat_r16(s, SCORE_ADD));
  nat_w16(s, SCORE_TARGET, r->a);
}
RTS_NATIVE(kaw_score_to_zero, score_to_zero(r))
RTS_NATIVE(kaw_score_up, score_up(r))

/* 0D:F12E (jsl, from the original options screen at 0E:E927): its texts,
 * each through 0E:E839 (bank $0D): the labels at column 11, rows 15 and 9
 * ($FC07), the values of 7F:65EF and 7F:65ED (text pointers from 0D:FBD1 /
 * 0D:FC22, 4 bytes an entry) there, at row 3 column 3 one of two texts by
 * 7F:65E7, at column 18 one of two by bit 7 of 7F:65E9 (the sound mask). */
static void place_text(Regs *r, uint16_t col, uint16_t row) {
  op_lda(r, col); wr_dp(r, 0x08, r->a);
  op_lda(r, row); wr_dp(r, 0x0A, r->a);
}
static void bank_d_text(Regs *r) {
  wr_dp(r, 0x0C, r->a);
  op_lda(r, 0x000D); wr_dp(r, 0x0E, r->a);
  jsl_keep(r, 0x0EE839);
}
static void options_texts(Regs *r) {
  Snes *s = r->s;
  place_text(r, 0x0B, 0x0F); op_lda(r, 0xFC07); bank_d_text(r);
  place_text(r, 0x0B, 0x0F);
  op_lda(r, nat_r16(s, 0x7F65EF)); op_asl(r); op_asl(r); op_tax(r);
  op_lda(r, nat_r16(s, (0x0DFBD1 + r->x) & 0xFFFFFF)); bank_d_text(r);
  place_text(r, 0x0B, 0x09); op_lda(r, 0xFC07); bank_d_text(r);
  place_text(r, 0x0B, 0x09);
  op_lda(r, nat_r16(s, 0x7F65ED)); op_asl(r); op_asl(r); op_tax(r);
  op_lda(r, nat_r16(s, (0x0DFC22 + r->x) & 0xFFFFFF)); bank_d_text(r);
  place_text(r, 0x03, 0x03);
  op_lda(r, 0x000D); wr_dp(r, 0x0E, r->a);
  op_lda(r, nat_r16(s, 0x7F65E7));
  op_lda(r, f_z(r) ? 0xFD06 : 0xFCF6);
  wr_dp(r, 0x0C, r->a); jsl_keep(r, 0x0EE839);
  place_text(r, 0x12, 0x03);
  op_lda(r, 0x000D); wr_dp(r, 0x0E, r->a);
  op_lda(r, nat_r16(s, 0x7F65E9)); op_and(r, 0x0080);
  op_lda(r, f_z(r) ? 0xFD25 : 0xFD16);
  wr_dp(r, 0x0C, r->a); jsl_keep(r, 0x0EE839);
}
void kaw_options_texts(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  options_texts(r);
  regs_leave(r);
  nat_rtl(s);
}

/* 0E:E598 (jsr, each frame): the script's step. State 0: the step's opcode
 * (0A:E7B6 + position, from 1) picks its handler (0A:F393), entered by
 * jmp ($0008) with X = A = the position, to return for this jsr; state 1:
 * a wait (7F:6579 frames, then state 0); state $0A (never seen in play):
 * the same wait, which a button (0E:E974, after the input mode 04:C111 and
 * the mouse 04:C15C) ends at once; other states nothing. */
void kaw_script_step(Snes *s) {
  Regs rr = regs_enter(s), *r = &rr;
  op_lda(r, nat_r16(s, 0x7F6577));
  if (f_z(r)) {
    op_lda(r, nat_r16(s, POS)); op_tax(r);
    op_lda(r, rd_long(r, 0x0AE7B6, r->x));
    op_lda(r, (uint16_t)(r->a - 1));                         /* dec a */
    nat_setp(s, FLAG_C, r->a & 0x8000); op_lda(r, (uint16_t)(r->a << 1));   /* asl a */
    op_tax(r);
    op_lda(r, rd_long(r, 0x0AF393, r->x)); wr_dp(r, 0x08, r->a);
    op_lda(r, nat_r16(s, POS)); op_tax(r);
    regs_leave(r);
    s->cpu.pc = rd_dp(r, 0x08);                              /* jmp ($0008) */
    return;
  }
  op_cmp(r, 0x0001);
  if (!f_z(r)) {
    op_cmp(r, 0x000A);
    if (!f_z(r)) { regs_leave(r); nat_rts(s); return; }
    jsl_keep(r, 0x04C111);                                   /* the input mode */
    jsl_keep(r, 0x04C15C);                                   /* the mouse */
    jsr_keep(r, 0xE974);                                     /* a button pressed (dp $08) */
    op_lda(r, rd_dp(r, 0x08));
    if (!f_z(r)) { op_lda(r, 0x0000); nat_w16(s, 0x7F6577, r->a); regs_leave(r); nat_rts(s); return; }
  }
  op_lda(r, nat_r16(s, 0x7F6579));
  op_lda(r, (uint16_t)(r->a - 1));                           /* dec a */
  if (f_z(r)) { op_lda(r, 0x0000); nat_w16(s, 0x7F6577, r->a); }
  else nat_w16(s, 0x7F6579, r->a);
  regs_leave(r); nat_rts(s);
}
