/*
 * Hero mode's simulation (hero_sim.h). Phase 3 (docs/MODES.md, "Build
 * plan"): the match's set-up (the map, both tents and kings, the teams at
 * their tents), movement (running, jumping, slopes, walls, planks,
 * ladders), and phase 4's combat and rules (the slash, damage, death and
 * respawn, the kings, winning).
 */
#include <stdint.h>
#include <string.h>
#include "hero_sim.h"

/* ---- the map ---- */

/* Level 2's tiles (the base level): its flat ground at the right end (row 44
 * down, columns 236-255) repeats every 6 columns from column 240; just left
 * of it, a slope (columns 232-237: a 1:4 ramp, then 45 degrees) rises from
 * lower ground (row 47, its surface tiles repeating every 4 columns from
 * 226) by 3 tiles; its tent (background tiles, the flag over the pole in
 * front) is columns 247-251, rows 36-43. Ladders and planks are the
 * level's own tiles (the open-air ladder at column 170, the walkway at row
 * 43 there). */
enum {
  GROUND_ROW = HERO_GROUND_ROW, VALLEY_ROW = HERO_VALLEY_ROW,
  PERIOD_COL = 240, PERIOD = 6,        /* the high ground's columns */
  LOW_COL = 226, LOW_PERIOD = 4,       /* the low ground's surface */
  RAMP_COL = 232, RAMP_W = 6,          /* the slope up, low to high */
  TENT_COL = 247, TENT_W = 5, TENT_ROW = 36, TENT_H = 8,
  LEFT_TENT_COL = 4,                   /* the left team's tent: columns 4-8, mirrored */
  TENT_TO_KING = 18,                   /* the king stands 18 px out from the tent's middle (his x; as on level 2) */
  /* hero mode's map (columns; the left half mirrors the right) */
  RAMP_AT = 154,                       /* the slope up out of the valley (RAMP_AT % 6 == RAMP_COL % 6: the ground lines up) */
  VALLEY_FROM = HERO_MAP_W - RAMP_AT - RAMP_W,   /* the slope down into the valley (the other mirrored), then the valley */
  WALK_ROW = HERO_WALK_ROW, WALK_FROM = 112, WALK_TO = 143,   /* the walkway over the valley */
  LADDER_A = 114, LADDER_B = 140,      /* its ladders (left columns) down to the valley */
  PLANK_ROW = HERO_PLANK_ROW, PLANK_FROM = 208, PLANK_TO = 215,   /* a plank to jump on (and its mirror) */
};

/* the level's ladder and plank tiles (tile words: palette 2 / priority) */
enum {
  T_LADDER_TIP = 0x0B52,               /* + 1: the right column; the handles above the floor (attr $1808) */
  T_LADDER_HOLE = 0x0B58,              /* the floor with the ladder's hole ($1841 / $1881) */
  T_LADDER = 0x0B54,                   /* the open-air shaft ($1840 / $1880) */
  T_LADDER_FOOT = 0x0B5A,              /* its bottom, over a floor */
  T_PLANK = 0x0920, T_PLANK_END = 0x091F,   /* planks ($0001), the left end */
};

static void put(HeroSim *s, int c, int r, uint16_t t) {
  if (c >= 0 && c < HERO_MAP_W && r >= 0 && r < HERO_MAP_H) s->map[r][c] = t;
}

static void ladder(HeroSim *s, int c, int top_row, int floor_row) {
  for (int k = 0; k < 2; k++) {
    put(s, c + k, top_row - 1, (uint16_t)(T_LADDER_TIP + k));
    put(s, c + k, top_row, (uint16_t)(T_LADDER_HOLE + k));
    for (int r = top_row + 1; r < floor_row - 1; r++) put(s, c + k, r, (uint16_t)(T_LADDER + k));
    put(s, c + k, floor_row - 1, (uint16_t)(T_LADDER_FOOT + k));
  }
}

static void planks(HeroSim *s, int row, int from, int to) {
  for (int c = from; c <= to; c++) put(s, c, row, T_PLANK);
  put(s, from, row, T_PLANK_END);
  put(s, to, row, T_PLANK_END ^ 0x4000);
}

bool hero_map_build(HeroSim *s, const uint16_t *lm) {
  memset(s->map, 0, sizeof s->map);
  if (!lm[GROUND_ROW * HERO_MAP_W + PERIOD_COL] || !lm[(GROUND_ROW + 1) * HERO_MAP_W + RAMP_COL + RAMP_W - 2]) return false;
#define LM(r, c) lm[(r) * HERO_MAP_W + (c)]
  for (int c = 0; c < HERO_MAP_W; c++) {
    for (int r = VALLEY_ROW + 1; r < HERO_MAP_H; r++) s->map[r][c] = LM(r, PERIOD_COL + c % PERIOD);   /* (the same below row 47) */
    if (c >= VALLEY_FROM + RAMP_W && c < RAMP_AT) {
      s->map[VALLEY_ROW][c] = LM(VALLEY_ROW, LOW_COL + c % LOW_PERIOD);
    } else if (c >= RAMP_AT && c < RAMP_AT + RAMP_W) {
      for (int r = GROUND_ROW; r <= VALLEY_ROW; r++) s->map[r][c] = LM(r, RAMP_COL + c - RAMP_AT);
    } else if (c >= VALLEY_FROM && c < VALLEY_FROM + RAMP_W) {
      for (int r = GROUND_ROW; r <= VALLEY_ROW; r++) {   /* the slope down: the other one mirrored */
        uint16_t t = LM(r, RAMP_COL + (HERO_MAP_W - 1 - c) - RAMP_AT);
        s->map[r][c] = t ? (uint16_t)(t ^ 0x4000) : 0;
      }
    } else {
      for (int r = GROUND_ROW; r <= VALLEY_ROW; r++) s->map[r][c] = LM(r, PERIOD_COL + c % PERIOD);
    }
  }
  for (int r = TENT_ROW; r < TENT_ROW + TENT_H; r++)
    for (int k = 0; k < TENT_W; k++) {
      uint16_t t = LM(r, TENT_COL + k);
      if (!t) continue;
      s->map[r][LEFT_TENT_COL + TENT_W - 1 - k] = (uint16_t)(t ^ 0x4000);   /* mirrored: flip each tile too */
      if (((t >> 10) & 7) == HERO_TENT_PAL) t = (uint16_t)((t & ~0x1C00) | HERO_TENT_RED_PAL << 10);   /* the right team's: red */
      s->map[r][TENT_COL + k] = t;
    }
#undef LM
  planks(s, WALK_ROW, WALK_FROM, WALK_TO);
  ladder(s, LADDER_A, WALK_ROW, VALLEY_ROW);
  ladder(s, LADDER_B, WALK_ROW, VALLEY_ROW);
  planks(s, PLANK_ROW, PLANK_FROM, PLANK_TO);
  planks(s, PLANK_ROW, HERO_MAP_W - 1 - PLANK_TO, HERO_MAP_W - 1 - PLANK_FROM);
  s->tent_x[0] = LEFT_TENT_COL * 8 + TENT_W * 4;
  s->tent_x[1] = TENT_COL * 8 + TENT_W * 4;
  s->ground_y = GROUND_ROW * 8;
  return true;
}

/* ---- set-up ---- */

/* the roles the AI's places start with, in order (the local player: the knight) */
static const uint8_t AI_ROLES[HERO_TEAM_MAX] = { 2, 3, 1, 4, 0, 5, 6, 2 };

/* health by role (barrel man, builder, knight, archer, shield man, white
 * mage, dark mage) and the kings': about 10 slashes (to tune) */
static const int16_t ROLE_HEALTH[HERO_ROLES] = { 80, 80, 100, 60, 140, 60, 60 };
enum { KING_HEALTH = 200 };

/* a hero at his tent, as at the start or respawning: place k of his team */
static void place_at_tent(HeroSim *s, HeroActor *a, int k) {
  int inward = a->team == 0 ? 1 : -1;  /* toward the middle of the map */
  a->facing_right = inward > 0;
  a->x = (s->tent_x[a->team] - 8 + inward * (24 + k * 14)) * HERO_FIX;
  a->y = (s->ground_y - 16) * HERO_FIX;
  a->vx = a->vy = 0;
  a->on_ground = 1;
  a->climbing = a->jumping = 0;
  a->coyote = a->jump_buf = a->drop_timer = 0;
  a->drop_row = -1;
  a->health = a->max_health;
  a->aim_x = (int16_t)(inward * 256);
  a->aim_y = 0;
  a->action = a->action_time = a->cool = a->hurt = 0;
  a->dead = 0;
  a->dead_time = 0;
  a->calm = 0;
  a->hit_mask = 0;
  a->barrels = HERO_BARRELS;
  a->spell = 0;
  memset(a->pcool, 0, sizeof a->pcool);
  a->ward = a->rally = a->hex = 0;
}

static uint32_t rnd(HeroSim *s) {
  uint32_t x = s->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return s->rng = x;
}

void hero_sim_start(HeroSim *s, const HeroWorld *w, const HeroSettings *set) {
  (void)w;
  s->step = 0;
  s->rng = set->seed | 1;
  memset(s->actor, 0, sizeof s->actor);
  memset(s->shot, 0, sizeof s->shot);
  memset(s->piece, 0, sizeof s->piece);
  s->piece_seq = 0;
  s->pad3 = 0;
  memset(s->fire, 0, sizeof s->fire);
  int size = set->team_size < 1 ? 1 : set->team_size > HERO_TEAM_MAX ? HERO_TEAM_MAX : set->team_size;
  int mine = set->player_team & 1;
  int32_t foot = (s->ground_y - 16) * HERO_FIX;
  s->winner = 0;
  s->over_steps = 0;
  s->events = 0;
  memset(s->event, 0, sizeof s->event);
  s->pad = 0;
  s->ai = set->ai ? 1 : 0;
  /* players 0-7: the local player's team; 8-15: the other team */
  for (int side = 0; side < 2; side++)
    for (int k = 0; k < size; k++) {
      HeroActor *a = &s->actor[side * HERO_TEAM_MAX + k];
      int team = side == 0 ? mine : !mine;
      a->kind = HERO_ACTOR_HERO;
      a->team = (uint8_t)team;
      a->role = side == 0 && k == 0 ? HERO_ROLE_KNIGHT : AI_ROLES[k];
      a->human = (side == 0 && k == 0) || (set->humans >> (side * HERO_TEAM_MAX + k) & 1);
      a->max_health = ROLE_HEALTH[a->role];
      a->next_role = a->role;
      place_at_tent(s, a, k);
      a->anim_time = (uint16_t)(rnd(s) & 31);   /* (not all in step) */
    }
  for (int team = 0; team < 2; team++) {
    HeroActor *k = &s->actor[HERO_PLAYERS + team];
    k->kind = HERO_ACTOR_KING;
    k->team = (uint8_t)team;
    k->facing_right = team == 0;
    k->x = (team == 1 ? s->tent_x[1] + TENT_TO_KING : s->tent_x[0] - TENT_TO_KING - 16) * HERO_FIX;
    k->y = foot;
    k->on_ground = 1;
    k->health = k->max_health = KING_HEALTH;
    k->aim_x = (int16_t)(team == 0 ? 256 : -256);
    k->drop_row = -1;
  }
}

/* ---- the tiles as the body sees them ----
 * Attribute bits (docs/PATHFINDING.md): $0105 ground to stand on ($0100
 * deadly, phase 4), $0002 wall, $0004 slope (bits 3-5 its profile), $0040 /
 * $0080 ladder (left / right column; with $0001, the floor with its hole).
 * A tile that is ground but not wall is a plank: it can be jumped through
 * from below, and dropped through where there's air under it (the
 * ground's grass is $0001 too, over walls). */
enum { A_GROUND = 0x0105, A_WALL = 0x0002, A_SLOPE = 0x0004, A_LADDER = 0x00C0 };

static uint16_t tile_at(const HeroSim *s, int px, int py) {
  if (px < 0 || px >= HERO_MAP_W * 8 || py < 0 || py >= HERO_MAP_H * 8) return 0;
  return s->map[py >> 3][px >> 3];
}
static uint16_t attr_at(const HeroSim *s, const HeroWorld *w, int px, int py) {
  if (px < 0 || px >= HERO_MAP_W * 8) return A_WALL;   /* (the map's sides) */
  if (py < 0) return 0;
  if (py >= HERO_MAP_H * 8) return A_GROUND | A_WALL;  /* (the bottom: phase 4 makes it deadly) */
  return w->attr[tile_at(s, px, py) & 0x3FF];
}

/* the surface of the tile at row `r` under pixel column px, or -1 if it's
 * not ground: its top, or on a slope the profile's height there (the
 * original reads the tables from the tile's 4th pixel: 0E:AC49) */
static int surface(const HeroSim *s, const HeroWorld *w, int px, int r) {
  if (r < 0) return -1;
  if (r >= HERO_MAP_H) return HERO_MAP_H * 8;
  uint16_t a = attr_at(s, w, px, r * 8);
  if (!(a & (A_GROUND | A_WALL | A_SLOPE))) return -1;
  if (!(a & A_SLOPE)) return r * 8;
  uint16_t t = tile_at(s, px, r * 8);
  int h = w->slope[(t & 0x4000) ? 1 : 0][((a >> 3) & 7) * 8 + ((px + 4) & 7)] & 7;
  return r * 8 + h;
}
static bool is_plank(uint16_t a) { return (a & A_GROUND) && !(a & (A_WALL | A_SLOPE)); }

/* the body: 8 px wide around x + 8, from the feet (y + 16) up 20 px */
enum { BODY_HALF = 4, BODY_H = 20, FOOT = 16 };

static bool wall_in(const HeroSim *s, const HeroWorld *w, int px, int top, int bottom) {
  for (int py = top; py <= bottom; py += 4) if (attr_at(s, w, px, py) & A_WALL) return true;
  return (attr_at(s, w, px, bottom) & A_WALL) != 0;
}

/* a teammate kneeling behind his shield is a step to stand on: his back's
 * top (px) under pixel column px, or -1 */
enum { KNEEL_H = 13, KNEEL_HALF = 7 };
static bool kneeling(const HeroActor *t) {
  return t->kind == HERO_ACTOR_HERO && !t->dead && t->action == HERO_ACT_SHIELD && t->on_ground;
}
static int kneel_top(const HeroSim *s, const HeroActor *a, int px, int from, int to) {
  int best = -1;
  for (int j = 0; j < HERO_PLAYERS; j++) {
    const HeroActor *t = &s->actor[j];
    if (t == a || t->team != a->team || !kneeling(t)) continue;
    int mx = (t->x >> 8) + 8, top = (t->y >> 8) + FOOT - KNEEL_H;
    if (px < mx - KNEEL_HALF || px > mx + KNEEL_HALF || top < from || top > to) continue;
    if (best < 0 || top < best) best = top;
  }
  return best;
}

/* a ladder's left column at this pixel, or -1 */
static int ladder_col(const HeroSim *s, const HeroWorld *w, int px, int py) {
  uint16_t a = attr_at(s, w, px, py);
  if (a & 0x0040) return px >> 3;
  if (a & 0x0080) return (px >> 3) - 1;
  return -1;
}

/* a ladder within 6 px of the body's middle at this height: its left
 * column, or -1 (the middle first) */
enum { GRAB = 6 };
static int ladder_near(const HeroSim *s, const HeroWorld *w, int cx, int py) {
  int lc = ladder_col(s, w, cx, py);
  if (lc < 0) lc = ladder_col(s, w, cx - GRAB, py);
  if (lc < 0) lc = ladder_col(s, w, cx + GRAB, py);
  return lc;
}

/* ---- movement ---- */

enum {
  RUN = 320,                           /* 1.25 px a step: 75 px a second (the original walks 17) */
  ACCEL = 64, DECEL = 96,              /* on the ground, per step (full speed in 5 steps) */
  AIR_ACCEL = 40,                      /* about 60% */
  GRAVITY = 90,                        /* 0.35 px a step, each step */
  JUMP = 1300,                         /* about 37 px high held, 16 px tapped */
  JUMP_CUT = 400,                      /* letting go while rising: at most 1.6 px a step up */
  LADDER_JUMP = 900,
  FALL_MAX = 6 * HERO_FIX,
  CLIMB = 2 * HERO_FIX,                /* 2 px a step on a ladder */
  COYOTE = 6, JUMP_BUFFER = 6, DROP_STEPS = 10,
  STEP_UP = 6,                         /* px: what the feet follow on the ground (slopes, seams) */
  WALK_PX = 7, CLIMB_PX = 6,           /* px per animation frame */
};

static void land(HeroActor *a, int surf) {
  a->y = (surf - FOOT) * HERO_FIX;
  a->vy = 0;
  a->on_ground = 1;
  a->jumping = 0;
}

/* start climbing the ladder whose left column is `lc` */
static void grab(HeroActor *a, int lc) {
  a->climbing = 1;
  a->on_ground = 0;
  a->jumping = 0;
  a->vx = a->vy = 0;
  a->x = (lc * 8) * HERO_FIX;          /* the body's middle on the ladder's middle */
}

static void climb_step(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in, uint16_t press) {
  int cx = (a->x >> 8) + 8, feet = (a->y >> 8) + FOOT;
  int dy = (in & HERO_IN_DOWN ? 1 : 0) - (in & HERO_IN_UP ? 1 : 0);
  int dir = (in & HERO_IN_RIGHT ? 1 : 0) - (in & HERO_IN_LEFT ? 1 : 0);
  if ((press & HERO_IN_JUMP) && !(in & HERO_IN_UP)) {   /* jump off (W sends up and jump: that climbs) */
    a->climbing = 0;
    a->vy = dy > 0 ? 0 : -LADDER_JUMP;
    a->jumping = dy <= 0;
    a->vx = dir * RUN / 2;
    if (dir) a->facing_right = dir > 0;
    return;
  }
  if (!dy && dir) {                    /* step off sideways */
    a->climbing = 0;
    a->vx = dir * RUN / 3;
    a->facing_right = dir > 0;
    return;
  }
  if (!dy) return;
  int ny = (a->y >> 8) + dy * (CLIMB >> 8), nfeet = ny + FOOT;
  if (dy < 0) {
    /* up: until the feet are above the ladder; then onto the floor with the hole */
    if (ladder_col(s, w, cx, nfeet - 1) < 0) {
      int r = (nfeet - 1) >> 3;
      for (int rr = r; rr <= r + 1; rr++) {
        int surf = surface(s, w, cx, rr);
        if (surf >= 0 && surf >= nfeet - 8 && surf <= feet) { a->climbing = 0; land(a, surf); return; }
      }
      a->climbing = 0;                 /* (the ladder ends in the air: let go) */
      return;
    }
    if (wall_in(s, w, cx, ny + FOOT - BODY_H, ny + FOOT - BODY_H)) return;
  } else {
    /* down: until the feet reach a floor that isn't the ladder's */
    int r = nfeet >> 3;
    uint16_t a2 = attr_at(s, w, cx, nfeet);
    if ((a2 & (A_GROUND | A_WALL)) && !(a2 & A_LADDER) && nfeet >= r * 8) { a->climbing = 0; land(a, surface(s, w, cx, r)); return; }
    if (ladder_col(s, w, cx, nfeet) < 0 && ladder_col(s, w, cx, nfeet - 8) < 0) { a->climbing = 0; return; }
  }
  a->y = ny * HERO_FIX;
  a->anim_time = (uint16_t)(a->anim_time + 2);
  if (a->anim_time >= CLIMB_PX) { a->anim_time = 0; a->anim_frame++; }
}

/* `in` the buttons held, `press` those new this step; a lunge (combat,
 * below) carries the body at its own speed, no gravity */
static void move_actor(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in, uint16_t press) {
  bool lunge = a->action == HERO_ACT_LUNGE;
  if (press & HERO_IN_JUMP) a->jump_buf = JUMP_BUFFER;
  else if (a->jump_buf) a->jump_buf--;
  if (a->drop_timer && !--a->drop_timer) a->drop_row = -1;
  int cx = (a->x >> 8) + 8, feet = (a->y >> 8) + FOOT;

  /* ladders: up where there's one at the body, down where there's one under the feet */
  if (!a->climbing) {
    int lc = -1;
    if (in & HERO_IN_UP) {
      lc = ladder_near(s, w, cx, feet - 4);
      if (lc < 0) lc = ladder_near(s, w, cx, feet - 12);
      if (lc >= 0 && ladder_near(s, w, cx, feet - 1) < 0 && a->on_ground) lc = -1;   /* (standing on top of it) */
    }
    if (lc < 0 && (in & HERO_IN_DOWN) && a->on_ground) lc = ladder_near(s, w, cx, feet);
    if (lc >= 0 && !(a->jumping && a->vy < -JUMP_CUT && !(in & HERO_IN_UP))) { grab(a, lc); a->jump_buf = 0; }
  }
  if (a->climbing) { climb_step(s, w, a, in, press); return; }

  /* running */
  bool dash = lunge || a->action == HERO_ACT_BASH;   /* (at their own speed) */
  int dir = dash ? 0 : (in & HERO_IN_RIGHT ? 1 : 0) - (in & HERO_IN_LEFT ? 1 : 0);
  int acc = a->on_ground ? ACCEL : AIR_ACCEL;
  if (dash) {
  } else if (dir) {
    a->facing_right = dir > 0;
    if (a->vx * dir < 0) acc += a->on_ground ? DECEL : 0;   /* turning */
    a->vx += dir * acc;
    if (a->vx > RUN) a->vx = RUN;
    if (a->vx < -RUN) a->vx = -RUN;
  } else if (a->on_ground) {
    if (a->vx > 0) a->vx = a->vx > DECEL ? a->vx - DECEL : 0;
    else if (a->vx < 0) a->vx = -a->vx > DECEL ? a->vx + DECEL : 0;
  }

  /* jumping: from the ground, just after leaving it, or pressed just before landing;
   * down + jump on a plank drops through it (or the drop on its own: a stick pushed down) */
  uint16_t under = attr_at(s, w, cx, feet);
  uint16_t below = attr_at(s, w, cx, (feet | 7) + 1);   /* (ground's grass is $0001 too, with walls under it) */
  bool plank = a->on_ground && is_plank(under) && !(under & A_LADDER) && !(below & (A_GROUND | A_WALL | A_SLOPE));
  if ((press & HERO_IN_DROP) && plank && !lunge) {
    a->on_ground = 0;
    a->drop_row = (int16_t)(feet >> 3);
    a->drop_timer = DROP_STEPS;
    a->vy = GRAVITY;
    a->jump_buf = 0;
  } else if (a->jump_buf && (a->on_ground || a->coyote)) {
    if ((in & HERO_IN_DOWN) && plank) {
      a->on_ground = 0;
      a->drop_row = (int16_t)(feet >> 3);
      a->drop_timer = DROP_STEPS;
      a->vy = GRAVITY;
    } else {
      a->vy = -JUMP;
      a->jumping = 1;
      a->on_ground = 0;
    }
    a->jump_buf = 0;
    a->coyote = 0;
  }

  /* across: walls stop the body (not the ground it walks on: the lowest pixels are the slope's) */
  if (a->vx) {
    int nx = a->x + a->vx;
    int lead = (nx >> 8) + 8 + (a->vx > 0 ? BODY_HALF : -BODY_HALF - 1);
    int top = feet - BODY_H, bottom = feet - 1 - (a->on_ground ? STEP_UP : 0);
    if (wall_in(s, w, lead, top, bottom)) { a->vx = 0; nx = a->x; }
    int32_t xmax = (HERO_MAP_W * 8 - 16) * HERO_FIX;
    a->x = nx < 0 ? 0 : nx > xmax ? xmax : nx;
    cx = (a->x >> 8) + 8;
  }

  /* down and up */
  if (a->on_ground) {
    /* follow the ground: slopes, seams; else walk off the edge */
    int best = -1;
    for (int r = (feet - STEP_UP) >> 3; r <= (feet + STEP_UP) >> 3 && best < 0; r++) {
      int surf = surface(s, w, cx, r);
      if (surf >= feet - STEP_UP && surf <= feet + STEP_UP) best = surf;
    }
    int kt = kneel_top(s, a, cx, feet - STEP_UP, feet + STEP_UP);
    if (kt >= 0 && (best < 0 || kt < best)) best = kt;
    if (best >= 0) { land(a, best); a->coyote = COYOTE; }
    else { a->on_ground = 0; a->vy = 0; }
  }
  if (!a->on_ground) {
    if (a->coyote) a->coyote--;
    if (a->jumping && a->vy < 0 && !(in & (HERO_IN_JUMP | HERO_IN_UP)) && a->vy < -JUMP_CUT) a->vy = -JUMP_CUT;
    if (!lunge) a->vy += GRAVITY;
    if (a->vy > FALL_MAX) a->vy = FALL_MAX;
    int32_t ny = a->y + a->vy;
    int nfeet = (ny >> 8) + FOOT;
    if (a->vy < 0) {
      /* the head: walls stop it (planks don't) */
      int head = nfeet - BODY_H;
      if (wall_in(s, w, cx - BODY_HALF, head, head) || wall_in(s, w, cx + BODY_HALF - 1, head, head)) {
        ny = (((head >> 3) + 1) * 8 + BODY_H - FOOT) * HERO_FIX;
        a->vy = 0;
      }
    } else {
      a->jumping = 0;
      /* landing: the first surface the feet reach this step, coming from above */
      for (int r = feet >> 3; r <= nfeet >> 3; r++) {
        if (r == a->drop_row) continue;
        int surf = surface(s, w, cx, r);
        if (surf >= 0 && surf >= feet && surf <= nfeet) {
          uint16_t at = attr_at(s, w, cx, r * 8);
          if (is_plank(at) && feet > surf) continue;
          land(a, surf);
          a->coyote = COYOTE;
          ny = a->y;
          break;
        }
      }
      if (!a->on_ground) {             /* (or a teammate's back) */
        int kt = kneel_top(s, a, cx, feet, nfeet);
        if (kt >= 0) { land(a, kt); a->coyote = COYOTE; ny = a->y; }
      }
    }
    a->y = ny;
  }

  /* the walk cycle while running on the ground (faster when faster); standing: its first frame */
  if (a->on_ground && a->vx) {
    a->anim_time = (uint16_t)(a->anim_time + ((a->vx < 0 ? -a->vx : a->vx) >> 4));
    if (a->anim_time >= WALK_PX * 16) { a->anim_time = 0; a->anim_frame = (uint16_t)((a->anim_frame + 1) % 6); }
  } else if (a->on_ground) {
    a->anim_frame = 0;
  }
}

/* ---- combat and rules ----
 * The slash: an 18-step swing (the role's fighting animation, 6 steps a
 * frame) that hits from its 6th to its 10th step everything of the other
 * team within 24 px of the body's middle (plus their half width) in a 90
 * degree arc along the aim, each once; running is half as fast meanwhile. A hit takes health, throws the one hit back along the
 * aim (12 steps without control) and plays the clash; at 0 he dies (the
 * death cry), lies there, and comes back at his tent 5 s later. The kings
 * stand at their tents, swing at enemies next to them, and heal when no one
 * has hit them for 5 s; a king's death ends the match. */
enum {
  SLASH_STEPS = 18, SLASH_HIT = 6, SLASH_HIT_END = 10, SLASH_COOL = 4,
  SLASH_REACH = 24 + 6, SLASH_DAMAGE = 20,
  KNOCK = 2 * HERO_FIX, KNOCK_UP = 300, HURT_STEPS = 12,
  KING_REACH = 28, KING_COOL = 40, KING_DAMAGE = 15,   /* (he reaches as far as a knight) */
  KING_CALM = 5 * HERO_STEP_RATE, KING_HEAL_EVERY = 20,
  A_DEADLY = 0x0100,
};

static uint32_t isqrt(uint32_t v) {
  uint32_t r = 0, b = 1u << 30;
  while (b > v) b >>= 2;
  while (b) {
    if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
    b >>= 2;
  }
  return r;
}

static void event_at(HeroSim *s, uint8_t sound, uint8_t fx, int x, int y) {
  if (s->events >= HERO_EVENTS) return;
  HeroEvent *e = &s->event[s->events++];
  e->sound = sound;
  e->fx = fx;
  e->x = (int16_t)x;
  e->y = (int16_t)y;
}
static void event(HeroSim *s, uint8_t sound, const HeroActor *at) { event_at(s, sound, HERO_FX_NONE, hero_mid_x(at), hero_mid_y(at)); }

static bool alive(const HeroActor *a) { return a->kind != HERO_ACTOR_NONE && !a->dead; }

static void kill(HeroSim *s, HeroActor *a) {
  a->dead = 1;
  a->dead_time = 0;
  a->health = 0;
  a->action = 0;
  a->hurt = 0;
  a->climbing = 0;
  a->vx = 0;
  a->ward = a->rally = a->hex = 0;
  event(s, HERO_SOUND_DEATH, a);
  if (a->kind == HERO_ACTOR_KING && !s->winner) s->winner = (uint8_t)(2 - a->team);   /* the other team + 1 */
}

static void damage(HeroSim *s, HeroActor *t, int amount, int dir) {
  if (t->ward) amount = (amount + 1) / 2;   /* (the white mage's ward) */
  t->health = (int16_t)(t->health - amount);
  t->calm = 0;
  event(s, HERO_SOUND_CLASH, t);
  if (t->health <= 0) { kill(s, t); return; }
  if (t->kind == HERO_ACTOR_KING) return;   /* (he stands his ground) */
  t->hurt = HURT_STEPS;
  t->action = 0;
  t->climbing = 0;
  t->vx = dir * KNOCK;
  if (t->on_ground) { t->vy = -KNOCK_UP; t->on_ground = 0; }
}

/* ---- the shield man ----
 * Holding the button he kneels behind his shield, turned to the aimed side
 * (his action animation, 00:9243, played back to front: the shield comes
 * round to face out); after 4 steps it blocks every arrow and blow from
 * that side (the clash plays; a lunge stopped there bounces back). He
 * can't walk or jump meanwhile, and teammates can stand on his back. His
 * secondary, the bash: 8 steps forward at 3 px a step, the shield out,
 * throwing the other team in front of him back (4 px a step) and stunning
 * them for 40 steps (5 damage), every 2 s. */
enum {
  SHIELD_COOL = 6,
  BASH_STEPS = 8, BASH_SPEED = 3 * HERO_FIX, BASH_REACH = 18, BASH_DAMAGE = 5,
  BASH_KNOCK = 4 * HERO_FIX, BASH_STUN = 40, BASH_COOL = 2 * HERO_STEP_RATE,
};

/* is `t`'s shield up toward a blow from map column from_x? */
static bool shielded(const HeroActor *t, int from_x) {
  if (t->kind != HERO_ACTOR_HERO || t->dead || t->action != HERO_ACT_SHIELD || t->action_time < HERO_SHIELD_UP) return false;
  int side = from_x - hero_mid_x(t);
  return t->facing_right ? side > 0 : side < 0;
}

/* a blow from `a` (a slash, a lunge, a bash): blocked by a shield turned to
 * it, else damage; true if it landed */
static bool strike(HeroSim *s, HeroActor *a, HeroActor *t, int amount, int dir) {
  if (shielded(t, hero_mid_x(a))) {
    event(s, HERO_SOUND_CLASH, t);
    t->calm = 0;
    return false;
  }
  damage(s, t, a->rally ? amount * 3 / 2 : amount, dir);   /* (rallied: half as much again) */
  return true;
}

static void start_bash(HeroActor *a) {
  int dir = a->aim_x > 0 ? 1 : a->aim_x < 0 ? -1 : (a->facing_right ? 1 : -1);
  a->facing_right = dir > 0;
  a->action = HERO_ACT_BASH;
  a->action_time = 0;
  a->hit_mask = 0;
  a->vx = dir * BASH_SPEED;
}

static void bash_hits(HeroSim *s, HeroActor *a) {
  int dir = a->facing_right ? 1 : -1;
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == a->team || (a->hit_mask >> j & 1)) continue;
    int dx = (hero_mid_x(t) - hero_mid_x(a)) * dir, dy = hero_mid_y(t) - hero_mid_y(a);
    if (dx < -4 || dx > BASH_REACH || dy < -16 || dy > 16) continue;
    a->hit_mask |= 1u << j;
    if (!strike(s, a, t, BASH_DAMAGE, dir) || t->dead || t->kind == HERO_ACTOR_KING) continue;
    t->vx = dir * BASH_KNOCK;
    t->hurt = BASH_STUN;
  }
}

/* the slash's hit: everything of the other team in the arc */
static void slash_hits(HeroSim *s, HeroActor *a) {
  bool king = a->kind == HERO_ACTOR_KING;
  int reach = king ? KING_REACH + 4 : SLASH_REACH;
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (t == a || !alive(t) || t->team == a->team || (a->hit_mask >> j & 1)) continue;
    int dx = hero_mid_x(t) - hero_mid_x(a), dy = hero_mid_y(t) - hero_mid_y(a);
    int32_t d2 = dx * dx + dy * dy;
    if (d2 > reach * reach) continue;
    int32_t dot = dx * a->aim_x + dy * a->aim_y;          /* |d| |aim| cos */
    if (d2 > 8 * 8 && (dot <= 0 || (int64_t)dot * dot * 2 < (int64_t)d2 * 256 * 256)) continue;   /* outside 45 degrees each side */
    a->hit_mask |= 1u << j;
    int dir = a->aim_x > 0 ? 1 : a->aim_x < 0 ? -1 : (dx >= 0 ? 1 : -1);
    strike(s, a, t, king ? KING_DAMAGE : SLASH_DAMAGE, dir);
  }
}

static void start_slash(HeroActor *a) {
  a->action = HERO_ACT_SLASH;
  a->action_time = 0;
  a->hit_mask = 0;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

/* ---- arrows ----
 * The archer holds the button to draw (his drawing animation, 00:9263) and
 * lets go to shoot along the aim: from the least draw (8 steps) to a full
 * one (40) the arrow flies at 3 to 7 px a step and does 8 to 20 damage. It
 * falls 0.15 px a step faster each step, hits the first of the other team
 * it meets (throwing him back as a slash does), and sticks in walls for 2
 * s. His secondary, the volley: three arrows fanned about 9 degrees apart,
 * every 3 s. The game's shooting sound ($98). */
enum {
  DRAW_MIN = 8, SHOT_COOL = 12,
  ARROW_SLOW = 3 * HERO_FIX, ARROW_FAST = 7 * HERO_FIX,
  ARROW_WEAK = 8, ARROW_STRONG = 20,
  ARROW_GRAVITY = 38,
  ARROW_STUCK = 2 * HERO_STEP_RATE, ARROW_LIFE = 4 * HERO_STEP_RATE,
  VOLLEY_COOL = 3 * HERO_STEP_RATE, VOLLEY_SPREAD = 40, VOLLEY_POWER = 200,
};

/* an arrow from the archer's chest along (ax, ay) (256 long), power 0-256 */
static void shoot(HeroSim *s, HeroActor *a, int ax, int ay, int power) {
  HeroShot *sh = NULL;
  for (int i = 0; i < HERO_SHOTS && !sh; i++) if (!s->shot[i].kind) sh = &s->shot[i];
  for (int i = 0; i < HERO_SHOTS && !sh; i++) if (s->shot[i].stuck) sh = &s->shot[i];   /* (full: one stuck in a wall goes) */
  if (!sh) return;
  int speed = ARROW_SLOW + (ARROW_FAST - ARROW_SLOW) * power / 256;
  memset(sh, 0, sizeof *sh);
  sh->kind = HERO_SHOT_ARROW;
  sh->team = a->team;
  sh->damage = (int16_t)(ARROW_WEAK + (ARROW_STRONG - ARROW_WEAK) * power / 256);
  if (a->rally) sh->damage = (int16_t)(sh->damage * 3 / 2);
  sh->life = ARROW_LIFE;
  sh->x = hero_mid_x(a) * HERO_FIX + ax * 8;
  sh->y = (hero_mid_y(a) - 2) * HERO_FIX + ay * 8;
  sh->vx = ax * speed / 256;
  sh->vy = ay * speed / 256;
}

static void keg_step(HeroSim *s, const HeroWorld *w, HeroShot *k);
static void fireball_step(HeroSim *s, const HeroWorld *w, HeroShot *sh);
static void bolt_step(HeroSim *s, const HeroWorld *w, HeroShot *sh);
static void cloud_step(HeroSim *s, HeroShot *sh);
static void ember_step(HeroSim *s, const HeroWorld *w, HeroShot *sh);

static void shots_step(HeroSim *s, const HeroWorld *w) {
  for (int i = 0; i < HERO_SHOTS; i++) {
    HeroShot *sh = &s->shot[i];
    if (!sh->kind) continue;
    if (sh->kind == HERO_SHOT_KEG) { keg_step(s, w, sh); continue; }
    if (sh->kind == HERO_SHOT_FIREBALL) { fireball_step(s, w, sh); continue; }
    if (sh->kind == HERO_SHOT_BOLT) { bolt_step(s, w, sh); continue; }
    if (sh->kind == HERO_SHOT_CLOUD) { cloud_step(s, sh); continue; }
    if (sh->kind == HERO_SHOT_FIRE) { ember_step(s, w, sh); continue; }
    if (!sh->life || !--sh->life) { sh->kind = 0; continue; }
    if (sh->stuck) continue;
    sh->vy += ARROW_GRAVITY;
    int32_t ax = sh->vx < 0 ? -sh->vx : sh->vx, ay = sh->vy < 0 ? -sh->vy : sh->vy;
    int n = (int)((ax > ay ? ax : ay) >> 9) + 1;         /* (2 px at most at a time) */
    for (int k = 0; k < n && sh->kind && !sh->stuck; k++) {
      sh->x += sh->vx / n;
      sh->y += sh->vy / n;
      int px = sh->x >> 8, py = sh->y >> 8;
      if (px < 0 || px >= HERO_MAP_W * 8 || py >= HERO_MAP_H * 8) { sh->kind = 0; break; }
      uint16_t at = py >= 0 ? attr_at(s, w, px, py) : 0;
      if ((at & A_WALL) || ((at & A_SLOPE) && py >= surface(s, w, px, py >> 3))) {
        sh->stuck = 1;
        sh->life = ARROW_STUCK;
        break;
      }
      for (int j = 0; j < HERO_ACTORS; j++) {
        HeroActor *t = &s->actor[j];
        if (!alive(t) || t->team == sh->team) continue;
        int feet = (t->y >> 8) + FOOT, mx = hero_mid_x(t);
        bool guard = shielded(t, sh->vx > 0 ? mx - 1 : mx + 1);   /* (coming at the shield's face) */
        int lo = mx - 6, hi = mx + 6;
        if (guard) { if (t->facing_right) hi = mx + 9; else lo = mx - 9; }
        if (px < lo || px > hi || py < feet - BODY_H || py > feet) continue;
        if (guard) event(s, HERO_SOUND_CLASH, t);
        else damage(s, t, sh->damage, sh->vx >= 0 ? 1 : -1);
        sh->kind = 0;
        break;
      }
    }
  }
}

/* ---- the knight's lunge ----
 * Holding the secondary winds it up (he shakes, faster and faster, and
 * glows red once it's loaded: half a second); let go then, it's a dash
 * along the aim (let go sooner: nothing), 5 px a step for 10 steps (not steeper upward than
 * 3 px a step; no gravity meanwhile: it crosses gaps), striking everything
 * of the other team it passes within 14 px for 25 damage, every 1.5 s. */
enum { LUNGE_STEPS = 10, LUNGE_SPEED = 5 * HERO_FIX, LUNGE_UP = 3 * HERO_FIX, LUNGE_REACH = 14, LUNGE_DAMAGE = 25, LUNGE_COOL = 90 };

static void start_lunge(HeroActor *a) {
  a->action = HERO_ACT_LUNGE;
  a->action_time = 0;
  a->hit_mask = 0;
  a->vx = a->aim_x * LUNGE_SPEED / 256;
  a->vy = a->aim_y * LUNGE_SPEED / 256;
  if (a->vy < -LUNGE_UP) a->vy = -LUNGE_UP;
  if (a->on_ground && a->vy > 0) a->vy = 0;
  if (a->vy < 0) a->on_ground = 0;
  a->jumping = 0;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

static void lunge_hits(HeroSim *s, HeroActor *a) {
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == a->team || (a->hit_mask >> j & 1)) continue;
    int dx = hero_mid_x(t) - hero_mid_x(a), dy = hero_mid_y(t) - hero_mid_y(a);
    if (dx * dx + dy * dy > LUNGE_REACH * LUNGE_REACH) continue;
    a->hit_mask |= 1u << j;
    if (!strike(s, a, t, LUNGE_DAMAGE, a->vx >= 0 ? 1 : -1)) {   /* (a shield: bounced back, the lunge over) */
      a->vx = a->vx > 0 ? -KNOCK : KNOCK;
      a->vy = 0;
      a->action_time = LUNGE_STEPS;
      return;
    }
  }
}


/* ---- the builder and the barrel man: pieces in the map ----
 * The builder hammers together, at the aimed spot within reach (about 5
 * tiles; 20 px ahead without an aim), a wall block (2 x 2 tiles of the
 * castle's stone, solid) or a ladder section (the builders' ladder, 2 x 3
 * tiles, climbable; its top a floor): 20 steps, then it's there (the knock
 * plays). A piece goes where the map is empty and nobody stands (a ladder
 * can be built round someone), resting on something (ground, a wall, a
 * plank, a ladder under a ladder) or against a wall at its side; the spot
 * aimed at slides down 3 tiles at most to find one. Each builder has 12
 * up at once: past that his oldest crumbles. His secondary, the hammer,
 * knocks down the piece aimed at (anyone's) at once, and hits the other
 * team in front of him for 6. Slashes break pieces too (a wall takes 4, a
 * ladder or barrel 2), and a keg's burst breaks all near it.
 * The barrel man puts a barrel (the builders' barrel, one solid tile) at
 * the aimed spot next to him, or picks up his team's barrel there; he
 * carries 3 and gets them back at his tent, one every half second. His
 * secondary throws a lit keg along the aim (as hard as the aim is long,
 * to 120 px: a stick throws it as far as it goes): it falls, bounces, stops on
 * the ground, and bursts after 1.5 s: 40 damage close by (less farther, to
 * 32 px), thrown back, and every piece within 28 px breaks; every 4 s. */
enum {
  BUILD_REACH = HERO_BUILD_REACH, BUILD_AHEAD = 20, BUILD_SLIDE = 3, BUILD_COOL = 8,
  HAMMER_STEPS = 16, HAMMER_HIT = 8, HAMMER_REACH = 18, HAMMER_PIECE_REACH = 24, HAMMER_DAMAGE = 6, HAMMER_COOL = 4,
  PUT_STEPS = 8, PUT_REACH = HERO_PUT_REACH, PUT_AHEAD = 12, REFILL_EVERY = 30,
  THROW_STEPS = 10, KEG_SPEED = 4 * HERO_FIX, KEG_SOFT = 24, KEG_FULL = 120, KEG_GRAVITY = 64, KEG_FUSE = 90, KEG_COOL = 4 * HERO_STEP_RATE,
  BURST_REACH = 32, BURST_DAMAGE = 40, BURST_BREAK = 28,
  A_FILLED = A_GROUND | A_WALL | A_SLOPE | A_LADDER,
};
static const uint8_t PIECE_HP[HERO_PIECE_KINDS] = { 4, 2, 2 };
/* the castle's stone pillar on level 2 (columns 28-29, rows 7-8): 2 x 2 */
static const uint16_t WALL_TILES[4] = { 0x1C92, 0x1C93, 0x1CAF, 0x1CB0 };

void hero_piece_size(int kind, int *w, int *h) {
  *w = kind == HERO_PIECE_BARREL ? 1 : 2;
  *h = kind == HERO_PIECE_LADDER ? 3 : kind == HERO_PIECE_BARREL ? 1 : 2;
}
uint16_t hero_piece_tile(const HeroWorld *w, int kind, int col, int row, int i) {
  (void)col; (void)row;
  if (kind == HERO_PIECE_WALL) return WALL_TILES[i & 3];
  if (kind == HERO_PIECE_LADDER) return w->ladder[i % 6];
  return w->barrel;
}

static bool body_in(const HeroActor *t, int x0, int y0, int x1, int y1) {
  int mx = hero_mid_x(t), feet = (t->y >> 8) + FOOT;
  return mx + BODY_HALF > x0 && mx - BODY_HALF < x1 && feet > y0 && feet - BODY_H < y1;
}

/* can a piece of this kind go with its top-left at tile (col, row)? */
static bool piece_fits(const HeroSim *s, const HeroWorld *w, int kind, int col, int row) {
  int pw, ph;
  hero_piece_size(kind, &pw, &ph);
  if (col < 1 || col + pw >= HERO_MAP_W || row < 1 || row + ph >= HERO_MAP_H) return false;
  for (int t = 0; t < 2; t++) {        /* (not on the tents) */
    int tc = s->tent_x[t] / 8;
    if (col + pw > tc - 4 && col < tc + 4) return false;
  }
  for (int r = row; r < row + ph; r++)
    for (int c = col; c < col + pw; c++)
      if (w->attr[s->map[r][c] & 0x3FF] & A_FILLED) return false;
  if (kind != HERO_PIECE_LADDER)
    for (int j = 0; j < HERO_ACTORS; j++) {
      const HeroActor *t = &s->actor[j];
      if (t->kind != HERO_ACTOR_NONE && !t->dead && body_in(t, col * 8, row * 8, (col + pw) * 8, (row + ph) * 8)) return false;
    }
  for (int c = col; c < col + pw; c++) {   /* resting on something */
    uint16_t at = w->attr[s->map[row + ph][c] & 0x3FF];
    if (at & (A_GROUND | A_WALL | A_SLOPE)) return true;
    if (kind == HERO_PIECE_LADDER && (at & A_LADDER)) return true;
  }
  for (int r = row; r < row + ph; r++)     /* or against a wall */
    if ((w->attr[s->map[r][col - 1] & 0x3FF] & A_WALL) || (w->attr[s->map[r][col + pw] & 0x3FF] & A_WALL)) return true;
  return false;
}

/* the point the aim reaches (the builder's, the barrel man's) */
static void aim_point(const HeroActor *a, int reach, int ahead, int *px, int *py) {
  int d = a->aim_len < 8 ? ahead : a->aim_len > reach ? reach : a->aim_len;
  *px = hero_mid_x(a) + a->aim_x * d / 256;
  *py = hero_mid_y(a) + a->aim_y * d / 256;
}

bool hero_piece_target(const HeroSim *s, const HeroWorld *w, const HeroActor *a, int kind, int *col, int *row) {
  int pw, ph, px, py;
  hero_piece_size(kind, &pw, &ph);
  if (kind == HERO_PIECE_BARREL) aim_point(a, PUT_REACH, PUT_AHEAD, &px, &py);
  else aim_point(a, BUILD_REACH, BUILD_AHEAD, &px, &py);
  int c = (px - pw * 4 + 4) >> 3, r = (py - ph * 4 + 4) >> 3;
  if (px - pw * 4 + 4 < 0) c = -1;
  *col = c; *row = r;
  for (int k = 0; k <= BUILD_SLIDE; k++)
    if (piece_fits(s, w, kind, c, r + k)) { *row = r + k; return true; }
  return false;
}

static int piece_at(const HeroSim *s, int px, int py) {
  for (int i = 0; i < HERO_PIECES; i++) {
    const HeroPiece *p = &s->piece[i];
    if (!p->kind) continue;
    int pw, ph;
    hero_piece_size(p->kind - 1, &pw, &ph);
    if (px >= p->col * 8 && px < (p->col + pw) * 8 && py >= p->row * 8 && py < (p->row + ph) * 8) return i;
  }
  return -1;
}

static void piece_remove(HeroSim *s, int i, bool quiet) {
  HeroPiece *p = &s->piece[i];
  int pw, ph;
  hero_piece_size(p->kind - 1, &pw, &ph);
  for (int r = 0; r < ph; r++)
    for (int c = 0; c < pw; c++) s->map[p->row + r][p->col + c] = p->under[r * pw + c];
  if (!quiet) event_at(s, HERO_SOUND_BREAK, HERO_FX_BREAK, p->col * 8 + pw * 4, p->row * 8 + ph * 4);
  memset(p, 0, sizeof *p);
}

static void piece_hit(HeroSim *s, int i, int dmg) {
  HeroPiece *p = &s->piece[i];
  if (p->hp > dmg) { p->hp = (uint8_t)(p->hp - dmg); event_at(s, HERO_SOUND_KNOCK, HERO_FX_NONE, p->col * 8 + 8, p->row * 8 + 8); return; }
  piece_remove(s, i, false);
}

static bool piece_put(HeroSim *s, const HeroWorld *w, const HeroActor *a, int kind, int col, int row) {
  int k = (int)(a - s->actor), mine = 0, oldest = -1, slot = -1;
  for (int i = 0; i < HERO_PIECES; i++) {
    const HeroPiece *p = &s->piece[i];
    if (!p->kind) { if (slot < 0) slot = i; continue; }
    if (p->owner != k || p->kind - 1 == HERO_PIECE_BARREL) continue;
    mine++;
    if (oldest < 0 || (uint16_t)(p->seq - s->piece[oldest].seq) > 0x8000u) oldest = i;
  }
  if (kind != HERO_PIECE_BARREL && mine >= HERO_BUILD_MAX && oldest >= 0) { piece_remove(s, oldest, false); if (slot < 0) slot = oldest; }
  if (slot < 0) return false;
  HeroPiece *p = &s->piece[slot];
  int pw, ph;
  hero_piece_size(kind, &pw, &ph);
  p->kind = (uint8_t)(kind + 1);
  p->team = a->team;
  p->owner = (uint8_t)k;
  p->hp = PIECE_HP[kind];
  p->col = (int16_t)col;
  p->row = (int16_t)row;
  p->seq = s->piece_seq++;
  p->pad = 0;
  memset(p->under, 0, sizeof p->under);
  for (int r = 0; r < ph; r++)
    for (int c = 0; c < pw; c++) {
      p->under[r * pw + c] = s->map[row + r][col + c];
      s->map[row + r][col + c] = hero_piece_tile(w, kind, col + c, row + r, r * pw + c);
    }
  return true;
}

static void start_build(HeroSim *s, const HeroWorld *w, HeroActor *a) {
  int col, row;
  if (!hero_piece_target(s, w, a, a->piece, &col, &row)) return;
  a->action = HERO_ACT_BUILD;
  a->action_time = 0;
  a->build_col = (int16_t)col;
  a->build_row = (int16_t)row;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

static void start_hammer(HeroActor *a) {
  a->action = HERO_ACT_HAMMER;
  a->action_time = 0;
  a->hit_mask = 0;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

static void hammer_hits(HeroSim *s, HeroActor *a) {
  for (int d = 6; d <= HAMMER_PIECE_REACH; d += 3) {   /* the first piece along the aim (pieces: a little farther) */
    int i = piece_at(s, hero_mid_x(a) + a->aim_x * d / 256, hero_mid_y(a) + a->aim_y * d / 256);
    if (i >= 0) { piece_remove(s, i, false); break; }
  }
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == a->team) continue;
    int dx = hero_mid_x(t) - hero_mid_x(a), dy = hero_mid_y(t) - hero_mid_y(a);
    if (dx * dx + dy * dy > HAMMER_REACH * HAMMER_REACH || dx * a->aim_x + dy * a->aim_y < 0) continue;
    strike(s, a, t, HAMMER_DAMAGE, a->aim_x >= 0 ? 1 : -1);
  }
}

/* the barrel man's press: his team's barrel there picked up, else one put down */
static void barrel_put(HeroSim *s, const HeroWorld *w, HeroActor *a) {
  int px, py;
  aim_point(a, PUT_REACH, PUT_AHEAD, &px, &py);
  int i = piece_at(s, px, py);
  if (i >= 0 && s->piece[i].kind - 1 == HERO_PIECE_BARREL && s->piece[i].team == a->team && a->barrels < HERO_BARRELS) {
    piece_remove(s, i, true);
    a->barrels++;
  } else {
    int col, row;
    if (!a->barrels || !hero_piece_target(s, w, a, HERO_PIECE_BARREL, &col, &row)) return;
    if (!piece_put(s, w, a, HERO_PIECE_BARREL, col, row)) return;
    a->barrels--;
    event_at(s, HERO_SOUND_KNOCK, HERO_FX_NONE, col * 8 + 4, row * 8 + 4);
  }
  a->action = HERO_ACT_PUT;
  a->action_time = 0;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

static void throw_keg(HeroSim *s, HeroActor *a) {
  HeroShot *sh = NULL;
  for (int i = 0; i < HERO_SHOTS && !sh; i++) if (!s->shot[i].kind) sh = &s->shot[i];
  for (int i = 0; i < HERO_SHOTS && !sh; i++) if (s->shot[i].stuck && s->shot[i].kind == HERO_SHOT_ARROW) sh = &s->shot[i];
  if (!sh) return;
  memset(sh, 0, sizeof *sh);
  sh->kind = HERO_SHOT_KEG;
  sh->team = a->team;
  sh->damage = (int16_t)(a->rally ? BURST_DAMAGE * 3 / 2 : BURST_DAMAGE);
  sh->life = KEG_FUSE;
  sh->x = hero_mid_x(a) * HERO_FIX;
  sh->y = (hero_mid_y(a) - 4) * HERO_FIX;
  /* as hard as the aim is long (the pointer near: a lob; a stick: full) */
  int strength = a->aim_len == 0 || a->aim_len > KEG_FULL ? KEG_FULL : a->aim_len < KEG_SOFT ? KEG_SOFT : a->aim_len;
  sh->vx = a->aim_x * KEG_SPEED / 256 * strength / KEG_FULL + a->vx / 2;
  sh->vy = a->aim_y * KEG_SPEED / 256 * strength / KEG_FULL - HERO_FIX;   /* (a little up: thrown) */
  a->action = HERO_ACT_THROW;
  a->action_time = 0;
  a->cool2 = KEG_COOL;
  if (a->aim_x) a->facing_right = a->aim_x > 0;
}

static void burst(HeroSim *s, HeroShot *k) {
  int x = k->x >> 8, y = k->y >> 8;
  event_at(s, HERO_SOUND_BURST, HERO_FX_BURST, x, y);
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == k->team) continue;
    int dx = hero_mid_x(t) - x, dy = hero_mid_y(t) - y;
    int d = (int)isqrt((uint32_t)(dx * dx + dy * dy));
    if (d > BURST_REACH) continue;
    damage(s, t, k->damage * (BURST_REACH * 2 - d) / (BURST_REACH * 2), dx >= 0 ? 1 : -1);
  }
  for (int i = 0; i < HERO_PIECES; i++) {
    HeroPiece *p = &s->piece[i];
    if (!p->kind) continue;
    int pw, ph;
    hero_piece_size(p->kind - 1, &pw, &ph);
    int nx = x < p->col * 8 ? p->col * 8 : x > (p->col + pw) * 8 ? (p->col + pw) * 8 : x;   /* (the nearest point of it) */
    int ny = y < p->row * 8 ? p->row * 8 : y > (p->row + ph) * 8 ? (p->row + ph) * 8 : y;
    if ((nx - x) * (nx - x) + (ny - y) * (ny - y) <= BURST_BREAK * BURST_BREAK) piece_remove(s, i, s->events >= HERO_EVENTS - 1);
  }
  k->kind = 0;
}

/* a keg in flight: falls, bounces off walls and the ground, rolls to a stop */
static void keg_step(HeroSim *s, const HeroWorld *w, HeroShot *k) {
  if (!--k->life) { burst(s, k); return; }
  k->vy += KEG_GRAVITY;
  if (k->vy > FALL_MAX) k->vy = FALL_MAX;
  int nx = (k->x + k->vx) >> 8, ny = (k->y + k->vy) >> 8, ox = k->x >> 8, oy = k->y >> 8;
  if (nx < 0 || nx >= HERO_MAP_W * 8) { k->vx = -k->vx / 2; nx = ox; }
  else if (attr_at(s, w, nx, oy) & A_WALL) { k->vx = -k->vx / 2; nx = ox; }
  uint16_t below = attr_at(s, w, nx, ny + 3);
  if (k->vy > 0 && (below & (A_GROUND | A_WALL | A_SLOPE)) && !(below & A_LADDER)) {
    int surf = surface(s, w, nx, (ny + 3) >> 3);
    if (surf >= 0 && surf <= ny + 4) {
      ny = surf - 3;
      k->vy = k->vy > 2 * HERO_FIX ? -k->vy / 3 : 0;   /* (a bounce, then still) */
      k->vx = k->vx * 3 / 4;
      if (k->vx > -32 && k->vx < 32) k->vx = 0;
      k->x = nx * HERO_FIX + (k->x & 255);
      k->y = ny * HERO_FIX;
      return;
    }
  }
  if (k->vy < 0 && (attr_at(s, w, nx, ny - 3) & A_WALL)) { k->vy = 0; ny = oy; }
  k->x = nx * HERO_FIX + ((k->x + k->vx) & 255);
  k->y = ny * HERO_FIX + ((k->y + k->vy) & 255);
}

/* ---- the mages ----
 * A mage casts for 16 steps (he stands; the spell happens at the 8th), at
 * the aimed point within 96 px (40 px ahead without an aim). His primary,
 * the attack button, and three powers: the special button casts the one
 * chosen (the switch button or the stick's circle goes to the next), or
 * the power keys cast each at once. Each power has its own wait.
 * The white mage heals (allies within 48 px of him, himself too: 25, every
 * 1.5 s); blinks (to the ground under the point, if he fits there; 6 s);
 * wards (the ally nearest the point within 24 px, else himself: half the
 * damage for 5 s; 10 s); rallies (allies within 48 px deal half as much
 * again for 5 s; 15 s).
 * The dark mage throws a fireball (straight, 4 px a step: 18 to the one it
 * hits, 8 to the others within 16 px; every second); calls lightning (half
 * a second after, on the ground under the point: 45 to the other team in
 * the column above it; 8 s); an ember cloud (56 px over the ground there,
 * dropping five embers in 3 s: 8 each; 12 s); and hexes (the enemy hero
 * nearest the point within 24 px: slowed to half, no actions, 3 s; 10 s).
 * Fire (his spells, all of them) sets wooden tiles alight: the map's ladders
 * (attribute $0800), the builders' ladders and barrels. A tile burns for
 * 1.5 s, sets its neighbours alight at half that, and burns away. */
enum {
  A_BURNS = 0x0800,
  CAST_EFFECT = 8, CAST_COOL = 6, SPELL_AHEAD = 40,
  HEAL_REACH = 48, HEAL_AMOUNT = 25, HEAL_COOL = 90,
  TARGET_REACH = 24, MAGIC_TIME = 5 * HERO_STEP_RATE, RALLY_REACH = 48, HEX_TIME = 3 * HERO_STEP_RATE,
  FIREBALL_SPEED = 4 * HERO_FIX, FIREBALL_LIFE = 50, FIREBALL_DAMAGE = 18, FIREBALL_SPLASH = 8, FIREBALL_REACH = 16, FIREBALL_COOL = 60,
  BOLT_WAIT = 30, BOLT_DAMAGE = 45, BOLT_HALF = 10, BOLT_HIGH = 160,
  CLOUD_HIGH = 56, CLOUD_LIFE = 180, CLOUD_EVERY = 36, EMBER_DAMAGE = 8, EMBER_REACH = 8, EMBER_GRAVITY = 48,
  FIRE_SPREAD = 45, FIRE_OUT = 90,
};
static const uint16_t POWER_COOL[2][HERO_POWERS] = {
  { 6 * HERO_STEP_RATE, 10 * HERO_STEP_RATE, 15 * HERO_STEP_RATE },   /* blink, ward, rally */
  { 8 * HERO_STEP_RATE, 12 * HERO_STEP_RATE, 10 * HERO_STEP_RATE },   /* lightning, ember cloud, hex */
};
static const int8_t EMBER_AT[5] = { -20, 12, -6, 22, 0 };

static bool is_mage(const HeroActor *a) { return a->role == HERO_ROLE_WHITE || a->role == HERO_ROLE_DARK; }

int hero_power_cool(int role, int power) {
  if ((role != HERO_ROLE_WHITE && role != HERO_ROLE_DARK) || power < 0 || power >= HERO_POWERS) return 0;
  return POWER_COOL[role == HERO_ROLE_DARK][power];
}

void hero_spell_target(const HeroActor *a, int *x, int *y) { aim_point(a, HERO_MAGE_REACH, SPELL_AHEAD, x, y); }

/* half as much again while rallied */
static int boosted(const HeroActor *a, int amount) { return a->rally ? amount * 3 / 2 : amount; }

static HeroShot *shot_new(HeroSim *s) {
  for (int i = 0; i < HERO_SHOTS; i++) if (!s->shot[i].kind) return &s->shot[i];
  for (int i = 0; i < HERO_SHOTS; i++) if (s->shot[i].stuck) return &s->shot[i];   /* (full: an arrow stuck in a wall goes) */
  return NULL;
}

/* the first ground at or under (px, py), within `depth` px: its surface, or -1 */
static int ground_under(const HeroSim *s, const HeroWorld *w, int px, int py, int depth) {
  for (int r = (py < 8 ? 0 : (py - 8) >> 3); r * 8 <= py + depth && r < HERO_MAP_H; r++) {
    int surf = surface(s, w, px, r);
    if (surf >= py - 8 && !(attr_at(s, w, px, surf - 1) & A_WALL)) return surf;
  }
  return -1;
}

/* where a blink to (px, py) lands: the ground there with room for the body, or -1 */
static int blink_spot(const HeroSim *s, const HeroWorld *w, int px, int py) {
  int surf = ground_under(s, w, px, py, 48);
  if (surf < 0 || surf >= HERO_MAP_H * 8) return -1;
  if (wall_in(s, w, px - BODY_HALF + 1, surf - BODY_H, surf - 1) || wall_in(s, w, px + BODY_HALF - 1, surf - BODY_H, surf - 1)) return -1;
  return surf;
}

/* the hero nearest (px, py) within `reach` (allies or enemies of `a`), or NULL */
static HeroActor *hero_near(HeroSim *s, const HeroActor *a, int px, int py, int reach, bool ally) {
  HeroActor *best = NULL;
  int32_t bd = reach * reach + 1;
  for (int j = 0; j < HERO_PLAYERS; j++) {
    HeroActor *t = &s->actor[j];
    if (t->kind != HERO_ACTOR_HERO || t->dead || (t->team == a->team) != ally) continue;
    int dx = hero_mid_x(t) - px, dy = hero_mid_y(t) - py;
    int32_t d = dx * dx + dy * dy;
    if (d < bd) { bd = d; best = t; }
  }
  return best;
}

/* a tile catches fire, if it burns (the map's wood, a builder's ladder or barrel) */
static void ignite(HeroSim *s, const HeroWorld *w, int col, int row) {
  if (col < 0 || col >= HERO_MAP_W || row < 0 || row >= HERO_MAP_H) return;
  int i = piece_at(s, col * 8, row * 8);
  if (!(w->attr[s->map[row][col] & 0x3FF] & A_BURNS) && !(i >= 0 && s->piece[i].kind - 1 != HERO_PIECE_WALL)) return;
  int slot = -1;
  for (int f = 0; f < HERO_FIRES; f++) {
    if (s->fire[f].on && s->fire[f].col == col && s->fire[f].row == row) return;
    if (!s->fire[f].on && slot < 0) slot = f;
  }
  if (slot < 0) return;
  HeroFire *f = &s->fire[slot];
  f->col = (int16_t)col;
  f->row = (int16_t)row;
  f->time = 0;
  f->on = 1;
  f->pad = 0;
}
static void ignite_around(HeroSim *s, const HeroWorld *w, int px, int py) {
  for (int dr = -1; dr <= 1; dr++)
    for (int dc = -1; dc <= 1; dc++) ignite(s, w, (px >> 3) + dc, (py >> 3) + dr);
}

static void fire_step(HeroSim *s, const HeroWorld *w) {
  for (int k = 0; k < HERO_FIRES; k++) {
    HeroFire *f = &s->fire[k];
    if (!f->on) continue;
    int i = piece_at(s, f->col * 8, f->row * 8);
    bool piece = i >= 0 && s->piece[i].kind - 1 != HERO_PIECE_WALL;
    if (!piece && !(w->attr[s->map[f->row][f->col] & 0x3FF] & A_BURNS)) { f->on = 0; continue; }   /* (gone already) */
    f->time++;
    if (f->time == FIRE_SPREAD) {
      ignite(s, w, f->col - 1, f->row); ignite(s, w, f->col + 1, f->row);
      ignite(s, w, f->col, f->row - 1); ignite(s, w, f->col, f->row + 1);
    }
    if (f->time >= FIRE_OUT) {
      if (piece) piece_remove(s, i, true);
      else s->map[f->row][f->col] = 0;
      f->on = 0;
    }
  }
}

static void blast(HeroSim *s, const HeroWorld *w, HeroShot *sh, const HeroActor *hit) {
  int x = sh->x >> 8, y = sh->y >> 8;
  event_at(s, HERO_SOUND_FIRE, HERO_FX_BLAST, x, y);
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (t == hit || !alive(t) || t->team == sh->team) continue;
    int dx = hero_mid_x(t) - x, dy = hero_mid_y(t) - y;
    if (dx * dx + dy * dy <= FIREBALL_REACH * FIREBALL_REACH) damage(s, t, sh->damage * FIREBALL_SPLASH / FIREBALL_DAMAGE, dx >= 0 ? 1 : -1);
  }
  ignite_around(s, w, x, y);
  sh->kind = 0;
}

/* the body of `t` at map point (px, py)? (a little wider: `half`) */
static bool body_at(const HeroActor *t, int px, int py, int half) {
  int feet = (t->y >> 8) + FOOT, mx = hero_mid_x(t);
  return px >= mx - half && px <= mx + half && py >= feet - BODY_H && py <= feet;
}

static void fireball_step(HeroSim *s, const HeroWorld *w, HeroShot *sh) {
  if (!--sh->life) { blast(s, w, sh, NULL); return; }
  for (int k = 0; k < 2; k++) {
    sh->x += sh->vx / 2;
    sh->y += sh->vy / 2;
    int px = sh->x >> 8, py = sh->y >> 8;
    if (px < 0 || px >= HERO_MAP_W * 8 || py >= HERO_MAP_H * 8) { sh->kind = 0; return; }
    uint16_t at = py >= 0 ? attr_at(s, w, px, py) : 0;
    if (at & A_BURNS) ignite(s, w, px >> 3, py >> 3);
    if ((at & A_WALL) || ((at & A_SLOPE) && py >= surface(s, w, px, py >> 3))) { blast(s, w, sh, NULL); return; }
    for (int j = 0; j < HERO_ACTORS; j++) {
      HeroActor *t = &s->actor[j];
      if (!alive(t) || t->team == sh->team || !body_at(t, px, py, 6)) continue;
      if (shielded(t, sh->vx > 0 ? hero_mid_x(t) - 1 : hero_mid_x(t) + 1)) {
        event(s, HERO_SOUND_CLASH, t);
        sh->kind = 0;
        return;
      }
      damage(s, t, sh->damage, sh->vx >= 0 ? 1 : -1);
      blast(s, w, sh, t);
      return;
    }
  }
}

/* lightning: the glow on the ground, then the strike */
static void bolt_step(HeroSim *s, const HeroWorld *w, HeroShot *sh) {
  if (--sh->life) return;
  int x = sh->x >> 8, ground = sh->y >> 8;
  event_at(s, HERO_SOUND_BOLT, HERO_FX_BOLT, x, ground);
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == sh->team) continue;
    int feet = (t->y >> 8) + FOOT, dx = hero_mid_x(t) - x;
    if (dx < -BOLT_HALF || dx > BOLT_HALF || feet > ground + 2 || feet < ground - BOLT_HIGH) continue;
    damage(s, t, sh->damage, dx >= 0 ? 1 : -1);
  }
  ignite(s, w, x >> 3, ground >> 3);
  ignite(s, w, x >> 3, (ground >> 3) - 1);
  sh->kind = 0;
}

static void cloud_step(HeroSim *s, HeroShot *sh) {
  --sh->life;
  if (sh->life % CLOUD_EVERY == 0) {
    int n = (CLOUD_LIFE - sh->life) / CLOUD_EVERY - 1;
    HeroShot *e = shot_new(s);
    if (e && e != sh) {
      memset(e, 0, sizeof *e);
      e->kind = HERO_SHOT_FIRE;
      e->team = sh->team;
      e->damage = sh->damage;
      e->life = 2 * HERO_STEP_RATE;
      e->x = sh->x + EMBER_AT[n % 5] * HERO_FIX;
      e->y = sh->y + 4 * HERO_FIX;
    }
  }
  if (!sh->life) sh->kind = 0;
}

/* an ember falling from the cloud */
static void ember_step(HeroSim *s, const HeroWorld *w, HeroShot *sh) {
  if (!--sh->life) { sh->kind = 0; return; }
  sh->vy += EMBER_GRAVITY;
  if (sh->vy > FALL_MAX / 2) sh->vy = FALL_MAX / 2;
  sh->y += sh->vy;
  int px = sh->x >> 8, py = sh->y >> 8;
  if (py >= HERO_MAP_H * 8) { sh->kind = 0; return; }
  for (int j = 0; j < HERO_ACTORS; j++) {
    HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == sh->team || !body_at(t, px, py, EMBER_REACH)) continue;
    damage(s, t, sh->damage, 0);
    sh->kind = 0;
    return;
  }
  uint16_t at = py >= 0 ? attr_at(s, w, px, py) : 0;
  if ((at & A_BURNS) || ((at & (A_GROUND | A_WALL | A_SLOPE)) && !(at & A_LADDER) && py >= surface(s, w, px, py >> 3)) || piece_at(s, px, py) >= 0) {
    ignite(s, w, px >> 3, py >> 3);
    event_at(s, 0, HERO_FX_BLAST, px, py);
    sh->kind = 0;
  }
}

/* a spell begins (false: nothing to cast it at) */
static bool start_cast(HeroSim *s, const HeroWorld *w, HeroActor *a, int spell) {
  int x, y;
  hero_spell_target(a, &x, &y);
  bool dark = a->role == HERO_ROLE_DARK;
  if (!dark && spell == 1 && blink_spot(s, w, x, y) < 0) return false;
  if (dark && spell == 3 && !hero_near(s, a, x, y, TARGET_REACH, false)) return false;
  a->action = HERO_ACT_CAST;
  a->action_time = 0;
  a->spell = (uint8_t)spell;
  a->cast_x = (int16_t)x;
  a->cast_y = (int16_t)y;
  if (spell) a->pcool[spell - 1] = POWER_COOL[dark][spell - 1];
  else a->cool2 = dark ? FIREBALL_COOL : HEAL_COOL;
  if (x != hero_mid_x(a)) a->facing_right = x > hero_mid_x(a);
  return true;
}

static void cast_effect(HeroSim *s, const HeroWorld *w, HeroActor *a) {
  int x = a->cast_x, y = a->cast_y;
  if (a->role == HERO_ROLE_WHITE) {
    if (a->spell == 0 || a->spell == 3) {          /* heal, rally: the allies around him */
      for (int j = 0; j < HERO_ACTORS; j++) {
        HeroActor *t = &s->actor[j];
        if (!alive(t) || t->team != a->team) continue;
        int dx = hero_mid_x(t) - hero_mid_x(a), dy = hero_mid_y(t) - hero_mid_y(a);
        int reach = a->spell ? RALLY_REACH : HEAL_REACH;
        if (dx * dx + dy * dy > reach * reach) continue;
        if (a->spell) { if (t->kind != HERO_ACTOR_HERO) continue; t->rally = MAGIC_TIME; }
        else { t->health = (int16_t)(t->health + HEAL_AMOUNT > t->max_health ? t->max_health : t->health + HEAL_AMOUNT); }
        event_at(s, 0, HERO_FX_SPARKLE, hero_mid_x(t), hero_mid_y(t));
      }
    } else if (a->spell == 1) {                     /* blink */
      int surf = blink_spot(s, w, x, y);
      if (surf < 0) return;
      event_at(s, 0, HERO_FX_BLINK, hero_mid_x(a), hero_mid_y(a));
      a->x = (x - 8) * HERO_FIX;
      a->vx = a->vy = 0;
      land(a, surf);
      a->climbing = 0;
      event_at(s, 0, HERO_FX_BLINK, hero_mid_x(a), hero_mid_y(a));
    } else {                                        /* ward */
      HeroActor *t = hero_near(s, a, x, y, TARGET_REACH, true);
      if (!t) t = a;
      t->ward = MAGIC_TIME;
      event_at(s, 0, HERO_FX_SPARKLE, hero_mid_x(t), hero_mid_y(t));
    }
    return;
  }
  if (a->spell == 3) {                              /* hex */
    HeroActor *t = hero_near(s, a, x, y, TARGET_REACH, false);
    if (!t) return;
    t->hex = HEX_TIME;
    t->action = 0;
    event_at(s, 0, HERO_FX_HEX, hero_mid_x(t), hero_mid_y(t));
    return;
  }
  HeroShot *sh = shot_new(s);
  if (!sh) return;
  memset(sh, 0, sizeof *sh);
  sh->team = a->team;
  if (a->spell != 1) event(s, HERO_SOUND_FIRE, a);   /* (lightning: its own, as it strikes) */
  if (a->spell == 0) {                              /* the fireball */
    sh->kind = HERO_SHOT_FIREBALL;
    sh->damage = (int16_t)boosted(a, FIREBALL_DAMAGE);
    sh->life = FIREBALL_LIFE;
    sh->x = hero_mid_x(a) * HERO_FIX + a->aim_x * 8;
    sh->y = (hero_mid_y(a) - 2) * HERO_FIX + a->aim_y * 8;
    sh->vx = a->aim_x * FIREBALL_SPEED / 256;
    sh->vy = a->aim_y * FIREBALL_SPEED / 256;
    return;
  }
  int ground = ground_under(s, w, x, y, 128);
  if (ground < 0) ground = y;
  sh->x = x * HERO_FIX;
  if (a->spell == 1) {                              /* lightning */
    sh->kind = HERO_SHOT_BOLT;
    sh->damage = (int16_t)boosted(a, BOLT_DAMAGE);
    sh->life = BOLT_WAIT;
    sh->y = ground * HERO_FIX;
  } else {                                          /* the ember cloud */
    sh->kind = HERO_SHOT_CLOUD;
    sh->damage = (int16_t)boosted(a, EMBER_DAMAGE);
    sh->life = CLOUD_LIFE;
    sh->y = (ground - CLOUD_HIGH < 0 ? 0 : ground - CLOUD_HIGH) * HERO_FIX;
  }
}

/* a slash's blade at its strike breaks a little of a piece in front */
static void slash_pieces(HeroSim *s, HeroActor *a) {
  for (int d = 8; d <= 20; d += 6) {
    int i = piece_at(s, hero_mid_x(a) + a->aim_x * d / 256, hero_mid_y(a) + a->aim_y * d / 256);
    if (i >= 0) { piece_hit(s, i, 1); return; }
  }
}

/* an action under way (`in`: the buttons held) */
static void action_step(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in) {
  switch (a->action) {
  case HERO_ACT_SLASH:
    a->action_time++;
    if (a->action_time >= SLASH_HIT && a->action_time <= SLASH_HIT_END) slash_hits(s, a);
    if (a->action_time == SLASH_HIT && a->kind == HERO_ACTOR_HERO) slash_pieces(s, a);
    if (a->action_time >= SLASH_STEPS) {
      a->action = 0;
      a->cool = a->kind == HERO_ACTOR_KING ? KING_COOL : SLASH_COOL;
    }
    break;
  case HERO_ACT_DRAW:
    if (a->action_time < HERO_DRAW_FULL) a->action_time++;
    if (!(in & HERO_IN_ATTACK)) {      /* let go: the arrow */
      int t = a->action_time < DRAW_MIN ? DRAW_MIN : a->action_time;
      shoot(s, a, a->aim_x, a->aim_y, (t - DRAW_MIN) * 256 / (HERO_DRAW_FULL - DRAW_MIN));
      event(s, HERO_SOUND_ARROW, a);
      a->action = 0;
      a->cool = SHOT_COOL;
    }
    break;
  case HERO_ACT_CHARGE:
    if (a->action_time < 255) a->action_time++;
    if (!(in & HERO_IN_SPECIAL)) {     /* let go: loaded, the lunge; else nothing; a slash asked for instead: at once */
      if (in & HERO_IN_ATTACK) a->action = 0;
      else if (a->action_time >= HERO_CHARGE_STEPS) start_lunge(a);
      else { a->action = 0; a->cool = SLASH_COOL; }
    }
    break;
  case HERO_ACT_LUNGE:
    a->action_time++;
    lunge_hits(s, a);
    if (a->action_time >= LUNGE_STEPS || !a->vx) {
      a->action = 0;
      a->vx /= 2;
      if (a->vy < 0) a->vy = 0;
      a->cool = SLASH_COOL;
      a->cool2 = LUNGE_COOL;
    }
    break;
  case HERO_ACT_SHIELD:
    if (a->action_time < 255) a->action_time++;
    if (!(in & HERO_IN_ATTACK)) { a->action = 0; a->cool = SHIELD_COOL; }
    break;
  case HERO_ACT_BUILD:
    a->action_time++;
    if (a->action_time % 6 == 3) event_at(s, HERO_SOUND_KNOCK, HERO_FX_NONE, a->build_col * 8 + 8, a->build_row * 8 + 8);
    if (a->action_time >= HERO_BUILD_STEPS) {
      a->action = 0;
      a->cool = BUILD_COOL;
      if (piece_fits(s, w, a->piece, a->build_col, a->build_row) && piece_put(s, w, a, a->piece, a->build_col, a->build_row)) {
        int pw, ph;
        hero_piece_size(a->piece, &pw, &ph);
        event_at(s, 0, HERO_FX_BUILT, a->build_col * 8 + pw * 4, a->build_row * 8 + ph * 4);
      }
    }
    break;
  case HERO_ACT_HAMMER:
    a->action_time++;
    if (a->action_time == HAMMER_HIT) hammer_hits(s, a);
    if (a->action_time >= HAMMER_STEPS) { a->action = 0; a->cool = HAMMER_COOL; }
    break;
  case HERO_ACT_PUT:
  case HERO_ACT_THROW:
    a->action_time++;
    if (a->action_time >= (a->action == HERO_ACT_PUT ? PUT_STEPS : THROW_STEPS)) { a->action = 0; a->cool = 4; }
    break;
  case HERO_ACT_BASH:
    a->action_time++;
    bash_hits(s, a);
    if (a->action_time >= BASH_STEPS) {
      a->action = 0;
      a->vx /= 3;
      a->cool = SHIELD_COOL;
      a->cool2 = BASH_COOL;
    }
    break;
  case HERO_ACT_CAST:
    a->action_time++;
    if (a->action_time == CAST_EFFECT) cast_effect(s, w, a);
    if (a->action_time >= HERO_CAST_STEPS) { a->action = 0; a->cool = CAST_COOL; }
    break;
  default: a->action = 0; break;
  }
}

static void set_aim(HeroActor *a, const HeroInput *in) {
  if (in && (in->buttons & HERO_IN_AIM) && (in->aim_x || in->aim_y)) {
    int32_t x = in->aim_x, y = in->aim_y;
    while (x > 4096 || x < -4096 || y > 4096 || y < -4096) { x /= 2; y /= 2; }   /* (no overflow below) */
    if (!x && !y) x = a->facing_right ? 1 : -1;
    uint32_t len = isqrt((uint32_t)(x * x + y * y));
    if (!len) len = 1;
    a->aim_x = (int16_t)(x * 256 / (int32_t)len);
    a->aim_y = (int16_t)(y * 256 / (int32_t)len);
    uint32_t far = isqrt((uint32_t)(in->aim_x * in->aim_x) + (uint32_t)(in->aim_y * in->aim_y));
    a->aim_len = (uint16_t)(far > 255 ? 255 : far);
  } else {
    a->aim_x = (int16_t)(a->facing_right ? 256 : -256);
    a->aim_y = 0;
    a->aim_len = 0;
  }
}

/* the primary action (the button pressed or held) and the secondary (the
 * other roles' own: phase 5; until then they slash) */
static void primary(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t press) {
  if (a->role == HERO_ROLE_BUILDER) {
    start_build(s, w, a);
  } else if (a->role == HERO_ROLE_BARREL) {
    if (press & HERO_IN_ATTACK) barrel_put(s, w, a);   /* (a press each) */
  } else if (a->role == HERO_ROLE_ARCHER || a->role == HERO_ROLE_SHIELD) {
    a->action = a->role == HERO_ROLE_ARCHER ? HERO_ACT_DRAW : HERO_ACT_SHIELD;
    a->action_time = 0;
    if (a->aim_x) a->facing_right = a->aim_x > 0;
  } else {
    start_slash(a);
  }
}
static void secondary(HeroSim *s, HeroActor *a) {
  if (a->role == HERO_ROLE_ARCHER) {
    for (int k = -1; k <= 1; k++)
      shoot(s, a, a->aim_x - a->aim_y * k * VOLLEY_SPREAD / 256, a->aim_y + a->aim_x * k * VOLLEY_SPREAD / 256, VOLLEY_POWER);
    event(s, HERO_SOUND_ARROW, a);
    a->cool = SHOT_COOL;
    a->cool2 = VOLLEY_COOL;
    if (a->aim_x) a->facing_right = a->aim_x > 0;
  } else if (a->role == HERO_ROLE_KNIGHT) {
    a->action = HERO_ACT_CHARGE;       /* (the lunge when he lets go) */
    a->action_time = 0;
    if (a->aim_x) a->facing_right = a->aim_x > 0;
  } else if (a->role == HERO_ROLE_SHIELD) {
    start_bash(a);
  } else if (a->role == HERO_ROLE_BUILDER) {
    start_hammer(a);
  } else if (a->role == HERO_ROLE_BARREL) {
    throw_keg(s, a);
  }
}

/* ---- the role wheel ----
 * At his tent (standing within 40 px of its middle) or while dead, the
 * wheel button opens a ring of the seven roles; the aim (when it moves) or
 * left / right picks one; jump, attack or the wheel button again takes it: at once at
 * the tent (with full health), when he comes back if dead. He stands while
 * it's open. The ring starts at the top and goes clockwise: the directions,
 * 256 long. */
static const int16_t WHEEL_DIR[HERO_ROLES][2] = {
  { 0, -256 }, { 200, -160 }, { 250, 57 }, { 111, 231 }, { -111, 231 }, { -250, 57 }, { -200, -160 },
};

static void set_role(HeroActor *a, int role) {
  a->role = (uint8_t)role;
  a->barrels = HERO_BARRELS;
  a->next_role = (uint8_t)role;
  a->max_health = ROLE_HEALTH[role];
  a->health = a->max_health;
  a->action = 0;
  a->cool = a->cool2 = 0;
  a->power = 0;
  memset(a->pcool, 0, sizeof a->pcool);
}

/* true while the wheel is open (the hero does nothing else) */
static bool wheel_step(HeroSim *s, HeroActor *a, const HeroInput *in, uint16_t b, uint16_t press) {
  bool at_tent = a->on_ground && !a->climbing && hero_mid_x(a) >= s->tent_x[a->team] - HERO_TENT_REACH &&
                 hero_mid_x(a) <= s->tent_x[a->team] + HERO_TENT_REACH;
  if (!a->wheel) {
    if ((press & HERO_IN_WHEEL) && (a->dead || at_tent) && !a->action) {
      a->wheel = 1;
      a->wheel_sel = a->dead ? a->next_role : a->role;
      return true;
    }
    return false;
  }
  if (!a->dead && !at_tent) { a->wheel = 0; return false; }   /* (thrown away from the tent) */
  int16_t ox = a->aim_x, oy = a->aim_y;
  if (in && (b & HERO_IN_AIM) && (in->aim_x || in->aim_y)) set_aim(a, in);
  if (a->aim_x != ox || a->aim_y != oy) {   /* (the aim moved: it picks; else the keys do) */
    int best = 0;
    int32_t bd = INT32_MIN;
    for (int r = 0; r < HERO_ROLES; r++) {
      int32_t d = WHEEL_DIR[r][0] * a->aim_x + WHEEL_DIR[r][1] * a->aim_y;
      if (d > bd) { bd = d; best = r; }
    }
    a->wheel_sel = (uint8_t)best;
  }
  if (press & HERO_IN_LEFT) a->wheel_sel = (uint8_t)((a->wheel_sel + HERO_ROLES - 1) % HERO_ROLES);
  if (press & HERO_IN_RIGHT) a->wheel_sel = (uint8_t)((a->wheel_sel + 1) % HERO_ROLES);
  if (press & (HERO_IN_WHEEL | HERO_IN_ATTACK | HERO_IN_JUMP)) {
    a->wheel = 0;
    if (a->dead) a->next_role = a->wheel_sel;
    else if (a->wheel_sel != a->role) set_role(a, a->wheel_sel);
    else a->next_role = a->role;
  }
  return true;
}

static void hero_step(HeroSim *s, const HeroWorld *w, HeroActor *a, int k, const HeroInput *in) {
  uint16_t b = in ? in->buttons : 0;
  uint16_t press = (uint16_t)(b & ~a->held);
  a->held = b;
  if (a->dead) {
    a->dead_time++;
    wheel_step(s, a, in, b, press);
    move_actor(s, w, a, 0, 0);         /* (the body falls and lies) */
    if (a->dead_time >= HERO_RESPAWN_STEPS && !s->winner) {
      a->wheel = 0;
      if (a->next_role != a->role) { a->role = a->next_role; a->max_health = ROLE_HEALTH[a->role]; }
      place_at_tent(s, a, k);
    }
    return;
  }
  if (a->hurt) { a->hurt--; b = press = 0; }
  if (s->winner) { b &= (uint16_t)~(HERO_IN_ATTACK | HERO_IN_SPECIAL); press &= b; }
  if (a->cool) a->cool--;
  if (a->cool2) a->cool2--;
  for (int p = 0; p < HERO_POWERS; p++) if (a->pcool[p]) a->pcool[p]--;
  if (a->ward) a->ward--;
  if (a->rally) a->rally--;
  if (a->hex) { a->hex--; b &= (uint16_t)~(HERO_IN_ATTACK | HERO_IN_SPECIAL | HERO_IN_SWITCH | HERO_IN_POWER1 | HERO_IN_POWER2 | HERO_IN_POWER3); press &= b; }
  if (wheel_step(s, a, in, b, press)) { move_actor(s, w, a, 0, 0); return; }
  if (a->role == HERO_ROLE_BUILDER && (press & HERO_IN_SWITCH) && a->action != HERO_ACT_BUILD) a->piece = (uint8_t)(a->piece == HERO_PIECE_WALL ? HERO_PIECE_LADDER : HERO_PIECE_WALL);
  if (a->role == HERO_ROLE_BARREL && a->barrels < HERO_BARRELS && a->on_ground && s->step % REFILL_EVERY == 0 &&
      hero_mid_x(a) >= s->tent_x[a->team] - HERO_TENT_REACH && hero_mid_x(a) <= s->tent_x[a->team] + HERO_TENT_REACH)
    a->barrels++;                      /* (back at his tent) */
  bool held = a->action == HERO_ACT_DRAW || a->action == HERO_ACT_SHIELD || a->action == HERO_ACT_CHARGE;   /* (aimed while held) */
  if (!a->action || held) set_aim(a, in);
  if (held && a->aim_x) a->facing_right = a->aim_x > 0;
  bool ready = !a->action && !a->cool && !a->climbing;
  if (is_mage(a)) {
    if (press & HERO_IN_SWITCH) a->power = (uint8_t)((a->power + 1) % HERO_POWERS);
    int want = press & HERO_IN_POWER1 ? 0 : press & HERO_IN_POWER2 ? 1 : press & HERO_IN_POWER3 ? 2 : -1;
    if (want >= 0) a->power = (uint8_t)want;
    else if (press & HERO_IN_SPECIAL) want = a->power;
    if (ready && want >= 0) { if (!a->pcool[want]) start_cast(s, w, a, want + 1); }
    else if (ready && (b & HERO_IN_ATTACK) && !a->cool2) start_cast(s, w, a, 0);
  } else if (ready && ((press & HERO_IN_SPECIAL) || (a->role == HERO_ROLE_KNIGHT && (b & HERO_IN_SPECIAL))) && !a->cool2) secondary(s, a);
  else if (ready && (b & HERO_IN_ATTACK)) primary(s, w, a, press);
  else if (a->action == HERO_ACT_SHIELD && (press & HERO_IN_SPECIAL) && !a->cool2) start_bash(a);   /* (the bash from behind the shield) */
  bool facing = a->facing_right;
  if (a->action == HERO_ACT_SHIELD && a->on_ground) {   /* kneeling: no running, jumping or climbing */
    b &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT | HERO_IN_UP | HERO_IN_DOWN | HERO_IN_JUMP | HERO_IN_DROP);
    press &= b;
    a->vx = 0;
  }
  if (a->action == HERO_ACT_BASH) b &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT), press &= b;
  if ((a->action == HERO_ACT_BUILD || a->action == HERO_ACT_CAST) && a->on_ground) {   /* hammering, casting: he stands */
    b &= (uint16_t)~(HERO_IN_LEFT | HERO_IN_RIGHT | HERO_IN_UP | HERO_IN_DOWN | HERO_IN_JUMP | HERO_IN_DROP);
    press &= b;
    a->vx = 0;
  }
  move_actor(s, w, a, b, press);
  if (a->hex) {                        /* hexed: half as fast */
    if (a->vx > RUN / 2) a->vx = RUN / 2;
    if (a->vx < -RUN / 2) a->vx = -RUN / 2;
  }
  if (a->action) {
    a->facing_right = facing;
    if (a->on_ground && a->action != HERO_ACT_LUNGE && a->action != HERO_ACT_BASH) {   /* slower while swinging or drawing */
      int max = a->action == HERO_ACT_DRAW || a->action == HERO_ACT_CHARGE ? RUN / 3 : RUN / 2;
      if (a->vx > max) a->vx = max;
      if (a->vx < -max) a->vx = -max;
    }
    action_step(s, w, a, b);
  }
  /* deadly ground (spikes, water) and the bottom of the map */
  int feet = (a->y >> 8) + FOOT;
  if (feet >= HERO_MAP_H * 8 || (a->on_ground && (attr_at(s, w, hero_mid_x(a), feet) & A_DEADLY) && !(attr_at(s, w, hero_mid_x(a), feet) & A_WALL)))
    kill(s, a);
}

static void king_step(HeroSim *s, HeroActor *k) {
  if (k->dead) { if (k->dead_time < 0xFFFF) k->dead_time++; return; }
  if (k->calm < 0xFFFF) k->calm++;
  if (k->calm >= KING_CALM && k->health < k->max_health && s->step % KING_HEAL_EVERY == 0) k->health++;
  if (k->cool) k->cool--;
  if (k->action) { action_step(s, NULL, k, 0); return; }
  if (k->cool || s->winner) return;
  /* an enemy next to him: turn to him and swing */
  for (int j = 0; j < HERO_PLAYERS; j++) {
    const HeroActor *t = &s->actor[j];
    if (!alive(t) || t->team == k->team) continue;
    int dx = hero_mid_x(t) - hero_mid_x(k), dy = hero_mid_y(t) - hero_mid_y(k);
    if (dx < -KING_REACH || dx > KING_REACH || dy < -20 || dy > 20) continue;
    k->facing_right = dx >= 0;
    k->aim_x = (int16_t)(dx >= 0 ? 256 : -256);
    k->aim_y = 0;
    start_slash(k);
    break;
  }
}

void hero_sim_step(HeroSim *s, const HeroWorld *w, const HeroInput *in, int n) {
  s->step++;
  s->events = 0;
  if (s->winner) s->over_steps++;
  for (int i = 0; i < HERO_ACTORS; i++) {
    HeroActor *a = &s->actor[i];
    if (a->kind == HERO_ACTOR_HERO) hero_step(s, w, a, i % HERO_TEAM_MAX, (i < n && (a->human || s->ai)) ? &in[i] : NULL);
    else if (a->kind == HERO_ACTOR_KING) king_step(s, a);
  }
  shots_step(s, w);
  fire_step(s, w);
}

uint64_t hero_sim_hash(const HeroSim *s) {
  const uint8_t *p = (const uint8_t *)s;
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < sizeof *s; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
  return h;
}

/* ---- for the AI's planner ---- */

_Static_assert((int)HERO_BODY_H == (int)BODY_H && (int)HERO_RUN == (int)RUN, "hero_sim.h's copies");

bool hero_sim_probe(const HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in, uint16_t press) {
  move_actor((HeroSim *)s, w, a, in, press);   /* (it only reads the simulation: the map, kneeling teammates) */
  int feet = (a->y >> 8) + FOOT;
  if (feet >= HERO_MAP_H * 8) return false;
  return !(a->on_ground && hero_sim_deadly(s, w, hero_mid_x(a), feet));
}
int hero_sim_surface(const HeroSim *s, const HeroWorld *w, int px, int row) { return surface(s, w, px, row); }
bool hero_sim_wall(const HeroSim *s, const HeroWorld *w, int px, int py) { return (attr_at(s, w, px, py) & A_WALL) != 0; }
bool hero_sim_deadly(const HeroSim *s, const HeroWorld *w, int px, int feet) {
  uint16_t at = attr_at(s, w, px, feet);
  return (at & A_DEADLY) && !(at & A_WALL);
}

bool hero_piece_fits(const HeroSim *s, const HeroWorld *w, int kind, int col, int row) { return piece_fits(s, w, kind, col, row); }

void hero_sim_set_role(HeroSim *s, int actor, int role) {
  if (actor >= 0 && actor < HERO_PLAYERS && role >= 0 && role < HERO_ROLES) set_role(&s->actor[actor], role);
}

/* a piece put straight into the map (tests' set-ups, the editor later), as
 * actor `owner` builds it; false if it doesn't fit there */
bool hero_sim_put_piece(HeroSim *s, const HeroWorld *w, int owner, int kind, int col, int row) {
  if (owner < 0 || owner >= HERO_ACTORS || kind < 0 || kind >= HERO_PIECE_KINDS || !piece_fits(s, w, kind, col, row)) return false;
  return piece_put(s, w, &s->actor[owner], kind, col, row);
}
