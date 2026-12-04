/*
 * The menu pointer and menu buttons (bank 0E / 0D), as plain C.
 *
 * In every menu screen the game makes a pointer object (a hand, template
 * $11B8, made by 0E:EF5C, W_POINTER_OBJ) and one object per button (template
 * $1238, made by 0E:EAFB; their OBJ_KIND is KIND_SELECTABLE). Each frame the
 * object loop (0E:875F) runs:
 *
 * - the pointer's handler, 0E:E98E (pointer_handler):
 *     1. when a button is newly held, it presses every button under the
 *        pointer's hot spot (pointer + 22, + 2);
 *     2. it moves the pointer (0D:ECE0, pointer_move): with the mouse it
 *        follows the mouse; with the joypad it glides one pixel a frame
 *        towards a target button, and when it's there, the d-pad picks the
 *        nearest button in that direction as the next target;
 *     3. while it moves, it leaves a trail of sparkles (template $11F8);
 * - each button's handler, 0E:EA67 (button_handler): when a pressed button
 *   is released, it gets its normal look back and its action runs (the
 *   address in OBJ_HANDLER2, by jmp ($0008)).
 *
 * These replace the original routines (registered in kaw_game.c) and are
 * checked against them in verify mode like any translation. They leave
 * memory, and the registers that matter, exactly as the original does,
 * including its scratch variables (dp $08, $0A, $0C, $2B, $2F, $45, $47 and
 * DP_CUR_OBJ, which the scans leave pointing at the last object scanned).
 * Things outside the subsystem are called as they are: the random numbers
 * (0E:9379), spawning (0E:BD56) and the mouse report (04:BD60).
 */
#include "kaw_game.h"

#define POINTER_HOT_X 0x16      /* the pointer's hot spot, from its position */
#define POINTER_HOT_Y 0x02
#define SPARKLE_TEMPLATE 0x11F8
#define CODE_MOUSE_MOTION 0x04BD60   /* jsl: mouse motion -> dp $08 (x), $0A (y) */
#define CODE_JUMP_08 0x0EEA8A        /* jmp ($0008), how a button's action runs */

static int pointer_steps = 1;        /* pointer speed (joypad), times the original */

void kaw_pointer_set_steps(int n) { pointer_steps = n < 1 ? 1 : n; }

/* 0E:E974: the buttons that press menu buttons: with the mouse ($07AB set)
 * its buttons ($1FBB), else B, Y, Select, Start, A, X of the joypad. The
 * original keeps the result in dp $08 too. */
static uint16_t menu_buttons(Snes *s) {
  uint16_t b = wram_get(s, W_POINTER_MODE) ? wram_get(s, 0x1FBB) : (uint16_t)(dp_get(s, DP_JOY) & 0xF0C0);
  dp_set(s, 0x08, b);
  return b;
}

/* 0E:E974 (jsr): menu_buttons as a routine (A, N / Z the result); charges
 * the original's time (master cycles) */
void kaw_menu_buttons(Snes *s) {
  uint16_t b = menu_buttons(s);
  s->cpu.a = b; nat_nz16(s, b);
  nat_charge(s, wram_get(s, W_POINTER_MODE) ? 224 : 264);
  nat_rts(s);
}

/* the objects in the active list, as the game's scans visit them: from the
 * last entry down to entry 1 (entry 0 is skipped) */
#define FOR_EACH_LISTED(s, idx) \
  for (uint16_t idx = (uint16_t)(dp_get(s, DP_ACTIVE_COUNT2) - 2); idx != 0; idx = (uint16_t)(idx - 2))

/* ---- pointer movement (0D:ECE0) ---- */

/* one axis of the glide: velocity +1 / -1 pixel a frame (16.16, as the
 * original: 0.99998), or 0 when the position is the target */
static void glide_axis(Snes *s, uint16_t p, int goal, int pos, int vel, int frac) {
  uint16_t d = (uint16_t)(obj_get(s, p, goal) - obj_get(s, p, pos));
  if (d == 0) { obj_set(s, p, vel, 0); obj_set(s, p, frac, 0); }
  else if (!(d & 0x8000)) { obj_set(s, p, frac, 0xFFFF); obj_set(s, p, vel, 0x0000); }
  else { obj_set(s, p, frac, 0x0001); obj_set(s, p, vel, 0xFFFF); }
}

static uint16_t abs16(uint16_t v) { return (v & 0x8000) ? (uint16_t)(-v) : v; }

/* The pointer is at its target: if the d-pad is held, pick the nearest
 * selectable object in that direction (by |dx| + |dy| from the pointer's
 * search point) and glide towards it. Returns false when there's none (then
 * the pointer doesn't move this frame). */
static bool pick_next_button(Snes *s, uint16_t p) {
  uint16_t joy = dp_get(s, DP_JOY);
  uint16_t sx = (uint16_t)(obj_get(s, p, OBJ_X) + 0x0F), sy = (uint16_t)(obj_get(s, p, OBJ_Y) - 5);
  dp_set(s, 0x08, sx);
  dp_set(s, 0x0A, sy);
  uint16_t best = 0xFFFF, best_dist = 0x7FFF;
  dp_set(s, 0x45, best);
  dp_set(s, 0x47, best_dist);
  FOR_EACH_LISTED(s, i) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    dp_set(s, DP_CUR_OBJ, o);
    if (obj_get(s, o, OBJ_KIND) != KIND_SELECTABLE) continue;
    uint16_t ox = obj_get(s, o, OBJ_X), oy = obj_get(s, o, OBJ_Y);
    if (joy & SNES_PAD_DOWN) { if (sy >= oy) continue; }        /* must be below */
    else if (joy & SNES_PAD_UP) { if (oy >= sy) continue; }     /* above */
    if (joy & SNES_PAD_RIGHT) { if (sx >= ox) continue; }       /* to the right */
    else if (joy & SNES_PAD_LEFT) { if (ox >= sx) continue; }   /* to the left */
    if (o == best) continue;
    uint16_t dx = abs16((uint16_t)(ox - sx));
    dp_set(s, 0x0C, dx);
    uint16_t dist = (uint16_t)(abs16((uint16_t)(oy - sy)) + dx);
    if (dist >= best_dist) continue;
    best_dist = dist; best = o;
    dp_set(s, 0x47, dist);
    dp_set(s, 0x45, o);
    dp_set(s, 0x2B, ox);
    dp_set(s, 0x2F, oy);
  }
  s->cpu.y = 0;                                  /* (the scan's index ends at 0) */
  if ((best & 0x8000) || best_dist == 0) return false;
  obj_set(s, p, OBJ_GOAL_X, (uint16_t)(dp_get(s, 0x2B) - 0x0F));
  obj_set(s, p, OBJ_GOAL_Y, (uint16_t)(dp_get(s, 0x2F) + 5));
  obj_set(s, p, OBJ_VX_FRAC, (uint16_t)(obj_get(s, p, OBJ_VX_FRAC) + 1));   /* start gliding */
  return true;
}

/* position += velocity, 16.16 (0E:8D29) */
static void apply_velocity(Snes *s, uint16_t p) {
  uint32_t y = ((uint32_t)obj_get(s, p, OBJ_Y) << 16 | obj_get(s, p, OBJ_Y_FRAC)) +
               ((uint32_t)obj_get(s, p, OBJ_VY) << 16 | obj_get(s, p, OBJ_VY_FRAC));
  uint32_t x = ((uint32_t)obj_get(s, p, OBJ_X) << 16 | obj_get(s, p, OBJ_X_FRAC)) +
               ((uint32_t)obj_get(s, p, OBJ_VX) << 16 | obj_get(s, p, OBJ_VX_FRAC));
  obj_set(s, p, OBJ_Y_FRAC, (uint16_t)y); obj_set(s, p, OBJ_Y, (uint16_t)(y >> 16));
  obj_set(s, p, OBJ_X_FRAC, (uint16_t)x); obj_set(s, p, OBJ_X, (uint16_t)(x >> 16));
}

/* keep the pointer on screen: x 17-212, y 17-194; at a limit it stops */
static void clamp_axis(Snes *s, uint16_t p, int pos, int vel, int frac, uint16_t max) {
  uint16_t v = obj_get(s, p, pos);
  if ((v & 0x8000) || v < 0x11) v = 0x11;
  else if (v >= max) v = max;
  else return;
  obj_set(s, p, pos, v);
  obj_set(s, p, vel, 0);
  obj_set(s, p, frac, 0);
}

static void pointer_move(Snes *s, uint16_t p) {
  if (wram_get(s, W_POINTER_MODE)) {
    /* the mouse: follow its motion (the velocity holds the motion, so the
     * sparkles show) */
    s->cpu.x = p;
    nat_call_long(s, CODE_MOUSE_MOTION);
    uint16_t dx = dp_get(s, 0x08), dy = dp_get(s, 0x0A);
    int ax, ay;
    if (kaw_rts_menu_pointer(s, &ax, &ay)) {   /* mouse & keyboard: the hot spot where the computer's pointer is */
      dx = (uint16_t)(ax - POINTER_HOT_X - (int16_t)obj_get(s, p, OBJ_X));
      dy = (uint16_t)(ay - POINTER_HOT_Y - (int16_t)obj_get(s, p, OBJ_Y));
    }
    obj_set(s, p, OBJ_X, (uint16_t)(obj_get(s, p, OBJ_X) + dx));
    obj_set(s, p, OBJ_Y, (uint16_t)(obj_get(s, p, OBJ_Y) + dy));
    obj_set(s, p, OBJ_VX, 0); obj_set(s, p, OBJ_VX_FRAC, dx);
    obj_set(s, p, OBJ_VY, 0); obj_set(s, p, OBJ_VY_FRAC, dy);
  } else {
    bool moving = obj_get(s, p, OBJ_VX_FRAC) | obj_get(s, p, OBJ_VY_FRAC);
    if (moving) {
      glide_axis(s, p, OBJ_GOAL_X, OBJ_X, OBJ_VX, OBJ_VX_FRAC);
      glide_axis(s, p, OBJ_GOAL_Y, OBJ_Y, OBJ_VY, OBJ_VY_FRAC);
      moving = obj_get(s, p, OBJ_VX_FRAC) | obj_get(s, p, OBJ_VY_FRAC);
    }
    if (moving || pick_next_button(s, p)) apply_velocity(s, p);
  }
  clamp_axis(s, p, OBJ_Y, OBJ_VY_FRAC, OBJ_VY, 0x00C2);
  clamp_axis(s, p, OBJ_X, OBJ_VX, OBJ_VX_FRAC, 0x00D4);
}

/* ---- pressing ---- */

/* every selectable object under the pointer's hot spot is pressed: it looks
 * pressed (tile + 2) and OBJ_STATE = 2; a toggle button that is on (OBJ_GOAL_X
 * = kind, OBJ_GOAL_Y = on) is switched off instead (tile - 2) */
static void press_buttons_under(Snes *s, uint16_t p) {
  uint16_t hx = (uint16_t)(obj_get(s, p, OBJ_X) + POINTER_HOT_X), hy = (uint16_t)(obj_get(s, p, OBJ_Y) + POINTER_HOT_Y);
  dp_set(s, 0x08, hx);
  dp_set(s, 0x0A, hy);
  FOR_EACH_LISTED(s, i) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    dp_set(s, DP_CUR_OBJ, o);
    if (obj_get(s, o, OBJ_KIND) != KIND_SELECTABLE) continue;
    uint16_t dx = (uint16_t)(hx - obj_get(s, o, OBJ_X)), dy = (uint16_t)(hy - obj_get(s, o, OBJ_Y));
    if ((dx & 0x8000) || dx >= 16 || (dy & 0x8000) || dy >= 16) continue;
    obj_set(s, o, OBJ_STATE, 2);
    if (obj_get(s, o, OBJ_GOAL_X) && obj_get(s, o, OBJ_GOAL_Y)) {
      obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) - 2));
      obj_set(s, o, OBJ_GOAL_Y, 0);
    } else {
      obj_set(s, o, OBJ_TILE, (uint16_t)(obj_get(s, o, OBJ_TILE) + 2));
      obj_set(s, o, OBJ_GOAL_Y, 1);
    }
    dp_set(s, DP_JOY_HELD, 1);
  }
  s->cpu.y = 0;
}

/* a sparkle near the pointer: x + 19-22, y - 3..0 (random; the original's
 * additions carry in the random routine's carry, kept here) */
static void sparkle(Snes *s, uint16_t p) {
  Cpu *c = &s->cpu;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t x = (uint16_t)((dp_get(s, DP_RANDOM) & 3) + obj_get(s, p, OBJ_X) + ((c->p & FLAG_C) ? 1 : 0) + 0x13);
  dp_set(s, 0x08, x);
  c->x = p;
  nat_call_near(s, CODE_RANDOM & 0xFFFF);
  uint16_t y = (uint16_t)((dp_get(s, DP_RANDOM) & 3) + obj_get(s, p, OBJ_Y) + ((c->p & FLAG_C) ? 1 : 0) - 3);
  dp_set(s, 0x0A, y);
  c->a = y;
  c->x = SPARKLE_TEMPLATE;
  nat_call_near(s, CODE_SPAWN & 0xFFFF);
  uint16_t o = c->x;
  if (o == 0xFFFF) return;
  obj_set(s, o, OBJ_X, dp_get(s, 0x08));
  obj_set(s, o, OBJ_Y, dp_get(s, 0x0A));
  obj_set(s, o, OBJ_ANIM_STEP, 1);
  obj_set(s, o, OBJ_ANIM_PERIOD, 3);
  obj_set(s, o, OBJ_DRAW, 0x0040);
  c->a = 0x0040;
}

/* 0E:E98E: the pointer's state handler (X = the pointer); leaves to 0E:877D */
void kaw_pointer_handler(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t p = c->x;
  if (!dp_get(s, DP_JOY_HELD) && menu_buttons(s)) press_buttons_under(s, p);
  int steps = wram_get(s, W_POINTER_MODE) ? 1 : pointer_steps;
  for (int i = 0; i < steps; i++) pointer_move(s, p);
  c->x = p;
  uint16_t speed = (uint16_t)(obj_get(s, p, OBJ_VX_FRAC) + obj_get(s, p, OBJ_VY_FRAC));
  c->a = speed;
  if (speed) sparkle(s, p);
  jump_to(s, CODE_NEXT_OBJECT);
}

/* 0E:EA67: a menu button's state handler (X = the button). When it's
 * pressed and no button is held any more: it gets its normal look back
 * (press-and-release buttons), and its action runs (0E:EA8A jmp ($0008)
 * with dp $08 = the action). Else on to the next object. */
void kaw_button_handler(Snes *s) {
  Cpu *c = &s->cpu;
  uint16_t b = c->x;
  uint16_t state = obj_get(s, b, OBJ_STATE);
  if (!state) { c->a = 0; nat_nz16(s, 0); jump_to(s, CODE_NEXT_OBJECT); return; }
  uint16_t held = menu_buttons(s);
  if (held) { c->a = held; nat_nz16(s, held); jump_to(s, CODE_NEXT_OBJECT); return; }
  if (!obj_get(s, b, OBJ_GOAL_X)) {             /* press and release: back to the normal look */
    uint16_t t = obj_get(s, b, OBJ_TILE), r = (uint16_t)(t - 2);
    obj_set(s, b, OBJ_TILE, r);
    nat_setp(s, FLAG_C, t >= 2);                 /* (sec ; sbc #2 sets C and V) */
    nat_setp(s, FLAG_V, (t ^ 2) & (t ^ r) & 0x8000);
  }
  obj_set(s, b, OBJ_STATE, 0);
  dp_set(s, DP_JOY_HELD, 0);
  uint16_t action = obj_get(s, b, OBJ_HANDLER2);
  dp_set(s, 0x08, action);
  c->a = action; nat_nz16(s, action);
  jump_to(s, CODE_JUMP_08);
}
