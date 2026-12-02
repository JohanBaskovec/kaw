/*
 * The level editor (docs/EDITOR.md).
 *
 * The level being made is played frozen: its objects aren't updated (their
 * handlers don't run, so they stay where they are, drawn as usual) and no
 * enemies come out; the camera is the editor's. Edits change the level both
 * in the running game (the map in WRAM, the objects, the poles' list) and in
 * the custom level (kaw_level.h), which is what's saved and test-played.
 *
 * Edits that touch the game's objects run at the gameplay loop's VBlank
 * wait (0E:822F), between frames in bank 0E, where the game's own routines
 * can be called as it calls them (as the sandbox does).
 *
 * Ground pieces are parts of the game's own levels of the same world, named
 * by where they are (level, columns, rows): their tiles are read from the
 * player's ROM at runtime (lz.c), so no game data is in this file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kaw_game.h"
#include "kaw_editor.h"
#include "kaw_level.h"
#include "kaw_lz.h"
#include "kaw_path.h"

#define CODE_GAMEPLAY_WAIT 0x0E822Fu   /* the gameplay loop's VBlank wait (a spin: it runs many times a step) */
#define CAMERA_MODE W7F(0x646F)
#define CAMERA_HOLD W7F(0x6471)
#define W_POLE_X 0x07AD
#define W_POLE_Y 0x07BD
#define W_POLE_SIZE 0x07CF

/* ---- the catalogue ---- */
enum { K_PIECE, K_OBJECT, K_POLE, K_TENT };
enum { C_GROUND, C_BUILDINGS, C_SCENERY, C_ENEMIES, C_TRAPS, C_ITEMS, C_SPECIAL, NCAT };
static const char *const CAT_NAME[NCAT] = { "Ground", "Buildings", "Scenery", "Enemies", "Traps", "Items", "Special" };

typedef struct {
  uint8_t world;                    /* 1 Real World, 2 Goblin Underworld, 3 Cloud World (03:FDF6) */
  uint8_t cat, kind;
  const char *name;
  uint8_t level, c0, r0, c1, r1;    /* a piece: that level's map, columns c0-c1, rows r0-r1 */
  uint16_t tmpl;                    /* an object: its template */
} Item;

#define PIECE(w, c, n, l, a, b, x, y) { w, c, K_PIECE, n, l, a, b, x, y, 0 }
#define OBJECT(w, c, n, t) { w, c, K_OBJECT, n, 0, 0, 0, 0, 0, t }
static const Item ITEMS[] = {
  /* Real World: level 1's map */
  PIECE(1, C_GROUND, "Grass", 1, 236, 43, 238, 47),
  PIECE(1, C_GROUND, "Earth", 1, 236, 45, 238, 47),
  PIECE(1, C_GROUND, "Slope", 1, 214, 39, 219, 44),
  PIECE(1, C_GROUND, "Ladder", 1, 225, 44, 226, 47),
  PIECE(1, C_GROUND, "Bridge", 1, 185, 36, 196, 44),
  PIECE(1, C_GROUND, "Stone", 1, 32, 45, 40, 45),
  PIECE(1, C_BUILDINGS, "House", 1, 196, 25, 212, 38),
  PIECE(1, C_BUILDINGS, "Cottage", 1, 226, 32, 235, 42),
  PIECE(1, C_BUILDINGS, "Tower", 1, 32, 27, 43, 44),
  PIECE(1, C_SCENERY, "Tree", 1, 220, 35, 225, 42),
  PIECE(1, C_SCENERY, "Big tree", 1, 239, 35, 244, 42),
  OBJECT(1, C_ENEMIES, "Swordsman", 0x0504),
  OBJECT(1, C_ENEMIES, "Archer", 0x0344),
  OBJECT(1, C_ENEMIES, "Knight", 0x0004),
  OBJECT(1, C_TRAPS, "Cannon >", 0x09C4),
  OBJECT(1, C_TRAPS, "< Cannon", 0x0A04),
  OBJECT(1, C_TRAPS, "Boulder", 0x0DB8),
  OBJECT(1, C_SPECIAL, "Goal", 0x10F8),
  /* Goblin Underworld: level 5's map */
  PIECE(2, C_GROUND, "Walkway", 5, 164, 40, 171, 40),
  PIECE(2, C_GROUND, "Floor", 5, 6, 59, 13, 59),
  PIECE(2, C_GROUND, "Rock", 5, 140, 32, 143, 35),
  PIECE(2, C_GROUND, "Ladder", 5, 175, 40, 176, 43),
  PIECE(2, C_BUILDINGS, "Tanks", 5, 141, 17, 157, 24),
  PIECE(2, C_BUILDINGS, "Furnace", 5, 165, 31, 172, 39),
  PIECE(2, C_BUILDINGS, "Tower", 5, 182, 24, 188, 39),
  PIECE(2, C_BUILDINGS, "Railing", 5, 191, 37, 198, 39),
  PIECE(2, C_SCENERY, "Mushrooms", 5, 6, 52, 19, 58),
  OBJECT(2, C_ENEMIES, "Goblin", 0x04C4),
  OBJECT(2, C_ENEMIES, "Fire goblin", 0x0444),
  OBJECT(2, C_ENEMIES, "Gun machine", 0x0484),
  OBJECT(2, C_ENEMIES, "Creature", 0x0284),
  OBJECT(2, C_TRAPS, "Drip", 0x0244),
  OBJECT(2, C_SPECIAL, "Goal", 0x1138),
  /* Cloud World: level 12's map */
  PIECE(3, C_GROUND, "Cloud", 12, 147, 16, 159, 20),
  PIECE(3, C_GROUND, "Big cloud", 12, 94, 52, 126, 60),
  PIECE(3, C_GROUND, "Pipe", 12, 164, 11, 170, 12),
  PIECE(3, C_GROUND, "Pipe up", 12, 163, 12, 164, 18),
  PIECE(3, C_BUILDINGS, "Dome", 12, 97, 41, 114, 51),
  PIECE(3, C_BUILDINGS, "Statue", 12, 131, 10, 149, 28),
  PIECE(3, C_SCENERY, "Spiral", 12, 208, 14, 213, 27),
  OBJECT(3, C_ENEMIES, "Soldier", 0x0FB8),
  OBJECT(3, C_ENEMIES, "Thrower", 0x0FF8),
  OBJECT(3, C_SPECIAL, "Goal", 0x1178),
  /* every world */
  OBJECT(0, C_ITEMS, "Gold", 0x0D38),
  OBJECT(0, C_ITEMS, "Key", 0x0EF8),
  { 0, C_SPECIAL, K_POLE, "Tent pole", 0, 0, 0, 0, 0, 0 },
  { 0, C_SPECIAL, K_TENT, "Tent", 0, 0, 0, 0, 0, 0 },
};
#define NITEMS ((int)(sizeof ITEMS / sizeof ITEMS[0]))

/* ---- state ---- */
#define MAX_ACTIONS 64
enum { A_PAINT, A_ERASE, A_PLACE, A_POLE, A_TENT };
typedef struct { uint8_t type; int16_t item; int x, y; } Action;

static struct {
  Snes *s;
  KawEditorHost host;
  bool installed;
  int mode, pending, slot;
  KawLevel lv;
  int world;                        /* of the level being made */
  int cat, sel[NCAT], scroll[NCAT];
  /* the view and the pointer */
  bool view;
  double gx0, gy0, zoom, fw;
  double fx, fy;
  bool inside;
  int buttons, prev;
  int keys;
  int cam_x, cam_y;
  bool drag;
  double drag_fx, drag_fy;
  int drag_cx, drag_cy;
  int last_c, last_r;               /* painting: the last stamp */
  Action q[MAX_ACTIONS];
  int nq;
  uint16_t live[KAW_LEVEL_MAX_OBJS];   /* each object's game object (0 = none) */
  char msg[64];
  int msg_frames;
  int frame;
} E;

static bool g_restart;                /* out to the main menu at the next gameplay loop wait */
static bool g_restart_wait;           /* ... once the buttons are up (the menu would take a held one as a press) */
static int g_after;                   /* then: 1 test the level, 2 leave the editor */
static void test_level(Snes *s);

static void message(const char *m) { snprintf(E.msg, sizeof E.msg, "%s", m); E.msg_frames = 150; }

static uint16_t rom16(Snes *s, uint32_t a) { return (uint16_t)(snes_peek(s, a) | (snes_peek(s, a + 1) << 8)); }
static int world_of(Snes *s, int level) {
  int k = rom16(s, 0x03FDF6u + (uint32_t)(level - 1) * 2);
  return k >= 1 && k <= 3 ? k : 1;
}
static bool item_here(int i) { return ITEMS[i].world == 0 || ITEMS[i].world == E.world; }

/* ---- pieces: the source levels' maps, and previews ---- */
static struct { int level; uint16_t *map; } g_src[3];
static const uint16_t *source_map(Snes *s, int level) {
  for (int i = 0; i < 3; i++) if (g_src[i].level == level && g_src[i].map) return g_src[i].map;
  for (int i = 0; i < 3; i++)
    if (!g_src[i].map || i == 2) {
      if (!g_src[i].map) g_src[i].map = malloc(KAW_LEVEL_CELLS * sizeof(uint16_t));
      if (!g_src[i].map) return NULL;
      g_src[i].level = 0;
      if (!kaw_lz_level_map(s, level, g_src[i].map)) return NULL;
      g_src[i].level = level;
      return g_src[i].map;
    }
  return NULL;
}
static int piece_w(const Item *it) { return it->c1 - it->c0 + 1; }
static int piece_h(const Item *it) { return it->r1 - it->r0 + 1; }
/* a piece's cells (empty cells: the world's empty tile, left out when stamped) */
static bool piece_cells(Snes *s, const Item *it, uint16_t *out) {
  const uint16_t *m = source_map(s, it->level);
  if (!m) return false;
  for (int r = 0; r < piece_h(it); r++)
    for (int c = 0; c < piece_w(it); c++) out[r * piece_w(it) + c] = m[(it->r0 + r) * KAW_LEVEL_COLS + it->c0 + c];
  return true;
}

typedef struct { uint32_t *px; int w, h, version; bool tried; int world; } Image;
static Image g_img[NITEMS];

static void render_preview(Snes *s, int i) {
  Image *im = &g_img[i];
  if (im->tried && im->world == E.world) return;
  if (!kaw_zoom_ready(s) || (dp_get(s, DP_BRIGHTNESS) & 0xFF) != 0x0F) return;   /* (not while the level fades in) */
  const Item *it = &ITEMS[i];
  if (it->kind != K_PIECE) return;
  int w = piece_w(it), h = piece_h(it);
  static uint16_t cells[64 * 64];
  if (w > 64 || h > 64 || !piece_cells(s, it, cells)) { im->tried = true; im->world = E.world; return; }
  free(im->px);
  im->px = calloc((size_t)(w * 8 * h * 8), sizeof(uint32_t));
  im->w = w * 8; im->h = h * 8;
  if (im->px) kaw_render_tiles(s, cells, w, h, im->px, w * 8);
  im->tried = true; im->world = E.world; im->version++;
}

const uint32_t *kaw_editor_image(int id, int *w, int *h, int *version) {
  if (id < 0 || id >= NITEMS || !g_img[id].px) return NULL;
  *w = g_img[id].w; *h = g_img[id].h; *version = g_img[id].version;
  return g_img[id].px;
}

/* ---- the running level ---- */
static void set_cell(Snes *s, int c, int r, uint16_t v) {
  if (c < 0 || c >= KAW_LEVEL_COLS || r < 0 || r >= KAW_LEVEL_ROWS) return;
  int k = r * KAW_LEVEL_COLS + c;
  E.lv.map[k] = v; E.lv.set[k] = 1;
  wram_set(s, W_LEVEL_MAP + (uint32_t)k * 2, v);
  wram_set(s, W_MAP_COPY + (uint32_t)k * 2, v);
}
static uint16_t empty_cell(void) { return kaw_level_empty_cell(E.lv.base); }
/* the cell as the level had it before the author changed it */
static uint16_t original_cell(int k) {
  int lvl;
  const uint16_t *base = kaw_level_base_map(&lvl);
  return E.lv.empty || lvl != E.lv.base ? empty_cell() : base[k];
}

static void poles_to_game(Snes *s) {
  int n = E.lv.npole < 8 ? E.lv.npole : 8;
  for (int i = 0; i < n; i++) {
    wram_set(s, W_POLE_X + (uint32_t)i * 2, E.lv.pole[i].x);
    wram_set(s, W_POLE_Y + (uint32_t)i * 2, E.lv.pole[i].y);
  }
  wram_set(s, W_POLE_SIZE, (uint16_t)(n * 2));
}

static int active_index(Snes *s, uint16_t o) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) if (wram_get(s, W_ACTIVE_LIST + i) == o) return i;
  return 0;
}
static void free_object(Snes *s, uint16_t o) {
  int i = active_index(s, o);
  if (!i) return;
  Cpu *c = &s->cpu;
  dp_set(s, DP_CUR_OBJ, o);
  c->x = o; c->y = (uint16_t)i;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_near(s, 0x8FF9);                 /* (the object's slot back to the pool, off the active list) */
}
static uint16_t spawn_object(Snes *s, uint16_t tmpl, int x, int y, int gx, int gy) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x08, (uint16_t)x);
  dp_set(s, 0x0A, (uint16_t)y);
  c->x = tmpl;
  c->p &= (uint8_t)~(FLAG_M | FLAG_X);
  nat_call_near(s, 0xB7E5);                 /* the object (and its unit type when the level has it) */
  uint16_t o = c->x == 0xFFFF ? dp_get(s, 0x59) : c->x;
  if (o < W_OBJ_POOL || o >= 0x1C7D) return 0;
  obj_set(s, o, OBJ_X, (uint16_t)x);
  obj_set(s, o, OBJ_Y, (uint16_t)y);
  obj_set(s, o, OBJ_GOAL_X, (uint16_t)gx);
  obj_set(s, o, OBJ_GOAL_Y, (uint16_t)gy);
  return o;
}
/* an object's goal fields, as the game's levels give the template (the first
 * entry with it in the units' table), else 0 */
static void default_goals(Snes *s, uint16_t tmpl, int *gx, int *gy) {
  *gx = *gy = 0;
  for (uint32_t x = 0; rom16(s, 0x0BB670u + x); x += 12)
    if (rom16(s, 0x0BB67Au + x) == tmpl) { *gx = rom16(s, 0x0BB676u + x); *gy = rom16(s, 0x0BB678u + x); return; }
}
static int distinct_templates(uint16_t extra) {
  uint16_t seen[KAW_LEVEL_MAX_OBJS + 1];
  int n = 0;
  for (int i = 0; i <= E.lv.nobj; i++) {
    uint16_t t = i < E.lv.nobj ? E.lv.obj[i].tmpl : extra;
    bool dup = false;
    for (int j = 0; j < n; j++) dup |= seen[j] == t;
    if (!dup) seen[n++] = t;
  }
  return n;
}

/* where a unit (or a pole, or the tent) stands for a point: x so its middle
 * is there, y 16 above the ground found at or below it */
static bool stand_at(Snes *s, int wx, int wy, int *x, int *y) {
  int c, r;
  if (!kaw_path_snap(s, wx, wy, &c, &r)) return false;
  *x = wx - 8; *y = r * 8 - 16;
  return true;
}

static void do_paint(Snes *s, int item, int c0, int r0) {
  const Item *it = &ITEMS[item];
  static uint16_t cells[64 * 64];
  if (!piece_cells(s, it, cells)) return;
  uint16_t blank = kaw_level_empty_cell(it->level);
  for (int r = 0; r < piece_h(it); r++)
    for (int c = 0; c < piece_w(it); c++) {
      uint16_t v = cells[r * piece_w(it) + c];
      if (v == blank) continue;
      set_cell(s, c0 + c, r0 + r, v);
    }
}

static bool remove_object_near(Snes *s, int wx, int wy) {
  int best = -1, bd = 14;
  for (int i = 0; i < E.lv.nobj; i++) {
    int d = abs(E.lv.obj[i].x + 8 - wx) + abs(E.lv.obj[i].y + 8 - wy);
    if (d < bd) { bd = d; best = i; }
  }
  if (best < 0) return false;
  if (E.live[best]) free_object(s, E.live[best]);
  for (int i = best; i + 1 < E.lv.nobj; i++) { E.lv.obj[i] = E.lv.obj[i + 1]; E.live[i] = E.live[i + 1]; }
  E.lv.nobj--;
  E.live[E.lv.nobj] = 0;
  return true;
}
static bool remove_pole_near(Snes *s, int wx, int wy) {
  for (int i = 0; i < E.lv.npole; i++) {
    int px = E.lv.pole[i].x, py = E.lv.pole[i].y;
    if (wx < px - 4 || wx > px + 12 || wy < py - 56 || wy > py + 16) continue;
    KawLevelCell cell[10];
    int n = kaw_level_pole_cells(s, E.lv.base, px, py, cell);
    for (int k = 0; k < n; k++) {
      if (cell[k].col < 0 || cell[k].col >= KAW_LEVEL_COLS || cell[k].row < 0 || cell[k].row >= KAW_LEVEL_ROWS) continue;
      int at = cell[k].row * KAW_LEVEL_COLS + cell[k].col;
      set_cell(s, cell[k].col, cell[k].row, original_cell(at) == cell[k].tile ? empty_cell() : original_cell(at));
    }
    for (int k = i; k + 1 < E.lv.npole; k++) E.lv.pole[k] = E.lv.pole[k + 1];
    E.lv.npole--;
    poles_to_game(s);
    return true;
  }
  return false;
}
static void do_erase(Snes *s, int wx, int wy) {
  if (remove_object_near(s, wx, wy) || remove_pole_near(s, wx, wy)) return;
  int c = wx >> 3, r = wy >> 3;
  for (int dr = 0; dr <= 1; dr++)
    for (int dc = 0; dc <= 1; dc++) set_cell(s, c + dc, r + dr, empty_cell());
}
static void do_place(Snes *s, int item, int wx, int wy) {
  const Item *it = &ITEMS[item];
  if (E.lv.nobj >= KAW_LEVEL_MAX_OBJS) { message("Too many objects"); return; }
  if (distinct_templates(it->tmpl) > 16) { message("Too many kinds of objects"); return; }
  int x = wx - 8, y = wy - 8, gx, gy;
  if (it->cat == C_ENEMIES || it->cat == C_ITEMS || it->cat == C_SPECIAL) {
    if (!stand_at(s, wx, wy, &x, &y)) { message("Nowhere to stand there"); return; }
  }
  default_goals(s, it->tmpl, &gx, &gy);
  E.lv.obj[E.lv.nobj] = (KawLevelObj){ (uint16_t)x, (uint16_t)y, (uint16_t)gx, (uint16_t)gy, it->tmpl, -1 };
  E.live[E.lv.nobj] = spawn_object(s, it->tmpl, x, y, gx, gy);
  E.lv.nobj++;
}
static void do_pole(Snes *s, int wx, int wy) {
  int x, y;
  if (!stand_at(s, wx, wy, &x, &y)) { message("Nowhere to stand there"); return; }
  if (!kaw_level_add_pole(s, &E.lv, x, y)) { message("8 poles at most"); return; }
  KawLevelCell cell[10];
  int n = kaw_level_pole_cells(s, E.lv.base, x, y, cell);
  for (int k = 0; k < n; k++) set_cell(s, cell[k].col, cell[k].row, cell[k].tile);
  poles_to_game(s);
}
static void do_tent(Snes *s, int wx, int wy) {
  int x, y;
  if (!stand_at(s, wx, wy, &x, &y)) { message("Nowhere to stand there"); return; }
  E.lv.entry_x = (uint16_t)(x - 8); E.lv.entry_y = (uint16_t)y;
  message("The tent moves there when you test");
}

static void queue(uint8_t type, int item, int x, int y) {
  if (E.nq < MAX_ACTIONS) E.q[E.nq++] = (Action){ type, (int16_t)item, x, y };
}

/* the game's objects that are the level's list entries (the level was just
 * loaded, frozen: they're where the list puts them) */
static void match_live(Snes *s) {
  memset(E.live, 0, sizeof E.live);
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (int i = 0; i < E.lv.nobj; i++)
    for (uint16_t k = 2; k < n && k < 0x100; k += 2) {
      uint16_t o = wram_get(s, W_ACTIVE_LIST + k);
      if (o < W_OBJ_POOL || o >= 0x1C7D) continue;
      bool used = false;
      for (int j = 0; j < i; j++) used |= E.live[j] == o;
      if (!used && obj_get(s, o, OBJ_X) == E.lv.obj[i].x && obj_get(s, o, OBJ_Y) == E.lv.obj[i].y) { E.live[i] = o; break; }
    }
}

static void clamp_camera(void) {
  if (E.cam_x < 0) E.cam_x = 0;
  if (E.cam_x > KAW_LEVEL_COLS * 8 - 256) E.cam_x = KAW_LEVEL_COLS * 8 - 256;
  if (E.cam_y < -16) E.cam_y = -16;
  if (E.cam_y > KAW_LEVEL_ROWS * 8 - 168) E.cam_y = KAW_LEVEL_ROWS * 8 - 168;
}

/* the gameplay loop's VBlank wait */
static void on_frame(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow || dp_get(s, DP_VBLANK) != 0x8045) return;   /* (not in a level) */
  if (g_restart) {                                        /* Test, Exit: out through the main menu */
    g_restart = false;
    if (g_after == 1) test_level(s);
    else if (g_after == 2) kaw_editor_quit(s);
    g_after = 0;
    if (kaw_menus_quit_now(s)) return;
  }
  if (E.mode == KAW_EDITOR_OFF) return;
  if (E.mode == KAW_EDITOR_STARTING) {
    if (wram_get(s, DP_LEVEL) != E.lv.base) return;
    E.mode = KAW_EDITOR_EDITING;
    match_live(s);
    E.cam_x = E.lv.entry_x - 100; E.cam_y = E.lv.entry_y - 120;
    clamp_camera();
    E.nq = 0;
  }
  if (E.mode != KAW_EDITOR_EDITING) return;
  bool tick = dp_get(s, DP_VBLANK_COUNT) >= 1;            /* (the pass that leaves the wait: once a game step) */
  if (tick) E.frame++;
  if (tick && E.msg_frames > 0) E.msg_frames--;
  for (int i = 0; i < E.nq; i++) {
    Action *a = &E.q[i];
    switch (a->type) {
    case A_PAINT: do_paint(s, a->item, a->x, a->y); break;
    case A_ERASE: do_erase(s, a->x, a->y); break;
    case A_PLACE: do_place(s, a->item, a->x, a->y); break;
    case A_POLE: do_pole(s, a->x, a->y); break;
    case A_TENT: do_tent(s, a->x, a->y); break;
    }
  }
  E.nq = 0;
  /* the camera: the editor's (held: 0F:EB37 leaves it), the whole map */
  if (tick && (E.keys & KAW_EDITOR_KEY_LEFT)) E.cam_x -= 4;
  if (tick && (E.keys & KAW_EDITOR_KEY_RIGHT)) E.cam_x += 4;
  if (tick && (E.keys & KAW_EDITOR_KEY_UP)) E.cam_y -= 4;
  if (tick && (E.keys & KAW_EDITOR_KEY_DOWN)) E.cam_y += 4;
  clamp_camera();
  dp_set(s, DP_LEVEL_MIN_X, 0);
  dp_set(s, DP_LEVEL_MAX_X, KAW_LEVEL_COLS * 8 - 256);
  dp_set(s, DP_CAMERA_X, (uint16_t)E.cam_x);
  dp_set(s, DP_CAMERA_Y, (uint16_t)E.cam_y);
  wram_set(s, CAMERA_MODE, 7);
  wram_set(s, CAMERA_HOLD, 0x7FFF);
  for (int i = 0; i < NITEMS; i++) if (item_here(i) && ITEMS[i].cat == E.cat) render_preview(s, i);
}

void kaw_editor_install(Snes *s, const KawEditorHost *host) {
  E.s = s;
  if (host) E.host = *host;
  if (E.installed) return;
  E.installed = true;
  snes_set_exec_hook(s, CODE_GAMEPLAY_WAIT, on_frame, NULL);
}

/* ---- starting ---- */
static void begin(Snes *s) {
  E.world = world_of(s, E.lv.base);
  E.mode = KAW_EDITOR_STARTING;
  E.pending = E.lv.base;
  E.nq = 0;
  E.cat = C_GROUND;
  kaw_level_play(s, &E.lv);
}

void kaw_editor_new(Snes *s, int base, bool empty) {
  kaw_level_new(s, &E.lv, base, empty);
  E.slot = -1;
  E.world = world_of(s, base);
  if (empty) {
    /* the whole map to roam, and ground under the tent to start from */
    E.lv.cam_min_x = 0; E.lv.cam_max_x = KAW_LEVEL_COLS * 8 - 256;
    for (int i = 0; i < NITEMS; i++) {
      const Item *it = &ITEMS[i];
      if (it->world != E.world || it->cat != C_GROUND || it->kind != K_PIECE) continue;
      static uint16_t cells[64 * 64];
      if (!piece_cells(s, it, cells)) break;
      int ground = (E.lv.entry_y + 16) / 8, c0 = E.lv.entry_x / 8 - 12;
      uint16_t blank = kaw_level_empty_cell(it->level);
      for (int c = c0; c < c0 + 32 && c < KAW_LEVEL_COLS; c++)
        for (int r = 0; r < piece_h(it) && ground + r < KAW_LEVEL_ROWS; r++) {
          uint16_t v = cells[r * piece_w(it) + ((c - c0) % piece_w(it))];
          if (v == blank || c < 0) continue;
          int k = (ground + r) * KAW_LEVEL_COLS + c;
          E.lv.map[k] = v; E.lv.set[k] = 1;
        }
      break;
    }
  }
  begin(s);
}

static uint8_t g_file[KAW_LEVEL_CELLS * 2 + 8192];

bool kaw_editor_open_file(Snes *s, const uint8_t *data, size_t n, const char **why) {
  static KawLevel lv;
  if (!kaw_level_load(s, &lv, data, n, why)) return false;
  E.lv = lv;
  E.slot = -1;
  begin(s);
  return true;
}

bool kaw_editor_open_slot(Snes *s, int slot) {
  if (!E.host.fetch || slot < 0 || slot >= KAW_EDITOR_SLOTS) return false;
  size_t n = E.host.fetch(E.host.user, slot, g_file, sizeof g_file);
  if (!n || !kaw_editor_open_file(s, g_file, n, NULL)) return false;
  E.slot = slot;
  return true;
}

const char *kaw_editor_slot_name(Snes *s, int slot) {
  static char name[32];
  name[0] = 0;
  if (!E.host.fetch || slot < 0 || slot >= KAW_EDITOR_SLOTS) return name;
  size_t n = E.host.fetch(E.host.user, slot, g_file, sizeof g_file);
  static KawLevel lv;
  if (n && kaw_level_load(s, &lv, g_file, n, NULL)) snprintf(name, sizeof name, "%s", lv.name);
  return name;
}

bool kaw_editor_can_upload(void) { return E.host.upload != NULL; }
void kaw_editor_upload(Snes *s) { (void)s; if (E.host.upload) E.host.upload(E.host.user); }

int kaw_editor_mode(void) { return E.mode; }
bool kaw_editor_frozen(void) { return E.mode == KAW_EDITOR_EDITING || E.mode == KAW_EDITOR_STARTING; }
int kaw_editor_pending_start(void) { return E.pending; }
void kaw_editor_started(Snes *s) { (void)s; E.pending = 0; }
const KawLevel *kaw_editor_level(void) { return E.mode == KAW_EDITOR_OFF ? NULL : &E.lv; }

void kaw_editor_back(Snes *s) { begin(s); }
void kaw_editor_quit(Snes *s) {
  E.mode = KAW_EDITOR_OFF;
  E.pending = 0;
  kaw_level_play(s, NULL);
}

static void test_level(Snes *s) {
  E.mode = KAW_EDITOR_TESTING;
  E.pending = E.lv.base;
  kaw_level_play(s, &E.lv);
}

static void save_level(Snes *s) {
  (void)s;
  if (E.slot < 0) {
    E.slot = 0;
    for (int i = 0; i < KAW_EDITOR_SLOTS; i++) if (!kaw_editor_slot_name(s, i)[0]) { E.slot = i; break; }
    snprintf(E.lv.name, sizeof E.lv.name, "My level %d", E.slot + 1);
  }
  size_t n = kaw_level_save(&E.lv, g_file, sizeof g_file);
  if (n && E.host.store && E.host.store(E.host.user, E.slot, g_file, n)) {
    char m[64];
    snprintf(m, sizeof m, "Saved as \"%s\"", E.lv.name);
    message(m);
  } else message("Couldn't save");
}
static void download_level(Snes *s) {
  (void)s;
  size_t n = kaw_level_save(&E.lv, g_file, sizeof g_file);
  char name[48];
  snprintf(name, sizeof name, "%s.kawlevel", E.lv.name[0] ? E.lv.name : "level");
  for (char *p = name; *p; p++) if (*p == ' ') *p = '-';
  if (n && E.host.download) E.host.download(E.host.user, name, g_file, n);
}

/* ---- the panels ---- */
#define LEFT_W 58
#define TAB_H 13
#define CARD 40
#define STRIP_H 50
#define BTN_H 13
enum { B_TEST, B_SAVE, B_DOWNLOAD, B_EXIT, NBTN };
static const char *const BTN_NAME[NBTN] = { "Test", "Save", "Download", "Exit" };
#define FRAME_H SNES_HEIGHT_MAX     /* the frame the front ends show (overscan: 239 lines) */
static int btn_y(int b) { return FRAME_H - 11 - (NBTN - b) * (BTN_H + 2) - 2; }

static int cat_items(int cat, int *out) {
  int n = 0;
  for (int i = 0; i < NITEMS; i++) if (item_here(i) && ITEMS[i].cat == cat) out[n++] = i;
  return n;
}
static int strip_cards(void) { int n = (int)((E.fw - LEFT_W - 22) / (CARD + 4)); return n < 1 ? 1 : n; }

static bool over_panel(double fx, double fy) { return fx < LEFT_W || fy < STRIP_H; }

static void world_point(Snes *s, double fx, double fy, int *wx, int *wy) {
  int cx, cy;
  kaw_zoom_camera(s, &cx, &cy);
  double z = E.view ? E.zoom : 1, x0 = E.view ? E.gx0 : -(E.fw - 256) / 2;
  double y0 = E.view ? E.gy0 : 0;
  *wx = (int)(cx + x0 + fx / z);
  *wy = (int)(cy + y0 + fy / z);
}

static int selected(void) {
  int list[NITEMS], n = cat_items(E.cat, list);
  if (!n) return -1;
  if (E.sel[E.cat] >= n) E.sel[E.cat] = 0;
  return list[E.sel[E.cat]];
}

static void press_panel(Snes *s, double fx, double fy) {
  if (fx < LEFT_W) {
    for (int b = 0; b < NBTN; b++)
      if (fy >= btn_y(b) && fy < btn_y(b) + BTN_H) {
        if (b == B_TEST) { g_after = 1; g_restart_wait = true; }   /* (out through the main menu, which starts it again) */
        else if (b == B_SAVE) save_level(s);
        else if (b == B_DOWNLOAD) download_level(s);
        else if (b == B_EXIT) { g_after = 2; g_restart_wait = true; }
        return;
      }
    int c = (int)((fy - 2) / (TAB_H + 1));
    if (fy >= 2 && c >= 0 && c < NCAT) E.cat = c;
    return;
  }
  /* the strip: arrows, cards */
  int list[NITEMS], n = cat_items(E.cat, list), k = strip_cards();
  double x = fx - LEFT_W;
  if (x < 10) { if (E.scroll[E.cat] > 0) E.scroll[E.cat]--; return; }
  if (fx >= E.fw - 10) { if (E.scroll[E.cat] + k < n) E.scroll[E.cat]++; return; }
  int i = (int)((x - 11) / (CARD + 4)) + E.scroll[E.cat];
  if (x >= 11 && i < n && i - E.scroll[E.cat] < k) E.sel[E.cat] = i;
}

void kaw_editor_view(Snes *s, double gx0, double gy0, double zoom, double fw) {
  (void)s;
  E.view = zoom > 0;
  E.gx0 = gx0; E.gy0 = gy0; E.zoom = zoom; E.fw = fw;
}

void kaw_editor_pointer(Snes *s, double fx, double fy, int buttons, bool inside) {
  if (g_restart_wait && !buttons) { g_restart_wait = false; g_restart = true; }
  if (E.mode != KAW_EDITOR_EDITING) return;
  int pressed = buttons & ~E.prev;
  E.fx = fx; E.fy = fy; E.inside = inside;
  E.prev = buttons;
  E.buttons = buttons;
  /* the middle button (or two fingers) drags the view */
  if (buttons & 4) {
    double z = E.view ? E.zoom : 1;
    if (pressed & 4) { E.drag = true; E.drag_fx = fx; E.drag_fy = fy; E.drag_cx = E.cam_x; E.drag_cy = E.cam_y; }
    else if (E.drag) { E.cam_x = E.drag_cx - (int)((fx - E.drag_fx) / z); E.cam_y = E.drag_cy - (int)((fy - E.drag_fy) / z); clamp_camera(); }
    return;
  }
  E.drag = false;
  if (!inside) return;
  if (pressed && over_panel(fx, fy)) { if (pressed & 1) press_panel(s, fx, fy); return; }
  if (over_panel(fx, fy)) return;
  int wx, wy;
  world_point(s, fx, fy, &wx, &wy);
  int item = selected();
  if (buttons & 2) {                                   /* erase (held: as it moves) */
    if ((pressed & 2) || (wx >> 3) != E.last_c || (wy >> 3) != E.last_r) queue(A_ERASE, -1, wx, wy);
    E.last_c = wx >> 3; E.last_r = wy >> 3;
    return;
  }
  if (!(buttons & 1) || item < 0) { E.last_c = E.last_r = -1000; return; }
  const Item *it = &ITEMS[item];
  if (it->kind == K_PIECE) {                           /* stamps, on a grid of the piece's size from the first */
    int w = piece_w(it), h = piece_h(it);
    int c = (wx >> 3) - w / 2, r = (wy >> 3) - h / 2;
    if (pressed & 1) { E.last_c = c; E.last_r = r; queue(A_PAINT, item, c, r); return; }
    int dc = c - E.last_c, dr = r - E.last_r;
    if (abs(dc) >= w || abs(dr) >= h) {
      int nc = E.last_c + (abs(dc) >= w ? (dc / w) * w : 0), nr = E.last_r + (abs(dr) >= h ? (dr / h) * h : 0);
      E.last_c = nc; E.last_r = nr;
      queue(A_PAINT, item, nc, nr);
    }
    return;
  }
  if (!(pressed & 1)) return;
  if (it->kind == K_OBJECT) queue(A_PLACE, item, wx, wy);
  else if (it->kind == K_POLE) queue(A_POLE, item, wx, wy);
  else if (it->kind == K_TENT) queue(A_TENT, item, wx, wy);
}

void kaw_editor_keys(Snes *s, int keys) { (void)s; E.keys = keys; }

bool kaw_editor_camera(int *x, int *y) {
  if (E.mode != KAW_EDITOR_EDITING) return false;
  *x = E.cam_x; *y = E.cam_y;
  return true;
}

#define PANEL 0xD8182028u
#define PANEL_HI 0xFF2C3A4Cu
#define GOLD 0xFFF0C050u
#define TEXT 0xFFF0E6C8u
#define DIM 0xFF9AA0A8u

static int ui_n, ui_max;
static KawUiItem *ui;
static void ui_add(uint8_t kind, int x, int y, int w, int h, uint32_t color, const char *text, int image) {
  if (ui_n < ui_max) ui[ui_n++] = (KawUiItem){ kind, (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, color, text, image };
}
static void ui_text(int x, int y, int size, uint32_t color, const char *t) { ui_add(KAW_UI_TEXT, x, y, size, size, color, t, -1); }

int kaw_editor_ui(Snes *s, KawUiItem *items, int max) {
  if (E.mode != KAW_EDITOR_EDITING) return 0;
  ui = items; ui_max = max; ui_n = 0;
  int fw = (int)E.fw;
  /* the pointer's ghost: the piece (or a box) where it would go */
  int item = selected();
  if (E.inside && !over_panel(E.fx, E.fy) && item >= 0) {
    const Item *it = &ITEMS[item];
    double z = E.view ? E.zoom : 1;
    int wx, wy, cx, cy;
    world_point(s, E.fx, E.fy, &wx, &wy);
    kaw_zoom_camera(s, &cx, &cy);
    double x0 = E.view ? E.gx0 : -(E.fw - 256) / 2, y0 = E.view ? E.gy0 : 0;
    #define FX(wxx) ((int)(((wxx) - cx - x0) * z))
    #define FY(wyy) ((int)(((wyy) - cy - y0) * z))
    if (it->kind == K_PIECE) {
      int c = (wx >> 3) - piece_w(it) / 2, r = (wy >> 3) - piece_h(it) / 2;
      int x = FX(c * 8), y = FY(r * 8), w = (int)(piece_w(it) * 8 * z), h = (int)(piece_h(it) * 8 * z);
      if (g_img[item].px) ui_add(KAW_UI_IMAGE, x, y, w, h, 0xA0FFFFFFu, NULL, item);
      ui_add(KAW_UI_FRAME, x, y, w, h, 0xC0FFFFFFu, NULL, -1);
    } else {
      int bx = wx - 8, by = wy - 8, bw = 16, bh = 16;
      if (it->kind == K_TENT) { bx = wx - 24; by = wy - 32; bw = 48; bh = 40; }
      if (it->kind == K_POLE) { bx = wx - 4; by = wy - 56; bw = 16; bh = 64; }
      ui_add(KAW_UI_FRAME, FX(bx), FY(by), (int)(bw * z), (int)(bh * z), GOLD, NULL, -1);
      ui_text(FX(bx), FY(by) - 7, 5, GOLD, it->name);
    }
  }
  if (E.buttons & 2 && E.inside && !over_panel(E.fx, E.fy)) ui_text((int)E.fx + 6, (int)E.fy + 4, 5, 0xFFFF8070u, "Erase");
  /* the tent's place, when moved */
  {
    double z = E.view ? E.zoom : 1;
    int cx, cy;
    kaw_zoom_camera(s, &cx, &cy);
    double x0 = E.view ? E.gx0 : -(E.fw - 256) / 2, y0 = E.view ? E.gy0 : 0;
    int tx = E.lv.entry_x, ty = E.lv.entry_y;
    ui_add(KAW_UI_FRAME, FX(tx - 16), FY(ty - 24), (int)(48 * z), (int)(40 * z), 0x80F0C050u, NULL, -1);
    ui_text(FX(tx - 16), FY(ty - 24) - 7, 5, 0xC0F0C050u, "Start");
  }
  /* left: categories, buttons */
  ui_add(KAW_UI_RECT, 0, 0, LEFT_W, FRAME_H, PANEL, NULL, -1);
  for (int c = 0; c < NCAT; c++) {
    int y = 2 + c * (TAB_H + 1);
    bool on = c == E.cat;
    ui_add(KAW_UI_RECT, 2, y, LEFT_W - 4, TAB_H, on ? GOLD : PANEL_HI, NULL, -1);
    ui_text(5, y + 3, 6, on ? 0xFF201810u : TEXT, CAT_NAME[c]);
  }
  for (int b = 0; b < NBTN; b++) {
    bool off = (b == B_DOWNLOAD && !E.host.download) || (b == B_SAVE && !E.host.store);
    ui_add(KAW_UI_RECT, 2, btn_y(b), LEFT_W - 4, BTN_H, b == B_TEST ? 0xFF3C6E3Cu : PANEL_HI, NULL, -1);
    ui_text(5, btn_y(b) + 3, 6, off ? DIM : TEXT, BTN_NAME[b]);
  }
  /* top: the category's items */
  ui_add(KAW_UI_RECT, LEFT_W, 0, fw - LEFT_W, STRIP_H, PANEL, NULL, -1);
  int list[NITEMS], n = cat_items(E.cat, list), k = strip_cards();
  if (E.scroll[E.cat] > 0) ui_text(LEFT_W + 2, 18, 7, GOLD, "<");
  if (E.scroll[E.cat] + k < n) ui_text(fw - 9, 18, 7, GOLD, ">");
  for (int j = 0; j < k && E.scroll[E.cat] + j < n; j++) {
    int i = list[E.scroll[E.cat] + j];
    int x = LEFT_W + 11 + j * (CARD + 4), y = 2;
    bool on = E.scroll[E.cat] + j == E.sel[E.cat];
    ui_add(KAW_UI_RECT, x, y, CARD, CARD, on ? 0xFF5A4A20u : PANEL_HI, NULL, -1);
    if (g_img[i].px) {                                /* the preview, fitted */
      int w = g_img[i].w, h = g_img[i].h;
      double f = (double)(CARD - 4) / (w > h ? w : h);
      int dw = (int)(w * f), dh = (int)(h * f);
      ui_add(KAW_UI_IMAGE, x + (CARD - dw) / 2, y + (CARD - dh) / 2, dw, dh, 0xFFFFFFFFu, NULL, i);
    } else {
      const Item *it = &ITEMS[i];
      const char *mark = it->kind == K_POLE ? "|" : it->kind == K_TENT ? "^" : it->cat == C_ENEMIES ? "!" : it->cat == C_ITEMS ? "$" : "*";
      ui_text(x + CARD / 2 - 5, y + 12, 10, GOLD, mark);
    }
    if (on) ui_add(KAW_UI_FRAME, x, y, CARD, CARD, GOLD, NULL, -1);
    ui_text(x + 1, y + CARD + 1, 4, on ? GOLD : TEXT, ITEMS[i].name);
  }
  /* bottom: help, or the last message */
  ui_add(KAW_UI_RECT, LEFT_W, FRAME_H - 8, fw - LEFT_W, 8, 0xA0101010u, NULL, -1);
  ui_text(LEFT_W + 3, FRAME_H - 6, 4, E.msg_frames > 0 ? GOLD : DIM,
          E.msg_frames > 0 ? E.msg : fw >= 330 ? "Left: place  Right: erase  Middle drag / WASD: move  Wheel: zoom"
                                                : "Left: place  Right: erase  Drag: move");
  return ui_n;
}

/* ---- commands (tests) ---- */
static int find_item(const char *name) {
  for (int i = 0; i < NITEMS; i++) if (item_here(i) && !strcmp(ITEMS[i].name, name)) return i;
  return -1;
}

void kaw_editor_command(Snes *s, const char *cmd, void (*say)(void *user, const char *line), void *user) {
  char name[32], line[160];
  int x, y;
  #define SAY(...) do { snprintf(line, sizeof line, __VA_ARGS__); say(user, line); } while (0)
  if (sscanf(cmd, "new:%d", &x) == 1) {
    kaw_editor_new(s, x, strstr(cmd, ":empty") != NULL);
    SAY("editor: new level from level %d%s", x, strstr(cmd, ":empty") ? ", empty" : "");
    return;
  }
  if (E.mode != KAW_EDITOR_EDITING) { SAY("editor: not editing"); return; }
  if (!strcmp(cmd, "items")) {
    for (int c = 0; c < NCAT; c++) {
      int list[NITEMS], n = cat_items(c, list), len = snprintf(line, sizeof line, "editor: %s:", CAT_NAME[c]);
      for (int j = 0; j < n && len < (int)sizeof line - 16; j++) len += snprintf(line + len, sizeof line - (size_t)len, " %s,", ITEMS[list[j]].name);
      say(user, line);
    }
  } else if (sscanf(cmd, "put:%31[^:]:%d:%d", name, &x, &y) == 3) {
    int i = find_item(name);
    if (i < 0) { SAY("editor: no item %s here", name); return; }
    const Item *it = &ITEMS[i];
    if (it->kind == K_PIECE) do_paint(s, i, (x >> 3) - piece_w(it) / 2, (y >> 3) - piece_h(it) / 2);
    else if (it->kind == K_OBJECT) do_place(s, i, x, y);
    else if (it->kind == K_POLE) do_pole(s, x, y);
    else do_tent(s, x, y);
    SAY("editor: %s at %d %d (%d objects, %d poles)", name, x, y, E.lv.nobj, E.lv.npole);
  } else if (sscanf(cmd, "preview:%31[^:]:", name) == 1 && strchr(cmd + 8, ':')) {   /* the piece's preview, raw ARGB */
    int i = find_item(name);
    if (i < 0 || ITEMS[i].kind != K_PIECE) { SAY("editor: no piece %s here", name); return; }
    g_img[i].tried = false;
    render_preview(s, i);
    const char *path = strchr(cmd + 8, ':') + 1;
    FILE *f = g_img[i].px ? fopen(path, "wb") : NULL;
    if (f) { fwrite(g_img[i].px, 4, (size_t)(g_img[i].w * g_img[i].h), f); fclose(f); }
    static uint16_t cells[64 * 64];
    piece_cells(s, &ITEMS[i], cells);
    SAY("editor: preview %s %dx%d, first cells %04X %04X %04X", name, g_img[i].w, g_img[i].h, cells[0], cells[1], cells[2]);
  } else if (sscanf(cmd, "erase:%d:%d", &x, &y) == 2) {
    int n0 = E.lv.nobj, p0 = E.lv.npole;
    do_erase(s, x, y);
    SAY("editor: erased at %d %d (%d objects, %d poles)", x, y, E.lv.nobj - n0 + n0, E.lv.npole - p0 + p0);
  } else if (!strncmp(cmd, "save:", 5)) {
    size_t n = kaw_level_save(&E.lv, g_file, sizeof g_file);
    FILE *f = n ? fopen(cmd + 5, "wb") : NULL;
    if (f) { fwrite(g_file, 1, n, f); fclose(f); SAY("editor: saved %s (%zu bytes)", cmd + 5, n); }
    else SAY("editor: can't write %s", cmd + 5);
  } else SAY("editor: unknown command %s", cmd);
  #undef SAY
}
