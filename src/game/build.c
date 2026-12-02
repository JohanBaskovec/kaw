/*
 * Builders place what they build (an enhancement: mouse & keyboard and
 * touch; docs/MOUSE.md, Builders).
 *
 * In the original, the builders' catapult (second box), tent (third) and
 * ladder (sixth) are built where the troop's head stands when the action
 * runs (0E:9332 runs the troop's action, 07:19, for its head each step):
 *   - catapult (0E:D5BD > 0D:F7A6, one try: it clears the action): the
 *     ground around the head free of hazards (0B:ED44), no wall in the
 *     body's row 3 columns left to 4 right (0B:EDA5), 5 cells of solid
 *     ground ahead (0B:EE43), 3 builders in the troop (0E:E16B); the head
 *     halts, the troop gathers on it (0E:E19B), and the catapult object
 *     (handler 0E:D80D, parts $0634) is made at the head's place;
 *   - tent (0E:DA19 > 0D:F7F0, held): only on a tent pole, the head on it
 *     exactly (0D:F8C9) with 4 builders (0E:E197); the game halts the head
 *     there itself;
 *   - ladder (0E:E078 > 0D:F9AB, held until built): hazards as for the
 *     catapult, 4 empty rows above solid ground in the head's two columns
 *     (0B:EEB7); the head builds a ladder of 2 x 3 tiles (DB $07DB-07E5)
 *     there and leaves the troop.
 * Here the box doesn't run the action: a ghost of the thing follows the
 * pointer, red where it can't be built (the same tests, the troop's size,
 * and a route there); a click places it (touch, with no hover: a tap shows
 * the ghost there, a second tap there places it); a right click (a long
 * press) or the box again cancels. Placed, the head gets a move order there
 * (rts.c) and, once it's there, the troop's action is set, so the game
 * builds it as it always does. The ghost stays, fainter, until then.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kaw_util.h"
#include "kaw_path.h"

enum { K_CATAPULT = 1, K_TENT = 2, K_LADDER = 5 };     /* the box = the troop's action */
#define CLASS_BUILDERS 1
#define TROOP_ACTION 0x0719
#define TROOP_CLASS 0x0721
#define TROOP_LIST 0x0739
#define W_POLE_X 0x07AD
#define W_POLE_Y 0x07BD
#define W_POLE_SIZE 0x07CF
#define W_LADDER_TILES 0x07DB        /* 6 tile words: top left, top right, middle..., bottom */
#define W_TENT_TILES W7F(0x3968)     /* 7 rows (bottom first, $20 bytes apart) of 9 tiles; bit 15 = none */
#define CATAPULT_PARTS 0x0634       /* its parts: 7 for the catapult, then 4 for the aim's arrow (left out) */
#define CATAPULT_BODY 7
#define CATAPULT_ATTR 0x2600
#define H_CATAPULT_WAIT 0xD5C2       /* the head waits for the troop to gather (OBJ_HANDLER2) */
#define H_CATAPULT_MAKE 0xD639
#define H_CATAPULT_WORK 0xD6C7       /* a builder working a catapult */
#define H_TENT_UP 0xDC5C
#define POLE_SNAP 40                 /* pointer pixels from a pole that snap the tent onto it */
#define PLACE_NEAR 3                 /* the head this close to its place: there */
#define DONE_WAIT 400                /* steps an action set may take to start building */

static int need(int kind) { return kind == K_CATAPULT ? 3 : kind == K_TENT ? 4 : 1; }

typedef struct {
  int kind;                          /* 0 = none */
  uint16_t g, head, type;
  int hx, hy, c, r;                  /* the head's place (object position), its map node */
  bool right;                        /* facing right there (the catapult) */
  bool ok;
} Place;

static struct {
  bool installed;
  Place p;                           /* being placed (pointer) */
  int wx, wy; bool inside;           /* the pointer on the map (inside: over the map, hovering) */
  bool preview; int tx, ty;          /* touch (no hover): the first tap shows the ghost there, a second there places it */
  int rc, rr, rsc, rsr; bool rok;    /* the last route check (goal, start, result) */
  struct { Place p; int phase, wait; } job[4];   /* per troop (group / 2): placed, on its way / building */
} B;

static uint16_t w16(Snes *s, uint32_t a) { return wram_get(s, a); }
static uint16_t map_tile(Snes *s, int c, int r) {
  if (c < 0 || c >= 256 || r < 0 || r >= 64) return 0;
  return w16(s, W_LEVEL_MAP + (uint32_t)r * 512 + (uint32_t)c * 2);
}
static uint16_t tile_attr(Snes *s, uint16_t t) { return w16(s, W_TILE_ATTR + ((t & 0x03FF) << 1)); }
static uint16_t cell_attr(Snes *s, int c, int r) { return tile_attr(s, map_tile(s, c, r)); }
static int16_t sx16(uint16_t v) { return (int16_t)v; }

/* the head's map column as the game's tests take it (0E:E213: one left of
 * its middle's), for an object x */
static int head_col(int x) { return (((x >> 2) - 1) & 0x1FE) >> 1; }

/* ---- the game's tests, for a head at (x, y) (its ground row r = (y + 16) / 8) ---- */

/* 0B:ED44: no hazard in the body's row (attribute & $34) or the ground's
 * (& $3C), a column either side */
static bool test_hazards(Snes *s, int k, int r) {
  for (int c = k - 1; c <= k + 1; c++) {
    if (cell_attr(s, c, r - 1) & 0x34) return false;
    if (cell_attr(s, c, r) & 0x3C) return false;
  }
  return true;
}
/* 0B:EE89 / EF34: a ground cell to build on: solid, not a ladder's top, not dp $33's tile */
static bool ground_cell(Snes *s, int c, int r, bool ee89) {
  uint16_t t = map_tile(s, c, r), a = tile_attr(s, t);
  if (!(a & 0x0001)) return false;
  if (ee89 && (a & 0x4000)) return false;
  if (t == w16(s, W_LADDER_TILES) || t == w16(s, W_LADDER_TILES + 2)) return false;
  return t != dp_get(s, 0x33);
}
static bool catapult_ok(Snes *s, int x, int r, bool right) {
  int k = head_col(x);
  if (!test_hazards(s, k, r)) return false;
  for (int c = k - 3; c <= k + 4; c++) if (cell_attr(s, c, r - 1) & 0x2006) return false;   /* 0B:EDA5 */
  int c0 = right ? k - 3 : k;                                                             /* 0B:EE43 */
  for (int c = c0; c < c0 + 5; c++) if (!ground_cell(s, c, r, true)) return false;
  return true;
}
/* 0B:EEB7 (and 0B:ED44): the ladder's two columns */
static bool ladder_ok(Snes *s, int x, int r) {
  int k = head_col(x);
  if (!test_hazards(s, k, r)) return false;
  for (int c = k; c <= k + 1; c++) {
    if (cell_attr(s, c, r - 4) & 0x2006) return false;
    for (int rr = r - 3; rr <= r - 1; rr++) {
      uint16_t t = map_tile(s, c, rr);
      if (t & 0x2000) return false;
      if ((t & 0x03FF) == w16(s, W_LADDER_TILES) || (t & 0x03FF) == w16(s, W_LADDER_TILES + 2)) return false;
      if (tile_attr(s, t) & 0x00CF) return false;
    }
    if (!ground_cell(s, c, r, false)) return false;
  }
  return true;
}
/* a tent pole there (0D:F8C9: the list at 07:AD / 07:BD) */
static int pole_near(Snes *s, int wx, int wy, int *px, int *py) {
  int best = -1, bd = POLE_SNAP;
  uint16_t n = w16(s, W_POLE_SIZE);
  for (uint16_t i = 0; i < n && i < 16; i += 2) {
    int x = w16(s, W_POLE_X + i), y = w16(s, W_POLE_Y + i);
    if (!x && !y) continue;
    int d = abs(x + 8 - wx) + abs(y + 8 - wy);
    if (d < bd) { bd = d; best = i; *px = x; *py = y; }
  }
  return best;
}
static bool pole_at(Snes *s, int x, int y) {
  uint16_t n = w16(s, W_POLE_SIZE);
  for (uint16_t i = 0; i < n && i < 16; i += 2)
    if (w16(s, W_POLE_X + i) == x && w16(s, W_POLE_Y + i) == y && (x || y)) return true;
  return false;
}

/* ---- the troop ---- */

static bool leaving(Snes *s, uint16_t u) { return obj_get(s, u, OBJ_TARGET) & 0x8000; }
/* builders of troop g that can build (as 0E:E16B counts: not leaving, not working a catapult) */
static int builders(Snes *s, uint16_t g) {
  int n = 0;
  for (int y = 0; y <= 0x2E; y += 2) {
    uint16_t u = wram_get(s, TROOP_LIST + y);
    if (u & 0x8000 || u >= 0x2000 || (obj_get(s, u, OBJ_UNIT) & 0xFF) != g) continue;
    if (leaving(s, u) || obj_get(s, u, OBJ_HANDLER2) == H_CATAPULT_WORK) continue;
    n++;
  }
  return n;
}
/* the troop's head: the unit of group g that follows no one */
static uint16_t troop_head(Snes *s, uint16_t g) {
  for (int y = 0; y <= 0x2E; y += 2) {
    uint16_t u = wram_get(s, TROOP_LIST + y);
    if (u & 0x8000 || u >= 0x2000 || (obj_get(s, u, OBJ_UNIT) & 0xFF) != g) continue;
    if (obj_get(s, u, OBJ_TARGET) == 0 && obj_get(s, u, OBJ_HANDLER2) != H_CATAPULT_WORK) return u;
  }
  return 0xFFFF;
}
static bool listed(Snes *s, uint16_t u, uint16_t type) {
  if (u < W_OBJ_POOL || u >= 0x2000) return false;
  for (int y = 0; y <= 0x2E; y += 2)
    if (wram_get(s, TROOP_LIST + y) == u) return obj_get(s, u, OBJ_UNIT) == type;
  return false;
}

/* a route for the head from where it stands to (c, r): checked again only
 * when either end changes */
static bool route_ok(Snes *s, uint16_t head, int c, int r) {
  int sc, sr;
  if (!kaw_path_unit_node(s, sx16(obj_get(s, head, OBJ_X)), sx16(obj_get(s, head, OBJ_Y)), &sc, &sr)) {
    if (B.rc == c && B.rr == r) return B.rok;          /* (between places: as last time) */
    return false;
  }
  if (B.rc == c && B.rr == r && B.rsc == sc && B.rsr == sr) return B.rok;
  static KawPathNode nodes[512];
  B.rc = c; B.rr = r; B.rsc = sc; B.rsr = sr;
  B.rok = kaw_path_find(s, sc, sr, c, r, nodes, 512, kaw_path_troop_flags(s, head)) > 0;
  return B.rok;
}

/* where the thing goes for the pointer, and whether it can */
static void place_at(Snes *s, Place *p, int wx, int wy) {
  int c, r;
  p->ok = false;
  if (p->kind == K_TENT) {
    int px, py;
    if (pole_near(s, wx, wy, &px, &py) >= 0) {
      p->hx = px; p->hy = py;
      p->c = (px + 4) >> 3; p->r = (py + 16) >> 3;
      p->ok = kaw_path_standable(s, p->c, p->r) && builders(s, p->g) >= need(p->kind) && route_ok(s, p->head, p->c, p->r);
      return;
    }
    p->hx = wx - 8; p->hy = wy - 16; p->c = (p->hx + 4) >> 3; p->r = (p->hy + 16) >> 3;
    return;
  }
  if (!kaw_path_snap(s, wx, wy, &c, &r)) {
    p->hx = wx - 8; p->hy = wy - 16; p->c = (p->hx + 4) >> 3; p->r = (p->hy + 16) >> 3;
    return;
  }
  p->c = c; p->r = r;
  p->hx = c * 8; p->hy = r * 8 - 16;                    /* (its middle in column c; x & 7 = 0: steady for the tests, and the ladder's x & 3 = 0) */
  int ux = sx16(obj_get(s, p->head, OBJ_X));
  p->right = p->hx > ux ? true : p->hx < ux ? false : (obj_get(s, p->head, OBJ_ATTR) & ATTR_PART_TABLE) != 0;
  bool here = p->kind == K_CATAPULT ? catapult_ok(s, p->hx, r, p->right) : ladder_ok(s, p->hx, r);
  p->ok = here && builders(s, p->g) >= need(p->kind) && route_ok(s, p->head, c, r);
}

/* ---- placing ---- */

bool kaw_build_placing(void) { return B.p.kind != 0; }

void kaw_build_pointer(Snes *s, int wx, int wy, bool inside) {
  (void)s;
  B.wx = wx; B.wy = wy; B.inside = inside;
}

static void drop_job(Snes *s, int j, bool clear) {
  if (!B.job[j].p.kind) return;
  uint16_t g = B.job[j].p.g;
  if (clear && wram_get(s, TROOP_ACTION + g) == (uint16_t)B.job[j].p.kind) wram_set(s, TROOP_ACTION + g, 0);
  B.job[j].p.kind = 0;
}

/* the status bar's box for troop g (0E:9302's hook, home.c): true when it's
 * taken here (the action isn't run) */
bool kaw_build_action(Snes *s, uint16_t g, uint16_t box) {
  if (!B.installed || g >= 8 || (g & 1)) return false;
  int j = g / 2;
  bool again = box && ((B.p.kind && B.p.g == g && B.p.kind == (int)box) || B.job[j].p.kind == (int)box);
  if (B.p.kind && B.p.g == g) B.p.kind = 0;                 /* (another box: placing ends) */
  if (B.job[j].p.kind) drop_job(s, j, true);                /* (any box: what was placed is forgotten) */
  if (again) return true;                                   /* the same box again: cancelled */
  if (box != K_CATAPULT && box != K_TENT && box != K_LADDER) return false;
  if (!kaw_rts_on(s) || wram_get(s, TROOP_CLASS + g) != CLASS_BUILDERS) return false;
  uint16_t head = troop_head(s, g);
  if (head == 0xFFFF) return false;
  memset(&B.p, 0, sizeof B.p);
  B.p.kind = box; B.p.g = g; B.p.head = head; B.p.type = obj_get(s, head, OBJ_UNIT);
  B.rc = -1; B.preview = false;
  return true;
}

void kaw_build_cancel(void) { B.p.kind = 0; }

/* a left click on the map while placing: placed there if it can be */
void kaw_build_click(Snes *s, int wx, int wy) {
  Place *p = &B.p;
  if (!p->kind) return;
  if (!listed(s, p->head, p->type) || leaving(s, p->head)) { p->kind = 0; return; }
  if (!B.inside) {                                          /* (touch: no hover) */
    Place q = *p;
    place_at(s, &q, wx, wy);
    if (!B.preview || q.hx != p->hx || q.hy != p->hy) { B.preview = true; B.tx = wx; B.ty = wy; *p = q; return; }
  }
  place_at(s, p, wx, wy);
  if (!p->ok) { kaw_rts_refuse_at(wx, wy); return; }
  if (!kaw_rts_order_exact(s, p->head, p->c, p->r, p->hx + 8)) { kaw_rts_refuse_at(wx, wy); return; }
  int j = p->g / 2;
  B.job[j].p = *p;
  B.job[j].phase = 0; B.job[j].wait = 0;
  p->kind = 0;
}

/* ---- each game step: the placed things ---- */

/* the head is there (halted within PLACE_NEAR of the place: the route's
 * executor stops it within a pixel or two): it's put on the place exactly
 * (the tent's test wants it on the pole), and the troop's action is set */
static void set_action(Snes *s, int j) {
  Place *p = &B.job[j].p;
  if (sx16(obj_get(s, p->head, OBJ_X)) != p->hx) obj_set(s, p->head, OBJ_X, (uint16_t)p->hx);
  wram_set(s, TROOP_ACTION + B.job[j].p.g, (uint16_t)B.job[j].p.kind);
  B.job[j].phase = 1; B.job[j].wait = 0;
}

void kaw_build_step(Snes *s) {
  if (!B.installed) return;
  if (B.p.kind) {
    if (!listed(s, B.p.head, B.p.type) || leaving(s, B.p.head)) B.p.kind = 0;
    else if (B.inside) place_at(s, &B.p, B.wx, B.wy);
    else if (B.preview) place_at(s, &B.p, B.tx, B.ty);
  }
  for (int j = 0; j < 4; j++) {
    Place *p = &B.job[j].p;
    if (!p->kind) continue;
    uint16_t u = p->head, g = p->g;
    if (wram_get(s, TROOP_CLASS + g) != CLASS_BUILDERS) { p->kind = 0; continue; }
    bool alive = listed(s, u, p->type);
    int x = alive ? sx16(obj_get(s, u, OBJ_X)) : 0, y = alive ? sx16(obj_get(s, u, OBJ_Y)) : 0;
    if (B.job[j].phase == 0) {
      if (!alive || leaving(s, u)) { p->kind = 0; continue; }
      int gx;
      bool going = kaw_rts_order_goal(u, &gx);
      if (going && gx != p->hx + 8) { p->kind = 0; continue; }   /* (another order replaced it) */
      bool near = abs(x - p->hx) <= PLACE_NEAR && abs(y - p->hy) <= 2;
      if (!going) {
        if (near) set_action(s, j);
        else p->kind = 0;                                   /* (the order failed: the red cross showed) */
      }
      continue;
    }
    /* the action is set: the game builds (or not); the ghost goes once it has started */
    B.job[j].wait++;
    uint16_t act = wram_get(s, TROOP_ACTION + g);
    int gx;
    if (alive && kaw_rts_order_goal(u, &gx) && gx != p->hx + 8) { drop_job(s, j, true); continue; }   /* (ordered elsewhere) */
    if (p->kind == K_CATAPULT) {
      uint16_t h2 = alive ? obj_get(s, u, OBJ_HANDLER2) : 0;
      if (h2 == H_CATAPULT_WAIT || h2 == H_CATAPULT_MAKE) continue;   /* (gathering, made next) */
      if (B.job[j].wait > 2) p->kind = 0;                   /* built, or the game's test said no */
    } else if (p->kind == K_TENT) {
      if (!pole_at(s, p->hx, p->hy) || act != K_TENT || (alive && obj_get(s, u, OBJ_HANDLER2) == H_TENT_UP)) p->kind = 0;
      else if (B.job[j].wait > DONE_WAIT) drop_job(s, j, true);
    } else {
      if (!alive || leaving(s, u) || act != K_LADDER) p->kind = 0;
      else if (B.job[j].wait > DONE_WAIT) drop_job(s, j, true);
    }
  }
}

void kaw_build_reset(void) { memset(&B.p, 0, sizeof B.p); memset(B.job, 0, sizeof B.job); B.rc = -1; }
void kaw_build_install(void) { B.installed = true; kaw_build_reset(); }

/* the box to mark with the red cross for troop g (pressed again: cancelled), or -1 */
int kaw_build_box(uint16_t g) {
  if (!B.installed || g >= 8 || (g & 1)) return -1;
  if (B.p.kind && B.p.g == g) return B.p.kind;
  if (B.job[g / 2].p.kind) return B.job[g / 2].p.kind;
  return -1;
}

/* ---- the ghosts' pictures ---- */

#define IMG_W 96
#define IMG_H 80
static uint32_t img[5][IMG_W * IMG_H];

/* the picture of what p builds into px (IMG_W x IMG_H at most), its top-left
 * from the head's position (object coordinates) */
static bool picture(Snes *s, const Place *p, uint32_t *px, int *x0, int *y0, int *w, int *h) {
  int k = head_col(p->hx), r = p->r;
  if (p->kind == K_CATAPULT) {
    uint16_t attr = (uint16_t)(CATAPULT_ATTR | (p->right ? ATTR_PART_TABLE : 0));
    return kaw_render_parts(s, CATAPULT_PARTS, CATAPULT_BODY, attr, x0, y0, w, h, px, IMG_W, IMG_H);
  }
  uint16_t cells[9 * 7];
  int cw, ch;
  if (p->kind == K_TENT) {
    cw = 9; ch = 7;
    for (int i = 0; i < 7; i++)                           /* (row i of the table: map row r - 1 - i) */
      for (int c = 0; c < 9; c++) cells[(6 - i) * 9 + c] = w16(s, W_TENT_TILES + (uint32_t)i * 0x20 + (uint32_t)c * 2);
    *x0 = (k - 3) * 8 + 4 - p->hx; *y0 = (r - 7) * 8 - p->hy;
  } else {
    cw = 2; ch = 3;
    for (int i = 0; i < 6; i++) cells[i] = w16(s, W_LADDER_TILES + (uint32_t)i * 2);
    *x0 = k * 8 + 4 - p->hx; *y0 = (r - 3) * 8 - p->hy;
  }
  *w = cw * 8; *h = ch * 8;
  uint16_t use[9 * 7];
  for (int i = 0; i < cw * ch; i++) use[i] = cells[i] & 0x8000 ? 0 : cells[i];
  memset(px, 0, (size_t)*w * (size_t)*h * 4);
  if (!kaw_zoom_ready(s)) return false;
  kaw_render_tiles(s, use, cw, ch, px, *w);
  for (int i = 0; i < cw * ch; i++)                         /* (no tile there: nothing) */
    if (cells[i] & 0x8000)
      for (int yy = 0; yy < 8; yy++) memset(px + ((i / cw) * 8 + yy) * *w + (i % cw) * 8, 0, 8 * 4);
  return true;
}

/* the ghosts to draw over the picture (game screen coordinates: object
 * position minus kaw_picture_camera): the one being placed (if the pointer
 * is over the map), state 0 / 1 = can / can't be built there; the placed
 * ones, state 2 */
int kaw_build_ghosts(Snes *s, KawGhost *out, int max) {
  if (!B.installed || !kaw_in_level(s) || !kaw_zoom_ready(s)) return 0;
  int n = 0, cx, cy;
  kaw_picture_camera(s, &cx, &cy);
  for (int i = 0; i < 5 && n < max; i++) {
    const Place *p = i == 0 ? &B.p : &B.job[i - 1].p;
    if (!p->kind || (i == 0 && !B.inside && !B.preview)) continue;
    int x0, y0, w, h;
    if (!picture(s, p, img[i], &x0, &y0, &w, &h)) continue;
    KawGhost *g = &out[n++];
    g->x = p->hx + x0 - cx; g->y = p->hy + y0 - cy; g->w = w; g->h = h; g->px = img[i];
    g->state = (uint8_t)(i == 0 ? (p->ok ? 0 : 1) : 2);
  }
  return n;
}

/* (tests) what's being placed and what's placed */
void kaw_build_status(Snes *s, char *buf, int size) {
  (void)s;
  int len = snprintf(buf, (size_t)size, "build: placing %d", B.p.kind);
  if (B.p.kind) len += snprintf(buf + len, (size_t)(size - len), " at %d %d %s", B.p.hx, B.p.hy, B.p.ok ? "ok" : "no");
  for (int j = 0; j < 4 && len < size; j++)
    if (B.job[j].p.kind) len += snprintf(buf + len, (size_t)(size - len), "; troop %d: %d at %d %d phase %d", j * 2, B.job[j].p.kind, B.job[j].p.hx, B.job[j].p.hy, B.job[j].phase);
}
