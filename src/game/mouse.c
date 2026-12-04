/*
 * The SNES Mouse in levels (bank 04), as plain C. docs/MOUSE.md.
 *
 * Mouse driver state (low WRAM, read through DB as the original does):
 *   $1FB1 the auto-read low byte (signature in bits 0-3, buttons in 6-7)
 *   $1FB4 mouse seen, $1FB8 / $1FB9 vertical / horizontal motion (sign +
 *   7 bits), $1FBA buttons (bit 0 left, bit 1 right), $1FBB buttons on the
 *   frame they change (else 0), $1FBC the buttons last seen, $1FBD / $1FBF
 *   the pointer's screen x / y, $1FC2 the pointer object, $1FC4 the marker.
 */
#include <math.h>
#include "kaw_game.h"

enum {
  M_RAW = 0x1FB1, M_SEEN = 0x1FB4, M_DY = 0x1FB8, M_DX = 0x1FB9,
  M_BUTTONS = 0x1FBA, M_PRESSED = 0x1FBB, M_LAST = 0x1FBC,
  M_X = 0x1FBD, M_Y = 0x1FBF, M_FIRST = 0x1FC1, M_POINTER = 0x1FC2, M_MARKER = 0x1FC4,
};
static uint32_t dbw(Snes *s, uint16_t a) { return ((uint32_t)s->cpu.db << 16) | a; }
static uint8_t m8(Snes *s, uint16_t a) { return nat_r8(s, dbw(s, a)); }
static void m8_set(Snes *s, uint16_t a, uint8_t v) { nat_w8(s, dbw(s, a), v); }
static uint16_t m16(Snes *s, uint16_t a) { return nat_r16(s, dbw(s, a)); }
static void m16_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, dbw(s, a), v); }
/* rol on a byte in memory through the carry */
static bool rol8(Snes *s, uint16_t a, bool carry) {
  uint8_t v = m8(s, a);
  m8_set(s, a, (uint8_t)((v << 1) | carry));
  return v & 0x80;
}

/* 04:C15C (jsl, each frame in mouse mode): read the mouse. Waits for the
 * joypad auto-read to finish (still busy: handed to the original, which
 * waits). No signature in the auto-read: the state is cleared. Mouse just
 * plugged in: noted ($1FB4, $1FC1). Else 16 motion bits from $4016 (vertical
 * then horizontal), the buttons, and the buttons on the frame they change.
 * On the first frame (04:C1D9) the mouse's speed setting. php / plp; sep
 * #$30 leaves X and Y's high bytes 0. */
void kaw_mouse_read(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p;
  c->p |= FLAG_M | FLAG_X;                                 /* sep #$30 */
  c->x &= 0x00FF; c->y &= 0x00FF;
  if (nat_r8(s, 0x004212) & 1) {                           /* auto-read busy: the original waits */
    nat_push8(s, p0);
    c->pc = 0xC15F;
    return;
  }
  c->x = 0;
  uint8_t raw = nat_r8(s, 0x004218);
  m8_set(s, M_RAW, raw);                                   /* 04:C17B */
  if ((raw & 0x0F) != 1) {
    c->a = (uint16_t)((c->a & 0xFF00) | (raw & 0x0F));
    for (uint16_t a = M_SEEN; a <= M_LAST; a++) if (a == M_SEEN || a >= M_DY) m8_set(s, a, 0);
  } else if (!m8(s, M_SEEN)) {
    c->a = (uint16_t)((c->a & 0xFF00) | 1);
    m8_set(s, M_SEEN, 1);
    m8_set(s, M_FIRST, 1);
  } else {
    bool carry = false;
    for (int i = 0; i < 16; i++) {
      carry = nat_r8(s, 0x004016) & 1;                     /* lda $4016 ; lsr */
      carry = rol8(s, M_DX, carry);
      carry = rol8(s, M_DY, carry);
    }
    c->y = 0;
    m8_set(s, M_BUTTONS, 0);
    carry = rol8(s, M_RAW, carry); carry = rol8(s, M_BUTTONS, carry);
    carry = rol8(s, M_RAW, carry); rol8(s, M_BUTTONS, carry);
    uint8_t b = m8(s, M_BUTTONS);
    if (b == m8(s, M_LAST)) { m8_set(s, M_PRESSED, 0); c->a = (uint16_t)(c->a & 0xFF00); }
    else { m8_set(s, M_PRESSED, b); m8_set(s, M_LAST, b); c->a = (uint16_t)((c->a & 0xFF00) | b); }
  }
  uint8_t first = m8(s, M_FIRST);
  c->a = (uint16_t)((c->a & 0xFF00) | first);
  if (first) { nat_call_near(s, 0xC1D9); m8_set(s, M_FIRST, 0); }
  c->p = p0;                                               /* plp */
  nat_rtl(s);
}

/* 04:C1D9 (jsr, from 04:C15C on the mouse's first frame): set the mouse's
 * speed to $1FB6: while the mouse is there ($1FB3), up to 16 times: a read
 * with the latch held (the mouse steps its speed), then a fresh latch, 10
 * bits skipped and the 2 speed bits into $1FB7; done when they match. Not
 * there, or no match: $1FB7 = $80. php / plp; sep #$30 leaves X and Y's high
 * bytes 0. */
void kaw_mouse_speed(Snes *s) {
  Cpu *c = &s->cpu;
  uint8_t p0 = c->p;
  c->p |= FLAG_M | FLAG_X;                                 /* sep #$30 */
  c->x &= 0x00FF; c->y &= 0x00FF;
  uint8_t a = m8(s, 0x1FB3);
  bool done = false;
  if (a) {
    m8_set(s, 0x1FB2, 0x10);
    do {
      nat_w8(s, 0x004016, 0x01);                           /* C1E6 */
      nat_r8(s, 0x004016);
      nat_w8(s, 0x004016, 0x00);
      nat_w8(s, 0x004016, 0x01);
      nat_w8(s, 0x004016, 0x00);
      m8_set(s, 0x1FB7, 0x00);
      for (int i = 0; i < 10; i++) nat_r8(s, 0x004016);
      c->y = 0;
      for (int i = 0; i < 2; i++) {
        bool carry = nat_r8(s, 0x004016) & 1;              /* lda $4016 ; lsr ; rol $1fb7 */
        rol8(s, 0x1FB7, carry);
      }
      a = m8(s, 0x1FB7);
      if (a == m8(s, 0x1FB6)) { done = true; break; }
      m8_set(s, 0x1FB2, (uint8_t)(m8(s, 0x1FB2) - 1));
    } while (m8(s, 0x1FB2));
  }
  if (!done) { a = 0x80; m8_set(s, 0x1FB7, 0x80); }
  c->a = (uint16_t)((c->a & 0xFF00) | a);
  c->p = p0;                                               /* plp */
  nat_rts(s);
}

/* 04:BD64 (jsr): the motion counts as signed numbers: dp $08 = x, $0A = y */
static void motion(Snes *s) {
  Cpu *c = &s->cpu;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (int axis = 0; axis < 2; axis++) {
    uint16_t raw = m16(s, axis ? M_DY : M_DX), v = raw & 0x007F;
    if (raw & 0x0080) v = (uint16_t)-v;
    dp_set(s, axis ? 0x0A : 0x08, v);
    c->a = v;
  }
  nat_nz16(s, c->a);
}
void kaw_mouse_motion(Snes *s) { motion(s); nat_rts(s); }

/* pointer coordinate a kept within [lo, hi]; how far it went past goes to
 * dp `excess` (left alone when inside). Flags as the original's tests. */
static void clamp_axis(Snes *s, uint16_t a, uint16_t lo, uint16_t hi, int excess) {
  uint16_t v = m16(s, a);
  if (v & 0x8000) { dp_set(s, excess, v); m16_set(s, a, lo); return; }
  nat_setp(s, FLAG_C, v >= lo);
  if (v < lo) { dp_set(s, excess, nat_adc16(s, v, (uint16_t)~lo, true)); m16_set(s, a, lo); return; }
  nat_setp(s, FLAG_C, v >= hi);
  if (v >= hi) { dp_set(s, excess, nat_adc16(s, v, (uint16_t)~hi, true)); m16_set(s, a, hi); }
}
/* put the pointer object at the pointer */
static void place_pointer(Snes *s) {
  Cpu *c = &s->cpu;
  c->x = m16(s, M_POINTER);
  /* (mouse & keyboard: the crosshair, 16 x 16 with its corner at the object,
   * is centred on the point that clicks) */
  int shift = kaw_rts_on(s) ? 8 : 0;
  obj_set(s, c->x, OBJ_X, (uint16_t)(m16(s, M_X) - shift));
  c->a = m16(s, M_Y);
  obj_set(s, c->x, OBJ_Y, (uint16_t)(c->a - shift));
  nat_nz16(s, c->a);
}
/* ---- the pointer over the whole window (an enhancement) ----
 *
 * While a front end draws the zoomed view (widescreen or zoom: the game's
 * 256 x 224 screen is then only part of the window, off centre near a
 * level's ends, smaller when zoomed out), the pointer lives in the window:
 * `fx, fy` in pixels of the frame at zoom 1 (fw x 224; the status bar is
 * its centred 256 columns from line $A8 down). Each frame it moves by the
 * mouse's counts and is kept inside the frame (6..fw-16, 14..210, as the
 * game's 6..$F0, $0E..$D2), then turned into the game's screen coordinates
 * ($1FBD / $1FBF): over the status bar, the status bar's own; elsewhere, the
 * play view's through the zoom (so they can be beyond 0..255, and below $A8
 * beside the status bar). The game's row test reads dp $2F (the y before
 * the move): it gets the row the pointer is really on. The game's clamps
 * leave the pointer alone then (04:BCEC), and with the right button held
 * (04:BB59) the view scrolls at the window's edges instead of the game's.
 * Pointing, the arrow and picking use positions relative to the leader and
 * the camera, so they work anywhere. wide.c draws the pointer there. */
static struct {
  bool on;                      /* the zoomed view is drawn (kaw_mouse_view) */
  double gx0, gy0, zoom, fw;    /* the view: screen position of the frame's top-left, zoom, width */
  bool have;                    /* fx, fy known */
  double fx, fy;                /* the pointer in the frame */
  bool hud;                     /* over the status bar */
  int ex, ey;                   /* right button held: how far past the edges (game pixels) */
} V;

void kaw_mouse_view(Snes *s, bool on, double gx0, double gy0, double zoom, double fw) {
  (void)s;
  if (!on || zoom <= 0 || fw < SNES_WIDTH) { V.on = V.have = false; return; }
  V.on = true; V.gx0 = gx0; V.gy0 = gy0; V.zoom = zoom; V.fw = fw;
}

bool kaw_mouse_wide(Snes *s, bool *hud) {
  (void)s;
  if (hud) *hud = V.hud;
  return V.on && V.have;
}

void kaw_mouse_frame_to_game(Snes *s, double fx, double fy, double fw, int *x, int *y, bool *hud) {
  (void)s;
  if (V.on) fw = V.fw;
  double hx0 = (fw - SNES_WIDTH) / 2;
  *hud = fx >= hx0 && fx < hx0 + SNES_WIDTH && fy >= 0xA8;
  if (*hud || !V.on) { *x = (int)floor(fx - hx0); *y = (int)floor(fy); }
  else { *x = (int)floor(V.gx0 + fx / V.zoom); *y = (int)floor(V.gy0 + fy / V.zoom); }
}

double kaw_mouse_view_zoom(Snes *s) { (void)s; return V.on ? V.zoom : 1; }

/* moves the pointer in the frame by (dx, dy) and sets $1FBD / $1FBF; returns
 * the y for the game's row test */
static uint16_t wide_move(Snes *s, int dx, int dy) {
  double hx0 = (V.fw - SNES_WIDTH) / 2;
  if (!V.have) {                                 /* from where the game has it */
    int x = (int16_t)m16(s, M_X), y = (int16_t)m16(s, M_Y);
    if (y >= 0xA8) { V.fx = x + hx0; V.fy = y; }
    else { V.fx = (x - V.gx0) * V.zoom; V.fy = (y - V.gy0) * V.zoom; }
    V.have = true;
  }
  double fx = V.fx + dx, fy = V.fy + dy;
  V.ex = V.ey = 0;
  bool scroll = !V.hud && (m8(s, M_BUTTONS) & 2) && nat_r16(s, 0x7F646F) == 1;
  if (scroll) {
    /* as 04:BB5D: past a threshold the pointer goes to the edge and the view
     * scrolls by how far past it was (so it keeps scrolling at the edge) */
    double t[4] = { 13, V.fw - 29, 20, 143 }, e[4] = { 8, V.fw - 24, 15, 148 };
    double ex = fx < t[0] ? fx - t[0] : fx >= t[1] ? fx - t[1] : 0;
    double ey = fy < t[2] ? fy - t[2] : fy >= t[3] ? fy - t[3] : 0;
    if (ex) fx = ex < 0 ? e[0] : e[1];
    if (ey) fy = ey < 0 ? e[2] : e[3];
    V.ex = (int)lround(ex / V.zoom); V.ey = (int)lround(ey / V.zoom);
  } else {
    fx = fx < 6 ? 6 : fx > V.fw - 16 ? V.fw - 16 : fx;
    fy = fy < 14 ? 14 : fy > 210 ? 210 : fy;
  }
  V.fx = fx; V.fy = fy;
  V.hud = fx >= hx0 && fx < hx0 + SNES_WIDTH && fy >= 0xA8;
  int x, y;
  if (V.hud) { x = (int)(fx - hx0); y = (int)fy; }
  else { x = (int)floor(V.gx0 + fx / V.zoom); y = (int)floor(V.gy0 + fy / V.zoom); }
  m16_set(s, M_X, (uint16_t)x);
  m16_set(s, M_Y, (uint16_t)y);
  return V.hud || y < 0xA8 ? (uint16_t)y : 0x00A7;
}

/* 04:BB59 (inside 04:BB06; an enhancement, never verified): with the right
 * button held, the pointer is kept away from the screen's edges (x $0D-$E3,
 * y $14-$8F) and the view scrolls by how far past it went (dp $0C / $0E,
 * added at 04:BBC3). Over the whole window: wide_move did it. Otherwise the
 * original goes on after this instruction (stz $0c). */
void kaw_mouse_scroll(Snes *s) {
  Cpu *c = &s->cpu;
  if ((V.on && V.have) || kaw_rts_on(s)) {
    if (kaw_rts_on(s)) V.ex = V.ey = 0;
    dp_set(s, 0x0C, (uint16_t)V.ex);
    dp_set(s, 0x0E, (uint16_t)V.ey);
    c->pc = 0xBBC3;
    return;
  }
  if (c->p & FLAG_M) nat_w8(s, (uint16_t)(c->d + 0x0C), 0);
  else dp_set(s, 0x0C, 0);
  c->pc = 0xBB5B;
}

/* 04:BCEC (jsr): the pointer kept on screen (x 6-$F0, y $0E-$D2) */
static void clamp(Snes *s) {
  if ((V.on && V.have) || kaw_rts_on(s)) { place_pointer(s); return; }   /* (wide_move kept it in the window) */
  clamp_axis(s, M_X, 0x0006, 0x00F0, 0x0C);
  clamp_axis(s, M_Y, 0x000E, 0x00D2, 0x0E);
  place_pointer(s);
}
void kaw_mouse_clamp(Snes *s) { clamp(s); nat_rts(s); }

/* 04:BF36: a distance as a direction code: 0 = 20 or more ahead, 2 = 13 or
 * more behind, 1 = close */
static uint16_t direction(Snes *s, uint16_t d) {
  if (d & 0x8000) { d ^= 0xFFFF; nat_setp(s, FLAG_C, d >= 0x0D); return d >= 0x0D ? 2 : 1; }
  nat_setp(s, FLAG_C, d >= 0x14);
  return d >= 0x14 ? 0 : 1;
}

/* 04:BB06 (jsl, each frame in a level in mouse mode): the pointer moves by
 * the mouse's motion; then, by the row the pointer was on:
 *   the play area: the pointer is an arrow pointing from the leader towards
 *     it (8 directions, table 00:8F75); a left click gives the leader that
 *     direction's command (00:8F77); the right button held scrolls at the
 *     screen's edges and lets a left click pick the unit under the pointer;
 *   the status bar (y >= $A8): the pointer is a hand; on its bottom row (y >=
 *     $BF) it picks the unit type under it (DB $011A); clicks there act on
 *     the leader or enter unit picking (camera mode 2).
 * Frames with a click (the buttons changing), the right button held over the
 * play area, the pointer on the bottom row, or no leader weren't all seen
 * natively in testing: they hand over to the original after the pointer has
 * moved (at 04:BB27). */
void kaw_mouse_level(Snes *s) {
  Cpu *c = &s->cpu;
  m16_set(s, 0x1FB6, 2);
  uint16_t y_was = m16(s, M_Y);
  dp_set(s, 0x2F, y_was);
  motion(s);
  c->x = m16(s, M_MARKER);                                 /* 04:BE71 */
  obj_set(s, c->x, OBJ_PARTS, 0x0E8B);
  if (kaw_rts_on(s)) {                                     /* (mouse & keyboard: rts.c) */
    y_was = kaw_rts_place(s);
    dp_set(s, 0x2F, y_was);
    kaw_rts_frame(s);
    c->a = m16(s, M_Y);
  } else if (V.on) {                                       /* (the whole window) */
    y_was = wide_move(s, (int16_t)dp_get(s, 0x08), (int16_t)dp_get(s, 0x0A));
    dp_set(s, 0x2F, y_was);
    c->a = m16(s, M_Y);
  } else {
    m16_set(s, M_X, nat_adc16(s, m16(s, M_X), dp_get(s, 0x08), false));
    c->a = nat_adc16(s, m16(s, M_Y), dp_get(s, 0x0A), false);
    m16_set(s, M_Y, c->a);
  }
  nat_call_near(s, 0xC1D9);
  place_pointer(s);
  int row = (y_was & 0x8000) || y_was < 0x00A8 ? 0 : y_was < 0x00BF ? 1 : 2;
  bool press = m8(s, M_PRESSED) != 0, right = m8(s, M_BUTTONS) & 2;
  uint16_t leader = dp_get(s, DP_LEADER);
  if (press || row == 2 || (row == 0 && (right || leader == 0xFFFF))) {
    c->pc = 0xBB27;                                        /* (the original goes on) */
    return;
  }
  if (!(y_was & 0x8000)) nat_setp(s, FLAG_C, row != 0);    /* (cmp #$bf, cmp #$a8) */
  clamp(s);
  if (row == 0) {                                          /* 04:BBF4: the arrow */
    dp_set(s, 0x2B, obj_get(s, leader, OBJ_X));
    dp_set(s, 0x2F, obj_get(s, leader, OBJ_Y));
    uint16_t p = m16(s, M_POINTER);
    dp_set(s, 0x45, nat_adc16(s, obj_get(s, p, OBJ_X), dp_get(s, DP_CAMERA_X), false));
    dp_set(s, 0x47, nat_adc16(s, obj_get(s, p, OBJ_Y), dp_get(s, DP_CAMERA_Y), false));
    dp_set(s, 0x08, nat_adc16(s, dp_get(s, 0x45), (uint16_t)~dp_get(s, 0x2B), true));
    dp_set(s, 0x0A, nat_adc16(s, dp_get(s, 0x47), (uint16_t)~dp_get(s, 0x2F), true));
    dp_set(s, 0x0C, direction(s, dp_get(s, 0x08)));
    uint16_t k = (uint16_t)((((direction(s, dp_get(s, 0x0A)) << 2) | dp_get(s, 0x0C)) << 2));
    nat_setp(s, FLAG_C, false);                            /* (the last asl) */
    dp_set(s, 0x08, nat_r16(s, 0x008F77 + k));
    c->x = p;
    obj_set(s, p, OBJ_PARTS, nat_r16(s, 0x008F75 + k));
  } else {
    obj_set(s, c->x, OBJ_PARTS, 0x0065);                   /* the hand */
  }
  c->a = 0;                                                /* (no click: and gives 0) */
  nat_setp(s, FLAG_Z, true); nat_setp(s, FLAG_N, false);
  nat_rtl(s);
}
