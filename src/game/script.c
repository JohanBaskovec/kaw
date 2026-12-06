/*
 * The input script engine (bank 0E): scripted play for the attract demo and
 * the tutorials. 7F:6575 is the position in the script (bank 0A, from
 * $E7B8), 7F:6577 / 6579 the state of the current step, 7F:657D / 657F a
 * stack of return positions. Opcode handlers are entered by a jump with X =
 * the script position and end with rts (natives of their own; their exit
 * registers and flags are the original's, since callers may read V, X, Y).
 */
#include "kaw_util.h"

#define POS 0x7F6575

static uint16_t operand(Snes *s, uint16_t off) { return long_get(s, 0x0AE7B8 + off, s->cpu.x); }

/* 0E:E5F2: the script position + A (clc ; adc ; sta): A and the flags as
 * the original leaves them (callers of the opcode handlers may read V, X,
 * Y: liveness.py; the handlers keep their exit exact) */
static void advance(Snes *s, uint16_t n) { nat_w16(s, POS, s->cpu.a = nat_adc16(s, n, nat_r16(s, POS), false)); }
void kaw_script_advance(Snes *s) { advance(s, s->cpu.a); nat_rts(s); }

/* 0E:E5FC: pick the unit the operand names (04:BF55; dp $45, -1 = none)
 * as the leader; next step (+4) */
void kaw_script_pick(Snes *s) {
  a_set(s, operand(s, 0));
  nat_call_long(s, 0x04BF55);
  uint16_t u = dp_get(s, 0x45);
  if (u != 0xFFFF) dp_set(s, DP_LEADER, u);
  advance(s, 4);
  nat_rts(s);
}

/* 0E:E614 / 0E:E62A: wait the operand's frames (7F:6579) in state 1 / 10
 * ($0A, a button ends it); next step (+4) */
static void wait_in(Snes *s, uint16_t state) {
  nat_w16(s, 0x7F6579, operand(s, 0));
  nat_w16(s, 0x7F6577, state);
  advance(s, 4);
  nat_rts(s);
}
void kaw_script_wait(Snes *s) { wait_in(s, 0x0001); }
void kaw_script_wait10(Snes *s) { wait_in(s, 0x000A); }

/* 0E:E649 / 0E:E651: state 2 / 3 */
void kaw_script_state2(Snes *s) { nat_w16(s, 0x7F6577, a_set(s, 0x0002)); nat_rts(s); }
void kaw_script_state3(Snes *s) { nat_w16(s, 0x7F6577, a_set(s, 0x0003)); nat_rts(s); }

/* 0E:E666 / 0E:E659: 04:BFDD / 04:BFD9 on the leader; next step (+2) */
static void on_leader(Snes *s, uint32_t fn) {
  x_set(s, dp_get(s, DP_LEADER));
  nat_call_long(s, fn);
  advance(s, 2);
  nat_rts(s);
}
void kaw_script_leader(Snes *s) { on_leader(s, 0x04BFDD); }
void kaw_script_leader_c034(Snes *s) { on_leader(s, 0x04BFD9); }

/* 0E:E6CF: the tent's spot (dp $E6 / $E8), the box (DB $011A) and dp $DA
 * from the operands, then the leader sends out that type's units (04:C658,
 * dp $21 = 7 meanwhile, then 0); next step (+10) */
void kaw_script_send(Snes *s) {
  dp_set(s, 0x21, 0x0007);
  dp_set(s, 0xE6, operand(s, 0));
  dp_set(s, 0xE8, operand(s, 2));
  db_set(s, 0x011A, operand(s, 4));
  dp_set(s, 0xDA, operand(s, 6));
  dp_set(s, 0x21, 0);
  x_set(s, dp_get(s, DP_LEADER));
  nat_call_long(s, 0x04C658);
  advance(s, 10);
  nat_rts(s);
}

/* 0E:E6FC: the box (DB $011A) from the operand, run as the leader's action
 * (0E:9302: it can wait for frames, so the jsl is handed over, its return
 * pushed); then 0E:E709: next step (+4) */
void kaw_script_box(Snes *s) {
  db_set(s, 0x011A, s->cpu.a = operand(s, 0));
  x_set(s, dp_get(s, DP_LEADER));
  nat_push8(s, 0x0E); nat_push8(s, 0xE7); nat_push8(s, 0x08);   /* (jsl $0e9302 at E705) */
  jump_to(s, 0x0E9302);
}
void kaw_script_box_end(Snes *s) { advance(s, 4); nat_rts(s); }

/* 0E:E710: 0E:EAB9, then the text 0E:E839; next step (+10) */
void kaw_script_text(Snes *s) {
  nat_call_near(s, 0xEAB9);
  nat_call_long(s, 0x0EE839);
  advance(s, 10);
  nat_rts(s);
}

/* 0D:F229 (jsl): the tile buffer's offset (7E:2000) for column dp $08,
 * row $0A: (row * 256 + column) * 2, flags from the last asl (callers read
 * A, X, Y) */
static uint16_t text_cell(Snes *s) {
  uint16_t a = nat_adc16(s, (uint16_t)(dp_get(s, 0x0A) << 8), dp_get(s, 0x08), false);
  nat_setp(s, FLAG_C, a & 0x8000);
  return a_set(s, (uint16_t)(a << 1));
}

/* 0D:F1E8 (jsl): the text at [$0C] into the tile buffer (7E:2000) from
 * column dp $08, row $0A: a byte each, 0 the end; 1 takes the next word
 * as the attribute (7F:6469); a character's tile is 00:91C1 + it, | the
 * attribute. The credits' text (the ending's script, 0E:E71E). Leaves A =
 * 0, X = the last character's offset, Y = the end's index, C = Z = 1. */
static void credits_text(Snes *s) {
  dp_set(s, 0x2B, text_cell(s));
  uint16_t y = 0;
  for (;;) {
    uint32_t text = dp_get(s, 0x0C) | ((uint32_t)(dp_get(s, 0x0E) & 0xFF) << 16);
    uint16_t c = nat_r16(s, (text + y) & 0xFFFFFF) & 0x00FF;  /* lda [$0c],y */
    if (c == 0x0001) {                                        /* F21E */
      y++;
      nat_w16(s, 0x7F6469, nat_r16(s, (text + y) & 0xFFFFFF));
      y += 2;
      continue;
    }
    if (c == 0x0000) break;                                   /* F21D: rtl */
    uint16_t tile = long_get(s, 0x0091C1, c) & 0x00FF;
    s->cpu.x = dp_get(s, 0x2B);
    nat_w16(s, (0x7E2000 + s->cpu.x) & 0xFFFFFF, tile | nat_r16(s, 0x7F6469));
    dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 1));
    dp_set(s, 0x2B, text_cell(s));
    y++;
  }
  s->cpu.y = y;
  a_set(s, 0); nat_setp(s, FLAG_C, true);                     /* (cmp #0) */
}
void kaw_credits_text(Snes *s) { credits_text(s); nat_rtl(s); }
void kaw_text_cell(Snes *s) { text_cell(s); nat_rtl(s); }

/* 0E:E71E: 0E:EAB9, then the credits' text (0D:F1E8); next step (+10) */
void kaw_script_credits_text(Snes *s) {
  nat_call_near(s, 0xEAB9);
  credits_text(s);
  advance(s, 10);
  nat_rts(s);
}

/* 0E:E673 / 0E:E677: a new object from the template the operand names
 * (0E:BD56; its speeds $14-$1A cleared) or a unit of the type it names
 * (0E:B7E5; dp $0E = 1), at the operands' x and y, with its $0A and $0C
 * from the next two (none free: nothing); next step (+12). The ending's
 * parade. */
static void spawn(Snes *s, bool unit) {
  dp_set(s, 0x0E, unit ? 0x0001 : 0x0000);
  uint16_t t = operand(s, 0);
  dp_set(s, 0x2B, operand(s, 2));
  dp_set(s, 0x2F, operand(s, 4));
  dp_set(s, 0x0A, operand(s, 6));
  dp_set(s, 0x0C, operand(s, 8));
  s->cpu.y = s->cpu.x = t;                                    /* tay ... tyx */
  a_set(s, dp_get(s, 0x0E));
  nat_call_near(s, unit ? 0xB7E5 : 0xBD56);
  uint16_t o = s->cpu.x;
  if (o != 0xFFFF) {
    if (!unit) for (int f = 0x14; f <= 0x1A; f += 2) obj_set(s, o, f, 0);
    obj_set(s, o, OBJ_X, dp_get(s, 0x2B));
    obj_set(s, o, OBJ_Y, dp_get(s, 0x2F));
    obj_set(s, o, OBJ_GOAL_X, dp_get(s, 0x0A));
    obj_set(s, o, OBJ_GOAL_Y, dp_get(s, 0x0C));
  }
  advance(s, 12);
  nat_rts(s);
}
void kaw_script_spawn_object(Snes *s) { spawn(s, false); }
void kaw_script_spawn_unit(Snes *s) { spawn(s, true); }

/* 0E:E75B and 0E:EF96: jsr $e75f ; rtl */
void kaw_clear_text_long(Snes *s) { nat_call_near(s, 0xE75F); nat_rtl(s); }

/* 0E:EF5C (jsl): a new object from template $11B8 (0E:BD56), its address
 * (or $FFFF) in 7F:65F7. Charges the original's own time (menu setup). */
void kaw_new_11b8(Snes *s) {
  x_set(s, 0x11B8);
  nat_call_near(s, 0xBD56);
  nat_w16(s, 0x7F65F7, a_set(s, s->cpu.x));
  nat_charge(s, 176);
  nat_rtl(s);
}

/* 0E:EF9A (jsl): jsr $ea8d ; rtl (a menu script started at 7F:6601).
 * Charges the jsr and rtl's time (it runs in level loads). */
void kaw_menu_script_long(Snes *s) {
  nat_call_near(s, 0xEA8D);
  nat_charge(s, 90);
  nat_rtl(s);
}

/* 0E:E777: the VBlank handler's second half (dp $02): $80DB becomes $8074,
 * and then the next step (+2) */
void kaw_script_vblank(Snes *s) {
  uint16_t v = a_set(s, dp_get(s, 0x02));
  cmp_flags(s, v, 0x80DB);
  if (v == 0x80DB) {
    dp_set(s, 0x02, 0x8074);
    advance(s, 2);
  }
  nat_rts(s);
}

/* 0E:E78A / 0E:E7A8: the value at the operand's long address (dp $08 /
 * $0A) one up while below 15 / one down while above 0; once there, the
 * next step (+6) */
static uint32_t long_ptr(Snes *s) {
  dp_set(s, 0x08, operand(s, 0));
  dp_set(s, 0x0A, operand(s, 2));
  return ((uint32_t)(dp_get(s, 0x0A) & 0xFF) << 16) | dp_get(s, 0x08);
}
void kaw_script_up(Snes *s) {
  uint32_t p = long_ptr(s);
  uint16_t v = nat_r16(s, p);
  cmp_flags(s, v, 0x000F);
  if (v == 0x000F) advance(s, 6);
  else nat_w16(s, p, a_set(s, (uint16_t)(v + 1)));            /* inc a */
  nat_rts(s);
}
void kaw_script_down(Snes *s) {
  uint32_t p = long_ptr(s);
  uint16_t v = a_set(s, nat_r16(s, p));
  if (!v) advance(s, 6);
  else nat_w16(s, p, a_set(s, (uint16_t)(v - 1)));            /* dec a */
  nat_rts(s);
}

/* 0E:E7C3: call: the position after this step (+4) onto the return stack
 * (7F:657F, index 7F:657D), then go to the operand. php / plp: A = the
 * operand, X = the index. */
void kaw_script_call(Snes *s) {
  uint8_t p0 = s->cpu.p;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t to = operand(s, 0);
  dp_set(s, 0x0A, to);
  dp_set(s, 0x08, (uint16_t)(nat_r16(s, POS) + 4));
  uint16_t i = s->cpu.x = nat_r16(s, 0x7F657D);
  nat_w16(s, (0x7F657F + i) & 0xFFFFFF, dp_get(s, 0x08));
  nat_w16(s, 0x7F657D, (uint16_t)(i + 2));
  nat_w16(s, POS, s->cpu.a = dp_get(s, 0x0A));
  s->cpu.p = p0;
  nat_rts(s);
}

/* 0E:E7F0: return: the position from the return stack. php / plp: A = the
 * position, X = the index. */
void kaw_script_return(Snes *s) {
  uint8_t p0 = s->cpu.p;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t i = s->cpu.x = (uint16_t)(nat_r16(s, 0x7F657D) - 2);
  nat_w16(s, 0x7F657D, i);
  nat_w16(s, POS, s->cpu.a = nat_r16(s, (0x7F657F + i) & 0xFFFFFF));
  s->cpu.p = p0;
  nat_rts(s);
}

/* ---- the menu engine's script (bank 01 from $F972; position 7F:6575 as
 * above; the loop at 0E:EA9C dispatches each opcode, which jumps back) ---- */

/* 0E:EAB9 / 0E:EAD2: four operands into dp $08, $0A, $0C, $0E (the input
 * script's, bank 0A from $E7BA / the menu script's, bank 01 from $F974);
 * A = the last, X kept */
static void operands(Snes *s, uint32_t base) {
  uint16_t v = 0;
  for (int i = 0; i < 4; i++) dp_set(s, 0x08 + 2 * i, v = long_get(s, base + 2 * i, s->cpu.x));
  a_set(s, v);
  nat_rts(s);
}
void kaw_script_operands(Snes *s) { operands(s, 0x0AE7B8); }
void kaw_menu_operands(Snes *s) { operands(s, 0x01F974); }

static void menu_loop(Snes *s) { jump_to(s, 0x0EEA9C); }

/* 0E:EA9C (jsr): the menu script's loop: the opcode at 01:F972 + the
 * position; 0 ends it (rts), else its handler (01:F622, 2 bytes an opcode
 * from 1) entered with X = A = the position (jmp ($0008)); the handlers
 * jump back here. Charges the original's time (master cycles). */
void kaw_menu_loop(Snes *s) {
  uint16_t pos = s->cpu.x = nat_r16(s, POS);
  uint16_t op = a_set(s, long_get(s, 0x01F972, pos));
  if (!op) { nat_charge(s, 174); nat_rts(s); return; }
  uint16_t k = (uint16_t)(op - 1);
  nat_setp(s, FLAG_C, k & 0x8000);                            /* asl a */
  uint16_t to = long_get(s, 0x01F622, (uint16_t)(k << 1));
  dp_set(s, 0x08, to);
  x_set(s, a_set(s, nat_r16(s, POS)));
  nat_charge(s, 350);
  s->cpu.pc = to;
}

/* 0E:EAEB: text (0E:E839) with the operands; next (+10) */
void kaw_menu_text(Snes *s) {
  nat_call_near(s, 0xEAD2);
  nat_call_long(s, 0x0EE839);
  advance(s, 10);
  menu_loop(s);
}

/* 0E:EAFB: a button (object template $1238) at the operands' position
 * (dp $08 / $0A; the first one remembered in 7F:65F1 / 65F3, 7F:65F5 set),
 * $10 = dp $0C (its bits 10-12 also into $22), action ($38) and kind ($0A)
 * from the next two words; kind 3: $26 = $20, then (kinds 1 and 3) $0C =
 * 1 - the option's value (7F:641B[action], a byte), and with it $10 + 2;
 * $1C = dp $0E; next (+14) */
void kaw_menu_button(Snes *s) {
  nat_call_near(s, 0xEAD2);
  dp_set(s, 0x2B, long_get(s, 0x01F97C, s->cpu.x));
  dp_set(s, 0x2F, long_get(s, 0x01F97E, s->cpu.x));
  if (!nat_r16(s, 0x7F65F5)) {
    nat_w16(s, 0x7F65F1, dp_get(s, 0x08));
    nat_w16(s, 0x7F65F3, dp_get(s, 0x0A));
    nat_w16(s, 0x7F65F5, 0x0001);
  }
  x_set(s, 0x1238);
  nat_call_near(s, 0xBD56);
  uint16_t o = s->cpu.x;
  obj_set(s, o, OBJ_STATE, 0);
  obj_set(s, o, OBJ_X, dp_get(s, 0x08));
  obj_set(s, o, OBJ_Y, dp_get(s, 0x0A));
  obj_set(s, o, OBJ_TILE, dp_get(s, 0x0C));
  uint16_t at = dp_get(s, 0x0C) & 0x1C00;
  if (at) obj_set(s, o, OBJ_ATTR, at);
  obj_set(s, o, OBJ_COLLIDE, dp_get(s, 0x2B));
  uint16_t kind = dp_get(s, 0x2F);
  obj_set(s, o, OBJ_GOAL_X, kind);
  obj_set(s, o, OBJ_GOAL_Y, 0);
  if (kind == 0x0003) obj_set(s, o, OBJ_KIND, 0x0020);
  if (kind == 0x0003 || kind == 0x0001) {
    uint16_t v = (long_get(s, 0x7F641B, obj_get(s, o, OBJ_COLLIDE)) & 0x00FF) ^ 0x0001;
    obj_set(s, o, OBJ_GOAL_Y, v);
    if (v) obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) + 2));
  }
  obj_set(s, o, OBJ_HANDLER2, dp_get(s, 0x0E));
  obj_set(s, o, OBJ_PARTS, 0);
  obj_set(s, o, OBJ_DRAW, 0);
  advance(s, 14);                                             /* (0E:EA9C reloads X) */
  menu_loop(s);
}

/* ---- text ---- */

/* 0E:E889: the text buffer offset of column dp $08, row $0A (32 a row,
 * words) into dp $2B (A and the flags as the original leaves them) */
static void text_pos(Snes *s) {
  uint16_t a = nat_adc16(s, (uint16_t)(dp_get(s, 0x0A) << 5), dp_get(s, 0x08), false);
  nat_setp(s, FLAG_C, a & 0x8000);
  dp_set(s, 0x2B, a_set(s, (uint16_t)(a << 1)));
}

/* 0E:E839 (jsl): write the text at the long address dp $0C (bank in $0E)
 * into the text buffer (7E:F368) from column dp $08, row $0A: each byte a
 * character (tile from 00:91C1, ored with the attribute 7F:6469); 1 = a
 * new attribute (the next word), $0D = the next row, 0 = the end. Leaves
 * A = 0, X = the last character's offset, Y = the end's index, C = Z = 1
 * (callers read A and X). */
void kaw_text(Snes *s) {
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                   /* rep #$30 */
  text_pos(s);
  uint16_t y = 0;
  for (;;) {
    uint32_t p = ((uint32_t)(dp_get(s, 0x0E) & 0xFF) << 16) | dp_get(s, 0x0C);
    uint16_t c = nat_r16(s, (p + y) & 0xFFFFFF) & 0x00FF;
    if (c == 0x0001) {                                        /* E87A */
      y++;
      nat_w16(s, 0x7F6469, nat_r16(s, (p + y) & 0xFFFFFF));
      y += 2;
      continue;
    }
    if (c == 0x0000) break;
    if (c == 0x000D) {                                        /* E86F */
      dp_set(s, 0x08, 0);
      dp_set(s, 0x0A, (uint16_t)(dp_get(s, 0x0A) + 1));
    } else {
      uint16_t tile = long_get(s, 0x0091C1, c) & 0x00FF;
      s->cpu.x = dp_get(s, 0x2B);
      nat_w16(s, (0x7EF368 + s->cpu.x) & 0xFFFFFF, tile | nat_r16(s, 0x7F6469));
      dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 1));
    }
    text_pos(s);
    y++;
  }
  s->cpu.y = y;
  a_set(s, 0); nat_setp(s, FLAG_C, true);                     /* (cmp #0) */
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
static void sound_cmd(Snes *s) {
  uint8_t t = (uint8_t)(nat_r8(s, 0x000010) ^ 0x01);
  nat_w8(s, 0x000010, t);
  nat_w8(s, 0x002142, (uint8_t)s->cpu.y);
  uint8_t v = (uint8_t)((uint8_t)s->cpu.x + (t & 1));
  nat_w8(s, 0x002141, v);
  s->cpu.a = (uint16_t)((s->cpu.a & 0xFF00) | v);
  nat_setp(s, FLAG_Z, v == 0); nat_setp(s, FLAG_N, v & 0x80);
}

/* 0E:EEED (jsl): one step of the count: the shown number moves 1/32 of the
 * way (+1) to the target and is drawn (0D:F0A9) at the box's column + 6,
 * row + 1; on the count's first step dp $02 (VBlank) $80DB becomes $8074.
 * A and the flags as the original leaves them (callers may read A, C, V). */
static void tally_step(Snes *s) {
  uint16_t shown = a_set(s, nat_r16(s, SCORE_SHOWN)), target = nat_r16(s, SCORE_TARGET);
  cmp_flags(s, shown, target);
  if (shown == target) return;
  dp_set(s, 0x08, nat_adc16(s, nat_r16(s, BOX_COL), 0x0006, false));
  dp_set(s, 0x0A, (uint16_t)(nat_r16(s, BOX_ROW) + 1));
  text_pos(s);                                                /* jsl 0E:E885 */
  uint16_t d = nat_adc16(s, target, (uint16_t)~shown, true);  /* sec ; sbc */
  bool down = d & 0x8000;
  if (down) d ^= 0xFFFF;
  d = (uint16_t)((d >> 5) + 1);
  dp_set(s, 0x2F, d);
  nat_w16(s, SCORE_SHOWN, down ? nat_adc16(s, shown, (uint16_t)~d, true) : nat_adc16(s, shown, d, false));
  a_set(s, nat_r16(s, SCORE_SHOWN));
  x_set(s, dp_get(s, 0x2B));
  nat_call_long(s, 0x0DF0A9);
  uint16_t v = a_set(s, dp_get(s, 0x02));
  cmp_flags(s, v, 0x80DB);
  if (v == 0x80DB) dp_set(s, 0x02, a_set(s, 0x8074));
}

/* 0E:ED7D (opcode $11): count until the shown number reaches the target,
 * with a tick sound ($AA) each step; then the next step (+2) */
void kaw_script_tally(Snes *s) {
  if (nat_r16(s, SCORE_SHOWN) == nat_r16(s, SCORE_TARGET)) { advance(s, 2); nat_rts(s); return; }
  tally_step(s);
  s->cpu.p |= FLAG_M;                                         /* sep #$20 */
  s->cpu.y = 0x00AA; x_set(s, 0x00AA);
  sound_cmd(s);                                               /* jsl 0E:C09E */
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);                    /* rep #$30 */
  nat_rts(s);
}

/* 0E:EE5F (opcode $16): 7F:6573 = 1; next step (+2) */
void kaw_script_flag(Snes *s) {
  nat_w16(s, 0x7F6573, 0x0001);
  advance(s, 2);
  nat_rts(s);
}

/* 0E:E72C (opcode $10): call the routine at the operand (with A = $E747,
 * the return address it was pushed as); the position and the step's state
 * are kept around it; next step (+4). php / plp. */
void kaw_script_routine(Snes *s) {
  uint8_t p0 = s->cpu.p;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  uint16_t fn = operand(s, 0);
  dp_set(s, 0x08, fn);
  uint16_t pos = nat_r16(s, POS), state = nat_r16(s, 0x7F6577);
  nat_nz16(s, state);                                         /* (lda: the flags php keeps) */
  uint8_t p1 = s->cpu.p;                                      /* php */
  a_set(s, 0xE747);                                           /* lda #$e748 ; dec a */
  nat_call_near(s, fn);
  s->cpu.p = p1;                                              /* plp */
  nat_w16(s, 0x7F6577, state);
  nat_w16(s, POS, pos);
  advance(s, 4);
  s->cpu.p = p0;
  nat_rts(s);
}

/* 0E:EDA1 (an opcode $10 routine): the score box: a corner tile ($045E) at
 * column + 5, row + 2; the 5 x 4 picture from tile $105F at the box's
 * column, row; the shown number at column + 6, row + 1 */
static void score_box(Snes *s) {
  dp_set(s, 0x08, nat_adc16(s, nat_r16(s, BOX_COL), 0x0005, false));
  dp_set(s, 0x0A, nat_adc16(s, nat_r16(s, BOX_ROW), 0x0002, false));
  text_pos(s);
  nat_w16(s, (0x7EF368 + dp_get(s, 0x2B)) & 0xFFFFFF, 0x045E);
  dp_set(s, 0x08, nat_r16(s, BOX_COL));
  dp_set(s, 0x0A, nat_r16(s, BOX_ROW));
  text_pos(s);
  uint16_t x = dp_get(s, 0x2B);
  dp_set(s, 0x08, 0x105F);
  for (int row = 0; row < 4; row++) {
    for (int col = 0; col < 5; col++) {
      nat_w16(s, (0x7EF368 + x) & 0xFFFFFF, dp_get(s, 0x08));
      dp_set(s, 0x08, (uint16_t)(dp_get(s, 0x08) + 1));
      x = (uint16_t)(x + 2);
    }
    x = (uint16_t)(x + 0x0036);
  }
  s->cpu.y = 0x0004;                                          /* (the loops' Y, as the original) */
  dp_set(s, 0x08, nat_adc16(s, nat_r16(s, BOX_COL), 0x0006, false));
  dp_set(s, 0x0A, (uint16_t)(nat_r16(s, BOX_ROW) + 1));
  text_pos(s);
  a_set(s, nat_r16(s, SCORE_SHOWN));
  x_set(s, dp_get(s, 0x2B));
  nat_call_long(s, 0x0DF0A9);
}
void kaw_score_box(Snes *s) { score_box(s); nat_rts(s); }

/* 0E:EE34 / 0E:EE4D (opcode $10 routines): add the points to the total and
 * count the shown number from it down to 0 / up from the old total to it */
void kaw_score_to_zero(Snes *s) {
  uint16_t t = nat_adc16(s, nat_r16(s, SCORE_TOTAL), nat_r16(s, SCORE_ADD), false);
  nat_w16(s, SCORE_TOTAL, t); nat_w16(s, SCORE_SHOWN, t);
  nat_w16(s, SCORE_TARGET, a_set(s, 0x0000));
  nat_rts(s);
}
void kaw_score_up(Snes *s) {
  uint16_t t = nat_r16(s, SCORE_TOTAL);
  nat_w16(s, SCORE_SHOWN, t);
  nat_w16(s, SCORE_TARGET, s->cpu.a = nat_adc16(s, t, nat_r16(s, SCORE_ADD), false));
  nat_rts(s);
}

/* 0D:F12E (jsl, from the original options screen at 0E:E927): its texts,
 * each through 0E:E839 (bank $0D): the labels at column 11, rows 15 and 9
 * ($FC07), the values of 7F:65EF and 7F:65ED (text pointers from 0D:FBD1 /
 * 0D:FC22, 4 bytes an entry) there, at row 3 column 3 one of two texts by
 * 7F:65E7, at column 18 one of two by bit 7 of 7F:65E9 (the sound mask).
 * Ends with what the last 0E:E839 leaves (callers read A and X). */
static void text_d(Snes *s, uint16_t col, uint16_t row, uint16_t at, bool a_is_at) {
  dp_set(s, 0x08, col); dp_set(s, 0x0A, row);
  if (a_is_at) { dp_set(s, 0x0E, 0x000D); dp_set(s, 0x0C, a_set(s, at)); }   /* (A as at the jsl) */
  else { dp_set(s, 0x0C, at); dp_set(s, 0x0E, a_set(s, 0x000D)); }
  nat_call_long(s, 0x0EE839);
}
void kaw_options_texts(Snes *s) {
  text_d(s, 0x0B, 0x0F, 0xFC07, false);
  text_d(s, 0x0B, 0x0F, nat_r16(s, (0x0DFBD1 + (uint16_t)(nat_r16(s, 0x7F65EF) << 2)) & 0xFFFFFF), false);
  text_d(s, 0x0B, 0x09, 0xFC07, false);
  text_d(s, 0x0B, 0x09, nat_r16(s, (0x0DFC22 + (uint16_t)(nat_r16(s, 0x7F65ED) << 2)) & 0xFFFFFF), false);
  text_d(s, 0x03, 0x03, nat_r16(s, 0x7F65E7) ? 0xFCF6 : 0xFD06, true);
  text_d(s, 0x12, 0x03, (nat_r16(s, 0x7F65E9) & 0x0080) ? 0xFD16 : 0xFD25, true);
  nat_rtl(s);
}

/* 0E:E598 (jsr, each frame): the script's step. State 0: the step's opcode
 * (0A:E7B6 + position, from 1) picks its handler (0A:F393), entered by
 * jmp ($0008) with X = A = the position, to return for this jsr; state 1:
 * a wait (7F:6579 frames, then state 0); state $0A (never seen in play):
 * the same wait, which a button (0E:E974, after the input mode 04:C111 and
 * the mouse 04:C15C) ends at once; other states nothing. Registers and
 * flags as the original leaves them (callers may read V, X, Y). */
void kaw_script_step(Snes *s) {
  uint16_t state = a_set(s, nat_r16(s, 0x7F6577));
  if (!state) {
    uint16_t pos = s->cpu.x = nat_r16(s, POS);
    uint16_t k = (uint16_t)(long_get(s, 0x0AE7B6, pos) - 1);  /* dec a */
    nat_setp(s, FLAG_C, k & 0x8000);                          /* asl a */
    uint16_t to = long_get(s, 0x0AF393, (uint16_t)(k << 1));
    dp_set(s, 0x08, to);
    x_set(s, a_set(s, nat_r16(s, POS)));
    s->cpu.pc = to;                                           /* jmp ($0008) */
    return;
  }
  cmp_flags(s, state, 0x0001);
  if (state != 0x0001) {
    cmp_flags(s, state, 0x000A);
    if (state != 0x000A) { nat_rts(s); return; }
    nat_call_long(s, 0x04C111);                               /* the input mode */
    nat_call_long(s, 0x04C15C);                               /* the mouse */
    nat_call_near(s, 0xE974);                                 /* a button pressed (dp $08) */
    if (a_set(s, dp_get(s, 0x08))) { nat_w16(s, 0x7F6577, a_set(s, 0x0000)); nat_rts(s); return; }
  }
  uint16_t n = a_set(s, (uint16_t)(nat_r16(s, 0x7F6579) - 1));   /* dec a */
  if (!n) nat_w16(s, 0x7F6577, a_set(s, 0x0000));
  else nat_w16(s, 0x7F6579, n);
  nat_rts(s);
}
