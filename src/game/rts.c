/*
 * Mouse & keyboard controls, like a modern RTS (an enhancement: a third
 * input type next to the joypad and the SNES Mouse; docs/MOUSE.md).
 *
 * The game runs with the SNES Mouse plugged in, so its status bar works as
 * with the original mouse; the front end sends the computer's pointer (an
 * absolute position, no capture), its three buttons and some keys
 * (kaw_rts_input). Each frame the game reads the mouse (04:BB06,
 * kaw_mouse_level), this layer places the pointer there and:
 *   - over the status bar, hands the clicks to the game's own handling
 *     (actions, unit types, the pause box), as the SNES Mouse's buttons;
 *   - over the play area, turns them into the game's own actions, through
 *     the routines the joypad and the mouse use:
 *       left click on a unit: it becomes the leader (its troop follows it;
 *         a unit that follows another stands for its troop's free unit, as
 *         04:BEFA does); on the tent: unit picking (as X on the joypad);
 *       right click: the leader walks towards the point (04:BFD9 / BFDD,
 *         with the up / down intent 04:BFE1 / BFE5 when it's above or
 *         below) and halts there (04:BFC1);
 *       middle drag, the window's edges, W A S D: a free camera (camera
 *         mode 7, held), back to following the leader when a unit is
 *         selected or Space is pressed.
 * Escape / Enter (the pause key) clicks the status bar's pause box.
 *
 * The game's logic is untouched: the routines called are the game's own.
 * The state here (the pointer, the order in progress) is outside the
 * game's memory.
 */
#include <math.h>
#include <stdlib.h>
#include "kaw_util.h"

enum {
  M_BUTTONS = 0x1FBA, M_PRESSED = 0x1FBB, M_X = 0x1FBD, M_Y = 0x1FBF,
};
#define CAMERA_MODE 0x7F646F
#define CAMERA_HOLD 0x7F6471
#define EDGE 8                  /* frame pixels from the window's edge that scroll */
#define SCROLL 6                /* camera pixels per game frame (keys, edges; the game runs every other frame) */
#define PICK_RANGE 0x12         /* as 04:BE8C: |dx| + |dy| below this */
/* a unit's position is its body's top-left: the middle is about 8 pixels down
 * and right of it (measured on the king: 10 x 16 pixels), the feet 15 down */
#define UNIT_MID 8
#define UNIT_FEET_Y 15
#define SHOW_ORDER 45           /* frames the marker of an order without a goal shows */
#define ORDER_STUCK 90          /* a move order gives up when the leader hasn't moved for this long */

/* A move order: the unit walks until its middle gets to x, then it's halted. Orders
 * belong to units, not to the selection: the unit goes on to its point (and is
 * halted there) when another one is selected. */
typedef struct { uint16_t unit, type; int x, y, dir, last_x, still; } Order;
#define MAX_ORDERS 16

static struct {
  bool on;
  double fx, fy;                /* the pointer in frame pixels at zoom 1 */
  double fw;                    /* the frame's width (256 without the zoomed view) */
  bool inside;                  /* over the window */
  int held, pressed;            /* buttons held / pressed since the game last read them */
  int keys, keys_pressed;
  double drag_x, drag_y;        /* middle drag since the game last read it (frame pixels) */
  double last_fx, last_fy;
  bool hud;                     /* the pointer is over the status bar */
  bool free_camera;
  uint64_t level_frame;         /* the frame kaw_rts_frame last ran (0: not in a level) */
  uint64_t input_frame;         /* the frame count at the last kaw_rts_input */
  int device_pressed;           /* SNES Mouse buttons pressed since the last frame ran (menus) */
  /* the move order in progress */
  Order orders[MAX_ORDERS]; int norders;
  int order_shown;              /* frames left to show the order's marker without a goal */
  /* unit picking (the tent's panel) */
  bool picking;                 /* idle, with the leader below */
  uint16_t pick_leader; int hud_press;     /* frames since a left click on the status bar (while it counts) */
  bool pending; int pending_x, pending_y, pending_frames;   /* a left click while the panel opens */
  /* the order's marker and path (kaw_rts_path), also for orders without a goal */
  uint16_t show_unit, show_type; int show_frames, show_x, show_y;
} R;

static uint32_t dbw(Snes *s, uint16_t a) { return ((uint32_t)s->cpu.db << 16) | a; }
static uint16_t m16(Snes *s, uint16_t a) { return nat_r16(s, dbw(s, a)); }
static void m16_set(Snes *s, uint16_t a, uint16_t v) { nat_w16(s, dbw(s, a), v); }
static void m8_set(Snes *s, uint16_t a, uint8_t v) { nat_w8(s, dbw(s, a), v); }
static uint16_t obj(Snes *s, uint16_t o, uint16_t f) { return nat_r16(s, dbw(s, (uint16_t)(o + f))); }
static int16_t sx16(uint16_t v) { return (int16_t)v; }

/* a level's frames read the mouse through kaw_rts_frame; elsewhere (menus,
 * the pause menu) the game reads the SNES Mouse's buttons */
static bool in_level(Snes *s) { return R.level_frame && snes_frame_count(s) <= R.level_frame + 2; }

/* (front ends call it before each frame and on each mouse or key event, so
 * presses shorter than a frame count: they're kept until a frame has run) */
void kaw_rts_input(Snes *s, bool on, double fx, double fy, double fw, bool inside, int buttons, int keys) {
  on = on && snes_native_mode(s) == SNES_NATIVE_ON;
  if (!on) { R.on = false; R.norders = 0; R.show_frames = 0; R.free_camera = false; R.level_frame = 0; return; }
  uint64_t frame = snes_frame_count(s);
  if (frame != R.input_frame) {                             /* a frame ran since the last call */
    R.input_frame = frame;
    R.device_pressed = 0;
    if (!in_level(s)) { R.pressed = R.keys_pressed = 0; R.drag_x = R.drag_y = 0; }   /* (not for a level later) */
  }
  if (!R.on) { R.held = buttons; R.keys = keys; R.pressed = R.keys_pressed = 0; R.last_fx = fx; R.last_fy = fy; }
  R.on = true;
  R.pressed |= buttons & ~R.held;
  R.keys_pressed |= keys & ~R.keys;
  if ((buttons & KAW_RTS_MIDDLE) && (R.held & KAW_RTS_MIDDLE)) {
    R.drag_x += fx - R.last_fx;
    R.drag_y += fy - R.last_fy;
  }
  R.held = buttons;
  R.keys = keys;
  R.fx = fx; R.fy = fy; R.fw = fw > 0 ? fw : SNES_WIDTH; R.inside = inside;
  R.last_fx = fx; R.last_fy = fy;
  /* the SNES Mouse: no motion (the pointer is placed); its buttons in menus,
   * a press held until a frame has seen it */
  R.device_pressed |= buttons & (KAW_RTS_LEFT | KAW_RTS_RIGHT);
  snes_set_mouse(s, 0, 0, 0, in_level(s) ? 0 : (buttons & (KAW_RTS_LEFT | KAW_RTS_RIGHT)) | R.device_pressed);
}

/* in menus: the computer's pointer in the menu screen's coordinates */
bool kaw_rts_menu_pointer(Snes *s, int *x, int *y) {
  (void)s;
  if (!R.on) return false;
  *x = (int)floor(R.fx - (R.fw - SNES_WIDTH) / 2);
  *y = (int)floor(R.fy);
  return true;
}

bool kaw_rts_on(Snes *s) { (void)s; return R.on; }

/* whether this frame's input may reach code that waits for frames: a click
 * (or the pause key) for the status bar, which the game's own handling
 * takes (an action can wait) */
bool kaw_rts_may_wait(Snes *s) {
  if (!R.on || !in_level(s)) return false;
  if (R.keys_pressed & KAW_RTS_KEY_PAUSE) return true;
  int x, y;
  bool hud;
  kaw_mouse_frame_to_game(s, R.fx, R.fy, R.fw, &x, &y, &hud);
  return hud && (R.pressed & KAW_RTS_LEFT);
}

/* the game's pointer is drawn only over the status bar (the computer's
 * pointer is the cursor over the play area) */
bool kaw_rts_hide_pointer(Snes *s) { return R.on && !R.hud && in_level(s); }

/* the game draws a pointer where the computer's is: in the menus and over
 * the status bar. The front end hides the computer's cursor then (and
 * shows it over the play area, where it's the only one). */
bool kaw_rts_game_cursor(Snes *s) {
  return R.on && ((in_level(s) && R.hud) || kaw_menu_screen(s) != -1);
}

/* the pointer in the game's screen coordinates; returns the y for the
 * game's row test (dp $2F): the status bar's rows only over the status bar */
uint16_t kaw_rts_place(Snes *s) {
  int x, y;
  bool hud;
  kaw_mouse_frame_to_game(s, R.fx, R.fy, R.fw, &x, &y, &hud);
  if (R.keys_pressed & KAW_RTS_KEY_PAUSE) { x = 0xE0; y = 0xC8; hud = true; }   /* the pause box */
  R.hud = hud;
  m16_set(s, M_X, (uint16_t)x);
  m16_set(s, M_Y, (uint16_t)y);
  return hud || y < 0xA8 ? (uint16_t)y : 0x00A7;
}

/* call a leader command (04:BFC1..BFFE, rtl) with X = the leader */
static void command(Snes *s, uint16_t leader, uint16_t addr) {
  s->cpu.x = leader;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_long(s, 0x040000 | addr);
}

static void camera_follow_leader(Snes *s) {
  R.free_camera = false;
  uint16_t mode = nat_r16(s, CAMERA_MODE);
  if (mode == 6 || mode == 7) nat_w16(s, CAMERA_MODE, 1);
}

/* unit picking (camera mode 2, the tent's panel in state 7, 8 or 10 once it
 * has opened): left as X does on the joypad (04:C5C7) and as the status
 * bar's own click does (04:BCE2): camera mode 1, panel state 0 */
static bool picking(Snes *s) { return nat_r16(s, CAMERA_MODE) == 2; }
static bool picking_idle(Snes *s) {
  uint16_t st = dp_get(s, DP_PANEL_STATE);
  return picking(s) && (st == 7 || st == 8 || st == 0x0A);
}
static void exit_picking(Snes *s) {
  nat_w16(s, CAMERA_MODE, 1);
  dp_set(s, DP_PANEL_STATE, 0);
  R.picking = false;
}

/* the unit under the point, as 04:BE8C: the nearest (|dx| + |dy| < 18) of
 * the units in the list at 07:39, not the leader. The point is the one that
 * clicks; the game's own pointer is 8 pixels up and left of its crosshair's
 * centre (the crosshair's corner is at the object), so the distance is
 * measured from there to the unit's position (its top-left: the unit's
 * middle is about 8 pixels down and right of it). */
static uint16_t unit_at(Snes *s, int wx, int wy) {
  uint16_t best = 0xFFFF;
  int best_d = PICK_RANGE;
  for (int y = 0x2E; y >= 0; y -= 2) {
    uint16_t u = m16(s, (uint16_t)(0x0739 + y));
    if (u & 0x8000 || u == dp_get(s, DP_LEADER)) continue;
    int d = abs(sx16(obj(s, u, 0x00)) - (wx - 8)) + abs(sx16(obj(s, u, 0x04)) - (wy - 8));
    if (d < best_d) { best_d = d; best = u; }
  }
  return best;
}

/* left click in the play area at map pixel (wx, wy). While the tent's panel
 * is still opening (not idle) a click waits for it (R.pending). */
static void select_at(Snes *s, int wx, int wy) {
  uint16_t best = unit_at(s, wx, wy);
  bool pick = picking(s);
  if (pick && !picking_idle(s)) {
    R.pending = true; R.pending_x = wx; R.pending_y = wy; R.pending_frames = 90;
    return;
  }
  if (best != 0xFFFF) {
    if (obj(s, best, 0x08)) {                               /* it follows another: its troop's free unit (04:BF59) */
      s->cpu.x = best;
      s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
      nat_call_near(s, 0xBF59);
      uint16_t f = dp_get(s, 0x45);
      if (f == 0xFFFF) return;                              /* (no free unit of that type, e.g. busy: as 04:BE8C, nothing) */
      best = f;
    }
    dp_set(s, DP_LEADER, best);                             /* (its order, if any, goes on) */
    if (pick) exit_picking(s);                              /* (the bar shows the unit's actions again) */
    camera_follow_leader(s);
    return;
  }
  /* the tent (around the level's entry point dp $E6 / $E8): unit picking,
   * as X on the joypad (04:C4BF), when the panel is idle; again: out of it */
  int ex = sx16(dp_get(s, 0xE6)), ey = sx16(dp_get(s, 0xE8));
  bool at_tent = wx >= ex - 24 && wx < ex + 40 && wy >= ey - 48 && wy < ey + 12;
  if (at_tent && pick) { exit_picking(s); return; }
  if (at_tent && dp_get(s, DP_PANEL_STATE) == 0 && dp_get(s, 0xD2) == 0) {
    nat_w16(s, CAMERA_MODE, 2);
    dp_set(s, DP_JOY_HELD, (uint16_t)(dp_get(s, DP_JOY_HELD) | 0x0040));
    dp_set(s, DP_PANEL_STATE, 5);
    uint16_t panel = m16(s, 0x0126);
    m16_set(s, (uint16_t)(panel + 0x2E), 0x0158);
    R.free_camera = false;
  }
}

/* the unit is still the one that was ordered: in the units' list (07:39) with its type */
static bool unit_listed(Snes *s, uint16_t u, uint16_t type) {
  if (u >= 0x2000) return false;
  for (int y = 0; y <= 0x2E; y += 2)
    if (m16(s, (uint16_t)(0x0739 + y)) == u) return obj(s, u, 0x20) == type;
  return false;
}

/* halt a unit as 04:BFC1 does the leader (which reloads X from $FC: not for
 * another unit): unless it's already halting or in the way ($0880), it
 * turns to stop ($10 bit 5, $0E bit 1) */
static void halt_unit(Snes *s, uint16_t u) {
  uint16_t a = obj(s, u, 0x0E);
  if (a & 0x0880) return;
  m16_set(s, (uint16_t)(u + 0x10), (uint16_t)(obj(s, u, 0x10) | 0x0020));
  m16_set(s, (uint16_t)(u + 0x0E), (uint16_t)(a | 0x0002));
}

static void drop_order(int i) { R.orders[i] = R.orders[--R.norders]; }

/* right click in the play area: the leader walks towards (wx, wy) */
static void order_to(Snes *s, int wx, int wy) {
  uint16_t leader = dp_get(s, DP_LEADER);
  if (picking(s)) {                                         /* a right click leaves unit picking and orders */
    if (!picking_idle(s)) return;                           /* (the panel is still opening) */
    exit_picking(s);
  }
  if (leader == 0xFFFF) return;
  int lx = sx16(obj(s, leader, 0x00)), ly = sx16(obj(s, leader, 0x04));
  int dx = wx - (lx + UNIT_MID), dy = wy - (ly + UNIT_MID);   /* from the unit's middle */
  int h = dx >= 6 ? 1 : dx <= -6 ? -1 : 0;
  int v = dy <= -20 ? -1 : dy >= 22 ? 1 : 0;                  /* (the ground at its feet is +7) */
  static const uint16_t table[3][3] = {                      /* [v + 1][h + 1]: 00:8F77's commands */
    { 0xBFE9, 0xBFE1, 0xBFF0 }, { 0xBFD9, 0xBFC1, 0xBFDD }, { 0xBFF7, 0xBFE5, 0xBFFE },
  };
  command(s, leader, table[v + 1][h + 1]);
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == leader) { drop_order(i); break; }   /* (a new order replaces its old one) */
  R.show_unit = leader; R.show_type = obj(s, leader, 0x20); R.show_frames = SHOW_ORDER;   /* (an order without a goal shows briefly) */
  R.show_x = wx; R.show_y = wy;
  if (h && R.norders < MAX_ORDERS)
    R.orders[R.norders++] = (Order){ leader, obj(s, leader, 0x20), wx, wy, h, lx, 0 };
}

/* the move orders: halt each unit once it's there */
static void order_step(Snes *s) {
  if (R.show_frames > 0 && (!unit_listed(s, R.show_unit, R.show_type) || --R.show_frames <= 0)) R.show_frames = 0;
  for (int i = 0; i < R.norders; ) {
    Order *o = &R.orders[i];
    if (!unit_listed(s, o->unit, o->type)) { drop_order(i); continue; }     /* (it died) */
    int lx = sx16(obj(s, o->unit, 0x00));
    if (lx != o->last_x) { o->last_x = lx; o->still = 0; }
    else if (++o->still >= ORDER_STUCK) { drop_order(i); continue; }        /* (blocked, or stopped by the game) */
    lx += UNIT_MID;                                         /* its middle gets to the point */
    if ((o->dir > 0 && lx >= o->x) || (o->dir < 0 && lx <= o->x)) {
      halt_unit(s, o->unit);
      if (R.show_unit == o->unit) R.show_frames = 0;
      drop_order(i);
      continue;
    }
    i++;
  }
}

/* the free camera: middle drag, the window's edges, W A S D */
static void camera_step(Snes *s) {
  if (R.keys_pressed & KAW_RTS_KEY_CENTER) camera_follow_leader(s);
  uint16_t mode = nat_r16(s, CAMERA_MODE);
  if (mode == 2) { R.drag_x = R.drag_y = 0; R.free_camera = false; return; }   /* unit picking looks at the tent */
  double zoom = kaw_mouse_view_zoom(s);
  double mx = -R.drag_x / zoom, my = -R.drag_y / zoom;
  R.drag_x = R.drag_y = 0;
  int k = R.keys;
  if (k & KAW_RTS_KEY_LEFT) mx -= SCROLL;
  if (k & KAW_RTS_KEY_RIGHT) mx += SCROLL;
  if (k & KAW_RTS_KEY_UP) my -= SCROLL;
  if (k & KAW_RTS_KEY_DOWN) my += SCROLL;
  if (R.inside && !R.hud && !(R.held & KAW_RTS_MIDDLE)) {      /* (not over the status bar) */
    if (R.fx < EDGE) mx -= SCROLL;
    else if (R.fx >= R.fw - EDGE) mx += SCROLL;
    if (R.fy < EDGE) my -= SCROLL;
    else if (R.fy >= SNES_HEIGHT - EDGE) my += SCROLL;
  }
  int ix = (int)lround(mx), iy = (int)lround(my);
  if (ix || iy) R.free_camera = true;
  if (!R.free_camera) return;
  int cx = sx16(dp_get(s, DP_CAMERA_X)) + ix, cy = sx16(dp_get(s, DP_CAMERA_Y)) + iy;
  int x0 = sx16(dp_get(s, DP_LEVEL_MIN_X)), x1 = sx16(dp_get(s, DP_LEVEL_MAX_X));
  if (cx < x0) cx = x0;
  if (cx > x1) cx = x1;
  if (cy < -16) cy = -16;
  if (cy > 0x14C) cy = 0x14C;
  dp_set(s, DP_CAMERA_X, (uint16_t)cx);
  dp_set(s, DP_CAMERA_Y, (uint16_t)cy);
  nat_w16(s, CAMERA_MODE, 7);                               /* held (0F:EB37 leaves it alone) */
  nat_w16(s, CAMERA_HOLD, 0x7FFF);
}

/* each time the game reads the mouse in a level (from kaw_mouse_level, after
 * kaw_rts_place): the play area's actions, and the buttons the game's own
 * handling sees (only over the status bar) */
void kaw_rts_frame(Snes *s) {
  uint8_t buttons = 0, pressed = 0;
  R.level_frame = snes_frame_count(s);
  /* a left click that waited for the tent's panel to open */
  if (R.pending) {
    if (!picking(s) || --R.pending_frames <= 0) R.pending = false;
    else if (picking_idle(s)) { R.pending = false; select_at(s, R.pending_x, R.pending_y); }
  }
  /* the status bar's own unit pick (its icons) while picking changes the
   * leader and leaves the panel open, showing the recruits: close it, as
   * the click on a unit does. (Recruiting resets the panel itself.) */
  if (R.hud_press > 0) R.hud_press--;
  if (!picking_idle(s)) R.picking = false;
  else if (!R.picking) { R.picking = true; R.pick_leader = dp_get(s, DP_LEADER); }
  else if (dp_get(s, DP_LEADER) != R.pick_leader) {
    if (R.hud_press > 0) exit_picking(s);                   /* (not when the leader fell in a fight: the panel stays) */
    else R.pick_leader = dp_get(s, DP_LEADER);
  }
  if (R.hud) {                                              /* (the left button: as the original's clicks) */
    pressed = (uint8_t)(R.pressed & KAW_RTS_LEFT);
    buttons = (uint8_t)((R.held & KAW_RTS_LEFT) | pressed);   /* (a click shorter than a frame) */
    if (pressed) R.hud_press = 4;
    if (R.keys_pressed & KAW_RTS_KEY_PAUSE) { buttons |= KAW_RTS_LEFT; pressed |= KAW_RTS_LEFT; }
  } else {
    int x = sx16(m16(s, M_X)) + sx16(dp_get(s, DP_CAMERA_X));
    int y = sx16(m16(s, M_Y)) + sx16(dp_get(s, DP_CAMERA_Y));
    if (R.pressed & KAW_RTS_LEFT) select_at(s, x, y);
    else if (R.pressed & KAW_RTS_RIGHT) order_to(s, x, y);
  }
  m8_set(s, M_BUTTONS, buttons);
  m8_set(s, M_PRESSED, pressed);
  R.pressed = 0;
  order_step(s);
  camera_step(s);
  R.keys_pressed = 0;
}

/* The orders in progress, as segments of the game's screen (map position
 * minus the camera, as the pointer's): from the unit's feet to the point that
 * was clicked, x0 y0 x1 y1. For the front end to draw (a pathfinder would
 * give more points). Returns how many. */
int kaw_rts_orders(Snes *s, int seg[][4], int max) {
  if (!R.on || !in_level(s)) return 0;
  int cx = sx16(dp_get(s, DP_CAMERA_X)), cy = sx16(dp_get(s, DP_CAMERA_Y)), n = 0;
  for (int i = 0; i < R.norders && n < max; i++) {
    const Order *o = &R.orders[i];
    seg[n][0] = sx16(obj(s, o->unit, 0x00)) - cx + UNIT_MID;
    seg[n][1] = sx16(obj(s, o->unit, 0x04)) - cy + UNIT_FEET_Y;
    seg[n][2] = o->x - cx; seg[n][3] = o->y - cy;
    n++;
  }
  if (R.show_frames > 0 && n < max && R.show_unit < 0x2000) {   /* an order without a goal, briefly */
    bool goal = false;
    for (int i = 0; i < R.norders; i++) goal |= R.orders[i].unit == R.show_unit;
    if (!goal) {
      seg[n][0] = sx16(obj(s, R.show_unit, 0x00)) - cx + UNIT_MID;
      seg[n][1] = sx16(obj(s, R.show_unit, 0x04)) - cy + UNIT_FEET_Y;
      seg[n][2] = R.show_x - cx; seg[n][3] = R.show_y - cy;
      n++;
    }
  }
  return n;
}

/* (the sandbox's `order`, docs/SANDBOX.md) the unit becomes the leader and is
 * given a right click's order to the map point */
bool kaw_rts_order_unit(Snes *s, uint16_t unit, int wx, int wy) {
  if (!R.on || unit < W_OBJ_POOL || unit >= 0x1C7D) return false;
  dp_set(s, DP_LEADER, unit);
  order_to(s, wx, wy);
  return true;
}
