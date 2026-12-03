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
#include <string.h>
#include "kaw_util.h"
#include "kaw_path.h"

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
#define REFUSED_FRAMES 45       /* how long a refused order's cross shows (game steps) */
#define ORDER_STUCK 90          /* steps without moving (not fighting) before the route is planned again */
#define MAX_REPLANS 4
#define CHECK_EVERY 10          /* steps between checks that the rest of the route is still there */

/* A move order: the unit follows a route (src/game/path.c) to the point and
 * is halted there with its middle on it. Orders belong to units, not to the
 * selection: the unit goes on when another one is selected. */
#define MAX_ROUTE 512
typedef struct {
  uint16_t unit, type;
  int flags;                       /* how its troop may move (kaw_path_troop_flags) */
  int gx, gc, gr;               /* where its middle stops (map x); the goal's standing place */
  KawPathNode route[MAX_ROUTE];
  int n, at;                    /* the route; the node it's at (or last passed) */
  int last_x, last_y, still, replans, check;
  bool ghost;                      /* a unit sent home (home.c): no troop, no red cross, gone when it fails */
  bool free_start;                 /* planned from where it hangs (not on the map's ground): it steps off first */
  int wait, age;
} Order;
#define MAX_ORDERS 16
#define MAX_GHOSTS 24
#define GHOST_LIFE (30 * 120)    /* steps: no ghost walks for longer than this */

static struct {
  bool on;
  uint16_t aim_unit; int aim_y, aim_held;   /* the catapult's aim goes on while the right button is held */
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
  /* the move orders in progress */
  Order orders[MAX_ORDERS]; int norders;
  int refused_x, refused_y, refused_frames;   /* a refused order's cross (map point) */
  /* unit picking (the tent's panel) */
  bool picking;                 /* idle, with the leader below */
  uint16_t pick_leader; int hud_press;     /* frames since a left click on the status bar (while it counts) */
  bool pending; int pending_x, pending_y, pending_frames;   /* a left click while the panel opens */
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
  if (!on) { R.on = false; R.norders = 0; R.refused_frames = 0; R.free_camera = false; R.level_frame = 0; return; }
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
  if ((buttons & KAW_RTS_MIDDLE) && (R.held & KAW_RTS_MIDDLE) && !(kaw_build_drags() && !inside)) {   /* (a touch drag choosing the barrels: no scrolling) */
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

/* the computer's cursor is hidden everywhere but over a level's play area:
 * the game draws its own pointer in the menus and over the status bar, and
 * the title and story screens need none (a click anywhere goes on). The
 * front end shows it over the play area, where it's the only one. */
bool kaw_rts_game_cursor(Snes *s) {
  return R.on && (!in_level(s) || R.hud || kaw_menu_screen(s) != -1);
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
  kaw_zoom_lift(s, 0);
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

static void refuse(int x, int y) { R.refused_x = x; R.refused_y = y; R.refused_frames = REFUSED_FRAMES; }

static bool facing_right(Snes *s, uint16_t u) { return obj(s, u, OBJ_ATTR) & 0x4000; }
static bool walking_way(Snes *s, uint16_t u, int d) {           /* walking (not halted / turning) that way */
  return !(obj(s, u, OBJ_MOVE) & 0x0002) && facing_right(s, u) == (d > 0);
}
/* walk that way (04:BFDD / BFD9): a unit walking the other way only starts
 * turning at the first command; the second completes the turn */
static void walk_way(Snes *s, uint16_t u, int d) {
  uint16_t cmd = d > 0 ? 0xBFDD : 0xBFD9;
  command(s, u, cmd);
  if (obj(s, u, OBJ_MOVE) & 0x0002) command(s, u, cmd);
}
static void set_intent(Snes *s, uint16_t u, bool up) {           /* 04:BFE1 / BFE5 */
  if (!(obj(s, u, OBJ_MOVE) & (up ? 0x4000 : 0x8000))) command(s, u, up ? 0xBFE1 : 0xBFE5);
}
static void clear_intent(Snes *s, uint16_t u) {
  uint16_t m = obj(s, u, OBJ_MOVE);
  if (m & 0xC000) m16_set(s, (uint16_t)(u + OBJ_MOVE), m & 0x3FFF);
}
static bool enemy_near(Snes *s, int x, int y) {                   /* (fighting: not stuck) */
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = m16(s, (uint16_t)(W_ACTIVE_LIST + i));
    if (o < W_OBJ_POOL || o >= 0x1C7D || obj(s, o, OBJ_KIND) != 1 || (obj(s, o, OBJ_UNIT) & 0xFF) < 8) continue;
    if (abs(sx16(obj(s, o, OBJ_X)) - x) < 40 && abs(sx16(obj(s, o, OBJ_Y)) - y) < 24) return true;
  }
  return false;
}

/* The catapult (builders' second action: two of them build it, one works
 * it): the builder stands still, his secondary handler is 0E:D6C7, and the
 * catapult object (handler 0E:D80D, target = the builder) reads his up /
 * down intent bits ($0E bits 14 / 15) each step and moves its angle ($0C,
 * -1 to -10, up = more negative) by one, clearing them. So the original's
 * "move" up / down (the joypad's, or a direction click with the SNES Mouse)
 * is the aim, never a walk. */
#define CATAPULT_HANDLER 0xD80D
#define CATAPULT_BUILDER 0xD6C7
#define AIM_DEAD 12             /* pixels around the builder's middle where a click does nothing */
#define AIM_FIRST 8             /* steps a held right button waits, then repeats every AIM_EVERY */
#define AIM_EVERY 2
static bool catapult_builder(Snes *s, uint16_t u) {
  if (u < W_OBJ_POOL || u >= 0x1C7D || obj(s, u, OBJ_HANDLER2) != CATAPULT_BUILDER) return false;
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = m16(s, (uint16_t)(W_ACTIVE_LIST + i));
    if (o >= W_OBJ_POOL && o < 0x1C7D && obj(s, o, OBJ_HANDLER) == CATAPULT_HANDLER && obj(s, o, OBJ_TARGET) == u) return true;
  }
  return false;
}
/* one step of the aim: the point above the builder raises the angle, below lowers it */
static void aim_step(Snes *s, uint16_t u, int wy) {
  int dy = wy - (sx16(obj(s, u, OBJ_Y)) + UNIT_MID);
  if (dy < -AIM_DEAD) set_intent(s, u, true);
  else if (dy > AIM_DEAD) set_intent(s, u, false);
}

/* a route from where the unit stands to the order's goal. Builders with
 * their barrels action may cross holes, a builder filling each column (if
 * the troop runs out of builders on the way, so be it); with their door
 * action, through doors: walking into one, the game's own test starts the
 * ram (0D:F8F7: the head at X & 7 = 1 with the door the next column ahead),
 * the order waits while it knocks, and once the door breaks the troop goes
 * home, as in the original (0E:DEA0: the ram is used up). */
static bool plan(Snes *s, Order *o) {
  int c, r, x = sx16(obj(s, o->unit, OBJ_X)), y = sx16(obj(s, o->unit, OBJ_Y));
  o->flags = o->ghost ? 0 : kaw_path_troop_flags(s, o->unit);
  o->at = 0; o->check = 0; o->free_start = false;
  if (!kaw_path_unit_node(s, x, y, &c, &r)) {
    /* not on the map's ground: hanging from a moving hook (the caverns),
     * carried... (not falling: that lands first) the route starts where it
     * is, as if it stood there: it steps off to the next place */
    if (o->ghost || (obj(s, o->unit, OBJ_MOVE) & 0x3000) || obj(s, o->unit, OBJ_HANDLER) == 0x87F5) return false;   /* (falling, climbing) */
    c = (x + 4) >> 3; r = (y + 16) >> 3;
    kaw_path_set_free_start(c, r);
    o->n = kaw_path_find(s, c, r, o->gc, o->gr, o->route, MAX_ROUTE, o->flags);
    kaw_path_set_free_start(-1, -1);
    o->free_start = o->n > 1;
    return o->n > 1;
  }
  o->n = kaw_path_find(s, c, r, o->gc, o->gr, o->route, MAX_ROUTE, o->flags);
  return o->n > 0;
}

/* a unit leaving its troop: sent back to the tent (the first action of
 * every troop: its target $08 = $FFFF, $0E bit 7; the game walks it there,
 * it can't be cancelled), or a builder that has filled a hole's column
 * ($08 = $8000: it walks off and is removed) */
static bool leaving(Snes *s, uint16_t u) { return obj(s, u, 0x08) & 0x8000; }

/* the builder that filled a hole has left: the order goes on with the
 * troop's new head (the one that followed it, or a builder that left: the
 * game makes it head, $08 = 0, a little later), else the nearest one */
static bool order_pass_on(Snes *s, Order *o) {
  uint16_t g = o->type & 0xFF, best = 0xFFFF;
  int best_d = 1 << 30;
  for (int y = 0; y <= 0x2E; y += 2) {
    uint16_t u = m16(s, (uint16_t)(0x0739 + y));
    if (u & 0x8000 || u >= 0x2000 || u == o->unit || (obj(s, u, OBJ_UNIT) & 0xFF) != g || leaving(s, u)) continue;
    int d = abs(sx16(obj(s, u, OBJ_X)) - o->last_x) + abs(sx16(obj(s, u, OBJ_Y)) - o->last_y);
    uint16_t t = obj(s, u, 0x08);                           /* (the troop's new head: no one of the troop left to follow) */
    if (t == 0 || t == o->unit || t < W_OBJ_POOL || t >= 0x2000 || leaving(s, t)) d -= 1 << 20;
    if (d < best_d) { best_d = d; best = u; }
  }
  if (best == 0xFFFF) return false;
  o->unit = best; o->type = obj(s, best, OBJ_UNIT);
  o->last_x = -1; o->still = 0;
  return true;
}

static void attack_end(Snes *s, uint16_t u);

/* right click in the play area: the leader goes to (wx, wy) by the shortest
 * safe route; refused (a red cross) when there's nowhere to stand there or
 * no way to it */
static void order_to(Snes *s, int wx, int wy) {
  uint16_t leader = dp_get(s, DP_LEADER);
  if (picking(s)) {                                         /* a right click leaves unit picking and orders */
    if (!picking_idle(s)) return;                           /* (the panel is still opening) */
    exit_picking(s);
  }
  if (leader == 0xFFFF || leader < W_OBJ_POOL || leader >= 0x1C7D || leaving(s, leader) || kaw_unit_ghost(s, leader)) return;
  if (catapult_builder(s, leader)) {                        /* working the catapult: the order is the aim, he stays */
    for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == leader) { drop_order(i); break; }
    aim_step(s, leader, wy);
    R.aim_unit = leader; R.aim_y = wy; R.aim_held = 0;
    return;
  }
  attack_end(s, leader);                                    /* (archers holding an attack: it ends) */
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == leader) { drop_order(i); break; }   /* (a new order replaces its old one) */
  if (R.norders >= MAX_ORDERS) return;
  Order *o = &R.orders[R.norders];
  memset(o, 0, sizeof *o);
  o->unit = leader; o->type = obj(s, leader, OBJ_UNIT);
  if (!kaw_path_snap(s, wx, wy, &o->gc, &o->gr) || !plan(s, o)) { refuse(wx, wy); return; }
  int lo = o->gc * 8, hi = o->gc * 8 + 7;                  /* (its middle in the goal's column) */
  o->gx = wx < lo ? lo + 4 : wx > hi ? lo + 4 : wx;
  (void)hi;
  o->last_x = -1;
  R.norders++;
}

/* ---- a new troop: out of the tent, to a free spot a little to the left ----
 * In the original a troop that comes out of the tent walks on to the left
 * until it's told otherwise (in Training 1, onto the trapdoor bridge). With
 * mouse & keyboard, once its head is out (its handler leaves 0E:E38A, the
 * walk out of the tent) it gets a quiet order (no red cross) to the first
 * free place left of the tent's door: standable, not a trapdoor, with no
 * other unit of the player's standing there, that the planner can reach;
 * the rest of the troop follows it. Any order given replaces it. */
#define SETTLE_FIRST 36          /* pixels left of the tent's door: the first place tried */
#define SETTLE_STEP 24           /* then this much further each time */
#define SETTLE_TRIES 12
#define SETTLE_ROOM 20           /* no other unit's middle this close (a halted troop gathers on its head's place) */
static bool settle_due[8];       /* per troop (group / 2): coming out of the tent */

/* no other unit of the player's where the troop will stand (around its
 * head's middle, mid: the rest gathers there when it halts) */
static bool spot_free(Snes *s, int mid, int feet, uint16_t g) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = m16(s, (uint16_t)(W_ACTIVE_LIST + i));
    if (o < W_OBJ_POOL || o >= 0x1C7D || obj(s, o, OBJ_KIND) != 1) continue;
    uint16_t id = obj(s, o, OBJ_UNIT);
    if (id == 0xFFFF || (id & 0xFF) >= 8 || (id & 0xFF) == g) continue;   /* (the player's units, not this troop) */
    int ux = sx16(obj(s, o, OBJ_X)) + UNIT_MID, uy = sx16(obj(s, o, OBJ_Y)) + UNIT_FEET_Y;
    if (abs(ux - mid) < SETTLE_ROOM && abs(uy - feet) < 16) return false;
  }
  return true;
}

static void settle(Snes *s, uint16_t head) {
  uint16_t g = obj(s, head, OBJ_UNIT) & 0xFF;
  int door = sx16(dp_get(s, 0xE6)) + 22 + UNIT_MID, fy = sx16(dp_get(s, 0xE8)) + UNIT_FEET_Y;
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == head) return;   /* (already ordered) */
  if (R.norders >= MAX_ORDERS) return;
  for (int k = 0; k < SETTLE_TRIES; k++) {
    int c, r;
    if (!kaw_path_snap(s, door - SETTLE_FIRST - k * SETTLE_STEP, fy, &c, &r)) continue;
    if (kaw_path_trap_cell(s, c, r) || kaw_path_trap_cell(s, c - 1, r) || kaw_path_trap_cell(s, c + 1, r)) continue;
    if (abs(r * 8 - fy) > 24 || !spot_free(s, c * 8 + 4, r * 8, g)) continue;
    Order *o = &R.orders[R.norders];
    memset(o, 0, sizeof *o);
    o->unit = head; o->type = obj(s, head, OBJ_UNIT);
    o->gc = c; o->gr = r; o->gx = c * 8 + 4; o->last_x = -1;
    if (!plan(s, o)) continue;
    R.norders++;
    return;
  }
  halt_unit(s, head);                                       /* (nowhere to go: it stops there) */
}

static void settle_step(Snes *s) {
  for (uint16_t g = 0; g < 6; g += 2) {
    uint16_t cls = m16(s, (uint16_t)(0x0721 + g)), base = m16(s, (uint16_t)(0x0731 + g));
    if (cls == 0xFFFF || cls == 7) { settle_due[g / 2] = false; continue; }
    uint16_t head = 0;
    bool out = false;
    for (uint16_t k = 0; k <= 0x0A; k += 2) {
      uint16_t u = m16(s, (uint16_t)(0x0739 + base + k));
      if (u & 0x8000 || u < W_OBJ_POOL || u >= 0x1C7D) continue;
      if (obj(s, u, OBJ_HANDLER) == 0xE38A) out = true;     /* (one coming out of the tent) */
      if (!obj(s, u, OBJ_TARGET)) head = u;
    }
    if (out && head && obj(s, head, OBJ_HANDLER) == 0xE38A) settle_due[g / 2] = true;
    else if (settle_due[g / 2] && head && obj(s, head, OBJ_HANDLER) != 0xE38A) {
      settle_due[g / 2] = false;
      settle(s, head);
    }
  }
}

/* a unit still in the world (the active list) with its $20 as the order saw it */
static int active_index(Snes *s, uint16_t u) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) if (m16(s, (uint16_t)(W_ACTIVE_LIST + i)) == u) return i;
  return 0;
}
static bool ghost_alive(Snes *s, const Order *o) {
  return o->unit >= W_OBJ_POOL && o->unit < 0x1C7D && obj(s, o->unit, OBJ_UNIT) == o->type && active_index(s, o->unit) != 0;
}
/* the object's slot back to the pool (as 0E:A5C2 does at the end), off the active list */
static void free_unit(Snes *s, uint16_t u) {
  int i = active_index(s, u);
  if (!i) return;
  Cpu *c = &s->cpu;
  dp_set(s, DP_CUR_OBJ, u);
  c->x = u; c->y = (uint16_t)i;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_near(s, 0x8FF9);
}
/* an order that can't go on: the unit halts and (a player's order) the red
 * cross shows; a ghost just stops, and is freed by its caller */
static void give_up(Snes *s, Order *o) {
  halt_unit(s, o->unit);
  if (!o->ghost) refuse(o->gx, o->gr * 8);
}

/* the troop is carrying out an action that holds it ($80 in its action,
 * 07:19): builders with the ram at a door (0D:F8F7 until 0E:DEA0 sends them
 * home, or 0E:DCDA gives up and clears the action) */
static bool troop_busy(Snes *s, uint16_t u) {
  uint16_t g = obj(s, u, OBJ_UNIT) & 0xFF;
  return g < 0x10 && nat_r16(s, 0x7E0000u + W_TROOP_ACTION + g) == ACTION_BUSY;
}

/* every place on row r from column a to b can be stood on */
static bool floor_between(Snes *s, int a, int b, int r) {
  for (int c = a < b ? a : b; c <= (a < b ? b : a); c++) if (!kaw_path_standable(s, c, r)) return false;
  return true;
}

/* in a snake pipe (Cloud World): gathering at its mouth (0E:A703) or riding it (0E:A786) */
static bool in_pipe(Snes *s, uint16_t u) { return obj(s, u, OBJ_HANDLER) == 0xA786 || obj(s, u, 0x1C) == 0xA703; }

/* the way to walk from (c, r) into the pipe that comes out at place nx */
static int pipe_way(Snes *s, int c, int r, KawPathNode nx) {
  int found = 0;
  for (int d = -1; d <= 1; d += 2) {
    int ex, ey;
    bool right;
    if (!kaw_path_pipe(s, c, r, d, &ex, &ey, &right)) continue;
    if (((ex + 4) >> 3) == nx.c) return d;
    if (!found) found = d;
  }
  return found;
}

/* barrels stacked under a drop (path.c, KAW_MOVE_STACK): the builders drop
 * them at the edge themselves (their barrels action, a builder each); once
 * the stack (with the barrels still falling, 0E:E019) is as high as planned
 * the action ends, so the rest walk off onto it */
#define H_BARREL_FALL 0xE019
#define STACK_GUARD 900            /* steps a finished stack keeps the troop falling onto it */
static struct { int c, top, d, left; uint16_t g; } SG[4];

/* units keep walking as they fall, and followers catch up faster: from the
 * edge they'd drift past a one-column stack and fall the whole height. A
 * unit of the troop falling in the column past the stack, above its top, is
 * kept over it (it falls straight down onto the barrels) */
static void stack_guard_step(Snes *s) {
  for (int i = 0; i < 4; i++) {
    if (SG[i].left <= 0) continue;
    SG[i].left--;
    for (int y = 0; y <= 0x2E; y += 2) {
      uint16_t u = m16(s, (uint16_t)(0x0739 + y));
      if (u & 0x8000 || u >= 0x2000 || (obj(s, u, OBJ_UNIT) & 0xFF) != SG[i].g || !(obj(s, u, OBJ_MOVE) & 0x3000)) continue;
      int x = sx16(obj(s, u, OBJ_X)), uy = sx16(obj(s, u, OBJ_Y));
      if (((x + 4) >> 3) != SG[i].c + SG[i].d || uy + 16 > SG[i].top * 8) continue;
      m16_set(s, u, (uint16_t)(SG[i].d > 0 ? SG[i].c * 8 + 3 : SG[i].c * 8 - 4));
    }
  }
}

static void stack_guard(uint16_t g, int c, int top, int d) {
  int k = 0;
  for (int i = 0; i < 4; i++) if (SG[i].left <= 0 || (SG[i].g == g && SG[i].c == c)) { k = i; break; }
  SG[k].g = g; SG[k].c = c; SG[k].top = top; SG[k].d = d; SG[k].left = STACK_GUARD;
}

/* units come out of a snake pipe walking (0E:A7A0 clears the halt), and
 * keep walking (into a pit, past the point): the player's units are halted
 * as they come out; an order walks its unit on from there */
static uint8_t was_piped[(0x2000 - W_OBJ_POOL) / 0x40 + 1];
static void pipe_exit_step(Snes *s) {
  for (int y = 0; y <= 0x2E; y += 2) {
    uint16_t u = m16(s, (uint16_t)(0x0739 + y));
    if (u & 0x8000 || u < W_OBJ_POOL || u >= 0x2000) continue;
    int k = (u - W_OBJ_POOL) / 0x40;
    bool riding = obj(s, u, OBJ_HANDLER) == 0xA786;
    if (was_piped[k] && !riding && !leaving(s, u)) halt_unit(s, u);
    was_piped[k] = riding;
  }
}

static void stack_step(Snes *s, Order *o, int r, KawPathNode nx) {
  uint16_t g = o->type & 0xFF;
  if (g >= 0x10 || nat_r16(s, 0x7E0000u + W_TROOP_ACTION + g) != BUILD_BARRELS) return;
  int ground = kaw_path_ground_below(s, nx.c, r), falling = 0;
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t b = m16(s, (uint16_t)(W_ACTIVE_LIST + i));
    if (b < W_OBJ_POOL || b >= 0x2000 || obj(s, b, OBJ_HANDLER) != H_BARREL_FALL) continue;
    if (abs(((sx16(obj(s, b, OBJ_X)) + 4) >> 3) - nx.c) <= 1) falling++;
  }
  if (ground - falling > nx.r) return;
  nat_w16(s, 0x7E0000u + W_TROOP_ACTION + g, 0);           /* high enough: no more barrels */
  stack_guard(g, nx.c, nx.r, nx.c > o->route[o->at].c ? 1 : -1);
  /* (the order's flags stay: the last barrels are still falling, and the
   * route checks would find the drop deadly until they land) */
}

/* one game step of an order; false when it's over */
static bool order_exec(Snes *s, Order *o) {
  if (o->ghost) {
    if (!ghost_alive(s, o) || ++o->age > GHOST_LIFE) return false;
    if (o->n == 0) {                                        /* not planned yet: when it stands somewhere */
      if (o->gc < 0 || (!plan(s, o) && ++o->wait > 90)) return false;
      if (o->n == 0) return true;
      o->last_x = -1;
    }
  } else if (!unit_listed(s, o->unit, o->type) || leaving(s, o->unit)) {   /* (it died, went back to the tent or filled a hole) */
    if (!(o->flags & KAW_PATH_FILL_HOLES) || !order_pass_on(s, o)) return false;
    o->at = 0;                                              /* (found again on the route below) */
  }
  uint16_t u = o->unit;
  int x = sx16(obj(s, u, OBJ_X)), y = sx16(obj(s, u, OBJ_Y));
  if (!o->ghost && troop_busy(s, u)) { o->last_x = x; o->last_y = y; o->still = 0; return true; }   /* (the ram at a door: it waits) */
  if (in_pipe(s, u)) { o->last_x = x; o->last_y = y; o->still = 0; return true; }   /* (a snake pipe: gathering at the mouth, riding) */
  uint16_t mv = obj(s, u, OBJ_MOVE);
  bool climbing = obj(s, u, OBJ_HANDLER) == 0x87F5, falling = mv & 0x3000;
  if (x != o->last_x || y != o->last_y) { o->last_x = x; o->last_y = y; o->still = 0; }
  else if (!climbing && ++o->still >= ORDER_STUCK) {        /* not moving: fighting (wait), else plan again */
    o->still = 0;
    if (!enemy_near(s, x, y) && (++o->replans > MAX_REPLANS || !plan(s, o))) { give_up(s, o); return false; }
  }
  if (climbing || falling) return true;
  int c, r;
  if (!kaw_path_unit_node(s, x, y, &c, &r)) {
    if (o->free_start && o->at == 0) {                      /* off the map's ground: step off towards the next place */
      if (obj(s, u, OBJ_HANDLER) == 0xBA38) set_intent(s, u, false);   /* (carried by a hook, 0E:BA38: up / down lets go) */
      else {
        int col = (x + 4) >> 3, d = o->route[1].c > col ? 1 : o->route[1].c < col ? -1 : (facing_right(s, u) ? 1 : -1);
        clear_intent(s, u);
        if (!walking_way(s, u, d)) walk_way(s, u, d);
      }
    }
    return true;                                            /* (between places, in the hurt pause...) */
  }
  if (o->free_start) { o->free_start = false; o->at = 1; } /* (on the ground now: the route from its second place) */
  int j = -1;
  for (int k = o->at; k < o->n; k++) if (o->route[k].c == c && o->route[k].r == r) { j = k; break; }
  if (j < 0) {
    if (o->route[o->at].r == r && abs(o->route[o->at].c - c) <= 1) j = o->at;   /* (between two places) */
    else if (o->route[o->at].r == r && abs(o->route[o->at].c - c) <= 8 && floor_between(s, c, o->route[o->at].c, r))
      j = o->at;                                            /* (the order passed on to a builder a little behind, on that floor) */
    else {                                                  /* off the route (pushed, knocked): plan again */
      if (++o->replans > MAX_REPLANS || !plan(s, o)) { give_up(s, o); return false; }
      return true;
    }
  }
  o->at = j;
  if (!o->free_start && ++o->check >= CHECK_EVERY) {                          /* the map changes (a bridge burnt, a trapdoor open) */
    o->check = 0;
    if (!kaw_path_still_valid(s, o->route + o->at, o->n - o->at, o->flags)) {
      halt_unit(s, u);
      if (++o->replans > MAX_REPLANS || !plan(s, o)) { give_up(s, o); return false; }
      return true;
    }
  }
  if (o->at + 1 < o->n && kaw_path_trap_open(s, o->route[o->at + 1].c, o->route[o->at + 1].r)) {
    halt_unit(s, u);                                        /* a trapdoor in front, open: wait at its edge until it closes */
    o->still = 0; o->last_x = x; o->last_y = y;             /* (waiting, not stuck) */
    return true;
  }
  if (o->at == o->n - 1) {                                  /* the last place: its middle to the point */
    clear_intent(s, u);
    int mid = x + UNIT_MID;
    bool halted = mv & 0x0002;
    if (abs(mid - o->gx) <= 1 || (!halted && (facing_right(s, u) ? mid >= o->gx : mid <= o->gx))) {
      halt_unit(s, u);
      return false;
    }
    int d = o->gx > mid ? 1 : -1;
    if (!walking_way(s, u, d)) walk_way(s, u, d);
    return true;
  }
  KawPathNode nx = o->route[o->at + 1];
  if (nx.move == KAW_MOVE_STACK) stack_step(s, o, r, nx);
  if (nx.move == KAW_MOVE_UP || nx.move == KAW_MOVE_DOWN) { /* a ladder: over its left column with the intent */
    int L = nx.c - 1, col = x >> 3;
    bool up = nx.move == KAW_MOVE_UP;
    if (col != L) {
      int d = L > col ? 1 : -1;
      if (!walking_way(s, u, d)) walk_way(s, u, d);
    }
    if (abs(L - col) <= 1) set_intent(s, u, up);            /* (not further: it would take any ladder on the way) */
    else clear_intent(s, u);
    return true;
  }
  int d = nx.c > c ? 1 : nx.c < c ? -1 : 0;                 /* walk (or drop) to the next place */
  if (nx.move == KAW_MOVE_PIPE) d = pipe_way(s, c, r, nx);  /* (into the mouth: the way that comes out there) */
  clear_intent(s, u);
  if (d && !walking_way(s, u, d)) walk_way(s, u, d);
  return true;
}

/* the move orders, each game step */
static void order_step(Snes *s) {
  if (R.refused_frames > 0) R.refused_frames--;
  for (int i = 0; i < R.norders; ) {
    if (!order_exec(s, &R.orders[i])) { drop_order(i); continue; }
    i++;
  }
}

/* ---- troops sent home (home.c): ghosts walk to the tent ---- */
static Order G[MAX_GHOSTS];
static int ng;
int kaw_rts_ghosts(void) { return ng; }

void kaw_rts_ghost_add(Snes *s, uint16_t u) {
  if (ng >= MAX_GHOSTS) { free_unit(s, u); return; }         /* (too many at once: this one is gone) */
  Order *o = &G[ng++];
  memset(o, 0, sizeof *o);
  o->ghost = true;
  o->unit = u; o->type = obj(s, u, OBJ_UNIT);
  int tx = sx16(dp_get(s, 0xE6)) + 22 + UNIT_MID, ty = sx16(dp_get(s, 0xE8)) + UNIT_FEET_Y;   /* the tent's door: where the king comes out */
  if (!kaw_path_snap(s, tx, ty, &o->gc, &o->gr)) o->gc = -1;
  o->gx = tx;
  o->last_x = -1;
}

void kaw_rts_ghost_step(Snes *s) {
  uint16_t leader = dp_get(s, DP_LEADER);                   /* (never a ghost: the king then, as 04:D255 with no unit left) */
  if (leader >= W_OBJ_POOL && leader < 0x1C7D && kaw_unit_ghost(s, leader)) dp_set(s, DP_LEADER, dp_get(s, 0xE4));
  for (int i = 0; i < ng; ) {
    if (!order_exec(s, &G[i])) {                             /* arrived, stuck, no way or dead: gone */
      if (ghost_alive(s, &G[i])) free_unit(s, G[i].unit);
      G[i] = G[--ng];
      continue;
    }
    i++;
  }
}

/* ---- archers' attack, held (home.c hooks it) ----
 * The original's attack (archers' actions 0E:852B / 8536 / 8541, the angle
 * in $0A: $1000 / $4000 / $5000, through 0E:854C) halts each archer of the
 * troop and gives it one shot: its secondary handler goes 8E15 (a staggered
 * wait), 8E43 (the bow drawn), shoots, and back to 877D. Here the troop's
 * move orders end when it's used, and the same attack starts again once the
 * last shot of the volley is gone, for as long as the troop isn't given a
 * move order (or is gone). */
#define VOLLEY_GAP 8             /* steps between the end of a volley and the next */
static struct { bool on; uint16_t mode; int wait; } V[8];   /* per troop (group / 2) */
static int volleys;              /* volleys started again (tests) */

static bool shooting(Snes *s, uint16_t u) {
  uint16_t h = obj(s, u, OBJ_HANDLER2);
  return h == 0x8E15 || h == 0x8E43;
}

/* 0E:854C, X = the troop's unit, $0A = the angle (an exec hook: the original runs) */
void kaw_rts_attack(Snes *s, uint16_t unit, uint16_t mode) {
  if (!R.on || unit < W_OBJ_POOL || unit >= 0x1C7D) return;
  uint16_t g = obj(s, unit, OBJ_UNIT) & 0xFF;
  if (g >= 0x10 || (g & 1) || nat_r16(s, 0x7E0721u + g) != CLASS_ARCHERS) return;
  if (!V[g / 2].on || V[g / 2].mode != mode) { V[g / 2].on = true; V[g / 2].mode = mode; V[g / 2].wait = 0; }
  for (int i = 0; i < R.norders; ) {                          /* they stop where they are */
    if ((R.orders[i].type & 0xFF) == g) { halt_unit(s, R.orders[i].unit); drop_order(i); continue; }
    i++;
  }
}

/* each game step (bank 0E, home.c): a volley over, the next */
void kaw_rts_attack_step(Snes *s) {
  for (uint16_t g = 0; g < 0x10; g += 2) {
    if (!V[g / 2].on) continue;
    if (!R.on || nat_r16(s, 0x7E0721u + g) != CLASS_ARCHERS || nat_r16(s, 0x7E0729u + g) == 0) { V[g / 2].on = false; continue; }
    uint16_t base = nat_r16(s, 0x7E0731u + g), first = 0xFFFF;
    bool busy = false;
    for (uint16_t o = 0; o <= 0x0A; o += 2) {
      uint16_t u = nat_r16(s, 0x7E0739u + base + o);
      if (u & 0x8000 || u < W_OBJ_POOL || u >= 0x1C7D) continue;
      if (first == 0xFFFF) first = u;
      busy |= shooting(s, u);
    }
    if (first == 0xFFFF) { V[g / 2].on = false; continue; }
    if (busy) { V[g / 2].wait = 0; continue; }
    if (++V[g / 2].wait < VOLLEY_GAP) continue;
    V[g / 2].wait = 0;
    Cpu *c = &s->cpu;
    uint16_t k08 = dp_get(s, 0x08), k0a = dp_get(s, 0x0A), kx = c->x, ky = c->y;
    dp_set(s, 0x0A, V[g / 2].mode);
    c->x = first;
    c->p &= (uint8_t)~(FLAG_M | FLAG_X);
    nat_call_near(s, 0x854C);
    volleys++;
    dp_set(s, 0x08, k08); dp_set(s, 0x0A, k0a); c->x = kx; c->y = ky;
  }
}

/* the status bar's box of the attack a troop holds (the action's index: $1000
 * 1, $4000 2, $5000 3), or -1; and ending it (the same box pressed again) */
int kaw_rts_attack_box(uint16_t g) {
  if (g >= 0x10 || (g & 1) || !V[g / 2].on) return -1;
  uint16_t m = V[g / 2].mode;
  return m == 0x1000 ? 1 : m == 0x4000 ? 2 : m == 0x5000 ? 3 : -1;
}
void kaw_rts_attack_stop(uint16_t g) { if (g < 0x10 && !(g & 1)) V[g / 2].on = false; }

/* a move order for a unit of a troop that holds its attack: the attack ends */
static void attack_end(Snes *s, uint16_t u) {
  uint16_t g = obj(s, u, OBJ_UNIT) & 0xFF;
  if (g < 0x10 && !(g & 1)) V[g / 2].on = false;
}
void kaw_rts_level_reset(void) { memset(V, 0, sizeof V); memset(settle_due, 0, sizeof settle_due); volleys = 0; R.norders = 0; ng = 0; R.aim_unit = 0; }
int kaw_rts_volleys(void) { return volleys; }
int kaw_rts_attacking(void) { int n = 0; for (int i = 0; i < 8; i++) n += V[i].on; return n; }

/* the free camera: middle drag, the window's edges, W A S D */
static void camera_step(Snes *s) {
  if (R.keys_pressed & KAW_RTS_KEY_CENTER) camera_follow_leader(s);
  uint16_t mode = nat_r16(s, CAMERA_MODE);
  if (mode == 2) { R.drag_x = R.drag_y = 0; R.free_camera = false; kaw_zoom_lift(s, 0); return; }   /* unit picking looks at the tent */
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
    else if (R.fy >= SNES_HEIGHT_MAX - EDGE) my += SCROLL;
  }
  int ix = (int)lround(mx), iy = (int)lround(my);
  if (ix || iy) R.free_camera = true;
  if (!R.free_camera) return;
  /* above the top limit, the minimap's room (wide.c): down lowers it first */
  double lift = kaw_zoom_lifted(s);
  if (iy > 0 && lift > 0) { double t = iy < lift ? iy : lift; lift -= t; iy -= (int)ceil(t); if (iy < 0) iy = 0; }
  int cx = sx16(dp_get(s, DP_CAMERA_X)) + ix, cy = sx16(dp_get(s, DP_CAMERA_Y)) + iy;
  int x0 = sx16(dp_get(s, DP_LEVEL_MIN_X)), x1 = sx16(dp_get(s, DP_LEVEL_MAX_X));
  if (cx < x0) cx = x0;
  if (cx > x1) cx = x1;
  if (cy < -16) { lift += -16 - cy; cy = -16; }
  kaw_zoom_lift(s, lift);
  if (cy > 0x14C) cy = 0x14C;
  dp_set(s, DP_CAMERA_X, (uint16_t)cx);
  dp_set(s, DP_CAMERA_Y, (uint16_t)cy);
  nat_w16(s, CAMERA_MODE, 7);                               /* held (0F:EB37 leaves it alone) */
  nat_w16(s, CAMERA_HOLD, 0x7FFF);
}

/* the camera to a map point (a click on the minimap, info.c): free, the
 * point in the middle of the play area, kept within the level */
void kaw_rts_look_at(Snes *s, int x, int y) {
  if (!R.on || nat_r16(s, CAMERA_MODE) == 2) return;
  int cx = x - SNES_WIDTH / 2, cy = y - 84;
  int x0 = sx16(dp_get(s, DP_LEVEL_MIN_X)), x1 = sx16(dp_get(s, DP_LEVEL_MAX_X));
  if (cx < x0) cx = x0;
  if (cx > x1) cx = x1;
  kaw_zoom_lift(s, cy < -16 ? -16 - cy : 0);               /* (into the minimap's room) */
  if (cy < -16) cy = -16;
  if (cy > 0x14C) cy = 0x14C;
  R.free_camera = true;
  dp_set(s, DP_CAMERA_X, (uint16_t)cx);
  dp_set(s, DP_CAMERA_Y, (uint16_t)cy);
  nat_w16(s, CAMERA_MODE, 7);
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
  if (R.hud) kaw_build_pointer(s, 0, 0, false);
  if (R.hud) {                                              /* (the left button: as the original's clicks) */
    pressed = (uint8_t)(R.pressed & KAW_RTS_LEFT);
    buttons = (uint8_t)((R.held & KAW_RTS_LEFT) | pressed);   /* (a click shorter than a frame) */
    if (pressed) R.hud_press = 4;
    if (R.keys_pressed & KAW_RTS_KEY_PAUSE) { buttons |= KAW_RTS_LEFT; pressed |= KAW_RTS_LEFT; }
  } else {
    int pcx, pcy;                                           /* (the picture's camera: where the click is on the map shown) */
    kaw_picture_camera(s, &pcx, &pcy);
    int x = sx16(m16(s, M_X)) + pcx;
    int y = sx16(m16(s, M_Y)) + pcy;
    kaw_build_pointer(s, x, y, R.inside);
    if (kaw_build_placing()) {                              /* (builders placing what they build: build.c) */
      int drag = kaw_build_drags() && !R.inside ? KAW_RTS_MIDDLE : 0;   /* (touch: a drag chooses the barrels) */
      if (R.pressed & KAW_RTS_RIGHT) kaw_build_cancel();
      else {
        if (R.pressed & KAW_RTS_LEFT) kaw_build_press(s, x, y, false);
        else if (R.pressed & drag) kaw_build_press(s, x, y, true);
        if (!(R.held & (KAW_RTS_LEFT | drag))) kaw_build_release(s, x, y);
      }
    } else if (R.pressed & KAW_RTS_LEFT) select_at(s, x, y);
    else if (R.pressed & KAW_RTS_RIGHT) order_to(s, x, y);
    else if ((R.held & KAW_RTS_RIGHT) && R.aim_unit && R.aim_unit == dp_get(s, DP_LEADER) && catapult_builder(s, R.aim_unit)) {
      R.aim_held++;                                         /* (held: the aim repeats, following the pointer) */
      if (R.aim_held >= AIM_FIRST && (R.aim_held - AIM_FIRST) % AIM_EVERY == 0) aim_step(s, R.aim_unit, y);
    } else R.aim_unit = 0;
  }
  m8_set(s, M_BUTTONS, buttons);
  m8_set(s, M_PRESSED, pressed);
  R.pressed = 0;
  settle_step(s);
  pipe_exit_step(s);
  order_step(s);
  stack_guard_step(s);
  camera_step(s);
  R.keys_pressed = 0;
}

/* The orders in progress, as segments of the game's screen (map position
 * minus the camera, as the pointer's): x0 y0 x1 y1 kind. Each route goes
 * from the unit's feet through the places where it turns, takes a ladder or
 * drops, to the point (kind 1 on its last segment: the ring there); a
 * refused order is a kind 2 entry (a cross at x1 y1). Returns how many. */
int kaw_rts_orders(Snes *s, int seg[][5], int max) {
  if (!R.on || !in_level(s)) return 0;
  int cx, cy, n = 0;
  kaw_picture_camera(s, &cx, &cy);                          /* (the picture's camera, not where it's heading) */
  for (int i = 0; i < R.norders && n < max; i++) {
    const Order *o = &R.orders[i];
    int px = sx16(obj(s, o->unit, OBJ_X)) + UNIT_MID, py = sx16(obj(s, o->unit, OBJ_Y)) + UNIT_FEET_Y;
    for (int k = o->at + 1; k < o->n && n < max; k++) {
      bool last = k == o->n - 1;
      if (!last) {                                          /* (only where the way changes) */
        const KawPathNode *a = &o->route[k], *b = &o->route[k + 1], *p = &o->route[k - 1];
        int d0 = a->c - p->c, d1 = b->c - a->c;
        if (b->move == a->move && a->move == KAW_MOVE_WALK && d0 == d1 && b->r == a->r) continue;
      }
      int qx = last ? o->gx : o->route[k].c * 8 + 4, qy = o->route[k].r * 8 - 1;
      if (o->route[k].move == KAW_MOVE_PIPE && !last) { px = qx; py = qy; continue; }   /* (through a pipe: no line across the map) */
      seg[n][0] = px - cx; seg[n][1] = py - cy; seg[n][2] = qx - cx; seg[n][3] = qy - cy; seg[n][4] = last;
      n++;
      px = qx; py = qy;
    }
  }
  if (R.refused_frames > 0 && n < max) {
    seg[n][0] = seg[n][2] = R.refused_x - cx; seg[n][1] = seg[n][3] = R.refused_y - cy; seg[n][4] = 2;
    n++;
  }
  return n;
}

/* (the sandbox's `order`, docs/SANDBOX.md) the unit becomes the leader and is
 * given a right click's order to the map point */
int kaw_rts_order_unit(Snes *s, uint16_t unit, int wx, int wy) {
  if (!R.on || unit < W_OBJ_POOL || unit >= 0x1C7D) return -1;
  dp_set(s, DP_LEADER, unit);
  R.refused_frames = 0;
  order_to(s, wx, wy);
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == unit) return 1;
  return catapult_builder(s, unit) ? 1 : 0;                 /* (an aim, not a route) */
}

/* (build.c) an order for a unit to place (gc, gr), its middle stopping at
 * gx; it becomes the leader. False when there's no way there. */
bool kaw_rts_order_exact(Snes *s, uint16_t unit, int gc, int gr, int gx) {
  if (!R.on || unit < W_OBJ_POOL || unit >= 0x1C7D || leaving(s, unit)) return false;
  dp_set(s, DP_LEADER, unit);
  camera_follow_leader(s);
  attack_end(s, unit);
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == unit) { drop_order(i); break; }
  if (R.norders >= MAX_ORDERS) return false;
  Order *o = &R.orders[R.norders];
  memset(o, 0, sizeof *o);
  o->unit = unit; o->type = obj(s, unit, OBJ_UNIT);
  o->gc = gc; o->gr = gr; o->gx = gx;
  if (!plan(s, o)) return false;
  o->last_x = -1;
  R.norders++;
  return true;
}

bool kaw_rts_order_goal(uint16_t unit, int *gx) {
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == unit) { *gx = R.orders[i].gx; return true; }
  return false;
}

void kaw_rts_refuse_at(int x, int y) { refuse(x, y); }

/* (build.c) an order is going to that point (whichever unit carries it now) */
bool kaw_rts_order_to(int gx, int gr) {
  for (int i = 0; i < R.norders; i++) if (R.orders[i].gx == gx && R.orders[i].gr == gr && !R.orders[i].ghost) return true;
  return false;
}

/* (the sandbox's `walk`) the game's own walk command for a unit (1 right, -1
 * left, 0 halt), with no route */
bool kaw_rts_walk_unit(Snes *s, uint16_t unit, int d) {
  if (unit < W_OBJ_POOL || unit >= 0x1C7D) return false;
  attack_end(s, unit);
  for (int i = 0; i < R.norders; i++) if (R.orders[i].unit == unit) { drop_order(i); break; }
  if (d) walk_way(s, unit, d); else halt_unit(s, unit);
  return true;
}
