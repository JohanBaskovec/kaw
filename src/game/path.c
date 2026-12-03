/*
 * Pathfinding for the mouse & keyboard orders (docs/PATHFINDING.md): the
 * shortest safe route between two standing places, from the live level map
 * and the tile attributes. Reads the game's memory only.
 *
 * A standing place (a node) is (foot column, ground row): the column of the
 * unit's feet, (X + 4) / 8, and the row of the tile under them, (Y + 16) / 8.
 * Moves, as the game's walking code makes them (0E:AC73, 0E:AE6D, 0E:AAF6):
 *   walk    to the next column, same row; or one row up (a step / slope: the
 *           tile at lower-body height is ground and the place above it free)
 *   drop    off a ledge: the unit falls in the next column to the first
 *           ground below; at most MAX_DROP rows (6 tiles can kill)
 *   ladder  up or down a ladder (2 columns, left one $0040), from any floor
 *           it passes through to its top / bottom end
 * Not standing places: deadly tiles ($0100) under the feet or left of them,
 * a wall ($0002) or ground at lower-body height, deadly at lower-body height.
 * Walls ($0002 at lower-body height) block walking. Enemies don't count.
 *
 * Builders with their barrels action (the troop's class 1, action 4: tested)
 * fill a hole in the floor over deadly tiles as they reach it, a builder per
 * column, and the others walk over: with KAW_PATH_FILL_HOLES such a hole is a
 * way, a KAW_MOVE_FILL node.
 *
 * Builders with their door action (action 3) break a door they walk into (a
 * ram, 0E:DC96 > 0D:F8F7): with KAW_PATH_BREAK_DOORS a door (a wall cell at
 * lower-body height whose attribute has $2008, 0B:EE03) is a way, a
 * KAW_MOVE_DOOR node.
 *
 * Snake pipes (Cloud World, levels $FE $0B-$15; 0E:A5DE): a unit walking
 * into a pipe's mouth (two cells, tiles $294 / $295 with attribute $0200, at
 * its own height: X / 8, Y / 8) as X reaches the mouth's left column (X % 8
 * = 0 walking right, 7 walking left) is swallowed: the troop gathers there
 * (0E:A703), then each unit rides the pipe (0E:A786: 4 pixels a frame, turning
 * at corner tiles, 0E:A82E) to the mouth at the other end (0E:A7A0), and
 * comes out walking. The ride depends only on the map's tiles, so the planner
 * follows it the same way (pipe_ride): a walk into a mouth is a KAW_MOVE_PIPE
 * move to where the unit comes out, and never a walk past it.
 *
 * Trapdoors (kind 3 objects, a 2 x 2 cell floor at the object's position,
 * map pixels): they open and close on their timers, and bridges are made of
 * them (Training 1: three side by side, opening one after another, then
 * closing one after another). An open one is a gap in the live map; the
 * planner counts its cells as ground all the same (kaw_path_trap_open says
 * which are open now), and the route executor (rts.c) waits at the edge of
 * an open one until it closes.
 */
#include <stdlib.h>
#include <string.h>
#include "kaw_util.h"
#include "kaw_path.h"

#define COLS 256
#define ROWS 64
#define NODES (COLS * ROWS)
#define MAX_DROP 5                /* rows: 48 px (6 tiles) can kill, 49 always does */

#define A_GROUND 0x0105           /* bits 0, 2, 8: something to stand on */
#define A_WALL 0x0002
#define A_LADDER 0x0040
#define A_DEADLY 0x0100
#define A_DOOR 0x2008             /* both bits: a door (the ram's test, 0B:EE03) */

/* costs in game steps (30 a second): walking 0.57 px a step, climbing 1 */
#define COST_WALK 14
#define COST_CLIMB_ROW 8
#define COST_CLIMB_START 10
#define COST_DROP_ROW 4
#define COST_HURT 45              /* the pause after a fall of 3 tiles or more */

static Snes *S;
#define MAX_TRAPS 32
static int traps[MAX_TRAPS][2], ntraps;      /* trapdoors' top-left cells, from the objects */
static uint64_t traps_frame = ~0ull;
static void find_traps(Snes *s) {
  uint64_t f = snes_frame_count(s);
  if (f == traps_frame) return;
  traps_frame = f;
  ntraps = 0;
  uint16_t n = dp_get(s, DP_ACTIVE_COUNT2);
  for (uint16_t i = 2; i < n && i < 0x100 && ntraps < MAX_TRAPS; i += 2) {
    uint16_t o = wram_get(s, W_ACTIVE_LIST + i);
    /* (kind 3 is also sheep, catapults...: a trapdoor has the blinking floor's handler, 0E:9211) */
    if (o < W_OBJ_POOL || o >= 0x1C7D || obj_get(s, o, OBJ_KIND) != 3 || obj_get(s, o, OBJ_HANDLER) != 0x9211) continue;
    traps[ntraps][0] = (int16_t)obj_get(s, o, OBJ_X) >> 3;
    traps[ntraps][1] = (int16_t)obj_get(s, o, OBJ_Y) >> 3;
    ntraps++;
  }
}
static bool trap_cell(int c, int r) {
  for (int i = 0; i < ntraps; i++)
    if (c >= traps[i][0] && c <= traps[i][0] + 1 && r >= traps[i][1] && r <= traps[i][1] + 1) return true;
  return false;
}
static uint16_t tile(int c, int r) {
  if (c < 0 || c >= COLS || r < 0 || r >= ROWS) return 0;
  return wram_get(S, W_LEVEL_MAP + (uint32_t)(r * COLS + c) * 2);
}
static uint16_t live_attr(int c, int r) {
  if (c < 0 || c >= COLS || r < 0) return 0;
  if (r >= ROWS) return 0;                      /* below the map: nothing (a fatal drop) */
  return wram_get(S, W_TILE_ATTR + ((tile(c, r) & 0x03FF) << 1));
}
static int Vc = -1, Vr = -1;                 /* a unit's own place counted as ground (kaw_path_set_free_start) */
static uint16_t attr(int c, int r) {
  if (c == Vc && r == Vr) return 0x0001;                 /* (plain ground: A_GROUND also has the deadly bit) */
  uint16_t a = live_attr(c, r);
  if (!(a & 0x0105) && ntraps && trap_cell(c, r)) a = 0x0001;   /* (an open trapdoor: ground when it closes) */
  return a;
}

/* (rts.c) plan from a unit that isn't on the map's ground (hanging from
 * a moving hook in the caverns, carried...): its place (c, r) counts as
 * ground until this is called again with -1, -1 */
void kaw_path_set_free_start(int c, int r) { Vc = c; Vr = r; }

/* the cell is a trapdoor's, open or closed */
bool kaw_path_trap_cell(Snes *s, int c, int r) { S = s; find_traps(s); return trap_cell(c, r); }

/* the ground under the place (c, r) is a trapdoor that's open now */
bool kaw_path_trap_open(Snes *s, int c, int r) {
  S = s;
  find_traps(s);
  return trap_cell(c, r) && !(live_attr(c, r) & 0x0105);
}

bool kaw_path_standable(Snes *s, int c, int r) {
  S = s;
  find_traps(s);
  if (c < 1 || c >= COLS - 1 || r < 2 || r >= ROWS) return false;
  uint16_t a = attr(c, r), body = attr(c, r - 1);
  if (!(a & A_GROUND) || (a & A_DEADLY) || (attr(c - 1, r) & A_DEADLY)) return false;
  return !(body & (A_GROUND | A_WALL | A_DEADLY));
}

/* the node under a unit at X, Y (its feet on a slope can be in either row) */
bool kaw_path_unit_node(Snes *s, int x, int y, int *c, int *r) {
  int cc = (x + 4) >> 3, rr = (y + 16) >> 3;
  if (kaw_path_standable(s, cc, rr)) { *c = cc; *r = rr; return true; }
  if (kaw_path_standable(s, cc, rr - 1)) { *c = cc; *r = rr - 1; return true; }
  return false;
}

/* a hole a builder can fill: no ground at the floor's row, room above, and
 * deadly tiles as the first ground below (within 4 rows) */
bool kaw_path_hole(Snes *s, int c, int r) {
  S = s;
  find_traps(s);
  if (c < 1 || c >= COLS - 1 || r < 2 || r >= ROWS - 1) return false;
  if ((attr(c, r) & (A_GROUND | A_WALL)) || (attr(c, r - 1) & (A_GROUND | A_WALL | A_DEADLY))) return false;
  for (int r2 = r + 1; r2 <= r + 4 && r2 < ROWS; r2++) {
    uint16_t a = attr(c, r2);
    if (a & A_GROUND) return (a & A_DEADLY) != 0;
  }
  return false;
}

#define COST_FILL 60                /* a builder filling a column */
#define ACTION_DOORS 3
#define ACTION_BARRELS 4
#define COST_DOOR 300               /* the ram: the troop gathers, knocks until it breaks */

int kaw_path_troop_flags(Snes *s, uint16_t unit) {
  uint16_t g = obj_get(s, unit, OBJ_UNIT) & 0xFF;
  if (g >= 0x10 || wram_get(s, W_TROOP_CLASS + g) != CLASS_BUILDERS) return 0;
  uint16_t a = wram_get(s, W_TROOP_ACTION + g);
  if (a == ACTION_BARRELS) return KAW_PATH_FILL_HOLES | KAW_PATH_BARRELS(wram_get(s, W_TROOP_COUNT + g) - 1);
  return a == ACTION_DOORS && wram_get(s, W_TROOP_COUNT + g) >= 2 ? KAW_PATH_BREAK_DOORS : 0;   /* (the ram takes two: 0E:E16B) */
}

/* a door builders can break: the place's body cell is a door, ground under it */
bool kaw_path_door(Snes *s, int c, int r) {
  S = s;
  if (c < 1 || c >= COLS - 1 || r < 2 || r >= ROWS) return false;
  return (attr(c, r - 1) & A_DOOR) == A_DOOR && (attr(c, r) & A_GROUND) && !(attr(c, r) & A_DEADLY);
}
int kaw_path_troop_size(Snes *s, uint16_t unit) {
  uint16_t g = obj_get(s, unit, OBJ_UNIT) & 0xFF;
  return g < 0x10 ? wram_get(s, W_TROOP_COUNT + g) : 1;
}

/* ---- snake pipes (Cloud World) ---- */
#define COST_PIPE_ENTER 80          /* the troop gathers at the mouth (0E:A703) */
#define COST_PIPE_CELL 4            /* 2 frames a cell */
#define PIPE_MAX_STEPS 4096

static bool pipe_level(void) { uint16_t l = dp_get(S, 0xFE); return l >= 0x0B && l < 0x16; }   /* (0E:A5DE) */
static uint16_t map_word(int c, int r) { return c < 0 || c >= COLS || r < 0 || r >= ROWS ? 0 : tile(c, r); }

/* a mouth: cells (c, r) and (c + 1, r) are tiles $294 / $295 (either), both $0200 */
static bool pipe_mouth(int c, int r) {
  for (int k = 0; k < 2; k++) {
    uint16_t t = map_word(c + k, r) & 0x03FF;
    if ((t != 0x294 && t != 0x295) || !(wram_get(S, W_TILE_ATTR + (t << 1)) & 0x0200)) return false;
  }
  return true;
}

/* the ride from unit position X, Y (X a multiple of 8) going right / left, as
 * 0E:A786 makes it: where it comes out (X, Y, facing) and how many cells */
static bool pipe_ride(int x, int y, bool right, int *ex, int *ey, bool *eright, int *cells) {
  static const int8_t dx[4] = { 0, 0, 4, -4 }, dy[4] = { -4, 4, 0, 0 };
  static const uint8_t turn[16] = { 2, 1, 2, 1, 3, 1, 1, 3, 0, 2, 2, 0, 0, 3, 0, 3 };   /* 0E:A889 */
  int dir = right ? 2 : 3;                                   /* (0E:A8DB) */
  x &= ~7;
  for (int step = 0; step < PIPE_MAX_STEPS; step++) {
    x += dx[dir]; y += dy[dir];
    if (x < 0 || y < 0 || x >= COLS * 8 || y >= ROWS * 8) return false;
    if ((x & 7) || (y & 7)) continue;
    int c = x >> 3, r = y >> 3;
    uint16_t t00 = map_word(c, r) & 0x43FF, t01 = map_word(c + 1, r) & 0x43FF;
    int k = (t00 & 0x3FF) == 0x2B8 ? 0 : (t01 & 0x3FF) == 0x2BD ? 4 :          /* corners (0E:A82E) */
            (map_word(c, r + 1) & 0x3FF) == 0x304 ? 8 : (map_word(c + 1, r + 1) & 0x3FF) == 0x307 ? 12 : -1;
    if (k >= 0) dir = turn[k + dir];
    if ((t00 == 0x4296 && t01 == 0x4295) || (t00 == 0x0295 && t01 == 0x0296)) {   /* the far mouth (0E:A7A0) */
      *ex = x; *ey = y; *eright = t00 == 0x0295; *cells = step / 2;
      return true;
    }
  }
  return false;
}

/* the mouth a walk from (c, r) that way goes into: the unit is swallowed as
 * X reaches the mouth's left column p (8p walking right: foot column p; 8p + 7
 * walking left: foot column p + 1), from this place or the next */
static bool pipe_entry(int c, int r, int d, int *px) {
  if (!pipe_level()) return false;
  int rm = r - 2;                                            /* (the unit's Y / 8: two rows above its ground) */
  for (int k = 0; k <= 1; k++) {
    int p = d > 0 ? c + k : c - k - 1;
    if (pipe_mouth(p, rm)) { *px = p * 8; return true; }
  }
  return false;
}

/* where a ride ends up standing: the place it comes out at, or the ground
 * below it (falling out: within the safe drop) */
static int pipe_landing(int ex, int ey, int *drop) {
  int c = (ex + 4) >> 3, r = (ey + 16) >> 3;
  *drop = 0;
  if (kaw_path_standable(S, c, r)) return r * COLS + c;
  if (kaw_path_standable(S, c, r - 1)) return (r - 1) * COLS + c;
  for (int r2 = r + 1; r2 < ROWS && r2 <= r + MAX_DROP; r2++)
    if (attr(c, r2) & A_GROUND) { *drop = r2 - r; return kaw_path_standable(S, c, r2) ? r2 * COLS + c : -1; }
  return -1;
}

bool kaw_path_pipe(Snes *s, int c, int r, int d, int *ex, int *ey, bool *right) {
  S = s;
  int px, cells;
  return pipe_entry(c, r, d, &px) && pipe_ride(px, r * 8 - 16, d > 0, ex, ey, right, &cells);
}

/* ---- barrels stacked under too high a drop ----
 * Builders with their barrels action drop a barrel off any edge whose next
 * column is empty at the body's and the ground's rows (0D:F964, 0B:EF66),
 * each from x & 3 = 1, and leave the troop; the barrel falls in that column
 * (0E:E019) and becomes a solid tile on the first ground (& $010F, deadly
 * included), so they stack. A drop of h rows needs h - MAX_DROP of them;
 * walking off the stack's top is a drop of as many rows. */
#define COST_BARREL 60

int kaw_path_ground_below(Snes *s, int c, int r) {
  S = s;
  while (r < ROWS && !(live_attr(c, r) & 0x010F)) r++;
  return r;
}

int kaw_path_stack(Snes *s, int c, int r, int c2, int *top) {
  S = s;
  if (c2 < 1 || c2 >= COLS - 1 || (attr(c2, r) & (A_GROUND | A_WALL)) || (attr(c2, r - 1) & (A_GROUND | A_WALL | A_DEADLY))) return -1;
  (void)c;
  int r2 = kaw_path_ground_below(s, c2, r);
  if (r2 >= ROWS) return -1;                                 /* (nothing under it: the barrels fall out of the level) */
  int h = r2 - r;
  bool deadly = (live_attr(c2, r2) & A_DEADLY) != 0;
  if (h <= MAX_DROP && !deadly && kaw_path_standable(s, c2, r2)) { *top = r2; return 0; }
  int k = h > MAX_DROP ? h - MAX_DROP : 1;
  if (k >= h || k > MAX_DROP) return -1;                     /* (the stack would reach the edge, or be too high to walk off) */
  int t = r2 - k;
  if ((attr(c2 - 1, t) & A_DEADLY) || (attr(c2 + 1, t) & A_DEADLY)) return -1;
  *top = t;
  return k;
}

/* ---- the moves from a node ---- */
typedef struct { int node, cost; uint8_t move; } Edge;
static int Flags;

static int edges(int c, int r, Edge *e) {
  int n = 0;
  for (int d = -1; d <= 1; d += 2) {
    int c2 = c + d, px;
    if (pipe_entry(c, r, d, &px)) {                           /* a snake's mouth: into the pipe, never past it */
      int ex, ey, cells, drop, to;
      bool er;
      if (pipe_ride(px, r * 8 - 16, d > 0, &ex, &ey, &er, &cells) && (to = pipe_landing(ex, ey, &drop)) >= 0)
        e[n++] = (Edge){ to, COST_WALK + COST_PIPE_ENTER + COST_PIPE_CELL * cells + COST_DROP_ROW * drop + (drop >= 3 ? COST_HURT : 0), KAW_MOVE_PIPE };
      continue;
    }
    if (attr(c2, r - 1) & A_WALL) {                           /* a wall: the unit turns round */
      if ((Flags & KAW_PATH_BREAK_DOORS) && kaw_path_door(S, c2, r))   /* (builders: a door, they break it) */
        e[n++] = (Edge){ r * COLS + c2, COST_WALK + COST_DOOR, KAW_MOVE_DOOR };
      continue;
    }
    if (kaw_path_standable(S, c2, r)) { e[n++] = (Edge){ r * COLS + c2, COST_WALK, KAW_MOVE_WALK }; continue; }
    if ((Flags & KAW_PATH_FILL_HOLES) && kaw_path_hole(S, c2, r)) {   /* builders: over the hole they fill */
      e[n++] = (Edge){ r * COLS + c2, COST_WALK + COST_FILL, KAW_MOVE_FILL };
      continue;
    }
    if ((attr(c2, r - 1) & A_GROUND) && kaw_path_standable(S, c2, r - 1)) {   /* a step or slope up */
      e[n++] = (Edge){ (r - 1) * COLS + c2, COST_WALK + 2, KAW_MOVE_WALK };
      continue;
    }
    if (attr(c2, r) & A_GROUND) continue;                     /* ground but no room: not a way */
    int r2 = r + 1;
    while (r2 < ROWS && r2 <= r + MAX_DROP + 1 && !(attr(c2, r2) & A_GROUND)) r2++;
    int h = r2 - r;
    if (r2 >= ROWS || h > MAX_DROP || !kaw_path_standable(S, c2, r2)) {   /* fatal, deadly or nowhere */
      int top, k;                                           /* (builders with barrels: stacked under it) */
      if ((Flags & KAW_PATH_FILL_HOLES) && (k = kaw_path_stack(S, c, r, c2, &top)) > 0 && k <= (Flags >> 4 & 15))
        e[n++] = (Edge){ top * COLS + c2, COST_WALK + COST_BARREL * k + COST_DROP_ROW * (top - r) + COST_HURT, KAW_MOVE_STACK };
      continue;
    }
    e[n++] = (Edge){ r2 * COLS + c2, COST_WALK + COST_DROP_ROW * h + (h >= 3 ? COST_HURT : 0),
                     h == 1 ? KAW_MOVE_WALK : KAW_MOVE_DROP };
  }
  /* ladders: the left column L is this one or the one before (a unit grabs
   * it when X / 8 = L; then X = 8L + 4, so its foot column is L + 1) */
  for (int L = c - 1; L <= c; L++) {
    if (attr(L, r) & A_LADDER) {                              /* down: a ladder tile under the feet */
      int r2 = r;
      while (r2 < ROWS && (attr(L, r2) & A_LADDER)) r2++;
      if (r2 > r && kaw_path_standable(S, L + 1, r2))
        e[n++] = (Edge){ r2 * COLS + L + 1, COST_CLIMB_START + COST_CLIMB_ROW * (r2 - r), KAW_MOVE_DOWN };
    }
    if ((attr(L, r - 1) & A_LADDER) && (attr(L, r - 2) & A_LADDER)) {   /* up: ladder at both body rows */
      int top = r - 1;
      while (top > 0 && (attr(L, top - 1) & A_LADDER)) top--;
      if (top < r && kaw_path_standable(S, L + 1, top))
        e[n++] = (Edge){ top * COLS + L + 1, COST_CLIMB_START + COST_CLIMB_ROW * (r - top), KAW_MOVE_UP };
    }
  }
  return n;
}

/* ---- A* ---- */
static int g_cost[NODES], came[NODES];
static uint8_t came_move[NODES], closed[NODES];
static int heap[NODES], heap_f[NODES], heap_n;

static void heap_push(int node, int f) {
  int i = heap_n++;
  while (i > 0) {
    int p = (i - 1) / 2;
    if (heap_f[p] <= f) break;
    heap[i] = heap[p]; heap_f[i] = heap_f[p]; i = p;
  }
  heap[i] = node; heap_f[i] = f;
}
static int heap_pop(void) {
  int top = heap[0], node = heap[--heap_n], f = heap_f[heap_n], i = 0;
  for (;;) {
    int l = 2 * i + 1, m = i;
    if (l < heap_n && heap_f[l] < f) m = l;
    if (l + 1 < heap_n && heap_f[l + 1] < (m == i ? f : heap_f[l])) m = l + 1;
    if (m == i) break;
    heap[i] = heap[m]; heap_f[i] = heap_f[m]; i = m;
  }
  heap[i] = node; heap_f[i] = f;
  return top;
}
static int heuristic(int a, int b) {
  int dc = abs(a % COLS - b % COLS), dr = abs(a / COLS - b / COLS);
  return dc * COST_WALK + dr * COST_DROP_ROW;
}

/* the standing place for a clicked map point: the first one at or below it in
 * its column, looking down through open space only (from a tile above the
 * point, at most 6 rows: a click inside rock finds nothing), else in the
 * columns next to it (up to 2 away) */
bool kaw_path_snap(Snes *s, int px, int py, int *c, int *r) {
  S = s;
  int c0 = px >> 3, r0 = py >> 3;
  for (int k = 0; k <= 4; k++) {
    int cc = c0 + ((k & 1) ? (k + 1) / 2 : -(k / 2));
    for (int rr = r0 - 1; rr <= r0 + 6; rr++) {
      if (kaw_path_standable(s, cc, rr)) { *c = cc; *r = rr; return true; }
      if (rr >= r0 && (attr(cc, rr) & (A_GROUND | A_WALL))) break;   /* solid: nothing further down counts */
    }
  }
  return false;
}

int kaw_path_find(Snes *s, int sc, int sr, int gc, int gr, KawPathNode *out, int max, int flags) {
  S = s;
  Flags = flags;
  if (!kaw_path_standable(s, sc, sr) || !kaw_path_standable(s, gc, gr)) return 0;
  int start = sr * COLS + sc, goal = gr * COLS + gc;
  memset(closed, 0, sizeof closed);
  for (int i = 0; i < NODES; i++) g_cost[i] = 0x7FFFFFFF;
  heap_n = 0;
  g_cost[start] = 0; came[start] = -1; came_move[start] = KAW_MOVE_WALK;
  heap_push(start, heuristic(start, goal));
  Edge e[8];
  while (heap_n) {
    int node = heap_pop();
    if (closed[node]) continue;
    closed[node] = 1;
    if (node == goal) break;
    int n = edges(node % COLS, node / COLS, e);
    for (int i = 0; i < n; i++) {
      int g = g_cost[node] + e[i].cost;
      if (closed[e[i].node] || g >= g_cost[e[i].node]) continue;
      g_cost[e[i].node] = g; came[e[i].node] = node; came_move[e[i].node] = e[i].move;
      heap_push(e[i].node, g + heuristic(e[i].node, goal));
    }
  }
  if (!closed[goal]) return 0;
  int len = 0;
  for (int v = goal; v != -1; v = came[v]) len++;
  if (len > max) return 0;
  int i = len;
  for (int v = goal; v != -1; v = came[v]) {
    i--;
    out[i] = (KawPathNode){ (int16_t)(v % COLS), (int16_t)(v / COLS), came_move[v] };
  }
  return len;
}

/* is each move of the route still possible (the map can change: a bridge
 * burnt, a trapdoor open)? */
bool kaw_path_still_valid(Snes *s, const KawPathNode *p, int n, int flags) {
  S = s;
  Flags = flags;
  Edge e[8];
  for (int i = 0; i + 1 < n; i++) {
    if (!kaw_path_standable(s, p[i].c, p[i].r) && !((flags & KAW_PATH_FILL_HOLES) && kaw_path_hole(s, p[i].c, p[i].r))
        && p[i].move != KAW_MOVE_STACK
        && !((flags & KAW_PATH_BREAK_DOORS) && kaw_path_door(s, p[i].c, p[i].r))) return false;
    int k = edges(p[i].c, p[i].r, e), want = p[i + 1].r * COLS + p[i + 1].c;
    bool ok = false;
    for (int j = 0; j < k; j++) ok |= e[j].node == want;
    if (!ok) return false;
  }
  return n > 0 && kaw_path_standable(s, p[n - 1].c, p[n - 1].r);
}
