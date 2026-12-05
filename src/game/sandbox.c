/*
 * A sandbox for debugging (not a game feature): text commands that change a
 * running level, so a situation can be set up and replayed exactly
 * (kaw-headless -e FRAME:COMMAND; docs/SANDBOX.md). No game data is stored:
 * the commands act on the level the game loaded from the user's ROM.
 *
 * Commands are queued and run at the next wait for VBlank of the gameplay
 * loop (0E:822F), in a level: the game is between frames there, in bank 0E,
 * so its own routines can be called as the game calls them (spawning 0E:B7E5
 * / 0E:BD56, dying 0E:A136).
 *
 *   list                      the active objects
 *   templates                 the level's enemy templates (its wave list) and
 *                             the unit types' templates (7E:F340)
 *   noenemies                 no more enemies come out (no spawn points), and
 *                             the enemy soldiers there die (as in a fight)
 *   kill:OBJ                  that object dies (a unit) the same way
 *   army:N0,N1,...,N6         the troops left of each type (the tent's counts)
 *   floor:X0:X1:Y             flat ground from map x X0 to X1 (pixels): empty
 *                             above Y, the level's own ground tiles from Y down
 *   spawn:TEMPLATE:X:Y        an object from a template (hex), at map X, Y
 *   move:OBJ:X:Y              put an object at map X, Y
 *   order:OBJ:X:Y             the unit becomes the leader and gets a right
 *                             click's order to map X, Y (mouse & keyboard on)
 *   walk:OBJ:D                the game's own walk command, no route: D = 1
 *                             right, -1 left, 0 halt
 *   tiles:X0:X1:Y0:Y1         the map's tiles there by attribute (ASCII)
 *   doors                     the door cells (attribute $2008: the builders' ram breaks them)
 *   path:OBJ:X:Y              the route the planner finds for the unit to map
 *                             X, Y (docs/PATHFINDING.md), or why there's none
 *   pole:X:Y                  a tent pole at map X, Y (a unit's position:
 *                             its top-left, 16 above the ground): builders
 *                             with their tent action build a tent there
 *   poles                     the level's tent poles
 *   place:TEMPLATE:X:Y[:GX[:GY]]  an object for the level (spawned now, and
 *                             in the level saved by savelevel), goal x / y
 *   entry:X:Y                 the tent (start) for the saved level
 *   newlevel:BASE[:empty]     start the level saved by savelevel afresh, from
 *                             level BASE (its map and lists, or an empty map)
 *   savelevel:PATH            write the level as changed by floor, pole,
 *                             place, entry (a level file: docs/EDITOR.md)
 *   mapcheck                  decompress the level's map on the host (lz.c) and
 *                             compare it with the one the game decompressed
 *   camera:X:Y                hold the view's top-left at map X, Y
 *   pipes                     the snake pipes (Cloud World): where each mouth leads
 *   attrs[:A]                 the tile attributes in use (cells, an example);
 *                             with A (hex), every cell that has it
 *   peek:ADDR[:N]             N (default 1) words of WRAM from ADDR (hex,
 *                             bank 7E unless 7Fxxxx)
 *
 * OBJ and TEMPLATE are hex (as `list` and `templates` print them).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kaw_util.h"
#include "kaw_path.h"
#include "kaw_level.h"
#include "kaw_lz.h"
#include "kaw_editor.h"

#define CODE_GAMEPLAY_WAIT 0x0E822F   /* lda $aa ; cmp #1 ; bcc (the gameplay loop's VBlank wait) */
#define MAP_COLS 256                  /* the level map: 256 x 64 tiles of 8 pixels, rows of 512 bytes */
#define MAP_ROWS 64

static struct {
  bool installed;
  char queue[32][96];
  int n;
  void (*report)(void *user, const char *line);
  void *user;
} SB;

static void say(const char *fmt, ...) {
  char line[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  if (SB.report) SB.report(SB.user, line);
}

static uint16_t w16(Snes *s, uint32_t a) { return wram_get(s, a); }
static bool in_groups(Snes *s, uint16_t o) {
  for (int y = 0; y <= 0x2E; y += 2) if (w16(s, W_UNIT_GROUPS + y) == o) return true;
  return false;
}
/* the object's index (x 2) in the active list, 0 if it isn't there */
static uint16_t active_index(Snes *s, uint16_t o) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) if (w16(s, W_ACTIVE_LIST + i) == o) return i;
  return 0;
}
static bool is_enemy(Snes *s, uint16_t o) {
  return obj_get(s, o, OBJ_KIND) == 1 && (obj_get(s, o, OBJ_UNIT) & 0xFF) >= 8 && !in_groups(s, o);
}

static void cmd_list(Snes *s) {
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  say("%u objects (G = the player's units, E = enemy soldiers):", n / 2u);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = w16(s, W_ACTIVE_LIST + i);
    if (o < W_OBJ_POOL || o >= 0x1C7D) continue;
    say("  %04X x=%5d y=%4d unit=%04X kind=%04X handler=%04X state=%04X move=%04X target=%04X health=%5d%s",
        o, (int16_t)obj_get(s, o, OBJ_X), (int16_t)obj_get(s, o, OBJ_Y), obj_get(s, o, OBJ_UNIT),
        obj_get(s, o, OBJ_KIND), obj_get(s, o, OBJ_HANDLER), obj_get(s, o, OBJ_STATE), obj_get(s, o, OBJ_MOVE),
        obj_get(s, o, OBJ_TARGET), (int16_t)obj_get(s, o, OBJ_HEALTH),
        in_groups(s, o) ? " G" : is_enemy(s, o) ? " E" : "");
  }
}

static void cmd_templates(Snes *s) {
  uint16_t last = w16(s, W_WAVE_LAST);
  for (uint16_t i = 0; i <= last && i < 40; i += 2)
    say("  enemy wave %2u: template %04X (%u left)", i / 2u, w16(s, W_WAVE_TEMPLATE + i), w16(s, W_WAVE_LEFT + i));
  for (uint16_t t = 0; t < 0x14; t += 2) say("  unit type %2u: template %04X", t, w16(s, 0xF340 + t));
}

/* a unit dies as in a fight: 0E:9DF6's call of 0E:A136 (death handler
 * 0E:9E04, which frees it once its animation has run; sound $86) */
static bool kill(Snes *s, uint16_t o) {
  uint16_t i = active_index(s, o);
  if (!i || (obj_get(s, o, OBJ_STATE) & 0x4000)) return false;   /* (not there, or dying already) */
  nat_w16(s, 0x7E0114, i);
  dp_set(s, 0x59, o);
  dp_set(s, 0x08, 0x9E04);
  dp_set(s, 0x0A, 0x0086);
  nat_call_near(s, 0xA136);
  return true;
}

static void cmd_noenemies(Snes *s) {
  wram_set(s, W_SPAWN_COUNT, 0);
  int killed = 0;
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100; i += 2) {
    uint16_t o = w16(s, W_ACTIVE_LIST + i);
    if (o >= W_OBJ_POOL && o < 0x1C7D && is_enemy(s, o) && kill(s, o)) killed++;
  }
  say("no more enemies come out; %d enemy soldiers die", killed);
}

static uint32_t map_at(int col, int row) { return (uint32_t)(row * MAP_COLS + col) * 2; }
static uint16_t attr(Snes *s, uint16_t tile) { return w16(s, W_TILE_ATTR + ((tile & 0x03FF) << 1)); }

/* the level as changed by the commands, for savelevel: the running level
 * (the custom level playing, else the game's own) plus the changes */
static KawLevel g_edit;
static bool g_editing;
static KawLevel *edit(Snes *s) {
  if (!g_editing) {
    const KawLevel *p = kaw_level_playing();
    if (p) g_edit = *p;
    else kaw_level_new(s, &g_edit, w16(s, DP_LEVEL), false);
    g_editing = true;
  }
  return &g_edit;
}
static void edit_cell(Snes *s, int c, int r, uint16_t v) {
  KawLevel *lv = edit(s);
  lv->map[r * MAP_COLS + c] = v;
  lv->set[r * MAP_COLS + c] = 1;
}

static void cmd_floor(Snes *s, int x0, int x1, int y) {
  if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
  int c0 = x0 / 8, c1 = x1 / 8, r0 = y / 8;
  if (c0 < 0) c0 = 0;
  if (c1 >= MAP_COLS) c1 = MAP_COLS - 1;
  if (r0 < 1 || r0 >= MAP_ROWS) { say("floor: y out of the map"); return; }
  /* the level's own ground: the first solid tile from the top of a column in
   * the range (and the one below it for the rest); empty: a tile with no
   * attribute from the same column's top */
  uint16_t top = 0, fill = 0, empty = 0xFFFF;
  for (int c = c0; c <= c1 && !top; c++)
    for (int r = 0; r < MAP_ROWS - 1; r++) {
      uint16_t t = w16(s, W_LEVEL_MAP + map_at(c, r));
      if (empty == 0xFFFF && !attr(s, t)) empty = t;
      if (attr(s, t) & 0x0007) { top = t; fill = w16(s, W_LEVEL_MAP + map_at(c, r + 1)); break; }
    }
  if (!top) { say("floor: no ground in that range to copy"); return; }
  if (empty == 0xFFFF) empty = 0;
  for (int c = c0; c <= c1; c++)
    for (int r = 0; r < MAP_ROWS; r++) {
      uint16_t t = r < r0 ? empty : r == r0 ? top : fill;
      wram_set(s, W_LEVEL_MAP + map_at(c, r), t);
      wram_set(s, W_MAP_COPY + map_at(c, r), t);
      edit_cell(s, c, r, t);
    }
  say("floor from x %d to %d at y %d: ground tile %03X (fill %03X), empty %03X", c0 * 8, c1 * 8 + 7, r0 * 8,
      top & 0x3FF, fill & 0x3FF, empty & 0x3FF);
}

/* the doors: map cells whose attribute has $2008 (what the builders' ram
 * looks for, 0B:EE03), as runs down each column: pixel x, y top..bottom, attribute */
/* the catapults (handler 0E:D80D): place, angle ($0C: -1 to -10), its builder ($08) */
static void cmd_catapults(Snes *s) {
  int n = 0;
  uint16_t end = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < end && i < 0x100; i += 2) {
    uint16_t o = w16(s, W_ACTIVE_LIST + i);
    if (obj_get(s, o, OBJ_HANDLER) != 0xD80D) continue;
    say("catapult at %d %d angle %04X builder %04X", (int16_t)obj_get(s, o, OBJ_X), (int16_t)obj_get(s, o, OBJ_Y), obj_get(s, o, OBJ_GOAL_Y), obj_get(s, o, OBJ_TARGET));
    n++;
  }
  say("%d catapults", n);
}

static void cmd_doors(Snes *s) {
  int n = 0;
  for (int c = 0; c < MAP_COLS; c++)
    for (int r = 0; r < MAP_ROWS; r++) {
      uint16_t a = attr(s, w16(s, W_LEVEL_MAP + map_at(c, r)));
      if ((a & 0x2008) != 0x2008) continue;
      int r1 = r;
      while (r1 + 1 < MAP_ROWS && (attr(s, w16(s, W_LEVEL_MAP + map_at(c, r1 + 1))) & 0x2008) == 0x2008) r1++;
      if (n++ < 40) say("door x %d y %d..%d attr %04X", c * 8, r * 8, r1 * 8 + 7, a);
      r = r1;
    }
  say("%d door columns", n);
}

/* the machine's portable state (snes_state_write / read) to / from a file */
static void cmd_state(Snes *s, bool save, const char *path) {
  static uint8_t buf[1 << 20];
  if (save) {
    size_t n = snes_state_write(s, buf, sizeof buf);
    FILE *f = n ? fopen(path, "wb") : NULL;
    if (f) { fwrite(buf, 1, n, f); fclose(f); }
    say(f ? "state saved: %s (%zu bytes)" : "statesave: can't write %s", path, n);
    return;
  }
  FILE *f = fopen(path, "rb");
  size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
  if (f) fclose(f);
  say(n && snes_state_read(s, buf, n) ? "state loaded: %s" : "stateload: not a state: %s", path);
}

/* the map by attribute: . empty, # solid, % solid with bit 1, H ladder, b burns
 * (not solid), X blocks, ? other */
static void cmd_tiles(Snes *s, int x0, int x1, int y0, int y1) {
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > MAP_COLS * 8) x1 = MAP_COLS * 8;
  if (y1 > MAP_ROWS * 8) y1 = MAP_ROWS * 8;
  for (int r = y0 / 8; r < (y1 + 7) / 8; r++) {
    char line[MAP_COLS + 1];
    int n = 0;
    for (int c = x0 / 8; c < (x1 + 7) / 8 && n < MAP_COLS; c++) {
      uint16_t a = attr(s, w16(s, W_LEVEL_MAP + map_at(c, r)));
      line[n++] = !a ? '.' : (a & 0x0040) ? 'H' : (a & 0x0007) ? ((a & 0x0002) ? '%' : '#') : (a & 0x0800) ? 'b' : (a & 0x2000) ? 'X' : '?';
    }
    line[n] = 0;
    say("%4d %s", r * 8, line);
  }
}

/* the tile attributes in use (7E:E100), how many cells each, one example;
 * with a value, the cells that have it */
static void cmd_attrs(Snes *s, int want) {
  static int count[0x10000], ex[0x10000];
  memset(count, 0, sizeof count);
  for (int r = 0; r < MAP_ROWS; r++)
    for (int c = 0; c < MAP_COLS; c++) {
      uint16_t a = attr(s, w16(s, W_LEVEL_MAP + map_at(c, r)));
      if (want >= 0 && a == want) say("attr %04X at %d %d (tile %04X)", a, c * 8, r * 8, w16(s, W_LEVEL_MAP + map_at(c, r)));
      if (!count[a]++) ex[a] = r * MAP_COLS + c;
    }
  if (want >= 0) return;
  for (int a = 0; a < 0x10000; a++)
    if (count[a]) say("attr %04X: %5d cells, e.g. %d %d", a, count[a], ex[a] % MAP_COLS * 8, ex[a] / MAP_COLS * 8);
}

/* the snake pipes (Cloud World): each mouth's ride, from the place a unit
 * walks into it from */
static void cmd_pipes(Snes *s) {
  int n = 0;
  for (int r = 2; r < MAP_ROWS; r++)
    for (int c = 1; c < MAP_COLS - 1; c++)
      for (int d = -1; d <= 1; d += 2) {
        int ex, ey;
        bool right;
        if (!kaw_path_pipe(s, c, r, d, &ex, &ey, &right)) continue;
        int ox, oy;                                  /* (each mouth is reached from two places: print the nearer) */
        bool orr;
        if (kaw_path_pipe(s, c - d, r, d, &ox, &oy, &orr) && ox == ex && oy == ey) continue;
        say("pipe: walking %s at (%d,%d) > out at %d %d facing %s", d > 0 ? "right" : "left", c * 8, r * 8, ex, ey, right ? "right" : "left");
        n++;
      }
  say("pipes: %d", n);
}

static void cmd_path(Snes *s, uint16_t o, int px, int py) {
  static KawPathNode route[1024];
  int sc, sr, gc, gr;
  if (o < W_OBJ_POOL || o >= 0x1C7D) { say("path: %04X isn't an object", o); return; }
  bool free = false;
  if (!kaw_path_unit_node(s, (int16_t)obj_get(s, o, OBJ_X), (int16_t)obj_get(s, o, OBJ_Y), &sc, &sr)) {
    if (obj_get(s, o, OBJ_MOVE) & 0x3000) { say("path: %04X isn't standing anywhere (falling, climbing?)", o); return; }
    sc = ((int16_t)obj_get(s, o, OBJ_X) + 4) >> 3; sr = ((int16_t)obj_get(s, o, OBJ_Y) + 16) >> 3;   /* (as rts.c: from where it hangs) */
    free = true;
    say("path: %04X isn't on the map's ground: from (%d,%d) as if it stood there", o, sc * 8, sr * 8);
  }
  if (!kaw_path_snap(s, px, py, &gc, &gr)) { say("path: nowhere to stand at %d %d: refused", px, py); return; }
  int flags = kaw_path_troop_flags(s, o);
  if (free) kaw_path_set_free_start(sc, sr);
  int n = kaw_path_find(s, sc, sr, gc, gr, route, 1024, flags);
  if (free) kaw_path_set_free_start(-1, -1);
  if (!n) { say("path: no way from (%d,%d) to (%d,%d): refused", sc, sr, gc, gr); return; }
  static const char *const moves[] = { "walk", "drop", "up", "down", "fill", "door", "pipe", "stack" };
  char line[200];
  char fill[40] = "";
  if (flags & KAW_PATH_FILL_HOLES) snprintf(fill, sizeof fill, " (fills holes, troop of %d)", kaw_path_troop_size(s, o));
  int len = snprintf(line, sizeof line, "path: %d nodes%s:", n, fill);
  int prev = -1;
  for (int i = 0; i < n; i++) {                       /* (only where the kind of move changes, and the end) */
    if (i > 0 && i < n - 1 && route[i].move == prev && route[i + 1].move == prev && route[i].move == KAW_MOVE_WALK) continue;
    prev = route[i].move;
    if (len > (int)sizeof line - 24) { say("%s", line); len = snprintf(line, sizeof line, "path:  "); }
    len += snprintf(line + len, sizeof line - (size_t)len, " %s(%d,%d)", i ? moves[route[i].move] : "start", route[i].c * 8, route[i].r * 8);
  }
  say("%s", line);
}

/* tent poles: the list at 7E:07AD (x) / 07BD (y), 07CF = its size in bytes
 * (at most 8 poles), filled at level start from 0B:B288 (level, x, y) by
 * 0D:E999. A builder with the tent action standing exactly on a pole, with
 * 3 others there, becomes the tent going up (0D:F860, handler 0E:DC5C); the
 * pole is then taken off the list (x = y = 0) and the old tent goes back to
 * pole drawn into the map (template 13F8, which folds the old tent up). The
 * pole's picture is map tiles (kaw_level_pole_cells). */

static void cmd_pole(Snes *s, int x, int y) {
  uint16_t n = w16(s, W_POLE_SIZE);
  KawLevel *lv = edit(s);
  if (n >= 16 || !kaw_level_add_pole(s, lv, x, y)) { say("pole: the level has 8 poles already"); return; }
  wram_set(s, W_POLE_X + n, (uint16_t)x);
  wram_set(s, W_POLE_Y + n, (uint16_t)y);
  wram_set(s, W_POLE_SIZE, (uint16_t)(n + 2));
  KawLevelCell cell[10];                              /* (its picture, now) */
  int nc = kaw_level_pole_cells(s, lv->base, x, y, cell);
  for (int i = 0; i < nc; i++)
    if (cell[i].col >= 0 && cell[i].col < MAP_COLS && cell[i].row >= 0 && cell[i].row < MAP_ROWS) {
      wram_set(s, W_LEVEL_MAP + map_at(cell[i].col, cell[i].row), cell[i].tile);
      wram_set(s, W_MAP_COPY + map_at(cell[i].col, cell[i].row), cell[i].tile);
    }
  say("pole %u at %d %d", n / 2u, x, y);
}

static void cmd_poles(Snes *s) {
  uint16_t n = w16(s, W_POLE_SIZE);
  if (!n) say("no tent poles");
  for (uint16_t i = 0; i < n && i < 16; i += 2) {
    uint16_t x = w16(s, W_POLE_X + i), y = w16(s, W_POLE_Y + i);
    say(x || y ? "  pole %u at %u %u" : "  pole %u: built on", i / 2u, x, y);
  }
}

static uint16_t cmd_spawn(Snes *s, uint16_t tmpl, int x, int y);

static void cmd_place(Snes *s, uint16_t tmpl, int x, int y, int gx, int gy) {
  KawLevel *lv = edit(s);
  if (lv->nobj >= KAW_LEVEL_MAX_OBJS) { say("place: the level has %d objects already", lv->nobj); return; }
  lv->obj[lv->nobj++] = (KawLevelObj){ (uint16_t)x, (uint16_t)y, (uint16_t)gx, (uint16_t)gy, tmpl, -1 };
  uint16_t o = cmd_spawn(s, tmpl, x, y);
  if (o != 0xFFFF) { obj_set(s, o, OBJ_GOAL_X, (uint16_t)gx); obj_set(s, o, OBJ_GOAL_Y, (uint16_t)gy); }
}

static void cmd_savelevel(Snes *s, const char *path) {
  static uint8_t buf[KAW_LEVEL_CELLS * 2 + 4096];
  size_t n = kaw_level_save(edit(s), buf, sizeof buf);
  FILE *f = n ? fopen(path, "wb") : NULL;
  if (!f) { say("savelevel: can't write %s", path); return; }
  fwrite(buf, 1, n, f);
  fclose(f);
  const KawLevel *lv = edit(s);
  int cells = 0;
  for (int i = 0; i < KAW_LEVEL_CELLS; i++) cells += lv->set[i];
  say("savelevel: %s (%zu bytes: base level %d, %d cells, %d objects, %d poles)", path, n, lv->base, cells, lv->nobj, lv->npole);
}

static uint16_t cmd_spawn(Snes *s, uint16_t tmpl, int x, int y) {
  Cpu *c = &s->cpu;
  dp_set(s, 0x08, (uint16_t)x);
  dp_set(s, 0x0A, (uint16_t)y);
  c->x = tmpl;
  nat_call_near(s, 0xB7E5);                       /* the object, and its unit type when it's a unit */
  uint16_t o = c->x == 0xFFFF ? dp_get(s, 0x59) : c->x;
  if (o < W_OBJ_POOL || o >= 0x1C7D) { say("spawn %04X: no object (the pool is full?)", tmpl); return 0xFFFF; }
  obj_set(s, o, OBJ_X, (uint16_t)x);
  obj_set(s, o, OBJ_Y, (uint16_t)y);
  say("spawned %04X from template %04X at %d %d (unit %04X)", o, tmpl, x, y, obj_get(s, o, OBJ_UNIT));
  return o;
}

/* force:PC:WHO:OFF:V[:N]: for N frames (default 1), each time the
 * instruction at PC (24-bit) is about to run, the word V is written at OFF
 * of: X / Y (the object in that register: dp + reg + OFF), dNN (the object
 * whose address is in dp NN) or - (OFF is a WRAM address); V = x writes
 * the X register (e.g. an object's address). Exec hooks run
 * before verify mode's snapshot, and in both its runs (the original's and
 * the native's, for a PC inside a verified call), so both see it: a way to
 * force paths never taken in play and check them. */
static struct Force { uint32_t pc, addr; char who; uint16_t dp, off, v; bool vx; uint64_t until; } g_force[16];
static int g_nforce;
static void force_hook(Snes *s, void *user) {
  struct Force *f = user;
  if (s->frames >= f->until) return;
  uint32_t a = f->addr;                                      /* '-': a WRAM address */
  if (f->who == 'x') a = (uint16_t)(s->cpu.d + s->cpu.x + f->off);
  else if (f->who == 'y') a = (uint16_t)(s->cpu.d + s->cpu.y + f->off);
  else if (f->who == 'd') a = (uint16_t)(s->cpu.d + nat_r16(s, (uint16_t)(s->cpu.d + f->dp)) + f->off);
  if (a >= 0x7E0000) a -= 0x7E0000;
  uint16_t v = f->vx ? s->cpu.x : f->v;
  wram_set(s, a, v);
  if (!s->in_shadow) say("force at %06X: %06X = %04X", (unsigned)f->pc, (unsigned)(0x7E0000 + a), v);
}
static void cmd_force(Snes *s, const char *arg) {
  unsigned pc, off, v = 0; char who[8], vs[8]; int n = 1;
  if (g_nforce >= 16 || sscanf(arg, "%x:%7[^:]:%x:%7[^:]:%d", &pc, who, &off, vs, &n) < 4) { say("force: PC:x|y|dNN|-:OFF:V|x[:N]"); return; }
  bool vx = (vs[0] | 0x20) == 'x';
  if (!vx) v = (unsigned)strtoul(vs, NULL, 16);
  struct Force *f = &g_force[g_nforce];
  *f = (struct Force){ .pc = pc & 0xFFFFFF, .addr = off, .off = (uint16_t)off, .v = (uint16_t)v, .vx = vx, .until = s->frames + (uint64_t)(n > 0 ? n : 1) };
  f->who = who[0] == '-' ? '-' : (char)(who[0] | 0x20);
  if (f->who == 'd') f->dp = (uint16_t)strtoul(who + 1, NULL, 16);
  else if (f->who != 'x' && f->who != 'y' && f->who != '-') { say("force: x, y, dNN or -"); return; }
  g_nforce++;
  snes_set_exec_hook(s, f->pc, force_hook, f);
  say("force at %06X armed (%d frames)", (unsigned)f->pc, n);
}

static void say_line(void *user, const char *line) { (void)user; say("%s", line); }

static void run(Snes *s, const char *cmd) {
  if (!strncmp(cmd, "editor:", 7)) { kaw_editor_command(s, cmd + 7, say_line, NULL); return; }
  unsigned a, b, cc, d, e, f, g;
  int x0, x1, y, y1;
  if (!strcmp(cmd, "list")) cmd_list(s);
  else if (!strcmp(cmd, "templates")) cmd_templates(s);
  else if (!strcmp(cmd, "noenemies")) cmd_noenemies(s);
  else if (sscanf(cmd, "pole:%d:%d", &x0, &y) == 2) cmd_pole(s, x0, y);
  else if (!strcmp(cmd, "poles")) cmd_poles(s);
  else if (!strcmp(cmd, "mapcheck")) {
    static uint16_t m[KAW_LEVEL_CELLS];
    int lv;
    const uint16_t *game = kaw_level_base_map(&lv);
    if (!kaw_lz_level_map(s, lv, m)) { say("mapcheck: level %d: the host decompressor failed", lv); return; }
    int diff = 0;
    for (int i = 0; i < KAW_LEVEL_CELLS; i++) diff += m[i] != game[i];
    say("mapcheck: level %d: %d cells differ", lv, diff);
  }
  else if (sscanf(cmd, "camera:%d:%d", &x0, &y) == 2) {
    dp_set(s, DP_CAMERA_X, (uint16_t)x0);
    dp_set(s, DP_CAMERA_Y, (uint16_t)y);
    wram_set(s, W_CAMERA_MODE, 7);                 /* held (0F:EB37 leaves it alone) */
    wram_set(s, W_CAMERA_MODE + 2, 0x7FFF);
    say("camera held at %d %d", x0, y);
  }
  else if (!strncmp(cmd, "force:", 6)) cmd_force(s, cmd + 6);
  else if (sscanf(cmd, "poke:%x:%x", &a, &b) == 2) {
    uint32_t base = a >= 0x7E0000 ? a - 0x7E0000 : a;
    wram_set(s, base, (uint16_t)b);
    say("%06X = %04X", (unsigned)(0x7E0000 + base), b & 0xFFFF);
  }
  else if (sscanf(cmd, "peek:%x", &a) == 1) {
    int n = 1;
    const char *p2 = strchr(cmd + 5, ':');
    if (p2) n = atoi(p2 + 1);
    if (n < 1) n = 1;
    if (n > 16) n = 16;
    uint32_t base = a >= 0x7E0000 ? a - 0x7E0000 : a;
    char line[160];
    int len = snprintf(line, sizeof line, "%06X:", (unsigned)(0x7E0000 + base));
    for (int i = 0; i < n; i++) len += snprintf(line + len, sizeof line - (size_t)len, " %04X", w16(s, base + (uint32_t)i * 2));
    say("%s", line);
  }
  else if (sscanf(cmd, "kill:%x", &a) == 1) say(kill(s, (uint16_t)a) ? "%04X dies" : "%04X: not a live object", a);
  else if (sscanf(cmd, "army:%u,%u,%u,%u,%u,%u,%u", &a, &b, &cc, &d, &e, &f, &g) == 7) {
    unsigned v[7] = { a, b, cc, d, e, f, g };
    for (int i = 0; i < 7; i++) wram_set(s, W_TROOPS_LEFT + (uint32_t)i * 2, (uint16_t)v[i]);
    say("troops left: %u %u %u %u %u %u %u", a, b, cc, d, e, f, g);
  }
  else if (sscanf(cmd, "floor:%d:%d:%d", &x0, &x1, &y) == 3) cmd_floor(s, x0, x1, y);
  else if (sscanf(cmd, "spawn:%x:%d:%d", &a, &x0, &y) == 3) cmd_spawn(s, (uint16_t)a, x0, y);
  else if (!strncmp(cmd, "place:", 6)) {
    int gx = 0, gy = 0;
    if (sscanf(cmd, "place:%x:%d:%d:%d:%d", &a, &x0, &y, &gx, &gy) >= 3) cmd_place(s, (uint16_t)a, x0, y, gx, gy);
    else say("place: TEMPLATE:X:Y[:GX[:GY]]");
  }
  else if (sscanf(cmd, "entry:%d:%d", &x0, &y) == 2) {
    KawLevel *lv = edit(s);
    lv->entry_x = (uint16_t)x0; lv->entry_y = (uint16_t)y;
    say("entry (the tent) for the saved level: %d %d", x0, y);
  }
  else if (!strncmp(cmd, "savelevel:", 10)) cmd_savelevel(s, cmd + 10);
  else if (sscanf(cmd, "newlevel:%d", &x0) == 1) {
    bool empty = strstr(cmd, ":empty") != NULL;
    if (x0 < 1 || x0 > 32) { say("newlevel: level 1-32"); return; }
    kaw_level_new(s, &g_edit, x0, empty);
    g_editing = true;
    say("new level from level %d%s", x0, empty ? ", empty" : "");
  }
  else if (sscanf(cmd, "movetroop:%x:%d:%d:%d", &a, &x0, &y, &x1) == 4) {   /* every unit of group a, x0 + i * x1 */
    int n = 0;
    for (int k = 0; k <= 0x2E; k += 2) {
      uint16_t u = w16(s, 0x0739 + (uint32_t)k);
      if (u & 0x8000 || u >= 0x2000 || (obj_get(s, u, OBJ_UNIT) & 0xFF) != a) continue;
      obj_set(s, u, OBJ_X, (uint16_t)(x0 + n * x1)); obj_set(s, u, OBJ_Y, (uint16_t)y);
      kaw_rts_walk_unit(s, u, 0);
      n++;
    }
    say("troop %u: %d units moved to %d %d", a, n, x0, y);
  }
  else if (sscanf(cmd, "move:%x:%d:%d", &a, &x0, &y) == 3) {
    if (a >= W_OBJ_POOL && a < 0x1C7D) { obj_set(s, (uint16_t)a, OBJ_X, (uint16_t)x0); obj_set(s, (uint16_t)a, OBJ_Y, (uint16_t)y); say("%04X moved to %d %d", a, x0, y); }
    else say("move: %04X isn't an object", a);
  }
  else if (sscanf(cmd, "order:%x:%d:%d", &a, &x0, &y) == 3)
  {
    int k = kaw_rts_order_unit(s, (uint16_t)a, x0, y);
    say(k > 0 ? "%04X ordered to %d %d" : k == 0 ? "order: %04X to %d %d refused (or it's leaving its troop)" : "order: %04X (needs mouse & keyboard on)", a, x0, y);
  }
  else if (sscanf(cmd, "tiles:%d:%d:%d:%d", &x0, &x1, &y, &y1) == 4) cmd_tiles(s, x0, x1, y, y1);
  else if (!strcmp(cmd, "doors")) cmd_doors(s);
  else if (!strcmp(cmd, "attrs")) cmd_attrs(s, -1);
  else if (!strcmp(cmd, "pipes")) cmd_pipes(s);
  else if (sscanf(cmd, "attrs:%x", &x0) == 1) cmd_attrs(s, x0);
  else if (!strcmp(cmd, "catapults")) cmd_catapults(s);
  else if (!strcmp(cmd, "catapults:leave")) {                /* each catapult's builder 8 pixels up: off it */
    uint16_t end = dp_get(s, DP_ACTIVE_COUNT2);
    for (uint16_t i = 2; i < end && i < 0x100; i += 2) {
      uint16_t o = w16(s, W_ACTIVE_LIST + i), b = obj_get(s, o, OBJ_TARGET);
      if (obj_get(s, o, OBJ_HANDLER) != 0xD80D || (b & 0x8000)) continue;
      obj_set(s, b, OBJ_Y, (uint16_t)(obj_get(s, b, OBJ_Y) - 8));
      say("builder %04X off catapult %04X", b, o);
    }
  }
  else if (!strncmp(cmd, "statesave:", 10) || !strncmp(cmd, "stateload:", 10)) cmd_state(s, cmd[5] == 's', cmd + 10);
  else if (sscanf(cmd, "walk:%x:%d", &a, &x0) == 2)
    say(kaw_rts_walk_unit(s, (uint16_t)a, x0) ? "%04X walks %d" : "walk: %04X isn't an object", a, x0);
  else if (sscanf(cmd, "path:%x:%d:%d", &a, &x0, &y) == 3) cmd_path(s, (uint16_t)a, x0, y);
  else say("unknown command: %s", cmd);
}

static void on_gameplay_wait(Snes *s, void *user) {
  (void)user;
  if (s->in_shadow || !SB.n || !kaw_in_level(s)) return;   /* (not in verify mode's run of the original) */
  Cpu save = s->cpu;
  s->cpu.db = 0x7E;
  s->cpu.p &= (uint8_t)~(FLAG_M | FLAG_X);
  for (int i = 0; i < SB.n; i++) { say("> %s", SB.queue[i]); run(s, SB.queue[i]); }
  SB.n = 0;
  s->cpu = save;                                  /* (the loop goes on as before: the calls returned) */
}

void kaw_sandbox_install(Snes *s, void (*report)(void *user, const char *line), void *user) {
  SB.report = report;
  SB.user = user;
  if (SB.installed) return;
  SB.installed = true;
  snes_set_exec_hook(s, CODE_GAMEPLAY_WAIT, on_gameplay_wait, NULL);
}

/* pointer[:X:Y]: the menu pointer (W_POINTER_OBJ) and the buttons
 * (selectable objects: position, action) listed, or the pointer's hot spot
 * put at X, Y (its target too, so it stays there): for pressing a menu's
 * buttons (A) */
static void cmd_pointer(Snes *s, const char *arg) {
  uint16_t o = wram_get(s, W_POINTER_OBJ);
  int x, y;
  if (o < W_OBJ_POOL || o >= 0x1C7D) { say("pointer: none (%04X)", o); return; }
  if (sscanf(arg, ":%d:%d", &x, &y) == 2) {
    x -= 0x16; y -= 0x02;                                    /* (pointer.c: POINTER_HOT_X / Y) */
    obj_set(s, o, OBJ_X, (uint16_t)x); obj_set(s, o, OBJ_Y, (uint16_t)y);
    obj_set(s, o, OBJ_GOAL_X, (uint16_t)x); obj_set(s, o, OBJ_GOAL_Y, (uint16_t)y);
    say("pointer %04X: hot spot at %d %d", o, x + 0x16, y + 0x02);
    return;
  }
  say("pointer %04X: hot spot at %d %d", o, obj_get(s, o, OBJ_X) + 0x16, obj_get(s, o, OBJ_Y) + 0x02);
  for (uint16_t i = (uint16_t)(dp_get(s, DP_ACTIVE_COUNT2) - 2); i != 0; i = (uint16_t)(i - 2)) {   /* (as pointer.c) */
    uint16_t b = wram_get(s, W_ACTIVE_LIST + i);
    if (obj_get(s, b, OBJ_KIND) != KIND_SELECTABLE) continue;
    say("button %04X at %d %d (16 x 16) action %04X", b, obj_get(s, b, OBJ_X), obj_get(s, b, OBJ_Y), obj_get(s, b, OBJ_HANDLER2));
  }
}

void kaw_sandbox_command(Snes *s, const char *cmd) {
  if (!strncmp(cmd, "force:", 6)) { say("> %s", cmd); cmd_force(s, cmd + 6); return; }   /* (at once: it can reach a level's loading) */
  if (!strncmp(cmd, "pointer", 7)) { say("> %s", cmd); cmd_pointer(s, cmd + 7); return; }  /* (at once: menus aren't levels) */
  if (SB.n >= (int)(sizeof SB.queue / sizeof SB.queue[0])) return;
  snprintf(SB.queue[SB.n++], sizeof SB.queue[0], "%s", cmd);
}
