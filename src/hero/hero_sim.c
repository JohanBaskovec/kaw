/*
 * Hero mode's simulation (hero_sim.h). Phase 3 (docs/MODES.md, "Build
 * plan"): the match's set-up (the map, both tents and kings, the teams at
 * their tents) and movement: running, jumping, slopes, walls, planks,
 * ladders.
 */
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
  int size = set->team_size < 1 ? 1 : set->team_size > HERO_TEAM_MAX ? HERO_TEAM_MAX : set->team_size;
  int mine = set->player_team & 1;
  int32_t foot = (s->ground_y - 16) * HERO_FIX;
  /* players 0-7: the local player's team; 8-15: the other team */
  for (int side = 0; side < 2; side++)
    for (int k = 0; k < size; k++) {
      HeroActor *a = &s->actor[side * HERO_TEAM_MAX + k];
      int team = side == 0 ? mine : !mine;
      int inward = team == 0 ? 1 : -1;  /* toward the middle of the map */
      a->kind = HERO_ACTOR_HERO;
      a->team = (uint8_t)team;
      a->role = side == 0 && k == 0 ? HERO_ROLE_KNIGHT : AI_ROLES[k];
      a->human = side == 0 && k == 0;
      a->facing_right = inward > 0;
      a->x = (s->tent_x[team] - 8 + inward * (24 + k * 14)) * HERO_FIX;
      a->y = foot;
      a->on_ground = 1;
      a->health = 18;
      a->drop_row = -1;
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
    k->health = 40;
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
  RUN = 640,                           /* 2.5 px a step: 150 px a second (the original walks 17) */
  ACCEL = 96, DECEL = 128,             /* on the ground, per step */
  AIR_ACCEL = 64,                      /* about 70% */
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

static void move_actor(HeroSim *s, const HeroWorld *w, HeroActor *a, uint16_t in) {
  uint16_t press = (uint16_t)(in & ~a->held);
  a->held = in;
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
  int dir = (in & HERO_IN_RIGHT ? 1 : 0) - (in & HERO_IN_LEFT ? 1 : 0);
  int acc = a->on_ground ? ACCEL : AIR_ACCEL;
  if (dir) {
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
   * down + jump on a plank drops through it */
  if (a->jump_buf && (a->on_ground || a->coyote)) {
    uint16_t under = attr_at(s, w, cx, feet);
    uint16_t below = attr_at(s, w, cx, (feet | 7) + 1);   /* (ground's grass is $0001 too, with walls under it) */
    if ((in & HERO_IN_DOWN) && a->on_ground && is_plank(under) && !(under & A_LADDER) && !(below & (A_GROUND | A_WALL | A_SLOPE))) {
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
    if (best >= 0) { land(a, best); a->coyote = COYOTE; }
    else { a->on_ground = 0; a->vy = 0; }
  }
  if (!a->on_ground) {
    if (a->coyote) a->coyote--;
    if (a->jumping && a->vy < 0 && !(in & (HERO_IN_JUMP | HERO_IN_UP)) && a->vy < -JUMP_CUT) a->vy = -JUMP_CUT;
    a->vy += GRAVITY;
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

void hero_sim_step(HeroSim *s, const HeroWorld *w, const HeroInput *in, int n) {
  s->step++;
  for (int i = 0; i < HERO_ACTORS; i++) {
    HeroActor *a = &s->actor[i];
    if (a->kind == HERO_ACTOR_NONE) continue;
    uint16_t b = (i < HERO_PLAYERS && i < n && a->human) ? in[i].buttons : 0;
    move_actor(s, w, a, b);
  }
}

uint64_t hero_sim_hash(const HeroSim *s) {
  const uint8_t *p = (const uint8_t *)s;
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < sizeof *s; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
  return h;
}
