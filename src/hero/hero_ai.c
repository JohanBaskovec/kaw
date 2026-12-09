/*
 * Hero mode's AI players: the movement graph, routes, behaviour by role
 * (hero_ai.h; docs/MODES.md, "AI players"). Integers only: the same
 * inputs on every machine.
 */
#include <stdlib.h>
#include <string.h>
#include "hero_ai.h"

enum {
  NE = HERO_AI_NODE_EDGES, CN = HERO_AI_COL_NODES,
  JUMP_COST = 16,                      /* (a jump costs more than its steps: no hopping along flat ground) */
  FALL_COST = 4,
  MOVE_MAX = 150,                      /* steps a probed move may take */
  REBUILD_REACH = 24,                  /* columns around a change whose edges are built again (a long fall's drift) */
  CHECK_EVERY = 8,                     /* steps between looks for map changes */
  HEAP_MAX = HERO_AI_NODES * 4,
  COL_STEPS = 8 * HERO_FIX / HERO_RUN,   /* the estimate: steps a column at best (1.25 px a step: 6) */
  WALL_OUT = 72,                       /* the builder's wall: px out from our king toward the enemy ... */
  BUILD_BACK = 22,                     /* ... and he stands so far behind it, building */
};

static uint32_t rnd(HeroAi *ai) {
  uint32_t x = ai->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return ai->rng = x;
}
static int iabs(int v) { return v < 0 ? -v : v; }
static int sgn(int v) { return (v > 0) - (v < 0); }
static int col_mid(int c) { return c * 8 + 4; }
static uint32_t isqrt(uint32_t v) {
  uint32_t r = 0, b = 1u << 30;
  while (b > v) b >>= 2;
  while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
  return r;
}

/* ---- the graph ---- */

/* a probe body standing at column c (its middle on the column's middle) */
static void probe_at(HeroActor *a, int c, int feet, int vx) {
  memset(a, 0, sizeof *a);
  a->kind = HERO_ACTOR_HERO;
  a->team = 2;                         /* (no one's: no teammate's back to stand on) */
  a->drop_row = -1;
  a->x = (col_mid(c) - 8) * HERO_FIX;
  a->y = (feet - 16) * HERO_FIX;
  a->vx = vx;
  a->on_ground = 1;
  a->facing_right = vx >= 0;
}

static bool standable(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int c, int feet) {
  int cx = col_mid(c);
  for (int py = feet - HERO_BODY_H; py < feet; py += 4) if (hero_sim_wall(s, w, cx, py)) return false;
  if (hero_sim_wall(s, w, cx, feet - 1) || hero_sim_deadly(s, w, cx, feet)) return false;
  HeroActor a;
  probe_at(&a, c, feet, 0);
  ai->probes++;
  return hero_sim_probe(s, w, &a, 0, 0) && a.on_ground && (a.y >> 8) + 16 == feet;
}

static void build_nodes(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int c) {
  int k = 0, cx = col_mid(c);
  for (int r = 1; r < HERO_MAP_H && k < CN; r++) {
    int surf = hero_sim_surface(s, w, cx, r);
    if (surf < 0 || hero_sim_surface(s, w, cx, r - 1) >= 0) continue;   /* (not ground; or the ground goes on above: inside it) */
    if (!standable(ai, s, w, c, surf)) continue;
    ai->node[c * CN + k].feet = (int16_t)surf;
    ai->node[c * CN + k].edges = 0;
    k++;
  }
  for (; k < CN; k++) { ai->node[c * CN + k].feet = -1; ai->node[c * CN + k].edges = 0; }
}

int hero_ai_node_at(const HeroAi *ai, int x, int feet) {
  if (x < 0 || x >= HERO_MAP_W * 8) return -1;
  int c = x >> 3, best = -1, bd = 9;
  for (int k = 0; k < CN; k++) {
    const HeroAiNode *n = &ai->node[c * CN + k];
    if (n->feet < 0) break;
    int d = iabs(n->feet - feet);
    if (d < bd) { bd = d; best = c * CN + k; }
  }
  return best;
}

/* the buttons a move holds at its step t (the probe's and the follower's) */
static uint16_t edge_input(const HeroAiEdge *e, int t, const HeroActor *a, bool left) {
  uint16_t d = e->dir > 0 ? HERO_IN_RIGHT : e->dir < 0 ? HERO_IN_LEFT : 0;
  switch (e->kind) {
  case HERO_AI_EDGE_WALK: return d;
  case HERO_AI_EDGE_FALL: return left ? 0 : d;
  case HERO_AI_EDGE_JUMP: return (uint16_t)((t < e->hold ? HERO_IN_JUMP : 0) | (!e->steer || t == 0 || a->vy < 0 ? d : 0));
  case HERO_AI_EDGE_UP: return HERO_IN_UP;
  case HERO_AI_EDGE_DOWN: return HERO_IN_DOWN;
  case HERO_AI_EDGE_DROP: return t == 0 ? HERO_IN_DROP : 0;
  }
  return 0;
}

/* a move probed from node `from`: the node it ends on (-1: none, or it
 * dies), *steps how long it took */
static int probe_move(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int from, const HeroAiEdge *e, int *steps) {
  int c = from / CN, feet = ai->node[from].feet;
  bool running = e->kind == HERO_AI_EDGE_WALK || e->kind == HERO_AI_EDGE_FALL || e->kind == HERO_AI_EDGE_JUMP;
  HeroActor a;
  probe_at(&a, c, feet, running ? e->dir * HERO_RUN : 0);
  uint16_t prev = 0;
  bool left = false, climbed = false;
  for (int t = 0; t < MOVE_MAX; t++) {
    uint16_t in = edge_input(e, t, &a, left), press = (uint16_t)(in & ~prev);
    prev = in;
    ai->probes++;
    if (!hero_sim_probe(s, w, &a, in, press)) return -1;
    *steps = t + 1;
    if (a.climbing) {
      if (e->kind != HERO_AI_EDGE_UP && e->kind != HERO_AI_EDGE_DOWN) return -1;
      climbed = left = true;
      continue;
    }
    if (!a.on_ground) { left = true; continue; }
    int n = hero_ai_node_at(ai, hero_mid_x(&a), (a.y >> 8) + 16);
    switch (e->kind) {
    case HERO_AI_EDGE_WALK: case HERO_AI_EDGE_FALL:
      if (n >= 0 && n != from) return n;
      if (a.vx == 0 && t > 1) return -1;   /* (a wall) */
      break;
    case HERO_AI_EDGE_UP: case HERO_AI_EDGE_DOWN:
      if (climbed) return n != from ? n : -1;
      if (t > 3) return -1;            /* (no ladder) */
      break;
    default:
      if (left) return n != from ? n : -1;
      if (t > 3) return -1;            /* (didn't leave the ground: no plank to drop through) */
      break;
    }
  }
  return -1;
}

static void add_edge(HeroAi *ai, int from, HeroAiEdge e) {
  HeroAiNode *n = &ai->node[from];
  HeroAiEdge *list = &ai->edge[from * NE];
  for (int i = 0; i < n->edges; i++)
    if (list[i].to == e.to) { if (e.cost < list[i].cost) list[i] = e; return; }   /* (the cheapest way there) */
  if (n->edges < NE) { list[n->edges++] = e; return; }
  int worst = 0;
  for (int i = 1; i < NE; i++) if (list[i].cost > list[worst].cost) worst = i;
  if (e.cost < list[worst].cost) list[worst] = e;
}

static const uint8_t HOLDS[4] = { 1, 5, 9, 14 };   /* (a tap ... the whole rise) */

static void build_edges(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int from) {
  ai->node[from].edges = 0;
  HeroAiEdge cand[32];
  int nc = 0;
  for (int d = -1; d <= 1; d += 2) {
    cand[nc++] = (HeroAiEdge){ 0, 0, HERO_AI_EDGE_WALK, 0, (int8_t)d, 0 };
    cand[nc++] = (HeroAiEdge){ 0, FALL_COST, HERO_AI_EDGE_FALL, 0, (int8_t)d, 0 };
  }
  for (int d = -1; d <= 1; d++)
    for (int h = 0; h < 4; h++)
      for (int st = 0; st <= (d != 0); st++) cand[nc++] = (HeroAiEdge){ 0, JUMP_COST, HERO_AI_EDGE_JUMP, HOLDS[h], (int8_t)d, (uint8_t)st };
  cand[nc++] = (HeroAiEdge){ 0, 0, HERO_AI_EDGE_UP, 0, 0, 0 };
  cand[nc++] = (HeroAiEdge){ 0, 0, HERO_AI_EDGE_DOWN, 0, 0, 0 };
  cand[nc++] = (HeroAiEdge){ 0, FALL_COST, HERO_AI_EDGE_DROP, 0, 0, 0 };
  for (int i = 0; i < nc; i++) {
    int steps = 0, to = probe_move(ai, s, w, from, &cand[i], &steps);
    if (to < 0) continue;
    cand[i].to = (uint16_t)to;
    int least = COL_STEPS * abs(to / CN - from / CN);   /* (never under the estimate's steps a column: a column walked from its middle takes half) */
    cand[i].cost = (uint16_t)(cand[i].cost + (steps < least ? least : steps));
    add_edge(ai, from, cand[i]);
  }
}

/* columns c0..c1 changed: their nodes again, and the edges of every node
 * that might reach them */
static void rebuild(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int c0, int c1) {
  if (c0 < 0) c0 = 0;
  if (c1 >= HERO_MAP_W) c1 = HERO_MAP_W - 1;
  for (int c = c0; c <= c1; c++) build_nodes(ai, s, w, c);
  int e0 = c0 - REBUILD_REACH < 0 ? 0 : c0 - REBUILD_REACH, e1 = c1 + REBUILD_REACH >= HERO_MAP_W ? HERO_MAP_W - 1 : c1 + REBUILD_REACH;
  for (int c = e0; c <= e1; c++)
    for (int k = 0; k < CN && ai->node[c * CN + k].feet >= 0; k++) build_edges(ai, s, w, c * CN + k);
  memcpy(ai->map, s->map, sizeof ai->map);
  for (int i = 0; i < HERO_PLAYERS; i++) { ai->brain[i].len = 0; ai->brain[i].doing = 0; }   /* (routes may be gone) */
}

static void watch_map(HeroAi *ai, const HeroSim *s, const HeroWorld *w) {
  int c0 = HERO_MAP_W, c1 = -1;
  for (int r = 0; r < HERO_MAP_H; r++)
    if (memcmp(ai->map[r], s->map[r], sizeof ai->map[r]))
      for (int c = 0; c < HERO_MAP_W; c++)
        if (ai->map[r][c] != s->map[r][c]) { if (c < c0) c0 = c; if (c > c1) c1 = c; }
  if (c1 >= 0) rebuild(ai, s, w, c0 - 1, c1 + 1);
}

void hero_ai_count(const HeroAi *ai, int *nodes, int *edges) {
  *nodes = *edges = 0;
  for (int i = 0; i < HERO_AI_NODES; i++)
    if (ai->node[i].feet >= 0) { (*nodes)++; *edges += ai->node[i].edges; }
}

/* ---- routes: A* ---- */

static int heur(int a, int b) { return iabs(a / CN - b / CN) * COL_STEPS; }

int hero_ai_route(HeroAi *ai, int a, int b, uint16_t *out, int max, int *steps) {
  static uint32_t heap[HEAP_MAX];      /* (scratch only) entries: (cost + estimate) * 4096 + node, as pushed */
  if (a < 0 || b < 0) return -1;
  if (++ai->search == 0) { memset(ai->stamp, 0, sizeof ai->stamp); ai->search = 1; }
  int hn = 0;
  ai->stamp[a] = ai->search; ai->cost[a] = 0; ai->from[a] = 0xFFFF; ai->closed[a] = 0;
  heap[hn++] = (uint32_t)heur(a, b) * 4096 + (uint32_t)a;
  while (hn) {
    int n = (int)(heap[0] & 4095);     /* the open node with the lowest cost + estimate */
    heap[0] = heap[--hn];
    for (int i = 0;;) {
      int l = 2 * i + 1, r = l + 1, m = i;
      if (l < hn && heap[l] < heap[m]) m = l;
      if (r < hn && heap[r] < heap[m]) m = r;
      if (m == i) break;
      uint32_t t = heap[i]; heap[i] = heap[m]; heap[m] = t; i = m;
    }
    if (ai->closed[n]) continue;
    ai->closed[n] = 1;
    if (n == b) break;
    for (int k = 0; k < ai->node[n].edges; k++) {
      const HeroAiEdge *e = &ai->edge[n * NE + k];
      int c = ai->cost[n] + e->cost, t = e->to;
      if (c > 0xFFFE) continue;
      if (ai->stamp[t] == ai->search && (ai->closed[t] || ai->cost[t] <= c)) continue;
      ai->stamp[t] = ai->search; ai->cost[t] = (uint16_t)c; ai->from[t] = (uint16_t)(n * NE + k); ai->closed[t] = 0;
      if (hn >= HEAP_MAX) continue;
      int i = hn++;
      heap[i] = (uint32_t)(c + heur(t, b)) * 4096 + (uint32_t)t;
      while (i > 0) {
        int p = (i - 1) / 2;
        if (heap[p] <= heap[i]) break;
        uint32_t tt = heap[i]; heap[i] = heap[p]; heap[p] = tt; i = p;
      }
    }
  }
  if (ai->stamp[b] != ai->search || !ai->closed[b]) return -1;
  int len = 0;
  for (int n = b; n != a; n = ai->from[n] / NE) len++;
  if (len > max) return -1;
  int i = len;
  for (int n = b; n != a; n = ai->from[n] / NE) out[--i] = ai->from[n];
  if (steps) *steps = ai->cost[b];
  return len;
}

/* the node nearest a point (a body there: its middle x, its feet) */
static int node_near(const HeroAi *ai, int x, int feet) {
  int n = hero_ai_node_at(ai, x, feet);
  if (n >= 0) return n;
  int c0 = x >> 3, best = -1, bd = 1 << 30;
  for (int dc = -8; dc <= 8; dc++) {
    int c = c0 + dc;
    if (c < 0 || c >= HERO_MAP_W) continue;
    for (int k = 0; k < CN && ai->node[c * CN + k].feet >= 0; k++) {
      int df = ai->node[c * CN + k].feet - feet;
      int d = iabs(dc) * 8 + (df < 0 ? -df * 2 : df);   /* (a place below is easier to reach than one above) */
      if (d < bd) { bd = d; best = c * CN + k; }
    }
  }
  return best;
}

/* ---- set-up ---- */

void hero_ai_init(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int level, uint32_t seed) {
  memset(ai, 0, sizeof *ai);
  ai->level = level < 0 ? 0 : level > 2 ? 2 : level;
  ai->rng = (seed * 2654435761u) | 1;
  for (int i = 0; i < HERO_PLAYERS; i++) { ai->brain[i].at = ai->brain[i].goal = -1; ai->brain[i].wall_col = -1; }
  for (int c = 0; c < HERO_MAP_W; c++) build_nodes(ai, s, w, c);
  for (int n = 0; n < HERO_AI_NODES; n++) if (ai->node[n].feet >= 0) build_edges(ai, s, w, n);
  memcpy(ai->map, s->map, sizeof ai->map);
}

/* ---- following a route ---- */

enum { IDLE, READY, GO, AIR };          /* an edge: not started, getting into place, under way on the ground, off it */

static uint16_t dir_keys(int d) { return d > 0 ? HERO_IN_RIGHT : d < 0 ? HERO_IN_LEFT : 0; }

/* the buttons that walk toward x, staying on ground of about the same height */
static uint16_t walk_to(const HeroAi *ai, const HeroActor *a, int x, int slack) {
  int mx = hero_mid_x(a), d = x - mx;
  if (iabs(d) <= slack) return 0;
  int feet = (a->y >> 8) + 16, ahead = mx + sgn(d) * 6;
  int n = hero_ai_node_at(ai, ahead, feet);
  if (n < 0 || iabs(ai->node[n].feet - feet) > 6) return 0;   /* (no ground there: an edge) */
  return dir_keys(d);
}

/* one step along the brain's route; false if it has none (or is there) */
static bool follow(HeroAi *ai, const HeroSim *s, const HeroWorld *w, const HeroActor *a, HeroAiBrain *b, uint16_t *keys) {
  (void)s; (void)w;
  bool ground = a->on_ground && !a->climbing;
  int here = ground ? hero_ai_node_at(ai, hero_mid_x(a), (a->y >> 8) + 16) : -1;
  if (here >= 0 && here != b->at) { b->at = (int16_t)here; b->stuck = 0; }
  else if (b->stuck < 0xFFFF) b->stuck++;
  const HeroAiEdge *e = b->pos < b->len ? &ai->edge[b->route[b->pos]] : NULL;
  int from = e ? b->route[b->pos] / NE : -1;
  if (!e) b->doing = IDLE;             /* (the route dropped: a new goal, the map changed) */
  /* arrived (or not where the edge goes: plan again) */
  if (e && ((b->doing == GO && here >= 0 && here != from) || (b->doing == AIR && here >= 0))) {
    if (here == e->to) b->pos++; else b->len = 0;
    b->doing = IDLE;
    e = b->pos < b->len ? &ai->edge[b->route[b->pos]] : NULL;
    from = e ? b->route[b->pos] / NE : -1;
  }
  if (b->doing == IDLE) {
    if (here < 0) return false;        /* (in the air, on a ladder, somewhere not a node: wait for a node) */
    if (here == b->goal) { b->len = 0; b->blocked = 0; return false; }
    if (!e || from != here) {
      int len = b->goal >= 0 ? hero_ai_route(ai, here, b->goal, b->route, HERO_AI_ROUTE, NULL) : -1;
      b->len = (uint16_t)(len < 0 ? 0 : len); b->pos = 0;
      b->blocked = len < 0 && b->goal >= 0;
      if (len <= 0) return false;
      e = &ai->edge[b->route[0]]; from = here;
    }
    b->doing = READY; b->edge_t = 0;
  }
  if (b->edge_t > e->cost * 2 + 90) { b->len = 0; b->doing = IDLE; return false; }   /* (taking too long) */
  int lx = col_mid(from / CN), mx = hero_mid_x(a), r = (mx - lx) * e->dir;
  if (b->doing == READY) {
    b->edge_t++;
    switch (e->kind) {
    case HERO_AI_EDGE_WALK: case HERO_AI_EDGE_FALL:
      b->doing = GO; b->edge_t = 0;
      break;
    case HERO_AI_EDGE_JUMP:
      if (e->dir == 0) {               /* straight up: still, at the column's middle */
        if (iabs(mx - lx) > 2) { *keys = dir_keys(lx - mx); return true; }
        if (iabs(a->vx) > 64) return true;
      } else if (b->backing) {         /* backing up for a run-up */
        if (r > -14 && b->edge_t < 40) { *keys = dir_keys(-e->dir); return true; }
        b->backing = 0;
        *keys = dir_keys(e->dir); return true;
      } else if (r < -3) {             /* running up to it */
        *keys = dir_keys(e->dir); return true;
      } else if (r > 3 || a->vx * e->dir < HERO_RUN * 3 / 4) {
        if (b->edge_t < 40) { b->backing = 1; *keys = dir_keys(-e->dir); return true; }   /* (past it, or too slow: back up) */
      }
      b->doing = GO; b->edge_t = 0;
      break;
    default:                           /* ladders, a plank: at the column's middle */
      if (iabs(mx - lx) > 2) { *keys = dir_keys(lx - mx); return true; }
      b->doing = GO; b->edge_t = 0;
      break;
    }
  }
  /* under way: the probe's buttons */
  if (!ground) b->doing = AIR;
  *keys = edge_input(e, b->edge_t, a, b->doing == AIR);
  b->edge_t++;
  return true;
}

/* ---- behaviour ---- */

static const uint8_t REACT[3] = { 28, 14, 6 };     /* steps between looks (+ up to as many again) */
static const uint16_t AIM_ERR[3] = { 56, 24, 8 };  /* aim error at most, 1/1024 turn */

static bool alive(const HeroActor *a) { return a->kind != HERO_ACTOR_NONE && !a->dead; }

/* the aim at a point dx, dy away, turned by the brain's error (x' = x - y e, y' = y + x e, e small) */
static void aim_at(const HeroAiBrain *b, int dx, int dy, int16_t *ax, int16_t *ay) {
  int e = b->err * 6434 / 1024;        /* (radians * 1024: 2 pi * 1024 = 6434) */
  int x = dx - dy * e / 1024, y = dy + dx * e / 1024;
  while (iabs(x) > 30000 || iabs(y) > 30000) { x /= 2; y /= 2; }
  if (!x && !y) x = 1;
  *ax = (int16_t)x; *ay = (int16_t)y;
}

/* an arrow drawn full along (ax, ay): how far above the point dx, dy it passes there (px, + below) */
static int arrow_miss(int ax, int ay, int dx, int dy) {
  int len = (int)isqrt((uint32_t)(ax * ax + ay * ay));
  if (!len) return 1 << 20;
  ax = ax * 256 / len; ay = ay * 256 / len;
  int32_t x = ax * 8, y = -2 * HERO_FIX + ay * 8, vx = ax * 7, vy = ay * 7;   /* (shoot(): from 2 px over the middle, 7 px a step drawn full) */
  for (int t = 0; t < 120; t++) {
    x += vx; y += vy; vy += 38;
    if ((dx >= 0 && x >= dx * HERO_FIX) || (dx < 0 && x <= dx * HERO_FIX)) return (y >> 8) - dy;
  }
  return 1 << 20;
}

/* a keg thrown along (ax, ay), its strength the aim's length: where it lands on dy's height, its x */
static int keg_land(int ax, int ay, int strength, int vx0, int dy) {
  int len = (int)isqrt((uint32_t)(ax * ax + ay * ay));
  if (!len) return 0;
  ax = ax * 256 / len; ay = ay * 256 / len;
  int32_t x = 0, y = -4 * HERO_FIX, vx = ax * 4 * HERO_FIX / 256 * strength / 120 + vx0 / 2, vy = ay * 4 * HERO_FIX / 256 * strength / 120 - HERO_FIX;
  for (int t = 0; t < 200; t++) {
    x += vx; y += vy; vy += 64;
    if (vy > 0 && y >= dy * HERO_FIX) break;
  }
  return x >> 8;
}

static bool melee_role(int r) { return r == HERO_ROLE_KNIGHT || r == HERO_ROLE_SHIELD || r == HERO_ROLE_BUILDER; }

/* how far from its target a role wants to stand (px) */
static int keep_off(int role) {
  switch (role) {
  case HERO_ROLE_ARCHER: return 110;
  case HERO_ROLE_DARK: return 80;
  case HERO_ROLE_BARREL: return 60;
  case HERO_ROLE_WHITE: return 36;
  default: return 12;
  }
}

/* what a hero goes for: an enemy near (or near our king, for the
 * defenders), else the enemy king; the white mage keeps by a teammate */
static int choose_target(const HeroSim *s, const HeroActor *a, int me) {
  int mx = hero_mid_x(a), my = hero_mid_y(a);
  const HeroActor *our_king = &s->actor[HERO_PLAYERS + a->team];
  /* raiders (the barrel man, the team's second knight) go for the king and
   * only fight what's in their way: a front line doesn't hold forever */
  bool raider = a->role == HERO_ROLE_BARREL || (a->role == HERO_ROLE_KNIGHT && me % HERO_TEAM_MAX >= HERO_TEAM_MAX / 2);
  int engage = raider ? 40 : a->role == HERO_ROLE_ARCHER || a->role == HERO_ROLE_DARK ? 180 : a->role == HERO_ROLE_WHITE ? 0 : 130;
  bool defender = a->role == HERO_ROLE_SHIELD || a->role == HERO_ROLE_BUILDER;
  int best = -1, bd = 1 << 30;
  for (int j = 0; j < HERO_PLAYERS; j++) {
    const HeroActor *t = &s->actor[j];
    if (!alive(t) || t->kind != HERO_ACTOR_HERO || t->team == a->team) continue;
    int d = iabs(hero_mid_x(t) - mx) + 2 * iabs(hero_mid_y(t) - my);
    int dk = iabs(hero_mid_x(t) - hero_mid_x(our_king));
    if ((d <= engage || (defender && dk < 220)) && d < bd) { bd = d; best = j; }
  }
  if (best >= 0) return best;
  if (a->role == HERO_ROLE_WHITE) {    /* the most hurt teammate, else the one nearest the enemy */
    const HeroActor *their_king = &s->actor[HERO_PLAYERS + !a->team];
    int hurt = 0;
    for (int j = 0; j < HERO_PLAYERS; j++) {
      const HeroActor *t = &s->actor[j];
      if (j == me || !alive(t) || t->kind != HERO_ACTOR_HERO || t->team != a->team) continue;
      int lack = t->max_health - t->health;
      int front = 4096 - iabs(hero_mid_x(t) - hero_mid_x(their_king));
      int score = lack * 64 + front;
      if (best < 0 || score > hurt) { hurt = score; best = j; }
    }
    if (best >= 0) return best;
  }
  if (defender) return -1;             /* (by our king) */
  return HERO_PLAYERS + !a->team;
}

/* the role's attack at a target dx, dy away (it's in view and alive) */
static uint16_t fight(HeroAi *ai, const HeroSim *s, const HeroActor *a, HeroAiBrain *b, const HeroActor *t, bool foe) {
  int dx = hero_mid_x(t) - hero_mid_x(a), dy = hero_mid_y(t) - hero_mid_y(a);
  int adx = iabs(dx), ady = iabs(dy), dist = adx + ady;
  bool ready = !a->action && !a->cool && !a->climbing;
  int patience = REACT[ai->level] / 2;
  uint16_t keys = 0;
  aim_at(b, dx, dy, &b->aim_x, &b->aim_y);
  switch (a->role) {
  case HERO_ROLE_KNIGHT:
    if (b->hold) {                     /* winding up the lunge: let go when loaded */
      if (--b->hold) keys |= HERO_IN_SPECIAL;
      break;
    }
    if (adx <= 26 && dy > -22 && dy < 18) { if (++b->near > patience && ready) keys |= HERO_IN_ATTACK; }
    else {
      b->near = 0;
      if (ai->level > 0 && adx >= 40 && adx <= 64 && ady < 12 && ready && !a->cool2 && !t->dead && rnd(ai) % 8 == 0)
        b->hold = HERO_CHARGE_STEPS + 2, keys |= HERO_IN_SPECIAL;
    }
    break;
  case HERO_ROLE_BUILDER:
    if (adx <= 20 && ady < 18) { if (++b->near > patience && ready && !a->cool2) keys |= HERO_IN_SPECIAL; }   /* the hammer */
    else b->near = 0;
    break;
  case HERO_ROLE_SHIELD: {
    bool threat = (t->action == HERO_ACT_SLASH || t->action == HERO_ACT_DRAW || t->action == HERO_ACT_CHARGE || t->action == HERO_ACT_CAST) &&
                  ((t->facing_right && dx < 0) || (!t->facing_right && dx > 0));
    if (adx <= 22 && ady < 18 && !a->cool2) { if (++b->near > patience) keys |= HERO_IN_SPECIAL; }   /* the bash (from behind the shield too) */
    else b->near = 0;
    if (threat && dist < 200 && (a->action == HERO_ACT_SHIELD || ready)) keys |= HERO_IN_ATTACK;   /* the shield up */
    break;
  }
  case HERO_ROLE_ARCHER:
    if (a->action == HERO_ACT_DRAW) {  /* drawing: aimed so the arrow drops onto him; let go when full */
      int best = 0, bm = 1 << 20;
      for (int k = 0; k <= 24; k++) {
        int m = iabs(arrow_miss(dx, dy - k * adx / 32, dx, dy));
        if (m < bm) { bm = m; best = k; }
      }
      aim_at(b, dx, dy - best * adx / 32, &b->aim_x, &b->aim_y);
      if (a->action_time < HERO_DRAW_FULL) keys |= HERO_IN_ATTACK;
      break;
    }
    if (dist < 240 && ady < 90 && ready) {
      if (!a->cool2 && dist < 150 && rnd(ai) % 4 == 0) keys |= HERO_IN_SPECIAL;   /* the volley */
      else if (++b->near > patience) keys |= HERO_IN_ATTACK;
    } else b->near = 0;
    break;
  case HERO_ROLE_BARREL:
    if (adx >= 24 && adx <= 100 && ady < 40 && ready && !a->cool2) {
      if (++b->near > patience) {      /* the keg: thrown as hard as lands it by him */
        int best = 120, bm = 1 << 20, ux = sgn(dx) * 181, uy = -181;
        for (int st = 24; st <= 120; st += 8) {
          int m = iabs(keg_land(ux, uy, st, a->vx, dy) - dx);
          if (m < bm) { bm = m; best = st; }
        }
        b->aim_x = (int16_t)(ux * best / 256); b->aim_y = (int16_t)(uy * best / 256);
        keys |= HERO_IN_SPECIAL;
      }
    } else b->near = 0;
    break;
  case HERO_ROLE_WHITE: {
    /* heal the most hurt teammate in reach (himself too) */
    const HeroActor *heal = NULL;
    int lack = 15;
    for (int j = 0; j < HERO_PLAYERS; j++) {
      const HeroActor *u = &s->actor[j];
      if (!alive(u) || u->kind != HERO_ACTOR_HERO || u->team != a->team) continue;
      int ux = hero_mid_x(u) - hero_mid_x(a), uy = hero_mid_y(u) - hero_mid_y(a);
      if (iabs(ux) + iabs(uy) > HERO_MAGE_REACH) continue;
      if (u->max_health - u->health > lack) { lack = u->max_health - u->health; heal = u; }
    }
    if (ready && !a->cool2 && heal) {
      int ux = hero_mid_x(heal) - hero_mid_x(a), uy = hero_mid_y(heal) - hero_mid_y(a);
      b->aim_x = (int16_t)ux; b->aim_y = (int16_t)uy;
      if (!ux && !uy) b->aim_x = (int16_t)(a->facing_right ? 1 : -1);
      keys |= HERO_IN_ATTACK;
    } else if (ready && !foe && dist <= HERO_MAGE_REACH) {   /* his teammate: a ward when foes are near him, a rally */
      bool fighting = false;
      for (int j = 0; j < HERO_PLAYERS; j++) {
        const HeroActor *u = &s->actor[j];
        if (alive(u) && u->kind == HERO_ACTOR_HERO && u->team != a->team && iabs(hero_mid_x(u) - hero_mid_x(t)) < 40) fighting = true;
      }
      b->aim_x = (int16_t)(dx ? dx : 1); b->aim_y = (int16_t)dy;
      if (fighting && !a->pcool[1] && !t->ward) keys |= HERO_IN_POWER2;
      else if (fighting && !a->pcool[2] && !t->rally) keys |= HERO_IN_POWER3;
    }
    break;
  }
  case HERO_ROLE_DARK:
    if (!foe || !ready) break;
    b->aim_x = (int16_t)dx; b->aim_y = (int16_t)dy;   /* (the aim's length: where a power lands) */
    if (dist <= HERO_MAGE_REACH && ++b->near > patience) {
      int crowd = 0;
      for (int j = 0; j < HERO_PLAYERS; j++) {
        const HeroActor *u = &s->actor[j];
        if (alive(u) && u->kind == HERO_ACTOR_HERO && u->team != a->team && iabs(hero_mid_x(u) - hero_mid_x(t)) < 32) crowd++;
      }
      if (crowd >= 2 && !a->pcool[1]) keys |= HERO_IN_POWER2;    /* the ember cloud on a group */
      else if (!a->pcool[0]) keys |= HERO_IN_POWER1;            /* lightning */
      else if (adx < 50 && !a->pcool[2] && !t->hex && t->kind == HERO_ACTOR_HERO) keys |= HERO_IN_POWER3;   /* a hex on one close */
      else if (!a->cool2) keys |= HERO_IN_ATTACK;
    } else if (adx <= 160 && ady < 24 && !a->cool2) {
      if (++b->near > patience) { aim_at(b, dx, dy, &b->aim_x, &b->aim_y); keys |= HERO_IN_ATTACK; }   /* the fireball */
    } else b->near = 0;
    break;
  }
  return keys;
}

/* the piece in the way going `dir` at the body's height, within 64 px: its index, -1 if none */
static int blocker(const HeroSim *s, const HeroActor *a, int dir) {
  int mx = hero_mid_x(a), feet = (a->y >> 8) + 16, best = -1, bd = 64;
  for (int i = 0; i < HERO_PIECES; i++) {
    const HeroPiece *p = &s->piece[i];
    if (!p->kind) continue;
    int pw, ph;
    hero_piece_size(p->kind - 1, &pw, &ph);
    int x0 = p->col * 8, x1 = (p->col + pw) * 8, y0 = p->row * 8, y1 = (p->row + ph) * 8;
    if (y1 <= feet - HERO_BODY_H || y0 >= feet) continue;
    int d = dir > 0 ? x0 - mx : mx - x1;
    if (d < -4 || d > bd) continue;
    bd = d; best = i;
  }
  return best;
}

/* breaking the piece in the way: walk up to it, then the role's blow at it
 * (the knight's slash, the builder's hammer, the barrel man's keg); false
 * if its role can't */
static bool breach(HeroAi *ai, const HeroActor *a, HeroAiBrain *b, const HeroPiece *p, uint16_t *keys) {
  int pw, ph;
  hero_piece_size(p->kind - 1, &pw, &ph);
  int cx = p->col * 8 + pw * 4, cy = p->row * 8 + ph * 4, mx = hero_mid_x(a);
  int dx = cx - mx, dy = cy - hero_mid_y(a), gap = iabs(dx) - pw * 4;
  bool ready = !a->action && !a->cool && a->on_ground;
  switch (a->role) {
  case HERO_ROLE_KNIGHT: case HERO_ROLE_BUILDER:
    if (gap > (a->role == HERO_ROLE_KNIGHT ? 6 : 12)) { *keys = dir_keys(dx); return true; }
    b->aim_x = (int16_t)dx; b->aim_y = (int16_t)dy;
    if (ready) *keys = a->role == HERO_ROLE_KNIGHT ? HERO_IN_ATTACK : (a->cool2 ? 0 : HERO_IN_SPECIAL);
    return true;
  case HERO_ROLE_BARREL: {
    if (gap < 24) { *keys = dir_keys(-dx); return true; }   /* (back off: the burst hurts no friend, but stand clear) */
    int best = 120, bm = 1 << 20, ux = sgn(dx) * 181, uy = -181;
    for (int st = 24; st <= 120; st += 8) {
      int m = iabs(keg_land(ux, uy, st, a->vx, dy) - dx);
      if (m < bm) { bm = m; best = st; }
    }
    b->aim_x = (int16_t)(ux * best / 256); b->aim_y = (int16_t)(uy * best / 256);
    if (ready && !a->cool2) *keys = HERO_IN_SPECIAL;
    return true;
  }
  default:
    (void)ai;
    return false;
  }
}

/* the roles a team of n has by default (the local player's place: the knight; hero_sim.c's) */
static const uint8_t TEAM_ROLES[HERO_TEAM_MAX] = { 2, 3, 1, 4, 0, 5, 6, 2 };

/* dead: the role to come back as (one the team lacks, if it has too many of his) */
static int pick_role(const HeroSim *s, const HeroActor *a, int me) {
  int have[HERO_ROLES] = { 0 }, want[HERO_ROLES] = { 0 }, n = 0;
  for (int j = 0; j < HERO_PLAYERS; j++) {
    const HeroActor *t = &s->actor[j];
    if (t->kind != HERO_ACTOR_HERO || t->team != a->team) continue;
    n++;
    if (j != me) have[t->dead ? t->next_role : t->role]++;
  }
  for (int k = 0; k < n && k < HERO_TEAM_MAX; k++) want[TEAM_ROLES[k]]++;
  int mine = a->next_role;
  if (have[mine] + 1 <= want[mine]) return mine;
  int best = mine, gap = 0;
  for (int r = 0; r < HERO_ROLES; r++)
    if (want[r] - have[r] > gap) { gap = want[r] - have[r]; best = r; }
  return best;
}

/* the wheel, while dead: open it, step to the role, take it (a press each, a step apart) */
static void choose_role(const HeroSim *s, const HeroActor *a, int me, HeroAiBrain *b, HeroInput *o) {
  if (!b->wheel_t) b->want = (uint8_t)pick_role(s, a, me);
  if (b->want == a->next_role && !a->wheel) return;
  if (b->wheel_t < 250) b->wheel_t++;
  if (b->wheel_t & 1) return;          /* (let go between presses) */
  if (!a->wheel) o->buttons = HERO_IN_WHEEL;
  else if (a->wheel_sel != b->want) o->buttons = HERO_IN_RIGHT;
  else o->buttons = HERO_IN_ATTACK;
}

/* the builder's wall: where it goes, out from our king toward the enemy
 * (where a block of his stands, else the first column where one fits on
 * the ground; its row: the ground's); false if nowhere */
static bool wall_place(const HeroSim *s, const HeroWorld *w, const HeroActor *a, HeroAiBrain *b) {
  int me = (int)(a - s->actor), toward = a->team == 0 ? 1 : -1;
  const HeroActor *king = &s->actor[HERO_PLAYERS + a->team];
  int row = (((king->y >> 8) + 16) >> 3) - 2;   /* (a block on the ground by the king) */
  for (int i = 0; i < HERO_PIECES; i++) {
    const HeroPiece *p = &s->piece[i];
    if (p->kind == HERO_PIECE_WALL + 1 && p->owner == me) { b->wall_col = p->col; b->wall_row = (int16_t)row; return true; }
  }
  for (int k = 0; k < 6; k++) {
    int c = ((hero_mid_x(king) + toward * WALL_OUT) >> 3) + toward * k - (toward < 0 ? 1 : 0);
    if (hero_piece_fits(s, w, HERO_PIECE_WALL, c, row)) { b->wall_col = (int16_t)c; b->wall_row = (int16_t)row; return true; }
  }
  return false;
}

/* the builder's walls up (not counting barrels) */
static int walls_of(const HeroSim *s, int me) {
  int n = 0;
  for (int i = 0; i < HERO_PIECES; i++) n += s->piece[i].kind == HERO_PIECE_WALL + 1 && s->piece[i].owner == me;
  return n;
}

static void drive(HeroAi *ai, const HeroSim *s, const HeroWorld *w, int i, HeroAiBrain *b, HeroInput *o) {
  const HeroActor *a = &s->actor[i];
  int mx = hero_mid_x(a);
  /* looking: what to go for, where to stand */
  if (b->think) b->think--;
  if (!b->think) {
    b->think = (uint16_t)(REACT[ai->level] + rnd(ai) % (REACT[ai->level] + 1));
    int t = choose_target(s, a, i);
    b->target = (uint8_t)(t + 1);
    int gx, gfeet;
    const HeroActor *our_king = &s->actor[HERO_PLAYERS + a->team];
    /* hurt (a third left): back to a white mage of ours, unless a foe is on him */
    if (a->health * 3 < a->max_health && a->role != HERO_ROLE_WHITE && (t < 0 || t >= HERO_PLAYERS ||
        iabs(hero_mid_x(&s->actor[t]) - mx) > 30)) {
      int best = -1, bd = 1 << 30;
      for (int j = 0; j < HERO_PLAYERS; j++) {
        const HeroActor *m = &s->actor[j];
        if (j == i || !alive(m) || m->kind != HERO_ACTOR_HERO || m->team != a->team || m->role != HERO_ROLE_WHITE) continue;
        int d = iabs(hero_mid_x(m) - mx);
        if (d < bd) { bd = d; best = j; }
      }
      if (best >= 0) { t = best; b->target = (uint8_t)(t + 1); }
    }
    int toward = a->team == 0 ? 1 : -1;  /* (the enemy's side) */
    if (t < 0 && a->role == HERO_ROLE_BUILDER && walls_of(s, i) < 2 && b->tries < 6 && wall_place(s, w, a, b)) {
      gx = b->wall_col * 8 + 8 - toward * BUILD_BACK;   /* a wall before our king: stand behind its place */
      gfeet = (our_king->y >> 8) + 16;
    } else if (t < 0) {                /* a defender with no one near: by our king, toward the enemy */
      gx = hero_mid_x(our_king) + toward * (36 + i % HERO_TEAM_MAX * 6);
      gfeet = (our_king->y >> 8) + 16;
    } else {
      const HeroActor *tg = &s->actor[t];
      int side = hero_mid_x(tg) >= mx ? 1 : -1;
      int off = keep_off(a->role);
      if (a->role == HERO_ROLE_WHITE && tg->team == a->team) side = toward, off = 30;   /* (behind his teammate) */
      else if (tg->team == a->team) off = 6;   /* (to his white mage) */
      gx = hero_mid_x(tg) - side * off;
      gfeet = (tg->y >> 8) + 16;
      if (tg->climbing || !tg->on_ground) gfeet += 8;
    }
    int goal = node_near(ai, gx, gfeet);
    if (goal != b->goal) { b->goal = (int16_t)goal; b->len = 0; }
    b->goal_x = (int16_t)gx;
    int16_t span = (int16_t)AIM_ERR[ai->level];
    b->err = (int16_t)((int)(rnd(ai) % (uint32_t)(2 * span + 1)) - span);
  }
  uint16_t keys = 0;
  /* moving: along the route, else to the spot */
  bool breaking = false;
  if (!follow(ai, s, w, a, b, &keys) && a->on_ground && !a->climbing) {
    keys = walk_to(ai, a, b->goal_x, melee_role(a->role) ? 6 : 10);
    int p = b->blocked ? blocker(s, a, sgn(b->goal_x - mx)) : -1;
    if (p >= 0) breaking = breach(ai, a, b, &s->piece[p], &keys);
    if (b->stuck > 240 && a->on_ground) {   /* (stuck: a jump somewhere, then think again) */
      keys = (uint16_t)(HERO_IN_JUMP | dir_keys(rnd(ai) & 1 ? 1 : -1));
      b->stuck = 0; b->think = 0; b->len = 0;
    }
  }
  /* the builder at his wall's place: a block on the ground, then one on it */
  const HeroActor *t = b->target ? &s->actor[b->target - 1] : NULL;
  if (!breaking) { b->aim_x = (int16_t)(a->facing_right ? 64 : -64); b->aim_y = 0; }
  if (!breaking && !t && a->role == HERO_ROLE_BUILDER && b->tries < 6 && a->on_ground && !a->action && !a->cool &&
      iabs(mx - b->goal_x) <= 4 && b->doing == IDLE) {
    int n = walls_of(s, i);
    if (n < 2 && b->wall_col >= 0) {   /* aimed at the block's middle: the aim's point is where it goes */
      int row = n == 0 || hero_piece_fits(s, w, HERO_PIECE_WALL, b->wall_col, b->wall_row) ? b->wall_row : b->wall_row - 2;   /* (the ground's first, if it was broken) */
      b->aim_x = (int16_t)(b->wall_col * 8 + 8 - mx); b->aim_y = (int16_t)(row * 8 + 8 - hero_mid_y(a));
      keys &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT);
      if (s->step % 10 == 0) {         /* (a press now and then: if it can't go there, a try spent) */
        if (hero_piece_fits(s, w, HERO_PIECE_WALL, b->wall_col, row)) keys |= HERO_IN_ATTACK; else b->tries++;
      }
    }
  }
  /* fighting */
  if (breaking) {
  } else if (t && alive(t) && (t->team != a->team || a->role == HERO_ROLE_WHITE)) {
    bool foe = t->team != a->team;
    uint16_t f = fight(ai, s, a, b, t, foe);
    /* a press each: let go a step between (the button is read on its press) */
    uint16_t presses = HERO_IN_SPECIAL | HERO_IN_POWER1 | HERO_IN_POWER2 | HERO_IN_POWER3;
    if (a->role == HERO_ROLE_KNIGHT && b->hold) presses &= (uint16_t)~HERO_IN_SPECIAL;
    if (a->role == HERO_ROLE_WHITE || a->role == HERO_ROLE_DARK || a->role == HERO_ROLE_ARCHER) presses |= HERO_IN_ATTACK;
    if (a->role == HERO_ROLE_ARCHER && a->action == HERO_ACT_DRAW) presses &= (uint16_t)~HERO_IN_ATTACK;
    f &= (uint16_t)~(b->prev & presses);
    keys |= f;
    if (f & (HERO_IN_ATTACK | HERO_IN_SPECIAL)) {
      int dx = hero_mid_x(t) - mx;
      bool stand = a->role == HERO_ROLE_ARCHER || a->role == HERO_ROLE_WHITE || a->role == HERO_ROLE_DARK || a->role == HERO_ROLE_BARREL;
      if (stand && b->doing <= READY) keys &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT);
      (void)dx;
    }
    if (a->action == HERO_ACT_DRAW || a->action == HERO_ACT_SHIELD) keys &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT);   /* (aimed, standing) */
  } else b->near = 0;
  o->buttons = (uint16_t)(keys | HERO_IN_AIM);
  o->aim_x = b->aim_x; o->aim_y = b->aim_y;
}

void hero_ai_step(HeroAi *ai, const HeroSim *s, const HeroWorld *w, HeroInput *in) {
  if (s->step % CHECK_EVERY == 0) watch_map(ai, s, w);
  for (int i = 0; i < HERO_PLAYERS; i++) {
    const HeroActor *a = &s->actor[i];
    if (a->kind != HERO_ACTOR_HERO || a->human) continue;
    HeroAiBrain *b = &ai->brain[i];
    HeroInput *o = &in[i];
    memset(o, 0, sizeof *o);
    if (a->dead || s->winner) {
      b->len = 0; b->doing = IDLE; b->target = 0; b->think = 0; b->hold = 0; b->at = -1; b->tries = 0;
      if (a->dead && !s->winner) choose_role(s, a, i, b, o);
      b->prev = o->buttons;
      continue;
    }
    b->wheel_t = 0;
    drive(ai, s, w, i, b, o);
    b->prev = o->buttons;
  }
}
