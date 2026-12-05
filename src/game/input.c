/*
 * Input mode (bank 04), as plain C.
 */
#include "kaw_game.h"

#define W_MOUSE_SEEN W7F(0x65FB)   /* frames the SNES Mouse signature has been seen (to 5) */

/* 04:C111 (jsl, each frame): whether the SNES Mouse drives the pointer
 * (W_POINTER_MODE = 1). Mode 2 is left alone. The mouse counts once its
 * signature (low nibble of the port = 1, dp $F6) has been seen 5 frames in a
 * row; otherwise the count and the mode go back to 0, and the mouse pointer
 * object (W $1FC2, if any) gets part list $0E8B. Leaves A, X and the flags
 * as the original. */
void kaw_input_mode(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t mode = wram_get(s, W_POINTER_MODE);
  if (mode == 2) {
    c->a = 2;
    nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_C, true); nat_setp(s, FLAG_N, false);
  } else if ((dp_get(s, DP_JOY) & 0x000F) == 1) {
    uint16_t seen = wram_get(s, W_MOUSE_SEEN);
    if (seen == 5) {
      c->a = 1;
      wram_set(s, W_POINTER_MODE, 1);
      nat_setp(s, FLAG_C, true); nat_nz16(s, 1);
    } else {
      nat_setp(s, FLAG_C, seen >= 5);                    /* cmp #$0005 */
      c->a = (uint16_t)(seen + 1);
      wram_set(s, W_MOUSE_SEEN, c->a);
      nat_nz16(s, c->a);
    }
  } else {
    wram_set(s, W_MOUSE_SEEN, 0);
    uint16_t m = nat_r16(s, ((uint32_t)c->db << 16) | 0x1FC2);   /* the mouse pointer object */
    c->x = m;
    nat_setp(s, FLAG_C, m == 0xFFFF);                    /* cpx #$ffff */
    if (m != 0xFFFF) obj_set(s, m, OBJ_PARTS, 0x0E8B);
    wram_set(s, W_POINTER_MODE, 0);
    c->a = 0;
    nat_nz16(s, 0);
  }
  nat_rtl(s);
}

/* flags as a load / logic op leaves them (N, Z) */
static uint16_t nz(Snes *s, uint16_t v) { nat_nz16(s, v); return v; }
/* cmp #m (C, N, Z) */
static void cmp_imm(Snes *s, uint16_t a, uint16_t m) { nat_setp(s, FLAG_C, a >= m); nat_nz16(s, (uint16_t)(a - m)); }
/* A = a + m after clc ; adc #m (C, V, N, Z) */
static void dp_add_a(Snes *s, uint16_t a, uint16_t m) {
  uint32_t t = (uint32_t)a + m;
  uint16_t r = (uint16_t)t;
  nat_setp(s, FLAG_C, t > 0xFFFF); nat_setp(s, FLAG_V, ~(a ^ m) & (a ^ r) & 0x8000);
  s->cpu.a = nz(s, r);
}
/* clc ; adc #m and sec ; sbc #m on a direct-page word (C, V, N, Z) */
static void dp_add(Snes *s, int off, uint16_t m, bool sub) {
  uint16_t a = dp_get(s, off), r;
  if (sub) { r = (uint16_t)(a - m); nat_setp(s, FLAG_C, a >= m); nat_setp(s, FLAG_V, (a ^ m) & (a ^ r) & 0x8000); }
  else { uint32_t t = (uint32_t)a + m; r = (uint16_t)t; nat_setp(s, FLAG_C, t > 0xFFFF); nat_setp(s, FLAG_V, ~(a ^ m) & (a ^ r) & 0x8000); }
  dp_set(s, off, r);
  s->cpu.a = nz(s, r);
}
/* lda $f8 ; ora #bit ; sta $f8 (the button is now held) */
static void hold(Snes *s, uint16_t bit) { s->cpu.a = nz(s, (uint16_t)(dp_get(s, DP_JOY_HELD) | bit)); dp_set(s, DP_JOY_HELD, s->cpu.a); }

/* B newly pressed: 04:C48D (or 04:C5C7) may start a unit action (0E:9302)
 * that waits for frames. The natives hand that over to the original, at the
 * top level (see kaw_input_may_wait); only verify mode, whose reference run
 * can't wait for frames, runs such frames as original code. */
bool kaw_joypad_guard(Snes *s) {
  return snes_native_mode(s) != SNES_NATIVE_VERIFY || !(dp_get(s, DP_JOY) & SNES_PAD_B);
}

static void push16(Snes *s, uint16_t v) { nat_push8(s, (uint8_t)(v >> 8)); nat_push8(s, (uint8_t)v); }

/* 04:C33F (jsr, each gameplay frame): dp $F6 keeps only the newly pressed
 * buttons (those held already, dp $F8, taken out; $F8 keeps those still
 * held); Start calls the pause (0E:93A6 at 04:C352, original: it runs over
 * many frames); then 04:C356 (kaw_joypad). Under verify, frames with Start
 * or B newly pressed run as original (their calls wait for frames). */
void kaw_joypad_new(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t held = (uint16_t)(dp_get(s, DP_JOY_HELD) & dp_get(s, DP_JOY));
  dp_set(s, DP_JOY_HELD, held);
  uint16_t now = (uint16_t)(dp_get(s, DP_JOY) ^ held);
  dp_set(s, DP_JOY, now);
  c->a = nz(s, now & SNES_PAD_START);
  c->pc = c->a ? 0xC352 : 0xC356;
}
bool kaw_joypad_new_guard(Snes *s) {
  if (snes_native_mode(s) != SNES_NATIVE_VERIFY) return true;
  uint16_t now = (uint16_t)(dp_get(s, DP_JOY) & ~dp_get(s, DP_JOY_HELD));
  return !(now & (SNES_PAD_START | SNES_PAD_B));
}

/* 04:C356: the joypad, in a level (the rest of 04:C33F, jsr, each frame).
 * 04:C33F itself (original) first keeps only newly pressed buttons in dp $F6
 * (taking out those already held, dp $F8) and on Start calls the pause
 * (0E:93A6); the pause runs over many frames, which native code can't (nor
 * can verify mode check it), so the native part starts after it. Then:
 *   in camera mode 2: 04:C5C7 only
 *   in camera mode 1: L / R scroll the camera (both: up / down) and free it
 *          (camera mode 6)
 *   Y: 04:C4DB;  A: with left / right, the previous / next unit type
 *          (04:D200 / 04:D221);  left / right: 04:C029 / 04:C034;
 *          up / down: 04:BFE1 / 04:BFE5
 *   then 04:C48D.
 * The routines it calls get A and the flags as from the original. */
static void joypad_tail(Snes *s) {                          /* 04:C489: jsr $c48d : rts */
  if (dp_get(s, DP_JOY) & SNES_PAD_B) { push16(s, 0xC48B); s->cpu.pc = 0xC48D; return; }   /* (B: may wait, handed over) */
  nat_call_near(s, 0xC48D);
  nat_rts(s);
}

void kaw_joypad(Snes *s) {
  Cpu *c = &s->cpu;
  c->x = dp_get(s, DP_LEADER);
  nat_setp(s, FLAG_C, c->x == 0xFFFF); nat_nz16(s, (uint16_t)(c->x + 1));   /* cpx #$ffff */
  if (c->x == 0xFFFF) { joypad_tail(s); return; }        /* no leader (never seen in play: checked poked) */
  uint16_t mode = c->a = wram_get(s, W_CAMERA_MODE);
  cmp_imm(s, mode, 2);
  if (mode == 2) {
    if (dp_get(s, DP_JOY) & SNES_PAD_B) { push16(s, 0xC3C1); c->pc = 0xC5C7; return; }   /* (jsr $c5c7 at C3BF: hand over) */
    nat_call_near(s, 0xC5C7); nat_rts(s); return;
  }
  if (mode == 1) {                                       /* (cmp #1 matched: C=1, Z=1) */
    cmp_imm(s, mode, 1);
    c->a = nz(s, dp_get(s, DP_JOY) & 0x0030);            /* L / R */
    if (c->a) {
      bool both = c->a == 0x0030;
      cmp_imm(s, c->a, 0x0030);
      wram_set(s, W_CAMERA_MODE, 6);
      if (both) {
        if (dp_get(s, DP_JOY) & SNES_PAD_UP) { dp_add(s, DP_CAMERA_Y, 4, true); dp_set(s, DP_JOY, c->a = nz(s, dp_get(s, DP_JOY) & ~SNES_PAD_UP)); }
        else if (dp_get(s, DP_JOY) & SNES_PAD_DOWN) { dp_add(s, DP_CAMERA_Y, 4, false); dp_set(s, DP_JOY, c->a = nz(s, dp_get(s, DP_JOY) & ~SNES_PAD_DOWN)); }
        else c->a = nz(s, dp_get(s, DP_JOY) & SNES_PAD_DOWN);
      } else {
        dp_add(s, DP_CAMERA_X, 4, (dp_get(s, DP_JOY) & 0x0020) != 0);
      }
    }
  } else {
    cmp_imm(s, mode, 1);
  }
  uint16_t j = dp_get(s, DP_JOY);                        /* C3E3 */
  c->a = nz(s, j & SNES_PAD_Y);
  if (c->a) { nat_call_near(s, 0xC4DB); nat_rts(s); return; }
  c->a = nz(s, j & SNES_PAD_A);
  if (c->a) {
    wram_set(s, W7F(0x646B), 1);
    wram_set(s, W7F(0x646D), 0x17);
    c->a = 0x17;
    uint32_t sel = ((uint32_t)c->db << 16) | 0x011A;
    if (j & SNES_PAD_LEFT) {
      hold(s, SNES_PAD_LEFT);
      nat_w16(s, sel, nz(s, (uint16_t)(nat_r16(s, sel) - 1)));
      nat_call_long(s, 0x04D200);
    } else if (j & SNES_PAD_RIGHT) {
      hold(s, SNES_PAD_RIGHT);
      nat_w16(s, sel, nz(s, (uint16_t)(nat_r16(s, sel) + 1)));
      nat_call_long(s, 0x04D221);
    } else {
      c->a = nz(s, j & SNES_PAD_RIGHT);
    }
  } else if ((c->a = nz(s, j & (SNES_PAD_LEFT | SNES_PAD_RIGHT)))) {
    c->a = nz(s, c->a & SNES_PAD_RIGHT);
    if (c->a) { hold(s, SNES_PAD_RIGHT); nat_call_near(s, 0xC029); }
    else { hold(s, SNES_PAD_LEFT); nat_call_near(s, 0xC034); }
  } else if ((c->a = nz(s, j & (SNES_PAD_UP | SNES_PAD_DOWN)))) {
    c->a = nz(s, c->a & SNES_PAD_UP);
    if (c->a) { nat_call_long(s, 0x04BFE1); hold(s, SNES_PAD_UP); }
    else { nat_call_long(s, 0x04BFE5); hold(s, SNES_PAD_DOWN); }
  }
  joypad_tail(s);
}

/* Whether a gameplay frame's input may reach code that waits for frames. Joypad (W_POINTER_MODE
 * = 0): neither Start (the pause) nor B (a unit action, 0E:9302) newly
 * pressed, as 04:C33F computes it (DP_JOY & ~DP_JOY_HELD). SNES Mouse (mode
 * 1, already seen): the buttons as 04:C15C will read them from the auto-read
 * unchanged since last frame and the left one not held (a left click can
 * start a unit action, and holding it while picking a unit runs 04:C636).
 * Those wait for frames, which native code can't. */
bool kaw_input_may_wait(Snes *s) {
  uint16_t mode = wram_get(s, W_POINTER_MODE);
  if (mode == 0) {
    uint16_t fresh = (uint16_t)(dp_get(s, DP_JOY) & ~dp_get(s, DP_JOY_HELD));
    return fresh & (SNES_PAD_START | SNES_PAD_B);
  }
  if (mode == 2) return kaw_demo_may_wait(s);
  if (mode != 1) return true;
  if (kaw_rts_may_wait(s)) return true;
  uint32_t db = (uint32_t)s->cpu.db << 16;
  uint8_t raw = nat_r8(s, 0x004218);
  if ((raw & 0x0F) != 1 || !nat_r8(s, db | 0x1FB4) || (nat_r8(s, 0x004212) & 1)) return true;
  uint8_t b = (uint8_t)(((raw >> 7) & 1) << 1 | ((raw >> 6) & 1));
  return b != nat_r8(s, db | 0x1FBC) || (b & 1);
}
/* Verify mode runs such frames as original code (its reference run can't
 * wait for frames). Otherwise the input routine and the gameplay loop hand
 * them over to the original at the top level (kaw_input_frame,
 * kaw_gameplay_second_half), where it can wait, and the routines it calls
 * still run natively. */
bool kaw_input_frame_guard(Snes *s) {
  return snes_native_mode(s) != SNES_NATIVE_VERIFY || !kaw_input_may_wait(s);
}

/* 04:C22A (jsl, each gameplay frame; guarded by kaw_input_frame_guard): the
 * status bar counters (04:D0C6), then in joypad mode 04:C33F: keep only the
 * newly pressed buttons in DP_JOY (DP_JOY_HELD = those still held), and the
 * joypad routine (04:C356); in mouse mode the mouse (04:C15C, 04:BB06).
 * php ... plp: flags as on entry. */
void kaw_input_frame(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p;
  if (wram_get(s, W_POINTER_MODE) == 2) {                  /* the attract demo */
    nat_push8(s, p0);                                      /* php */
    nat_call_long(s, 0x04D0C6);
    c->a = nz(s, 2);
    cmp_imm(s, 2, 2);
    c->pc = 0xC24F;                                        /* kaw_demo_input */
    return;
  }
  if (kaw_input_may_wait(s)) {                             /* (reached at the top level: see the guard) */
    uint16_t mode = wram_get(s, W_POINTER_MODE);
    nat_push8(s, p0);                                      /* php */
    if (mode > 2) { c->pc = 0xC22B; return; }              /* (never seen: the original goes on) */
    nat_call_long(s, 0x04D0C6);
    c->a = nz(s, mode);                                    /* lda $0007ab */
    if (mode) {                                            /* the mouse: C15C, then jsl $04bb06 handed over */
      cmp_imm(s, 1, 0x0002);
      nat_call_long(s, 0x04C15C);
      nat_push8(s, 0x04); push16(s, 0xC247);
      c->pc = 0xBB06;
      return;
    }
    push16(s, 0xC24C);                                     /* jsr $c33f handed over: it can wait for frames */
    c->pc = 0xC33F;
    return;
  }
  nat_call_long(s, 0x04D0C6);
  if (nz(s, wram_get(s, W_POINTER_MODE))) {                /* the mouse (mode 1; the guard keeps others out) */
    cmp_imm(s, 1, 0x0002);
    nat_call_long(s, 0x04C15C);
    nat_call_long(s, 0x04BB06);
    c->p = p0;                                             /* plp */
    nat_rtl(s);
    return;
  }
  uint16_t held = nz(s, (uint16_t)(dp_get(s, DP_JOY_HELD) & dp_get(s, DP_JOY)));
  dp_set(s, DP_JOY_HELD, held);
  dp_set(s, DP_JOY, nz(s, (uint16_t)(dp_get(s, DP_JOY) ^ held)));
  c->a = nz(s, (uint16_t)(dp_get(s, DP_JOY) & SNES_PAD_START));
  nat_call_near(s, 0xC356);                                /* (the rest of C33F; its rts) */
  c->p = p0;                                               /* plp */
  nat_rtl(s);
}

/* The attract demo's input (W_POINTER_MODE 2): a script of steps
 * (DEMO_SCRIPT) that wait or hold buttons for some frames; the held buttons
 * go through 04:C33F as the joypad's would. The buttons this frame's step
 * passes to 04:C33F, or -1 when it passes none (-2: a step never seen). */
static int32_t demo_pad(Snes *s) {
  uint16_t state = wram_get(s, W_DEMO_STATE), n = wram_get(s, W_DEMO_COUNT);
  if (state && n) return state == 1 ? -1 : wram_get(s, W_DEMO_PAD);
  uint16_t at = wram_get(s, W_SCRIPT_CURSOR), step = nat_r16(s, DEMO_SCRIPT + at);
  if (step == 2) return nat_r16(s, DEMO_SCRIPT + 2 + at);
  return step > 2 ? -2 : -1;
}
/* Whether the demo's input may wait for frames: 04:C33F does on Start or B
 * newly pressed (as kaw_joypad_new_guard), and steps never seen may. */
bool kaw_demo_may_wait(Snes *s) {
  int32_t pad = demo_pad(s);
  if (pad == -1) return false;
  if (pad < 0) return true;
  return ((uint16_t)pad & ~dp_get(s, DP_JOY_HELD)) & (SNES_PAD_START | SNES_PAD_B);
}
bool kaw_demo_input_guard(Snes *s) {
  return snes_native_mode(s) != SNES_NATIVE_VERIFY || !kaw_demo_may_wait(s);
}

/* 04:C24F (from 04:C22A, after its php; ends with its plp, rtl): the
 * attract demo's input. The mouse read (04:C15C); a button pressed (the
 * mouse's, or B, Y, Start, Select, A, X, L, R) ends the demo once the screen
 * is fully bright (W_DEMO_END 2, W_OUTCOME 6). Else the script: a step's
 * frames counted down (a held step's buttons through 04:C33F each frame),
 * then the next step: 1 n waits n frames (no buttons held), 2 b n holds b
 * for n frames (this one included), 0 ends the demo (W_DEMO_END 1). 04:C33F
 * is handed over (it can wait for frames) and returns to the plp at 04:C2F1
 * (glue); steps 3 to 6 (never seen) are the original's. */
static void demo_done(Snes *s) { s->cpu.p = nat_pull8(s); nat_rtl(s); }
static void demo_joypad(Snes *s) { push16(s, 0xC2F0); s->cpu.pc = 0xC33F; }
static void demo_ended(Snes *s, uint16_t how) {
  wram_set(s, W_DEMO_END, how);
  s->cpu.a = 6;
  wram_set(s, W_OUTCOME, 6);
  demo_done(s);
}
void kaw_demo_input(Snes *s) {
  Cpu *c = &s->cpu;
  uint32_t db = (uint32_t)c->db << 16;
  nat_call_long(s, 0x04C15C);
  uint16_t pad = dp_get(s, DP_JOY);
  bool pressed = (pad & 0x000F) == 1 ? (nat_r8(s, db | 0x1FBA) & 3) : (pad & 0xF0C0);
  if (pressed && dp_get(s, DP_BRIGHTNESS) == 0x0F) { demo_ended(s, 2); return; }
  uint16_t state = wram_get(s, W_DEMO_STATE);
  if (state) {
    uint16_t n = wram_get(s, W_DEMO_COUNT);
    if (n) {
      c->a = (uint16_t)(n - 1);
      wram_set(s, W_DEMO_COUNT, c->a);
      if (state == 1) { demo_done(s); return; }
      c->a = nz(s, wram_get(s, W_DEMO_PAD));
      dp_set(s, DP_JOY, c->a);
      demo_joypad(s);
      return;
    }
    wram_set(s, W_DEMO_STATE, 0);
  }
  uint16_t at = wram_get(s, W_SCRIPT_CURSOR);
  c->x = at;
  uint16_t step = nat_r16(s, DEMO_SCRIPT + at);
  if (!step) { demo_ended(s, 1); return; }
  uint16_t to = nat_r16(s, DEMO_STEPS + (uint16_t)((step - 1) << 1));
  dp_set(s, 0x08, to);
  c->a = nz(s, at);
  if (to == 0xC2F3) {                                      /* wait */
    wram_set(s, W_DEMO_COUNT, nat_r16(s, DEMO_SCRIPT + 2 + at));
    wram_set(s, W_DEMO_STATE, 1);
    c->a = (uint16_t)(at + 4);
    wram_set(s, W_SCRIPT_CURSOR, c->a);
    dp_set(s, DP_JOY_HELD, 0);
    demo_done(s);
  } else if (to == 0xC313) {                               /* hold buttons */
    uint16_t b = nat_r16(s, DEMO_SCRIPT + 2 + at);
    wram_set(s, W_DEMO_PAD, b);
    dp_set(s, DP_JOY, b);
    wram_set(s, W_DEMO_COUNT, (uint16_t)(nat_r16(s, DEMO_SCRIPT + 4 + at) - 1));
    wram_set(s, W_DEMO_STATE, 2);
    dp_add_a(s, at, 6);
    wram_set(s, W_SCRIPT_CURSOR, c->a);
    demo_joypad(s);
  } else {
    c->pc = to;                                            /* (never seen: original) */
  }
}

/* 04:C48D (jsr, from the joypad routine): B newly pressed with a leader
 * whose kind has bit 0 and the panel idle starts a unit action (jsl
 * 0E:9302, which can wait for frames: handed over at the jsl, 04:C4A6;
 * kaw_joypad_actions_guard leaves those frames to the original under
 * verify). Then X newly pressed, with dp $D2 and the panel idle, enters
 * unit picking: camera mode 2, X held, panel state 5, the pointer
 * object's parts $0158. */
static void joypad_x(Snes *s);
void kaw_joypad_after_action(Snes *s) { joypad_x(s); }
bool kaw_joypad_after_action_guard(Snes *s) { return !(s->cpu.p & (FLAG_M | FLAG_X)); }
static bool action_starts(Snes *s) {
  uint16_t x = dp_get(s, DP_LEADER);
  return (dp_get(s, DP_JOY) & SNES_PAD_B) && x != 0xFFFF && (obj_get(s, x, OBJ_KIND) & 1) && !dp_get(s, DP_PANEL_STATE);
}
bool kaw_joypad_actions_guard(Snes *s) {
  return snes_native_mode(s) != SNES_NATIVE_VERIFY || !action_starts(s);
}
void kaw_joypad_actions(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t joy = dp_get(s, DP_JOY);
  c->a = nz(s, joy & SNES_PAD_B);
  if (c->a) {
    c->x = dp_get(s, DP_LEADER);
    nat_setp(s, FLAG_C, c->x == 0xFFFF);                   /* (cpx #$ffff) */
    nat_nz16(s, (uint16_t)(c->x + 1));
    if (c->x != 0xFFFF && (c->a = nz(s, obj_get(s, c->x, OBJ_KIND) & 1)) &&
        !(c->a = nz(s, dp_get(s, DP_PANEL_STATE)))) {
      c->pc = 0xC4A6;                                      /* (jsl $0e9302: original) */
      return;
    }
  }
  joypad_x(s);
}
/* 04:C4AA (the return from the unit action's jsl, or the B tests): X newly
 * pressed enters unit picking; rts */
static void joypad_x(Snes *s) {
  Cpu *c = &s->cpu;
  c->a = nz(s, dp_get(s, DP_JOY) & SNES_PAD_X);
  if (!c->a) { nat_rts(s); return; }
  if ((c->a = nz(s, dp_get(s, 0xD2)))) { nat_rts(s); return; }
  if ((c->a = nz(s, dp_get(s, DP_PANEL_STATE)))) { nat_rts(s); return; }
  c->a = 2; wram_set(s, W_CAMERA_MODE, 2);
  hold(s, SNES_PAD_X);
  c->a = 5; dp_set(s, DP_PANEL_STATE, 5);
  c->x = nat_r16(s, (((uint32_t)c->db << 16) + 0x0126) & 0xFFFFFF);
  c->a = nz(s, 0x0158); obj_set(s, c->x, OBJ_PARTS, 0x0158);
  nat_rts(s);
}

/* 04:C5C7 (jsr, camera mode 2, while the panel is in state 7, 8 or 10;
 * guarded like the joypad routine): X leaves the mode (W_CAMERA_MODE = 1,
 * panel state 0). B assigns the unit type (04:C636), then Left / Right
 * step it. A and flags as the original. */
void kaw_camera_pick(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t st = dp_get(s, DP_PANEL_STATE);
  c->a = st;
  if (st != 7 && st != 8 && st != 0x0A) { cmp_imm(s, st, 0x000A); nat_rts(s); return; }
  uint16_t joy = dp_get(s, DP_JOY);
  c->a = nz(s, joy & SNES_PAD_X);
  if (c->a) {
    hold(s, SNES_PAD_X);
    c->a = nz(s, 1);
    wram_set(s, W_CAMERA_MODE, 1);
    dp_set(s, DP_PANEL_STATE, 0);
    nat_rts(s);
    return;
  }
  c->a = nz(s, joy & SNES_PAD_B);
  if (c->a) {                                              /* B: the unit type picked */
    nat_call_near(s, 0xC636);                              /* (04:C636) */
    joy = dp_get(s, DP_JOY);
  }
  /* left / right: the unit type selected (7E:011A, 0..6) one down / up,
   * wrapping */
  c->a = nz(s, joy & SNES_PAD_LEFT);
  if (c->a) {
    c->a = (uint16_t)(dp_get(s, DP_JOY_HELD) | SNES_PAD_LEFT); dp_set(s, DP_JOY_HELD, c->a); nz(s, c->a);
    uint16_t v = (uint16_t)(nat_r16(s, 0x00011A) - 1);
    nat_w16(s, 0x00011A, v); nz(s, v);
    if (v & 0x8000) { c->a = nz(s, 6); nat_w16(s, 0x00011A, 6); }
    nat_rts(s);
    return;
  }
  c->a = nz(s, joy & SNES_PAD_RIGHT);
  if (c->a) {
    c->a = (uint16_t)(dp_get(s, DP_JOY_HELD) | SNES_PAD_RIGHT); dp_set(s, DP_JOY_HELD, c->a); nz(s, c->a);
    c->a = (uint16_t)(nat_r16(s, 0x00011A) + 1);
    nat_w16(s, 0x00011A, c->a);
    cmp_imm(s, c->a, 0x0007);
    if (c->a == 7) nat_w16(s, 0x00011A, 0);
    nat_rts(s);
    return;
  }
  nat_rts(s);
}

/* 04:C4DB (jsr, from the joypad routine when Y is newly pressed): part
 * list 7F:646B $1855 becomes $1807; with a direction newly pressed too,
 * camera mode 1, that direction held (dp $F8), and 04:C7DE picks the
 * nearest unit that way (the test routine in dp $0E: right $C838, up
 * $C84D, down $C863, left $C824). Checked in this order: right, up,
 * down, left. */
void kaw_joypad_y(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t v = c->a = wram_get(s, W7F(0x646B));
  cmp_imm(s, v, 0x1855);
  if (v == 0x1855) { c->a = 0x1807; wram_set(s, W7F(0x646B), 0x1807); }
  uint16_t j = dp_get(s, DP_JOY);
  c->a = nz(s, j & 0x0F00);
  if (!c->a) { nat_rts(s); return; }
  wram_set(s, W_CAMERA_MODE, 1);
  static const struct { uint16_t bit, test; } dir[4] = {
    { SNES_PAD_RIGHT, 0xC838 }, { SNES_PAD_UP, 0xC84D }, { SNES_PAD_DOWN, 0xC863 }, { SNES_PAD_LEFT, 0xC824 },
  };
  int i = 0;
  for (; i < 3; i++) if ((c->a = nz(s, j & dir[i].bit))) break;
  if (i == 3) c->a = nz(s, j & SNES_PAD_DOWN);              /* (the last test: and #$0400 gave 0) */
  dp_set(s, DP_JOY_HELD, c->a = nz(s, (uint16_t)(dp_get(s, DP_JOY_HELD) | dir[i].bit)));
  c->a = dir[i].test;
  nz(s, c->a);
  dp_set(s, 0x0E, c->a);
  nat_call_long(s, 0x04C7DE);
  nat_rts(s);
}
